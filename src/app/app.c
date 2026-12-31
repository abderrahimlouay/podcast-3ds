#include "app.h"
#include "../parser/feed_parser.h"
#include "../page/page.h"
#include "../parser/chapters.h"
#include "../parser/json.h"
#include "../parser/opml.h"
#include "../picture/picture.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { MAX_PATH = 512, MAX_FEED = 64 << 20, MAX_OPML = 8 << 20, MAX_IMAGE = 12 << 20, MAX_CHAPTERS = 1 << 20, MAX_SEARCH = 2 << 20 };
struct App { char folder[256]; char *certificates; Storage *storage; Net *net; };

App *app_open(const char *folder, const char *certificates)
{
    char path[MAX_PATH];
    App *a = calloc(1, sizeof *a);
    if (!a || snprintf(a->folder, sizeof a->folder, "%s", folder) >= (int)sizeof a->folder) { free(a); return NULL; }
    mkdir(folder, 0777);
    snprintf(path, sizeof path, "%s/episodes", folder);
    mkdir(path, 0777);
    snprintf(path, sizeof path, "%s/covers", folder);
    mkdir(path, 0777);
    snprintf(path, sizeof path, "%s/library.db", folder);
    a->storage = storage_open(path);
    a->certificates = certificates ? strdup(certificates) : NULL;
    a->net = net_new(certificates);
    if (a->storage && a->net && (a->certificates || !certificates)) return a;
    app_close(a);
    return NULL;
}

void app_close(App *a)
{
    if (!a) return;
    storage_close(a->storage);
    net_free(a->net);
    free(a->certificates);
    free(a);
}

Storage *app_storage(App *a) { return a->storage; }

static AppReport report(AppResult result, int64_t feed, const char *message)
{
    AppReport r = { .result = result, .feed = feed };
    snprintf(r.message, sizeof r.message, "%s", message ? message : "");
    return r;
}

// ---- Feeds ----

// What people type or paste, as an address. false: cannot be one.
static bool clean_address(const char *text, char *out, size_t size)
{
    static const char *const others[] = { "feed://", "itpc://", "pcast://", "podcast://" };
    while (*text && (unsigned char)*text <= ' ') text++;
    size_t length = strlen(text);
    while (length && (unsigned char)text[length - 1] <= ' ') length--;
    if (length > 5 && !strncasecmp(text, "feed:http", 9)) { text += 5; length -= 5; }
    const char *scheme = "";
    if (strncasecmp(text, "http://", 7) && strncasecmp(text, "https://", 8)) {
        scheme = "https://";
        for (size_t i = 0; i < sizeof others / sizeof *others; i++) {
            size_t n = strlen(others[i]);
            if (!strncasecmp(text, others[i], n)) { text += n; length -= n; scheme = "http://"; break; } // these stand for http
        }
    }
    for (size_t i = 0; i < length; i++) if ((unsigned char)text[i] <= ' ') return false;
    return length > 3 && memchr(text, '.', length) && snprintf(out, size, "%s%.*s", scheme, (int)length, text) < (int)size;
}

typedef struct { App *app; int64_t feed; bool first; int added; bool failed; } Saving;

static void save(void *user, Episode *e)
{
    Saving *s = user;
    if (s->failed) return;
    e->feed_id = s->feed;
    e->is_new = !s->first; // a new subscription does not bring hundreds of "new" episodes
    SaveResult result = storage_save_episode(s->app->storage, e);
    s->added += result == SAVE_ADDED;
    s->failed = result == SAVE_FAILED;
}

typedef enum { READ_OK, READ_NOT_A_FEED, READ_STORAGE } ReadResult;

