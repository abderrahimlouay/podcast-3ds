#include "xml.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Works on whole tokens: a tag, a comment, a run of text. What is not complete yet waits in `buffer`.

enum { MAX_DEPTH = 64, MAX_ATTRIBUTES = 32, MAX_NAME = 64, MAX_TOKEN = 4 << 20 };
enum { UTF8, WINDOWS_1252 }; // the second also reads ISO-8859-1

struct Xml {
    XmlHandler handler;
    void *user;
    char *buffer;
    size_t length, capacity;
    size_t searched; // no end of the first token before this
    int encoding;
    bool started, seen_root, failed;
    int depth;
    char names[MAX_DEPTH][MAX_NAME];
};

Xml *xml_new(XmlHandler handler, void *user)
{
    Xml *x = calloc(1, sizeof *x);
    if (x) { x->handler = handler; x->user = user; }
    return x;
}

void xml_free(Xml *x)
{
    if (!x) return;
    free(x->buffer);
    free(x);
}

int xml_depth(const Xml *x) { return x->depth; }
const char *xml_open(const Xml *x, int up) { return up >= 0 && up < x->depth ? x->names[x->depth - 1 - up] : ""; }

const char *xml_get(const XmlAttribute *a, int count, const char *name)
{
    for (int i = 0; i < count; i++) if (!strcmp(a[i].name, name)) return a[i].value;
    return NULL;
}

// ---- Characters ----

