#include "json.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DEEP = 32 };
typedef struct { const char *p, *end; char path[256]; char *text; size_t size; JsonValue *on_value; void *user; } Json;

static void space(Json *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t')) j->p++; }
static bool take(Json *j, char c) { space(j); if (j->p >= j->end || *j->p != c) return false; j->p++; return true; }

static bool put(Json *j, size_t *n, uint32_t c, bool byte)
{
    if (*n + 5 > j->size) {
        char *more = realloc(j->text, j->size * 2 + 64);
        if (!more) return false;
        j->text = more;
        j->size = j->size * 2 + 64;
    }
    char *to = j->text + *n;
    int used = 1;
    if (byte || c < 0x80) to[0] = (char)c;
    else if (c < 0x800) { to[0] = (char)(0xC0 | c >> 6); to[1] = (char)(0x80 | (c & 63)); used = 2; }
    else if (c < 0x10000) { to[0] = (char)(0xE0 | c >> 12); to[1] = (char)(0x80 | (c >> 6 & 63)); to[2] = (char)(0x80 | (c & 63)); used = 3; }
    else { to[0] = (char)(0xF0 | c >> 18); to[1] = (char)(0x80 | (c >> 12 & 63)); to[2] = (char)(0x80 | (c >> 6 & 63)); to[3] = (char)(0x80 | (c & 63)); used = 4; }
    *n += (size_t)used;
    j->text[*n] = 0;
    return true;
}

static bool four(Json *j, uint32_t *code)
{
    *code = 0;
    for (int i = 0; i < 4; i++, j->p++) {
        if (j->p >= j->end) return false;
        const char c = *j->p;
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) return false;
        *code = *code << 4 | (uint32_t)digit;
    }
    return true;
}

static bool string(Json *j) // into text, behind its first quote
{
    size_t n = 0;
    if (!put(j, &n, 0, true)) return false;
    n = 0;
    while (j->p < j->end) {
        const char c = *j->p++;
        uint32_t code = (unsigned char)c, low;
        if (c == '"') return true;
        if (c != '\\') { if (!put(j, &n, code, true)) return false; continue; }
        if (j->p >= j->end) return false;
        const char kind = *j->p++;
        if (kind == 'u') {
            if (!four(j, &code)) return false;
            if (code >= 0xD800 && code < 0xDC00 && j->end - j->p > 6 && j->p[0] == '\\' && j->p[1] == 'u') {
                j->p += 2;
                if (!four(j, &low)) return false;
                code = low >= 0xDC00 && low < 0xE000 ? 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00) : 0xFFFD;
            } else if (code >= 0xD800 && code < 0xE000) code = 0xFFFD;
            if (!code) code = ' ';
        } else code = kind == 'n' ? '\n' : kind == 't' ? '\t' : kind == 'r' ? '\r' : kind == 'b' || kind == 'f' ? ' ' : (unsigned char)kind;
        if (!put(j, &n, code, false)) return false;
    }
    return false;
}

static size_t enter(Json *j, const char *name) // makes the path longer; gives its old length
{
    const size_t before = strlen(j->path);
    snprintf(j->path + before, sizeof j->path - before, "%s%s", before ? "." : "", name);
    return before;
}

static bool value(Json *j, int depth)
{
    space(j);
    if (j->p >= j->end || depth > DEEP) return false;
    const char c = *j->p;
    if (c == '{' || c == '[') {
        const char close = c == '{' ? '}' : ']';
        j->p++;
        j->on_value(j->user, j->path, "");
        if (take(j, close)) return true;
        for (int i = 0; ; i++) {
            char number[16];
            snprintf(number, sizeof number, "%d", i);
            if (c == '{' && (!take(j, '"') || !string(j) || !take(j, ':'))) return false;
            const size_t before = enter(j, c == '{' ? j->text : number);
            if (!value(j, depth + 1)) return false;
            j->path[before] = 0;
            if (take(j, close)) return true;
            if (!take(j, ',')) return false;
        }
    }
    if (c == '"') {
        j->p++;
        if (!string(j)) return false;
        j->on_value(j->user, j->path, j->text);
        return true;
    }
    size_t n = 0;
    while (j->p < j->end && ((*j->p >= '0' && *j->p <= '9') || (*j->p >= 'a' && *j->p <= 'z') || *j->p == '-' || *j->p == '+' || *j->p == '.' || *j->p == 'E'))
        if (!put(j, &n, (unsigned char)*j->p++, true)) return false;
    if (n) j->on_value(j->user, j->path, j->text);
    return n > 0;
}

bool json_read(const char *data, size_t length, JsonValue *on_value, void *user)
{
    Json j = { .p = data, .end = data + length, .on_value = on_value, .user = user };
    if (length > 3 && !memcmp(data, "\xEF\xBB\xBF", 3)) j.p += 3;
    bool ok = value(&j, 0);
    space(&j);
    ok = ok && j.p == j.end;
    free(j.text);
    return ok;
}