// Reads a downloaded feed into the library. The caller has begun a transaction.
static ReadResult read_feed(Saving *s, const char *path, Feed *known, const NetAnswer *answer)
{
    static char block[16 << 10];
    size_t length;
    FILE *file = fopen(path, "rb");
    FeedParser *p = feed_parser_new(save, s);
    bool ok = file && p;
    while (ok && (length = fread(block, 1, sizeof block, file)) > 0) ok = feed_parser_write(p, block, length);
    ok = ok && feed_parser_finish(p);
    ReadResult result = !ok ? READ_NOT_A_FEED : s->failed ? READ_STORAGE : READ_OK;
    if (result == READ_OK) {
        Feed *f = feed_parser_feed(p);
        f->id = known->id;
        f->refreshed = time(NULL);
        if (feed_parser_whole(p)) { // otherwise ask for all of it again next time
            text_set(&f->etag, answer->etag);
            text_set(&f->modified, answer->modified);
        }
        if (!storage_update_feed(s->app->storage, f)) result = READ_STORAGE;
        text_set(&known->new_url, f->new_url);
    }
    feed_parser_free(p);
    if (file) fclose(file);
    return result;
}

static void ignore(void *user, Episode *e) { (void)user; (void)e; }

// A feed that says it moved is only followed when there is a feed at the new address.
static bool is_feed_at(App *a, const char *address, const char *path)
{
    static char block[16 << 10];
    NetAnswer answer;
    size_t length;
    bool ok = net_get(a->net, &(NetRequest){ .url = address, .max_size = MAX_FEED }, path, &answer) == NET_OK;
    net_answer_clear(&answer);
    FILE *file = ok ? fopen(path, "rb") : NULL;
    FeedParser *p = file ? feed_parser_new(ignore, NULL) : NULL;
    ok = p != NULL;
    while (ok && (length = fread(block, 1, sizeof block, file)) > 0) ok = feed_parser_write(p, block, length);
    ok = ok && feed_parser_finish(p);
    feed_parser_free(p);
    if (file) fclose(file);
    return ok;
}

static void follow(App *a, const Feed *f, const char *moved, bool sure, const char *path)
{
    char address[1024];
    if (!moved || !strcmp(moved, f->url) || !clean_address(moved, address, sizeof address)) return;
    if (sure || is_feed_at(a, address, path)) storage_move_feed(a->storage, f->id, address); // refused when it is a subscription already
}

static AppReport refresh(App *a, Feed *f, AppProgress progress)
{
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/feed.tmp", a->folder);
    NetAnswer answer;
    // Downloaded completely first: the library is then changed in one short moment, or not at all.
    NetResult net = net_get(a->net, &(NetRequest){ .url = f->url, .etag = f->etag, .modified = f->modified, .max_size = MAX_FEED,
        .progress = progress.progress, .user = progress.user }, path, &answer);
    AppReport r = report(net == NET_OK ? APP_OK : net == NET_NOT_MODIFIED ? APP_NOTHING_NEW : APP_NETWORK, f->id, answer.message);
    r.net = net;
    if (net == NET_OK) {
        Saving s = { .app = a, .feed = f->id, .first = f->refreshed == 0 };
        ReadResult read = storage_begin(a->storage) ? read_feed(&s, path, f, &answer) : READ_STORAGE;
        if (read == READ_OK && !storage_commit(a->storage)) read = READ_STORAGE;
        if (read == READ_STORAGE) r = report(APP_STORAGE, f->id, storage_error(a->storage));
        if (read == READ_NOT_A_FEED) r = report(APP_NOT_A_FEED, f->id, answer.type);
        storage_rollback(a->storage);
        if (read == READ_OK) {
            r.added = s.added;
            if (f->new_url) follow(a, f, f->new_url, answer.moved_to && !strcmp(answer.moved_to, f->new_url), path);
            else follow(a, f, answer.moved_to, true, path);
        }
        unlink(path);
    }
    net_answer_clear(&answer);
    return r;
}

AppReport app_refresh(App *a, int64_t id, AppProgress progress)
{
    Feed f;
    if (!storage_feed(a->storage, id, &f)) return report(APP_UNKNOWN, id, "no such subscription");
    AppReport r = refresh(a, &f, progress);
    feed_clear(&f);
    return r;
}