static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static char *put_utf8(char *out, uint32_t c)
{
    if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
    if (c < 0x80) *out++ = (char)c;
    else if (c < 0x800) { *out++ = (char)(0xC0 | c >> 6); *out++ = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { *out++ = (char)(0xE0 | c >> 12); *out++ = (char)(0x80 | (c >> 6 & 63)); *out++ = (char)(0x80 | (c & 63)); }
    else { *out++ = (char)(0xF0 | c >> 18); *out++ = (char)(0x80 | (c >> 12 & 63)); *out++ = (char)(0x80 | (c >> 6 & 63)); *out++ = (char)(0x80 | (c & 63)); }
    return out;
}

// Length of the valid UTF-8 character at p, 0 when it is not one.
static int utf8_length(const unsigned char *p, size_t left)
{
    int n = p[0] < 0x80 ? 1 : p[0] >= 0xC2 && p[0] < 0xE0 ? 2 : p[0] >= 0xE0 && p[0] < 0xF0 ? 3 : p[0] >= 0xF0 && p[0] < 0xF5 ? 4 : 0;
    if (n == 0 || (size_t)n > left) return 0;
    for (int i = 1; i < n; i++) if ((p[i] & 0xC0) != 0x80) return 0;
    if ((p[0] == 0xE0 && p[1] < 0xA0) || (p[0] == 0xED && p[1] > 0x9F) || (p[0] == 0xF0 && p[1] < 0x90) || (p[0] == 0xF4 && p[1] > 0x8F)) return 0;
    return n;
}

static const uint16_t windows_1252[32] = { // 0x80 to 0x9F
    0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F,
    0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178 };

static uint32_t entity(const char *name, size_t length)
{
    static const struct { const char *name; uint16_t c; } known[] = {
        { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' },
        { "nbsp", 0xA0 }, { "copy", 0xA9 }, { "reg", 0xAE }, { "laquo", 0xAB }, { "raquo", 0xBB }, { "middot", 0xB7 },
        { "ndash", 0x2013 }, { "mdash", 0x2014 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "ldquo", 0x201C }, { "rdquo", 0x201D },
        { "bull", 0x2022 }, { "hellip", 0x2026 }, { "trade", 0x2122 }, { "euro", 0x20AC },
        { "agrave", 0xE0 }, { "acirc", 0xE2 }, { "auml", 0xE4 }, { "ccedil", 0xE7 }, { "egrave", 0xE8 }, { "eacute", 0xE9 }, { "ecirc", 0xEA },
        { "icirc", 0xEE }, { "ocirc", 0xF4 }, { "ouml", 0xF6 }, { "ugrave", 0xF9 }, { "ucirc", 0xFB }, { "uuml", 0xFC }, { "ntilde", 0xF1 }, { "szlig", 0xDF } };
    if (length > 1 && name[0] == '#') {
        bool hex = name[1] == 'x' || name[1] == 'X';
        uint32_t c = 0;
        size_t i = hex ? 2 : 1;
        if (i == length) return 0;
        for (; i < length; i++) {
            char d = name[i];
            int v = d >= '0' && d <= '9' ? d - '0' : hex && (d | 32) >= 'a' && (d | 32) <= 'f' ? (d | 32) - 'a' + 10 : -1;
            if (v < 0) return 0;
            c = c * (hex ? 16 : 10) + (uint32_t)v;
            if (c > 0x10FFFF) return 0xFFFD;
        }
        return c ? c : 0xFFFD;
    }
    for (size_t i = 0; i < sizeof known / sizeof *known; i++)
        if (strlen(known[i].name) == length && !memcmp(known[i].name, name, length)) return known[i].c;
    return 0;
}

// Text of the document as clean UTF-8, with a zero at the end. The caller frees it.
static char *decode(const Xml *x, const char *text, size_t length, bool entities, size_t *out_length)
{
    char *result = malloc(length * 3 + 1), *out = result;
    if (!result) return NULL;
    for (size_t i = 0; i < length;) {
        unsigned char c = (unsigned char)text[i];
        if (entities && c == '&') {
            size_t limit = length - i < 12 ? length - i : 12;
            const char *end = memchr(text + i, ';', limit);
            uint32_t value = end ? entity(text + i + 1, (size_t)(end - text) - i - 1) : 0;
            if (value) { out = put_utf8(out, value); i = (size_t)(end - text) + 1; continue; }
        }
        if (c == '\r') { *out++ = '\n'; i += i + 1 < length && text[i + 1] == '\n' ? 2 : 1; } // XML has one kind of line end
        else if (c < 0x80) { if (c) *out++ = (char)c; i++; }
        else if (x->encoding == WINDOWS_1252) { out = put_utf8(out, c < 0xA0 ? windows_1252[c - 0x80] : c); i++; }
        else {
            int n = utf8_length((const unsigned char *)text + i, length - i);
            if (n) { memcpy(out, text + i, (size_t)n); out += n; i += (size_t)n; }
            else { out = put_utf8(out, 0xFFFD); i++; }
        }
    }
    *out = 0;
    if (out_length) *out_length = (size_t)(out - result);
    return result;
}

// ---- Tokens ----

static bool give_text(Xml *x, const char *text, size_t length, bool entities)
{
    if (length == 0 || x->depth == 0) return true;
    size_t n;
    char *clean = decode(x, text, length, entities, &n);
    if (!clean) return false;
    if (n) x->handler.text(x->user, clean, n);
    free(clean);
    return true;
}

static void close_one(Xml *x)
{
    x->handler.end(x->user, x->names[x->depth - 1]);
    x->depth--;
}

static void close_tag(Xml *x, const char *name)
{
    int at = x->depth - 1;
    while (at >= 0 && strcmp(x->names[at], name)) at--;
    if (at < 0) return; // closes nothing that is open
    while (x->depth > at) close_one(x);
}

static size_t name_length(const char *p, const char *end)
{
    const char *at = p;
    while (at < end && !is_space(*at) && *at != '/' && *at != '>' && *at != '=') at++;
    return (size_t)(at - p);
}

// The inside of <...>
static bool tag(Xml *x, const char *p, const char *end)
{
    bool closing = p < end && *p == '/';
    if (closing) p++;
    size_t n = name_length(p, end);
    if (n == 0) return false;
    char name[MAX_NAME];
    size_t kept = n < MAX_NAME ? n : MAX_NAME - 1;
    memcpy(name, p, kept);
    name[kept] = 0;
    if (closing) { close_tag(x, name); return true; }
    if (x->depth == MAX_DEPTH) return false;
    p += n;

    XmlAttribute attributes[MAX_ATTRIBUTES];
    char *owned[MAX_ATTRIBUTES * 2];
    int count = 0, owned_count = 0;
    bool ok = true, empty = end[-1] == '/';
    while (ok && count < MAX_ATTRIBUTES) {
        while (p < end && (is_space(*p) || *p == '/')) p++;
        n = name_length(p, end);
        if (n == 0) break;
        const char *key = p;
        p += n;
        while (p < end && is_space(*p)) p++;
        if (p == end || *p != '=') continue; // no value
        p++;
        while (p < end && is_space(*p)) p++;
        if (p == end || (*p != '"' && *p != '\'')) break;
        const char *close = memchr(p + 1, *p, (size_t)(end - p - 1));
        if (!close) break;
        char *k = strndup(key, n), *v = decode(x, p + 1, (size_t)(close - p - 1), true, NULL);
        owned[owned_count++] = k;
        owned[owned_count++] = v;
        ok = k && v;
        attributes[count++] = (XmlAttribute){ k, v };
        p = close + 1;
    }
    if (ok) {
        x->seen_root = true;
        strcpy(x->names[x->depth++], name);
        x->handler.start(x->user, name, attributes, count);
        if (empty) close_one(x);
    }
    while (owned_count) free(owned[--owned_count]);
    return ok;
}

static bool declaration(Xml *x, const char *p, size_t length)
{
    char text[256];
    if (length >= sizeof text) length = sizeof text - 1;
    memcpy(text, p, length);
    text[length] = 0;
    char *e = strstr(text, "encoding");
    if (strncmp(text, "xml", 3) || !e || !(e = strpbrk(e, "\"'"))) return true;
    char *end = strchr(e + 1, *e);
    if (!end) return true;
    *end = 0;
    e++;
    if (!strcasecmp(e, "utf-8") || !strcasecmp(e, "utf8") || !strcasecmp(e, "us-ascii")) return true;
    if (!strcasecmp(e, "iso-8859-1") || !strcasecmp(e, "windows-1252") || !strcasecmp(e, "latin1")) { x->encoding = WINDOWS_1252; return true; }
    return false;
}

// Where `what` ends in the first token, NULL when it has not arrived. Remembers how far it looked.
static const char *find(Xml *x, const char *p, size_t length, size_t from, const char *what)
{
    size_t n = strlen(what), at = x->searched > from ? x->searched : from;
    for (; at + n <= length; at++) {
        const char *hit = memchr(p + at, what[0], length - at - n + 1);
        if (!hit) { at = length - n + 1; break; }
        at = (size_t)(hit - p);
        if (!memcmp(hit, what, n)) return hit;
    }
    x->searched = at > from ? at : from;
    return NULL;
}

static const char *find_tag_end(const char *p, size_t length)
{
    char quote = 0;
    bool after_equals = false; // a quote only opens a value there; elsewhere it is a stray
    for (size_t i = 1; i < length; i++) {
        char c = p[i];
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '>') return p + i;
        else if ((c == '"' || c == '\'') && after_equals) { quote = c; after_equals = false; }
        else if (c == '=') after_equals = true;
        else if (!is_space(c)) after_equals = false;
    }
    return NULL;
}

static const char *find_doctype_end(const char *p, size_t length)
{
    int brackets = 0;
    for (size_t i = 0; i < length; i++) {
        if (p[i] == '[') brackets++;
        else if (p[i] == ']') brackets--;
        else if (p[i] == '>' && brackets <= 0) return p + i;
    }
    return NULL;
}

static bool starts(const char *p, size_t length, const char *with)
{
    size_t n = strlen(with);
    return length >= n && !memcmp(p, with, n);
}

// Handles the first token. Returns its size, 0 when it is not complete, or -1 when it cannot be read.
static long token(Xml *x, const char *p, size_t length)
{
    const char *end;
    if (*p != '<') {
        end = find(x, p, length, 0, "<");
        if (!end) return 0;
        return give_text(x, p, (size_t)(end - p), true) ? end - p : -1;
    }
    if (length < 9 && !memchr(p, '>', length)) return 0; // too short to tell what it is
    if (starts(p, length, "<!--")) {
        end = find(x, p, length, 4, "-->");
        return end ? end - p + 3 : 0;
    }
    if (starts(p, length, "<![CDATA[")) {
        end = find(x, p, length, 9, "]]>");
        if (!end) return 0;
        return give_text(x, p + 9, (size_t)(end - p - 9), false) ? end - p + 3 : -1;
    }
    if (p[1] == '?') {
        end = find(x, p, length, 2, "?>");
        if (!end) return 0;
        return declaration(x, p + 2, (size_t)(end - p - 2)) ? end - p + 2 : -1;
    }
    if (p[1] == '!') {
        end = find_doctype_end(p, length);
        return end ? end - p + 1 : 0;
    }
    end = find_tag_end(p, length);
    if (!end) return 0;
    return tag(x, p + 1, end) ? end - p + 1 : -1;
}

bool xml_write(Xml *x, const char *data, size_t length)
{
    if (x->failed) return false;
    if (x->length + length > x->capacity) {
        size_t capacity = (x->length + length) * 2;
        char *bigger = realloc(x->buffer, capacity);
        if (!bigger) return !(x->failed = true);
        x->buffer = bigger;
        x->capacity = capacity;
    }
    if (length) memcpy(x->buffer + x->length, data, length);
    x->length += length;

    size_t at = 0;
    if (!x->started) {
        if (x->length < 3) return true;
        if (starts(x->buffer, x->length, "\xEF\xBB\xBF")) at = 3;
        x->started = true;
    }
    while (at < x->length) {
        long size = token(x, x->buffer + at, x->length - at);
        if (size < 0) return !(x->failed = true);
        if (size == 0) break;
        at += (size_t)size;
        x->searched = 0;
    }
    x->length -= at;
    memmove(x->buffer, x->buffer + at, x->length);
    if (x->length > MAX_TOKEN) x->failed = true;
    return !x->failed;
}

bool xml_finish(Xml *x)
{
    if (x->failed || !x->seen_root) return false;
    bool whole = x->depth == 0;
    while (x->depth) close_one(x); // what arrived is still useful
    return whole;
}
