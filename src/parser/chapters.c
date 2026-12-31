#include "chapters.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { MOST = 400, TITLE = 200 };

static void add(ChapterList *list, int start, const char *title)
{
    if (list->count >= MOST || start < 0) return;
    if (!(list->count & 15)) {
        Chapter *more = realloc(list->items, (size_t)(list->count + 16) * sizeof *more);
        if (!more) return;
        list->items = more;
    }
    while (*title == ' ' || *title == '\n') title++;
    list->items[list->count++] = (Chapter){ start, strdup(title) };
}

static int earlier(const void *a, const void *b) { return ((const Chapter *)a)->start - ((const Chapter *)b)->start; }
static void sort(ChapterList *list) { if (list->count) qsort(list->items, (size_t)list->count, sizeof *list->items, earlier); }

static uint32_t big(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static uint32_t seven(const uint8_t *p) { return (uint32_t)(p[0] & 127) << 21 | (uint32_t)(p[1] & 127) << 14 | (uint32_t)(p[2] & 127) << 7 | (p[3] & 127); }

// ---- ID3 ----

static void utf8(char *out, size_t *n, uint32_t c)
{
    if (*n + 5 > TITLE) return;
    if (c < 0x80) out[(*n)++] = (char)c;
    else if (c < 0x800) { out[(*n)++] = (char)(0xC0 | c >> 6); out[(*n)++] = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { out[(*n)++] = (char)(0xE0 | c >> 12); out[(*n)++] = (char)(0x80 | (c >> 6 & 63)); out[(*n)++] = (char)(0x80 | (c & 63)); }
    else { out[(*n)++] = (char)(0xF0 | c >> 18); out[(*n)++] = (char)(0x80 | (c >> 12 & 63)); out[(*n)++] = (char)(0x80 | (c >> 6 & 63)); out[(*n)++] = (char)(0x80 | (c & 63)); }
    out[*n] = 0;
}

static void id3_text(const uint8_t *p, size_t size, char *out) // the first byte says how it is written
{
    size_t n = 0;
    *out = 0;
    if (size < 2) return;
    const int kind = *p++;
    size--;
    if (kind == 0) { while (size-- && *p) utf8(out, &n, *p++); return; }
    if (kind == 3) { snprintf(out, TITLE, "%.*s", (int)size, (const char *)p); return; }
    bool little = false;
    if (kind == 1 && size >= 2) { little = p[0] == 0xFF; p += 2; size -= 2; }
    for (; size >= 2; p += 2, size -= 2) {
        uint32_t c = little ? p[0] | (uint32_t)p[1] << 8 : big(p, 2);
        if (!c) break;
        if (c >= 0xD800 && c < 0xDC00 && size >= 4) {
            p += 2; size -= 2;
            c = 0x10000 + ((c - 0xD800) << 10) + (((little ? p[0] | (uint32_t)p[1] << 8 : big(p, 2)) - 0xDC00) & 0x3FF);
        }
        utf8(out, &n, c);
    }
}

static void id3(ChapterRead *read, void *file, ChapterList *list)
{
    uint8_t head[10];
    if (read(file, 0, head, 10) != 10 || head[3] < 3 || head[3] > 4 || head[5] & 0x80) return; // 0x80: bytes put in between; no podcast tool does it
    const bool four = head[3] == 4;
    const int64_t end = 10 + (int64_t)seven(head + 6);
    int64_t at = 10;
    if (head[5] & 0x40 && read(file, at, head, 4) == 4) at += four ? seven(head) : big(head, 4) + 4;
    while (at + 10 < end && read(file, at, head, 10) == 10 && *head) {
        const int64_t size = four ? seven(head + 4) : big(head + 4, 4);
        at += 10;
        if (!memcmp(head, "CHAP", 4) && size > 17) {
            uint8_t body[2048]; // a picture may follow behind the title
            char title[TITLE] = "";
            const size_t got = read(file, at, body, size < (int64_t)sizeof body ? (size_t)size : sizeof body);
            const uint8_t *name = memchr(body, 0, got);
            size_t p = name ? (size_t)(name - body) + 1 : got;
            if (p + 16 <= got) {
                const uint32_t start = big(body + p, 4);
                for (p += 16; p + 10 < got; ) {
                    const size_t n = four ? seven(body + p + 4) : big(body + p + 4, 4);
                    if (!memcmp(body + p, "TIT2", 4)) { id3_text(body + p + 10, n < got - p - 10 ? n : got - p - 10, title); break; }
                    if (n > got) break;
                    p += 10 + n;
                }
                if (*title || start) add(list, (int)(start / 1000), title);
            }
        }
        if (size < 0) return;
        at += size;
    }
}

// ---- MP4 ----

static int64_t find_box(ChapterRead *read, void *file, int64_t *at, int64_t end, const char *name) // the end of the box; `at` goes into it. 0: not there
{
    uint8_t head[16];
    for (int tries = 0; *at + 8 <= end && tries < 1000 && read(file, *at, head, 8) == 8; tries++) {
        int64_t size = big(head, 4), inside = 8;
        if (size == 1 && read(file, *at + 8, head + 8, 8) == 8) { size = (int64_t)((uint64_t)big(head + 8, 4) << 32 | big(head + 12, 4)); inside = 16; }
        if (size == 0) size = end - *at;
        if (size < inside || size > end - *at) return 0;
        if (!memcmp(head + 4, name, 4)) { const int64_t stop = *at + size; *at += inside; return stop; }
        *at += size;
    }
    return 0;
}

static void mp4(ChapterRead *read, void *file, int64_t size, ChapterList *list)
{
    int64_t at = 0, end = size;
    uint8_t head[9];
    if (!(end = find_box(read, file, &at, end, "moov")) || !(end = find_box(read, file, &at, end, "udta")) || !(end = find_box(read, file, &at, end, "chpl"))) return;
    if (read(file, at, head, 9) != 9) return;
    const int count = *head ? head[8] : head[4];
    for (int i = 0, skip = *head ? 9 : 5; i < count; i++) {
        uint8_t entry[9];
        char title[256];
        at += skip;
        if (at + 9 > end || read(file, at, entry, 9) != 9) return;
        const size_t n = read(file, at + 9, title, entry[8]);
        title[n < 255 ? n : 255] = 0;
        add(list, (int)(((uint64_t)big(entry, 4) << 32 | big(entry + 4, 4)) / 10000000), title);
        skip = 9 + entry[8];
    }
}

// ---- Times ----

static int time_at(const char *p, int *length) // "12:30" or "1:02:03"; -1: none
{
    const char *from = p;
    int parts[3], n = 0;
    for (; n < 3; n++) {
        int digits = 0;
        for (parts[n] = 0; *p >= '0' && *p <= '9' && digits < 4; digits++) parts[n] = parts[n] * 10 + *p++ - '0';
        if (!digits || digits > 3 || (n && (digits != 2 || parts[n] > 59))) return -1;
        if (n == 2 || *p != ':' || p[1] < '0' || p[1] > '9') { n++; break; }
        p++;
    }
    *length = (int)(p - from);
    return n == 3 ? parts[0] * 3600 + parts[1] * 60 + parts[2] : n == 2 ? parts[0] * 60 + parts[1] : -1;
}

// ---- Ogg ----

static void ogg(ChapterRead *read, void *file, ChapterList *list)
{
    enum { MOST_TAGS = 48 << 10 };
    uint8_t *tags = malloc(MOST_TAGS), head[27], lacing[255];
    size_t n = 0;
    int64_t at = 0;
    for (int page = 0; tags && page < 40 && n < MOST_TAGS && read(file, at, head, 27) == 27 && !memcmp(head, "OggS", 4); page++) {
        const int parts = head[26];
        size_t size = 0;
        bool last = false;
        if (read(file, at + 27, lacing, (size_t)parts) != (size_t)parts) break;
        for (int i = 0; i < parts && !last; i++) { size += lacing[i]; last = lacing[i] < 255; }
        if (page) { // the first page is about the sound
            if (size > MOST_TAGS - n) size = MOST_TAGS - n;
            n += read(file, at + 27 + parts, tags + n, size);
            if (last) break;
        } else for (int i = 0; i < parts; i++) if (!i) for (size = 0; i < parts; i++) size += lacing[i];
        at += 27 + parts + (int64_t)size;
    }
#define LITTLE(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24)
    size_t p = 8;
    if (tags && n > 16 && !memcmp(tags, "OpusTags", 8) && LITTLE(tags + p) < n - 16) {
        p += 4 + LITTLE(tags + p);
        uint32_t count = LITTLE(tags + p);
        int number = -1, start = -1;
        for (p += 4; count && p + 4 <= n; count--) {
            const uint32_t size = LITTLE(tags + p);
            p += 4;
            if (size > n - p) break;
            char text[TITLE];
            int which, used;
            snprintf(text, sizeof text, "%.*s", (int)size, (const char *)tags + p);
            p += size;
            if (strncasecmp(text, "CHAPTER", 7) || sscanf(text + 7, "%d", &which) != 1) continue;
            const char *is = strchr(text, '=');
            if (!is) continue;
            if (strncasecmp(is - 4, "NAME", 4)) { start = time_at(is + 1, &used); number = which; }
            else if (which == number) { add(list, start, is + 1); number = -1; }
        }
    }
    free(tags);
}

void chapters_from_audio(ChapterRead *read, void *file, int64_t size, ChapterList *list)
{
    char head[12] = "";
    *list = (ChapterList){ 0 };
    read(file, 0, head, sizeof head);
    if (!memcmp(head, "ID3", 3)) id3(read, file, list);
    else if (!memcmp(head + 4, "ftyp", 4)) mp4(read, file, size, list);
    else if (!memcmp(head, "OggS", 4)) ogg(read, file, list);
    sort(list);
}

// ---- JSON ----

typedef struct { ChapterList *list; int now, start; bool hidden; char title[TITLE]; } Reading;
static void one(Reading *r) { if (r->now >= 0 && !r->hidden) add(r->list, r->start, r->title); }
static void chapter_value(void *user, const char *path, const char *text)
{
    Reading *r = user;
    int at, used = 0;
    if (sscanf(path, "chapters.%d%n", &at, &used) != 1) return;
    if (at != r->now) { one(r); *r = (Reading){ .list = r->list, .now = at, .start = -1 }; }
    if (!strcmp(path + used, ".startTime")) r->start = (int)atof(text);
    if (!strcmp(path + used, ".title")) snprintf(r->title, sizeof r->title, "%s", text);
    if (!strcmp(path + used, ".toc")) r->hidden = !strcmp(text, "false");
}

void chapters_from_json(const char *data, size_t length, ChapterList *list)
{
    *list = (ChapterList){ 0 };
    Reading r = { .list = list, .now = -1 };
    json_read(data, length, chapter_value, &r);
    one(&r);
    sort(list);
}

// ---- Show notes ----

static bool between(const char *p, int *used) // what stands between the time and the title
{
    static const char *const signs[] = { " ", "-", "\xE2\x80\x93", "\xE2\x80\x94", ":", "|", ".", ")", "(", "[", "]", "*", "\xE2\x80\xA2", "\xC2\xB7", "\xC2\xA0", "\t", "\xE2\x80\x8E", "\xE2\x80\x8F" };
    for (size_t i = 0; i < sizeof signs / sizeof *signs; i++) if (!strncmp(p, signs[i], *used = (int)strlen(signs[i]))) return true;
    return false;
}

void chapters_from_text(const char *text, ChapterList *list)
{
    *list = (ChapterList){ 0 };
    int before = -1;
    while (*text) {
        char line[400];
        size_t n = 0;
        for (; *text && *text != '\n'; text++) { // Arabic digits as ours
            const unsigned char *u = (const unsigned char *)text;
            char c = *text;
            if (u[0] == 0xD9 && u[1] >= 0xA0 && u[1] <= 0xA9) { c = (char)('0' + u[1] - 0xA0); text++; }
            if (n + 1 < sizeof line) line[n++] = c;
        }
        if (*text) text++;
        line[n] = 0;
        int used, start;
        char *p = line;
        while (between(p, &used)) p += used;
        if ((start = time_at(p, &used)) >= 0) {
            p += used;
            while (between(p, &used)) p += used;
        } else { // at the end?
            char *last = NULL;
            for (char *q = p; *q; q++) if (*q >= '0' && *q <= '9' && (q == p || ((q[-1] < '0' || q[-1] > '9') && q[-1] != ':')) && time_at(q, &used) >= 0) last = q;
            if (!last) continue;
            start = time_at(last, &used);
            char *rest = last + used;
            while (between(rest, &used)) rest += used;
            if (*rest || last == p) continue; // in the middle of a sentence
            for (bool cut = true; cut; ) { // the signs before it
                cut = false;
                for (int k = 1; k <= 3 && last - k > p; k++) if (between(last - k, &used) && used == k) { last -= k; cut = true; break; }
            }
            *last = 0;
        }
        if (start <= before || !*p) continue;
        before = start;
        add(list, start, p);
    }
    if (list->count < 3) chapter_list_free(list); // one or two times are more likely about something else
}