AppReport app_subscribe(App *a, const char *text, AppProgress progress)
{
    char address[1024];
    if (!clean_address(text, address, sizeof address)) return report(APP_NOT_A_FEED, 0, "not an address");
    int64_t id = storage_add_feed(a->storage, address, NULL);
    if (!id) return report(APP_STORAGE, 0, storage_error(a->storage));
    AppReport r = app_refresh(a, id, progress);
    if (r.result != APP_OK && r.result != APP_NOTHING_NEW) { // never read: do not keep it
        Feed f;
        if (storage_feed(a->storage, id, &f) && !f.refreshed) { storage_remove_feed(a->storage, id); r.feed = 0; }
        feed_clear(&f);
    }
    return r;
}

int app_refresh_all(App *a, AppProgress progress, AppEach *each, void *user)
{
    FeedList list;
    int added = 0;
    if (!storage_feeds(a->storage, &list)) return 0;
    for (int i = 0; i < list.count; i++) {
        AppReport r = refresh(a, &list.items[i], progress);
        added += r.added;
        if (each && !each(user, &r, i + 1, list.count)) break;
    }
    feed_list_free(&list);
    return added;
}

// ---- Chapters ----

static char *whole_file(const char *path, long most, size_t *length) // NULL: not there, empty or too large
{
    FILE *file = fopen(path, "rb");
    char *data = NULL;
    long size = -1;
    if (file && !fseek(file, 0, SEEK_END)) size = ftell(file);
    if (size > 0 && size <= most) data = malloc((size_t)size);
    if (data) { rewind(file); size = (long)fread(data, 1, (size_t)size, file); }
    if (file) fclose(file);
    *length = data ? (size_t)size : 0;
    return data;
}

static void chapters_path(const App *a, int64_t id, char *path) { snprintf(path, MAX_PATH, "%s/episodes/%lld.chapters", a->folder, (long long)id); }
static size_t read_audio(void *stream, int64_t at, void *out, size_t size) { return stream_read(stream, at, out, size); }

static void from_notes(const char *notes, ChapterList *list)
{
    Page page;
    Str text = { 0 };
    page_read(&page, notes);
    for (int i = 0; i < page.count; i++) if (page.runs[i].kind == RUN_TEXT) str_puts(&text, page.runs[i].text); else str_putc(&text, '\n');
    page_free(&page);
    if (text.p) chapters_from_text(text.p, list);
    str_free(&text);
}

void app_chapters(App *a, int64_t id, Stream *stream, ChapterList *list)
{
    char path[MAX_PATH];
    size_t length;
    Episode e;
    *list = (ChapterList){ 0 };
    if (!storage_episode(a->storage, id, &e)) return;
    chapters_path(a, id, path);
    char *json = whole_file(path, MAX_CHAPTERS, &length);
    if (json) chapters_from_json(json, length, list);
    free(json);
    if (!list->count) {
        Stream *s = stream ? stream_hold(stream) : e.file ? stream_file(e.file) : NULL;
        if (s) chapters_from_audio(read_audio, s, stream_size(s), list);
        stream_release(s);
    }
    if (!list->count && e.notes) from_notes(e.notes, list);
    while (list->count && e.duration > 0 && list->items[list->count - 1].start >= e.duration) free(list->items[--list->count].title);
    episode_clear(&e);
}

// ---- Searching ----

const char *app_directory = "https://itunes.apple.com/search?media=podcast&limit=30&term=";

void found_list_free(FoundList *list)
{
    for (int i = 0; i < list->count; i++) { Found *f = &list->items[i]; free(f->title); free(f->author); free(f->kind); free(f->url); free(f->image); }
    free(list->items);
    *list = (FoundList){ 0 };
}

typedef struct { FoundList *list; int room; } Finding;
static void found_value(void *user, const char *path, const char *text)
{
    Finding *f = user;
    int at, used = 0;
    if (sscanf(path, "results.%d%n", &at, &used) != 1 || at < 0 || at >= 200) return;
    if (at >= f->room) {
        Found *more = realloc(f->list->items, (size_t)(at + 16) * sizeof *more);
        if (!more) return;
        memset(more + f->room, 0, (size_t)(at + 16 - f->room) * sizeof *more);
        f->list->items = more;
        f->room = at + 16;
    }
    if (at >= f->list->count) f->list->count = at + 1;
    Found *one = &f->list->items[at];
    const char *name = path + used;
    if (!strcmp(name, ".collectionName")) text_set(&one->title, text);
    if (!strcmp(name, ".artistName")) text_set(&one->author, text);
    if (!strcmp(name, ".primaryGenreName")) text_set(&one->kind, text);
    if (!strcmp(name, ".feedUrl")) text_set(&one->url, text);
    if (!strcmp(name, ".artworkUrl100")) text_set(&one->image, text);
    if (!strcmp(name, ".trackCount")) one->episodes = atoi(text);
}

