#include "net.h"
#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef NET_MBEDTLS // the 3DS
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#endif

// The poll() of the 3DS does not wake up when a connection opens, only when its time is over. curl_easy_perform gives
// it a whole second, which every new connection then takes. So there is a loop of our own below, with short waits.
#ifdef NET_MBEDTLS
enum { WAIT_MS = 10 };
#else
enum { WAIT_MS = 200 };
#endif

#define AGENT "Podcast3DS/0.1 (+https://github.com/abderrahimlouay/podcast-3ds)"
enum { MAX_PATH = 512 };

struct Net {
    CURL *curl;
    CURLM *multi; // holds the open connections
    int receive_buffer;
    char *certificates;
#ifdef NET_MBEDTLS
    mbedtls_x509_crt authorities;
#endif
};

#ifdef NET_MBEDTLS
// curl would read all the authorities again for every connection, which takes the console seconds.
static CURLcode use_authorities(CURL *curl, void *config, void *net)
{
    (void)curl;
    mbedtls_ssl_conf_ca_chain(config, &((Net *)net)->authorities, NULL);
    return CURLE_OK;
}
#endif

Net *net_new(const char *certificates)
{
    static bool started;
    if (!started && curl_global_init(CURL_GLOBAL_DEFAULT)) return NULL;
    started = true;
    Net *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    n->curl = curl_easy_init(); // kept: it reuses connections, and a new secure one takes the console seconds
    n->multi = curl_multi_init();
    if (certificates) n->certificates = strdup(certificates);
#ifdef NET_MBEDTLS
    mbedtls_x509_crt_init(&n->authorities);
    // More than 0: some could not be read, the others can be used. Without any, no server is trusted.
    if (certificates && mbedtls_x509_crt_parse_file(&n->authorities, certificates) < 0) { net_free(n); return NULL; }
#endif
    if (!n->curl || !n->multi || (certificates && !n->certificates)) { net_free(n); return NULL; }
    return n;
}

void net_free(Net *n)
{
    if (!n) return;
    if (n->curl) curl_easy_cleanup(n->curl);
    if (n->multi) curl_multi_cleanup(n->multi);
    free(n->certificates);
#ifdef NET_MBEDTLS
    mbedtls_x509_crt_free(&n->authorities);
#endif
    free(n);
}

void net_answer_clear(NetAnswer *a)
{
    free(a->etag); free(a->modified); free(a->type); free(a->moved_to);
    *a = (NetAnswer){ 0 };
}

void net_set_receive_buffer(Net *n, int bytes) { n->receive_buffer = bytes; }

static int on_socket(void *net, curl_socket_t socket, curlsocktype purpose)
{
    int bytes = ((Net *)net)->receive_buffer;
    (void)purpose;
    if (bytes) setsockopt(socket, SOL_SOCKET, SO_RCVBUF, &bytes, sizeof bytes); // when refused, the system's stays
    return CURL_SOCKOPT_OK;
}

static CURLcode transfer(Net *n)
{
    CURLcode result = CURLE_FAILED_INIT;
    if (curl_multi_add_handle(n->multi, n->curl)) return result;
    int running = 1, left;
    while (running) {
        if (curl_multi_perform(n->multi, &running)) break;
        if (running && curl_multi_poll(n->multi, NULL, 0, WAIT_MS, NULL)) break;
    }
    for (CURLMsg *m; (m = curl_multi_info_read(n->multi, &left)); ) if (m->msg == CURLMSG_DONE) result = m->data.result;
    curl_multi_remove_handle(n->multi, n->curl);
    return result;
}

// ---- One request ----

typedef struct {
    const NetRequest *request;
    NetAnswer *answer;
    FILE *file;
    const char *tag;      // what an earlier call was told the file is
    const char *tag_path; // where to note it, or NULL
    int64_t had;         // bytes from an earlier call
    int64_t got;         // bytes of this one
    int64_t total;       // of the whole file, 0 when unknown
    int64_t range_start; // what a 206 says it starts at
    bool temporary;      // a redirect that is not for ever was met
    bool redirected, disk_full, too_large, cancelled, wrong_range;
} Transfer;

static bool header_is(const char *line, size_t length, const char *name, char **value)
{
    size_t n = strlen(name);
    if (length <= n || strncasecmp(line, name, n) || line[n] != ':') return false;
    const char *p = line + n + 1, *end = line + length;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    while (end > p && (unsigned char)end[-1] <= ' ') end--;
    free(*value);
    *value = strndup(p, (size_t)(end - p));
    return true;
}

