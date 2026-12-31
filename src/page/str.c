#include <stdlib.h>
#include <string.h>
#include "page.h"

void str_add(Str *s, const char *text, size_t length)
{
    if (s->n + length + 1 > s->cap) {
        size_t cap = s->cap * 2 + length + 32;
        char *p = realloc(s->p, cap);
        if (!p) return;
        s->p = p; s->cap = cap;
    }
    if (length) memcpy(s->p + s->n, text, length);
    s->n += length;
    s->p[s->n] = 0;
}
void str_puts(Str *s, const char *text) { str_add(s, text, strlen(text)); }
void str_putc(Str *s, char c) { str_add(s, &c, 1); }
void str_free(Str *s) { free(s->p); memset(s, 0, sizeof *s); }

int utf8_get(const char *text, size_t length, uint32_t *code)
{
    const uint8_t *t = (const uint8_t *)text;
    static const uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
    int n = t[0] < 0x80 ? 1 : t[0] >> 5 == 6 ? 2 : t[0] >> 4 == 14 ? 3 : t[0] >> 3 == 30 ? 4 : 0;
    *code = 0xFFFD;
    if (n == 0 || (size_t)n > length) return 1;
    uint32_t c = n == 1 ? t[0] : t[0] & (0x7F >> n);
    for (int i = 1; i < n; i++) {
        if (t[i] >> 6 != 2) return 1;
        c = c << 6 | (t[i] & 0x3F);
    }
    if (c >= least[n] && c < 0x110000 && (c < 0xD800 || c > 0xDFFF)) *code = c;
    return n;
}

void str_utf8(Str *s, uint32_t c)
{
    char b[4];
    if (c >= 0x110000 || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
    if (c < 0x80) { b[0] = c; str_add(s, b, 1); }
    else if (c < 0x800) { b[0] = 0xC0 | c >> 6; b[1] = 0x80 | (c & 63); str_add(s, b, 2); }
    else if (c < 0x10000) { b[0] = 0xE0 | c >> 12; b[1] = 0x80 | (c >> 6 & 63); b[2] = 0x80 | (c & 63); str_add(s, b, 3); }
    else { b[0] = 0xF0 | c >> 18; b[1] = 0x80 | (c >> 12 & 63); b[2] = 0x80 | (c >> 6 & 63); b[3] = 0x80 | (c & 63); str_add(s, b, 4); }
}