AppReport app_search(App *a, const char *words, AppProgress progress, FoundList *list)
{
    char address[1024], path[MAX_PATH];
    size_t n = (size_t)snprintf(address, sizeof address, "%s", app_directory), length;
    for (const unsigned char *p = (const unsigned char *)words; *p && n + 4 < sizeof address; p++) {
        const bool plain = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9');
        n += (size_t)snprintf(address + n, sizeof address - n, plain ? "%c" : "%%%02X", *p);
    }
    NetAnswer answer;
    *list = (FoundList){ 0 };
    snprintf(path, sizeof path, "%s/search.tmp", a->folder);
    const NetResult net = net_get(a->net, &(NetRequest){ .url = address, .max_size = MAX_SEARCH, .progress = progress.progress, .user = progress.user }, path, &answer);
    AppReport r = report(net == NET_OK ? APP_OK : APP_NETWORK, 0, answer.message);
    r.net = net;
    net_answer_clear(&answer);
    char *data = net == NET_OK ? whole_file(path, MAX_SEARCH, &length) : NULL;
    unlink(path);
    if (net == NET_OK && (!data || !json_read(data, length, found_value, &(Finding){ .list = list }))) { r.result = APP_NETWORK; r.net = NET_REFUSED; }
    free(data);
    int kept = 0;
    for (int i = 0; i < list->count; i++) { // some have no public feed
        Found *f = &list->items[i], none = { 0 };
        if (f->url && f->title) { Found swap = list->items[kept]; list->items[kept++] = *f; *f = swap; }
        else { free(f->title); free(f->author); free(f->kind); free(f->url); free(f->image); *f = none; }
    }
    list->count = kept;
    return r;
}

// ---- Downloads ----

static const char *ending(const Episode *e)
{
    static const struct { const char *type, *ending; } known[] = {
        { "audio/mpeg", ".mp3" }, { "audio/mp3", ".mp3" }, { "audio/mp4", ".m4a" }, { "audio/x-m4a", ".m4a" }, { "audio/m4a", ".m4a" },
        { "audio/aac", ".aac" }, { "audio/ogg", ".ogg" }, { "audio/opus", ".opus" }, { "audio/flac", ".flac" }, { "audio/wav", ".wav" } };
    for (size_t i = 0; e->audio_type && i < sizeof known / sizeof *known; i++)
        if (!strncasecmp(e->audio_type, known[i].type, strlen(known[i].type))) return known[i].ending;
    size_t length = strcspn(e->audio_url, "?#");
    for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
        size_t n = strlen(known[i].ending);
        if (length > n && !strncasecmp(e->audio_url + length - n, known[i].ending, n)) return known[i].ending;
    }
    return ".mp3";
}

// Named by number: titles can hold what the SD card cannot.
static void episode_path(const App *a, const Episode *e, char *path)
{
    snprintf(path, MAX_PATH, "%s/episodes/%lld%s", a->folder, (long long)e->id, ending(e));
}

// ---- Covers ----

void app_picture_path(const App *a, const char *url, char *path, size_t size) // many episodes can have the same one
{
    uint64_t hash = 14695981039346656037u; // FNV-1a
    for (const char *p = url; *p; p++) hash = (hash ^ (unsigned char)*p) * 1099511628211u;
    snprintf(path, size, "%s/covers/%08lx%08lx", a->folder, (unsigned long)(hash >> 32), (unsigned long)(hash & 0xFFFFFFFF));
}