static size_t on_header(char *line, size_t size, size_t count, void *user)
{
    Transfer *t = user;
    size_t length = size * count;
    if (length > 5 && !strncasecmp(line, "HTTP/", 5)) { // each redirect has headers of its own
        const char *space = memchr(line, ' ', length);
        int status = space ? atoi(space + 1) : 0;
        if (status == 301 || status == 308) t->redirected = true;
        else if (status >= 300 && status < 400 && status != 304) t->redirected = t->temporary = true;
        char message[sizeof t->answer->message];
        memcpy(message, t->answer->message, sizeof message);
        net_answer_clear(t->answer);
        memcpy(t->answer->message, message, sizeof message);
        t->answer->status = status;
        t->range_start = -1;
        t->total = 0;
        return length;
    }
    char *range = NULL;
    if (header_is(line, length, "ETag", &t->answer->etag) || header_is(line, length, "Last-Modified", &t->answer->modified)
        || header_is(line, length, "Content-Type", &t->answer->type)) return length;
    if (header_is(line, length, "Content-Range", &range) && range) {
        long long start = -1, end = 0, total = 0;
        if (sscanf(range, "bytes %lld-%lld/%lld", &start, &end, &total) >= 2) { t->range_start = start; t->total = total; }
        else if (sscanf(range, "bytes */%lld", &total) == 1) t->total = total;
    }
    free(range);
    return length;
}

// `path`.tag holds the ETag or date of the server's file that `path`.part is the beginning of.
static const char *tag_of(const NetAnswer *a)
{
    // A weak ETag, W/"...", does not promise the same bytes.
    return a->etag && strncmp(a->etag, "W/", 2) ? a->etag : a->modified;
}

static void read_tag(const char *path, char *tag, size_t size)
{
    FILE *file = fopen(path, "rb");
    size_t length = file ? fread(tag, 1, size - 1, file) : 0;
    tag[length] = 0;
    if (file) fclose(file);
}

static void write_tag(const char *path, const NetAnswer *a)
{
    const char *tag = tag_of(a);
    FILE *file = tag ? fopen(path, "wb") : NULL;
    if (!file) { unlink(path); return; }
    fputs(tag, file);
    fclose(file);
}

static size_t on_body(char *data, size_t size, size_t count, void *user)
{
    Transfer *t = user;
    size_t length = size * count;
    int status = t->answer->status;
    if (status != 200 && status != 206) return length; // the page of an error
    if (status == 206 && !t->got) { // some servers send the piece without looking whether the file is still the same
        const char *tag = tag_of(t->answer);
        if (t->range_start != t->had || !t->tag || (tag && strcmp(tag, t->tag))) { t->wrong_range = true; return 0; }
    }
    if (status == 200 && t->had) { // the file changed, or the server cannot go on: from the beginning
        rewind(t->file);
        if (ftruncate(fileno(t->file), 0)) { t->disk_full = true; return 0; }
        t->had = 0;
    }
    if (status == 200 && !t->got && t->tag_path) write_tag(t->tag_path, t->answer); // now: the battery can run out before the end
    t->got += (int64_t)length;
    if (t->request->max_size && t->had + t->got > t->request->max_size) { t->too_large = true; return 0; }
    if (fwrite(data, 1, length, t->file) != length) { t->disk_full = true; return 0; }
    return length;
}

static int on_progress(void *user, curl_off_t total, curl_off_t done, curl_off_t a, curl_off_t b)
{
    Transfer *t = user;
    (void)a; (void)b;
    if (!t->request->progress) return 0;
    int64_t whole = t->total ? t->total : total ? t->had + total : 0;
    if (t->request->progress(t->request->user, t->had + done, whole)) return 0;
    t->cancelled = true;
    return 1;
}

static NetResult result_of(const Transfer *t, CURLcode code)
{
    int status = t->answer->status;
    if (t->cancelled) return NET_CANCELLED;
    if (t->disk_full) return NET_NO_SPACE;
    if (t->too_large) return NET_TOO_LARGE;
    if (code == CURLE_PEER_FAILED_VERIFICATION || code == CURLE_SSL_CACERT_BADFILE || code == CURLE_SSL_CONNECT_ERROR) return NET_NOT_SECURE;
    if (code == CURLE_UNSUPPORTED_PROTOCOL || code == CURLE_URL_MALFORMAT || code == CURLE_TOO_MANY_REDIRECTS) return NET_REFUSED;
    if (code != CURLE_OK) return NET_NO_CONNECTION;
    if (status == 304) return NET_NOT_MODIFIED;
    return status == 200 || status == 206 ? NET_OK : NET_REFUSED;
}

static struct curl_slist *add_header(struct curl_slist *list, const char *name, const char *value)
{
    char line[600];
    if (!value || strpbrk(value, "\r\n") || snprintf(line, sizeof line, "%s: %s", name, value) >= (int)sizeof line) return list;
    struct curl_slist *longer = curl_slist_append(list, line);
    return longer ? longer : list;
}

static NetResult perform(Net *n, Transfer *t, const char *if_range, bool compressed)
{
    CURL *c = n->curl;
    setvbuf(t->file, NULL, _IOFBF, 64 << 10); // the SD card is slow with small pieces
    char error[CURL_ERROR_SIZE] = "";
    char range[32];
    struct curl_slist *headers = NULL;
    curl_easy_reset(c); // keeps the open connections
    curl_easy_setopt(c, CURLOPT_URL, t->request->url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, AGENT);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https"); // a feed must not lead to files or other services
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L); // podcasts often pass through several counters
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L); // no total limit: an episode can take an hour
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, error);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, t);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, t);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, t);
    curl_easy_setopt(c, CURLOPT_SOCKOPTFUNCTION, on_socket);
    curl_easy_setopt(c, CURLOPT_SOCKOPTDATA, n);