bool app_picture_fetch(Net *net, const char *url, const char *path, AppProgress progress)
{
    char whole[MAX_PATH + 4];
    NetAnswer answer;
    snprintf(whole, sizeof whole, "%s.tmp", path);
    bool ok = net_get(net, &(NetRequest){ .url = url, .max_size = MAX_IMAGE, .progress = progress.progress, .user = progress.user }, whole, &answer) == NET_OK
        && picture_make(whole, path);
    net_answer_clear(&answer);
    unlink(whole);
    return ok;
}

// ---- Episodes ----

Net *app_new_net(const App *a) { return net_new(a->certificates); }

AppReport app_transfer_start(App *a, int64_t id, AppTransfer *t)
{
    Episode e;
    *t = (AppTransfer){ .episode = id };
    if (!storage_episode(a->storage, id, &e)) return report(APP_UNKNOWN, 0, "no such episode");
    AppReport r = report(e.file && !access(e.file, F_OK) ? APP_NOTHING_NEW : APP_OK, e.feed_id, NULL);
    t->feed = e.feed_id;
    t->size = e.audio_size;
    t->url = strdup(e.audio_url);
    episode_path(a, &e, t->path);
    if (e.image_url) {
        t->image = strdup(e.image_url);
        app_picture_path(a, e.image_url, t->image_path, sizeof t->image_path);
    }
    if (e.chapters_url) {
        t->chapters = strdup(e.chapters_url);
        chapters_path(a, id, t->chapters_path);
    }
    episode_clear(&e);
    return t->url ? r : report(APP_STORAGE, t->feed, "no memory");
}

AppReport app_transfer_run(Net *net, const AppTransfer *t, AppProgress progress)
{
    NetAnswer answer;
    AppReport r = report(APP_OK, t->feed, NULL);
    if (t->image && !t->at_once && access(t->image_path, F_OK)) app_picture_fetch(net, t->image, t->image_path, (AppProgress){ 0 }); // it goes on without
    NetResult result = net_download(net, &(NetRequest){ .url = t->url, .progress = progress.progress, .user = progress.user, .stream = t->stream }, t->path, &answer);
    if (result != NET_OK) { r = report(APP_NETWORK, t->feed, answer.message); r.net = result; }
    else if (answer.type && !strncasecmp(answer.type, "text/html", 9)) { // the sign-in page of a hotspot, for example
        unlink(t->path);
        r = report(APP_NETWORK, t->feed, "a web page instead of audio");
        r.net = NET_REFUSED;
    }
    net_answer_clear(&answer);
    if (r.result == APP_OK && t->chapters) { // it is no loss without them
        net_get(net, &(NetRequest){ .url = t->chapters, .max_size = MAX_CHAPTERS }, t->chapters_path, &answer);
        net_answer_clear(&answer);
    }
    return r;
}

AppReport app_transfer_end(App *a, AppTransfer *t, AppReport r)
{
    if (r.result == APP_OK && !storage_set_file(a->storage, t->episode, t->path)) r = report(APP_STORAGE, t->feed, storage_error(a->storage));
    free(t->url); free(t->image); free(t->chapters);
    t->url = t->image = t->chapters = NULL;
    return r;
}

AppReport app_download(App *a, int64_t id, AppProgress progress)
{
    AppTransfer t;
    AppReport r = app_transfer_start(a, id, &t);
    if (r.result == APP_OK) r = app_transfer_run(a->net, &t, progress);
    r = app_transfer_end(a, &t, r);
    if (r.result == APP_NOTHING_NEW) r.result = APP_OK;
    return r;
}

static void delete_files(const App *a, const Episode *e)
{
    char path[MAX_PATH];
    episode_path(a, e, path);
    net_forget(path);
    if (e->file) unlink(e->file);
    chapters_path(a, e->id, path);
    unlink(path);
}

bool app_delete_download(App *a, int64_t id)
{
    Episode e;
    if (!storage_episode(a->storage, id, &e)) return false;
    delete_files(a, &e);
    episode_clear(&e);
    return storage_set_file(a->storage, id, NULL);
}

bool app_listened(App *a, int64_t id, int seconds, int duration, int heard, int64_t now)
{
    Episode e;
    int64_t feed = 0;
    if (heard > 0 && storage_episode(a->storage, id, &e)) { feed = e.feed_id; episode_clear(&e); }
    bool over = duration > 60 && seconds >= duration - 30;
    bool ok = storage_begin(a->storage) && storage_set_position(a->storage, id, seconds, now) && (!feed || storage_add_heard(a->storage, feed, (int)(now / 86400), heard)) && (duration <= 0 || storage_set_duration(a->storage, id, duration))
        && (!over || storage_set_played(a->storage, id, true));
    if (ok && storage_commit(a->storage)) return true;
    storage_rollback(a->storage);
    return false;
}

int64_t app_finished(App *a, int64_t id, bool delete_file)
{
    EpisodeList queue;
    Episode e;
    int64_t next = 0;
    if (storage_queue(a->storage, &queue)) {
        bool behind = false;
        for (int i = 0; i < queue.count; i++) {
            const Episode *q = &queue.items[i];
            if (q->id == id) { behind = true; next = 0; } // the ones before it only count when none follows
            else if (q->file && !next) next = q->id;
        }
        if (behind && !next) for (int i = 0; i < queue.count && !next; i++) if (queue.items[i].file && queue.items[i].id != id) next = queue.items[i].id;
        episode_list_free(&queue);
    }
    storage_queue_remove(a->storage, id);
    storage_set_played(a->storage, id, true);
    if (delete_file && storage_episode(a->storage, id, &e)) {
        if (!e.favorite) app_delete_download(a, id);
        episode_clear(&e);
    }
    return next;
}

// Looks at what is in the folder. Trying the names of every episode takes minutes on an SD card.
static void delete_files_of(App *a, int64_t feed)
{
    typedef struct { char text[48]; } Name;
    Name *names = NULL;
    size_t count = 0, room = 0;
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/episodes", a->folder);
    DIR *folder = opendir(path);
    for (struct dirent *f; folder && (f = readdir(folder)); ) {
        if (*f->d_name < '0' || *f->d_name > '9' || strlen(f->d_name) >= sizeof(Name)) continue;
        if (count == room) {
            Name *more = realloc(names, (room = room * 2 + 16) * sizeof *more);
            if (!more) break;
            names = more;
        }
        strcpy(names[count++].text, f->d_name);
    }
    if (folder) closedir(folder);
    for (size_t i = 0; i < count; i++) {
        Episode e;
        if (storage_episode(a->storage, atoll(names[i].text), &e) && e.feed_id == feed) { // 12.mp3, 12.mp3.part, 12.mp3.tag
            snprintf(path, sizeof path, "%s/episodes/%s", a->folder, names[i].text);
            unlink(path);
        }
        episode_clear(&e);
    }
    free(names);
}

bool app_unsubscribe(App *a, int64_t feed)
{
    delete_files_of(a, feed);
    return storage_remove_feed(a->storage, feed);
}

// ---- OPML ----

typedef struct { Storage *storage; } Importing;
static void import_one(void *user, const char *url, const char *title)
{
    char address[1024];
    if (clean_address(url, address, sizeof address)) storage_add_feed(((Importing *)user)->storage, address, title);
}

static int feed_count(App *a)
{
    FeedList list;
    if (!storage_feeds(a->storage, &list)) return 0;
    int n = list.count;
    feed_list_free(&list);
    return n;
}

int app_import_opml(App *a, const char *path)
{
    size_t size;
    char *data = whole_file(path, MAX_OPML, &size);
    int added = -1;
    if (data && storage_begin(a->storage)) {
        int before = feed_count(a);
        bool ok = opml_read(data, size, import_one, &(Importing){ .storage = a->storage });
        if (ok) added = feed_count(a) - before;
        if (!ok) storage_rollback(a->storage);
        else if (!storage_commit(a->storage)) added = -1;
    }
    free(data);
    return added;
}

bool app_export_opml(App *a, const char *path)
{
    FeedList list;
    if (!storage_feeds(a->storage, &list)) return false;
    FILE *file = fopen(path, "wb");
    bool ok = file && opml_write(file, &list);
    if (file && fclose(file)) ok = false;
    feed_list_free(&list);
    return ok;
}