#ifdef NET_MBEDTLS
    curl_easy_setopt(c, CURLOPT_CAINFO, NULL);
    curl_easy_setopt(c, CURLOPT_SSL_CTX_FUNCTION, use_authorities);
    curl_easy_setopt(c, CURLOPT_SSL_CTX_DATA, n);
#else
    if (n->certificates) curl_easy_setopt(c, CURLOPT_CAINFO, n->certificates);
#endif
    if (compressed) curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    if (t->had) {
        snprintf(range, sizeof range, "%lld-", (long long)t->had);
        curl_easy_setopt(c, CURLOPT_RANGE, range);
        headers = add_header(headers, "If-Range", if_range);
    } else {
        headers = add_header(headers, "If-None-Match", t->request->etag);
        headers = add_header(headers, "If-Modified-Since", t->request->modified);
    }
    if (headers) curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);

    CURLcode code = transfer(n);
    curl_slist_free_all(headers);
    if (code != CURLE_OK) snprintf(t->answer->message, sizeof t->answer->message, "%s", *error ? error : curl_easy_strerror(code));
    else if (t->answer->status >= 400) snprintf(t->answer->message, sizeof t->answer->message, "HTTP %d", t->answer->status);
    if (code == CURLE_OK && t->redirected && !t->temporary) {
        char *url = NULL;
        if (curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &url) == CURLE_OK && url) t->answer->moved_to = strdup(url);
    }
    static const CURLINFO times[] = { CURLINFO_NAMELOOKUP_TIME_T, CURLINFO_CONNECT_TIME_T, CURLINFO_APPCONNECT_TIME_T, CURLINFO_STARTTRANSFER_TIME_T };
    int *const into[] = { &t->answer->found_ms, &t->answer->connected_ms, &t->answer->secured_ms, &t->answer->answered_ms };
    for (int i = 0; i < 4; i++) {
        curl_off_t microseconds = 0;
        curl_easy_getinfo(c, times[i], &microseconds);
        *into[i] = (int)(microseconds / 1000);
    }
    // Leave no pointer into this function behind.
    curl_easy_reset(c);
    return result_of(t, code);
}

// ---- Into files ----

static bool beside(char *out, const char *path, const char *ending) { return snprintf(out, MAX_PATH, "%s%s", path, ending) < MAX_PATH; }

static NetResult no_file(NetAnswer *a, const char *path)
{
    snprintf(a->message, sizeof a->message, "%.80s: %s", path, strerror(errno));
    return NET_NO_SPACE;
}

NetResult net_get(Net *n, const NetRequest *request, const char *path, NetAnswer *answer)
{
    *answer = (NetAnswer){ 0 };
    Transfer t = { .request = request, .answer = answer, .file = fopen(path, "wb") };
    if (!t.file) return no_file(answer, path);
    NetResult result = perform(n, &t, NULL, true);
    if (fclose(t.file) && result == NET_OK) result = no_file(answer, path);
    if (result != NET_OK) unlink(path);
    return result;
}

void net_forget(const char *path)
{
    char name[MAX_PATH];
    if (beside(name, path, ".part")) unlink(name);
    if (beside(name, path, ".tag")) unlink(name);
}

NetResult net_download(Net *n, const NetRequest *request, const char *path, NetAnswer *answer)
{
    char part[MAX_PATH], tag_path[MAX_PATH], tag[512];
    struct stat info;
    *answer = (NetAnswer){ 0 };
    if (!beside(part, path, ".part") || !beside(tag_path, path, ".tag")) { errno = ENAMETOOLONG; return no_file(answer, path); }

    for (int attempt = 0; ; attempt++) {
        read_tag(tag_path, tag, sizeof tag);
        bool go_on = *tag && !stat(part, &info) && info.st_size > 0;
        Transfer t = { .request = request, .answer = answer, .file = fopen(part, go_on ? "ab" : "wb"), .tag = tag, .tag_path = tag_path,
            .had = go_on ? info.st_size : 0 };
        if (!t.file) return no_file(answer, part);
        int64_t had = t.had;
        NetResult result = perform(n, &t, tag, false);
        if (fclose(t.file) && result == NET_OK) result = no_file(answer, part);
        if (had && answer->status == 416 && t.total == had) result = NET_OK; // it was complete already
        else if (had && (answer->status == 416 || t.wrong_range) && attempt == 0) { // the pieces do not fit: once more from the beginning
            net_forget(path);
            net_answer_clear(answer);
            continue;
        }
        if (result == NET_REFUSED && !t.had && !t.got) net_forget(path);
        if (result != NET_OK) return result;
        unlink(path); // the 3DS does not rename onto a file
        if (rename(part, path)) return no_file(answer, path);
        unlink(tag_path);
        return NET_OK;
    }
}
