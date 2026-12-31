// Knows the tags and the few CSS properties that show notes really use. Pictures are left out.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "page.h"

#define LINK 0x2866D2
typedef struct { char tag[12]; uint8_t bold, italic, underline, strike, align, hidden, pre; int8_t script; float size; uint32_t color; int list; } Style;
typedef struct { Page *page; Style stack[48]; int depth; Str text; bool space, line; } Parser;

static Run *add_run(Parser *p, int kind, const char *text, size_t n)
{
    Page *g = p->page;
    if (g->count == g->cap) {
        Run *r = realloc(g->runs, (g->cap * 2 + 16) * sizeof *r);
        if (!r) return NULL;
        g->runs = r; g->cap = g->cap * 2 + 16;
    }
    Style *s = &p->stack[p->depth];
    Run *r = &g->runs[g->count++];
    *r = (Run){.kind = kind, .bold = s->bold, .italic = s->italic, .underline = s->underline, .strike = s->strike, .align = s->align,
        .script = s->script, .size = s->size, .color = s->color, .text = strndup(text ? text : "", n)};
    return r;
}
static void flush(Parser *p)
{
    if (p->text.n) add_run(p, RUN_TEXT, p->text.p, p->text.n);
    p->text.n = 0;
}
static void flush_inside(Parser *p) // the line goes on: a space before a link does not belong to the link
{
    if (p->space && p->line) str_putc(&p->text, ' ');
    p->space = false;
    flush(p);
}
static void put(Parser *p, uint32_t c)
{
    if (p->stack[p->depth].hidden) return;
    bool space = c == ' ' || c == '\t' || c == '\n' || c == '\r';
    if (space && !p->stack[p->depth].pre) { p->space = true; return; }
    if (c == '\r') return;
    if (c == '\n') { flush(p); add_run(p, RUN_BREAK, NULL, 0); p->line = false; return; }
    if (p->space && p->line) str_putc(&p->text, ' ');
    p->space = false;
    p->line = true;
    str_utf8(&p->text, c == '\t' ? ' ' : c);
}
static void new_line(Parser *p, bool force)
{
    if (p->stack[p->depth].hidden) return;
    flush(p);
    if (p->line || force) add_run(p, RUN_BREAK, NULL, 0);
    p->line = p->space = false;
}

static const struct { const char *name; uint16_t code; } ENTITIES[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0}, {"copy", 0xA9}, {"reg", 0xAE}, {"deg", 0xB0}, {"plusmn", 0xB1},
    {"sup1", 0xB9}, {"sup2", 0xB2}, {"sup3", 0xB3}, {"micro", 0xB5}, {"middot", 0xB7}, {"times", 0xD7}, {"divide", 0xF7}, {"laquo", 0xAB}, {"raquo", 0xBB},
    {"iquest", 0xBF}, {"iexcl", 0xA1}, {"pound", 0xA3}, {"yen", 0xA5}, {"euro", 0x20AC}, {"sect", 0xA7}, {"frac12", 0xBD}, {"frac14", 0xBC}, {"frac34", 0xBE},
    {"agrave", 0xE0}, {"aacute", 0xE1}, {"acirc", 0xE2}, {"atilde", 0xE3}, {"auml", 0xE4}, {"aelig", 0xE6}, {"ccedil", 0xE7}, {"egrave", 0xE8}, {"eacute", 0xE9},
    {"ecirc", 0xEA}, {"euml", 0xEB}, {"iacute", 0xED}, {"icirc", 0xEE}, {"iuml", 0xEF}, {"ntilde", 0xF1}, {"oacute", 0xF3}, {"ocirc", 0xF4}, {"ouml", 0xF6},
    {"ugrave", 0xF9}, {"uacute", 0xFA}, {"ucirc", 0xFB}, {"uuml", 0xFC}, {"szlig", 0xDF}, {"oelig", 0x153}, {"Agrave", 0xC0}, {"Auml", 0xC4}, {"Ccedil", 0xC7},
    {"Egrave", 0xC8}, {"Eacute", 0xC9}, {"Ouml", 0xD6}, {"Uuml", 0xDC}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019},
    {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"bull", 0x2022}, {"hellip", 0x2026}, {"larr", 0x2190}, {"uarr", 0x2191}, {"rarr", 0x2192}, {"darr", 0x2193},
    {"harr", 0x2194}, {"rArr", 0x21D2}, {"hArr", 0x21D4}, {"minus", 0x2212}, {"radic", 0x221A}, {"infin", 0x221E}, {"asymp", 0x2248}, {"ne", 0x2260},
    {"le", 0x2264}, {"ge", 0x2265}, {"sum", 0x2211}, {"int", 0x222B}, {"part", 0x2202}, {"forall", 0x2200}, {"exist", 0x2203}, {"isin", 0x2208},
    {"alpha", 0x3B1}, {"beta", 0x3B2}, {"gamma", 0x3B3}, {"delta", 0x3B4}, {"epsilon", 0x3B5}, {"theta", 0x3B8}, {"lambda", 0x3BB}, {"mu", 0x3BC},
    {"pi", 0x3C0}, {"rho", 0x3C1}, {"sigma", 0x3C3}, {"tau", 0x3C4}, {"phi", 0x3C6}, {"omega", 0x3C9}, {"Delta", 0x394}, {"Sigma", 0x3A3}, {"Omega", 0x3A9},
    {"thinsp", 0x2009}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"zwnj", 0x200C}, {"zwj", 0x200D}, {"lrm", 0x200E}, {"rlm", 0x200F}, {"shy", 0xAD}};

static int entity(const char *t, uint32_t *code) // bytes used, 0 when it is a plain &
{
    const char *end = memchr(t, ';', strnlen(t, 12));
    if (!end) return 0;
    if (t[1] == '#') {
        char *stop;
        *code = t[2] == 'x' || t[2] == 'X' ? strtoul(t + 3, &stop, 16) : strtoul(t + 2, &stop, 10);
        return stop == end && *code ? (int)(end + 1 - t) : 0;
    }
    size_t n = end - t - 1;
    for (size_t i = 0; i < sizeof ENTITIES / sizeof *ENTITIES; i++)
        if (strlen(ENTITIES[i].name) == n && !memcmp(ENTITIES[i].name, t + 1, n)) { *code = ENTITIES[i].code; return (int)n + 2; }
    return 0;
}

static bool color_of(const char *v, uint32_t *out)
{
    static const struct { const char *name; uint32_t rgb; } NAMED[] = {{"black", 0}, {"white", 0xFFFFFF}, {"red", 0xFF0000}, {"green", 0x008000}, {"blue", 0x0000FF},
        {"yellow", 0xFFFF00}, {"orange", 0xFFA500}, {"purple", 0x800080}, {"pink", 0xFFC0CB}, {"brown", 0xA52A2A}, {"gray", 0x808080}, {"grey", 0x808080},
        {"lightgray", 0xD3D3D3}, {"darkgray", 0xA9A9A9}, {"cyan", 0x00FFFF}, {"aqua", 0x00FFFF}, {"magenta", 0xFF00FF}, {"fuchsia", 0xFF00FF}, {"lime", 0x00FF00},
        {"navy", 0x000080}, {"teal", 0x008080}, {"maroon", 0x800000}, {"olive", 0x808000}, {"silver", 0xC0C0C0}, {"gold", 0xFFD700}, {"crimson", 0xDC143C},
        {"tomato", 0xFF6347}, {"coral", 0xFF7F50}, {"salmon", 0xFA8072}, {"darkred", 0x8B0000}, {"darkblue", 0x00008B}, {"darkgreen", 0x006400}, {"lightblue", 0xADD8E6},
        {"lightgreen", 0x90EE90}, {"dodgerblue", 0x1E90FF}, {"royalblue", 0x4169E1}, {"steelblue", 0x4682B4}, {"skyblue", 0x87CEEB}, {"violet", 0xEE82EE}, {"indigo", 0x4B0082}};
    while (isspace((unsigned char)*v)) v++;
    if (*v == '#') {
        char *end;
        uint32_t n = strtoul(v + 1, &end, 16);
        int digits = (int)(end - v - 1);
        if (digits == 3) { *out = (n >> 8 & 15) * 0x110000 | (n >> 4 & 15) * 0x1100 | (n & 15) * 0x11; return true; }
        if (digits == 6 || digits == 8) { *out = digits == 8 ? n >> 8 : n; return true; }
        return false;
    }
    if (!strncmp(v, "rgb", 3)) {
        const char *p = strchr(v, '(');
        uint32_t rgb = 0;
        if (!p) return false;
        p++;
        for (int i = 0; i < 3; i++) {
            char *end;
            long n = strtol(p, &end, 10);
            if (end == p) return false;
            rgb = rgb << 8 | (n < 0 ? 0 : n > 255 ? 255 : n);
            while (*end == ',' || *end == ' ') end++;
            p = end;
        }
        *out = rgb;
        return true;
    }
    size_t n = 0;
    while (isalpha((unsigned char)v[n])) n++;
    for (size_t i = 0; i < sizeof NAMED / sizeof *NAMED; i++)
        if (strlen(NAMED[i].name) == n && !strncasecmp(NAMED[i].name, v, n)) { *out = NAMED[i].rgb; return true; }
    return false;
}

static float size_of(const char *v, float parent)
{
    char *end;
    float n = strtof(v, &end), s = parent;
    if (end == v) {
        static const struct { const char *name; float size; } WORDS[] = {{"xx-small", .7f}, {"x-small", .75f}, {"small", .85f}, {"medium", 1}, {"large", 1.2f},
            {"x-large", 1.4f}, {"xx-large", 1.7f}, {"smaller", 0}, {"larger", 0}};
        for (int i = 0; i < 9; i++) if (!strncmp(v, WORDS[i].name, strlen(WORDS[i].name))) s = i == 7 ? parent * .85f : i == 8 ? parent * 1.2f : WORDS[i].size;
    } else if (!strncmp(end, "px", 2)) s = n / 16; 
    else if (!strncmp(end, "pt", 2)) s = n / 12;
    else if (!strncmp(end, "rem", 3)) s = n;
    else if (!strncmp(end, "em", 2)) s = parent * n;
    else if (*end == '%') s = parent * n / 100;
    return s < .7f ? .7f : s > 2 ? 2 : s;
}

static void declarations(Style *s, const char *p, size_t n)
{
    const char *end = p + n;
    while (p < end) {
        const char *stop = memchr(p, ';', end - p), *colon;
        if (!stop) stop = end;
        colon = memchr(p, ':', stop - p);
        if (colon) {
            char name[24] = "", value[64] = "";
            const char *a = p, *b = colon + 1;
            while (a < colon && isspace((unsigned char)*a)) a++;
            while (b < stop && isspace((unsigned char)*b)) b++;
            for (size_t i = 0; i < sizeof name - 1 && a < colon && !isspace((unsigned char)*a); i++) name[i] = tolower((unsigned char)*a++);
            for (size_t i = 0; i < sizeof value - 1 && b < stop; i++) value[i] = tolower((unsigned char)*b++);
            uint32_t color;
            if (!strcmp(name, "color")) { if (color_of(value, &color)) s->color = color == 0 || color == 0xFFFFFF ? NO_COLOR : color; }
            else if (!strcmp(name, "font-size")) s->size = size_of(value, s->size);
            else if (!strcmp(name, "font-weight")) s->bold = !strncmp(value, "bold", 4) || atoi(value) >= 600;
            else if (!strcmp(name, "font-style")) s->italic = !strncmp(value, "italic", 6) || !strncmp(value, "oblique", 7);
            else if (!strncmp(name, "text-decoration", 15)) {
                if (strstr(value, "underline")) s->underline = 1;
                if (strstr(value, "line-through")) s->strike = 1;
                if (!strncmp(value, "none", 4)) s->underline = s->strike = 0;
            } else if (!strcmp(name, "text-align")) s->align = !strncmp(value, "left", 4) || !strncmp(value, "start", 5) || !strncmp(value, "justify", 7) ? ALIGN_LEFT
                : !strncmp(value, "right", 5) || !strncmp(value, "end", 3) ? ALIGN_RIGHT : ALIGN_CENTER;
            else if (!strcmp(name, "display")) { if (!strncmp(value, "none", 4)) s->hidden = 1; }
            else if (!strcmp(name, "visibility")) { if (!strncmp(value, "hidden", 6)) s->hidden = 1; }
            else if (!strcmp(name, "white-space")) s->pre = !strncmp(value, "pre", 3);
            else if (!strcmp(name, "vertical-align")) { if (!strncmp(value, "super", 5)) s->script = 1; else if (!strncmp(value, "sub", 3)) s->script = -1; }
        }
        p = stop + 1;
    }
}

static bool has_word(const char *list, const char *word, size_t n)
{
    for (const char *p = list; *p; ) {
        while (isspace((unsigned char)*p)) p++;
        size_t k = strcspn(p, " \t\r\n");
        if (k == n && !memcmp(p, word, n)) return true;
        p += k;
    }
    return false;
}
static void attribute(const char *tag, size_t length, const char *name, Str *out)
{
    out->n = 0;
    str_add(out, "", 0);
    size_t n = strlen(name);
    const char *p = tag, *end = tag + length;
    while (p < end && !isspace((unsigned char)*p)) p++;
    while (p < end) {
        while (p < end && (isspace((unsigned char)*p) || *p == '/')) p++;
        const char *a = p;
        while (p < end && *p != '=' && !isspace((unsigned char)*p)) p++;
        bool match = (size_t)(p - a) == n && !strncasecmp(a, name, n);
        if (p == a && p < end && *p != '=') { p++; continue; }
        while (p < end && isspace((unsigned char)*p)) p++;
        if (p >= end || *p != '=') continue;
        for (p++; p < end && isspace((unsigned char)*p); p++) {}
        char quote = p < end && (*p == '"' || *p == '\'') ? *p++ : 0;
        const char *v = p;
        while (p < end && (quote ? *p != quote : !isspace((unsigned char)*p))) p++;
        if (match) {
            for (const char *q = v; q < p; ) {
                uint32_t c;
                int used = *q == '&' ? entity(q, &c) : 0;
                if (used) { str_utf8(out, c); q += used; } else str_putc(out, *q++);
            }
            return;
        }
        if (quote && p < end) p++;
    }
}

static void blank_line(Parser *p) // between paragraphs, but only one
{
    const Page *g = p->page;
    if (p->stack[p->depth].hidden || p->line || g->count < 2 || g->runs[g->count - 1].kind != RUN_BREAK || g->runs[g->count - 2].kind == RUN_BREAK) return;
    add_run(p, RUN_BREAK, NULL, 0);
}

static bool one_of(const char *tag, const char *list) { return has_word(list, tag, strlen(tag)); }
#define BLOCKS "div p h1 h2 h3 h4 h5 h6 ul ol li table tr blockquote pre center section article header footer details summary dl dt dd figure figcaption"

static void close_tag(Parser *p, const char *tag)
{
    int at = p->depth;
    while (at > 0 && strcmp(p->stack[at].tag, tag)) at--;
    if (at <= 0) return;
    if (one_of(tag, BLOCKS)) new_line(p, false); else flush_inside(p);
    p->depth = at - 1;
}

static void open_tag(Parser *p, const char *tag, const char *inside, size_t length, Str *value)
{
    if (!strcmp(tag, "br")) { new_line(p, true); return; }
    if (!strcmp(tag, "li") && !strcmp(p->stack[p->depth].tag, "li")) close_tag(p, "li");
    if (!strcmp(tag, "p") && !strcmp(p->stack[p->depth].tag, "p")) close_tag(p, "p");
    bool block = one_of(tag, BLOCKS);
    if (block) new_line(p, false); else flush_inside(p);
    if (one_of(tag, "p h1 h2 h3 h4 h5 h6")) blank_line(p);
    if (p->depth + 1 >= (int)(sizeof p->stack / sizeof *p->stack)) return;
    Style *s = &p->stack[p->depth + 1];
    *s = p->stack[p->depth];
    snprintf(s->tag, sizeof s->tag, "%s", tag);
    int list = s->list;
    if (one_of(tag, "b strong th")) s->bold = 1;
    else if (one_of(tag, "i em cite dfn var")) s->italic = 1;
    else if (one_of(tag, "u ins")) s->underline = 1;
    else if (one_of(tag, "s del strike")) s->strike = 1;
    else if (!strcmp(tag, "sup")) s->script = 1;
    else if (!strcmp(tag, "sub")) s->script = -1;
    else if (one_of(tag, "small rt")) s->size *= .8f;
    else if (!strcmp(tag, "big")) s->size *= 1.2f;
    else if (!strcmp(tag, "center")) s->align = ALIGN_CENTER;
    else if (!strcmp(tag, "pre")) { s->pre = 1; s->align = ALIGN_LEFT; }
    else if (!strcmp(tag, "ul")) { s->list = -1; s->align = ALIGN_LEFT; }
    else if (!strcmp(tag, "ol")) { s->list = 1; s->align = ALIGN_LEFT; }
    else if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && !tag[2]) { s->bold = 1; s->size *= 1.6f - .12f * (tag[1] - '1'); }
    else if (one_of(tag, "script style head title button select textarea svg audio video iframe object template noscript")) s->hidden = 1;
    else if (!strcmp(tag, "a")) { s->color = LINK; s->underline = 1; }
    if (!strcmp(tag, "font")) { uint32_t c; attribute(inside, length, "color", value); if (color_of(value->p, &c)) s->color = c; }
    attribute(inside, length, "align", value);
    if (value->n) s->align = !strcmp(value->p, "left") ? ALIGN_LEFT : !strcmp(value->p, "right") ? ALIGN_RIGHT : ALIGN_CENTER;
    attribute(inside, length, "style", value);
    declarations(s, value->p, value->n);
    p->depth++;
    if (!s->hidden) {
        if (!strcmp(tag, "hr")) {
            add_run(p, RUN_RULE, NULL, 0);
            p->line = p->space = false;
        } else if (!strcmp(tag, "li")) {
            char mark[16] = "\xE2\x80\xA2 ";
            if (list > 0) { snprintf(mark, sizeof mark, "%d. ", list); p->stack[p->depth - 1].list++; }
            str_puts(&p->text, mark);
            p->line = true;
        } else if (one_of(tag, "td th") && p->line) str_puts(&p->text, "   ");
    }
    if (one_of(tag, "img hr input meta link wbr col source")) p->depth--;
}

static bool is_html(const char *t)
{
    static const char *const signs[] = { "<p", "<br", "<div", "<li", "<ul", "<span", "<h1", "<h2", "<h3", "<table" };
    for (; (t = strchr(t, '<')); t++) for (size_t i = 0; i < sizeof signs / sizeof *signs; i++) if (!strncasecmp(t, signs[i], strlen(signs[i]))) return true;
    return false;
}

void page_read(Page *page, const char *t)
{
    Parser *p = calloc(1, sizeof *p);
    Str value = {0};
    memset(page, 0, sizeof *page);
    if (!p) return;
    p->page = page;
    p->stack[0] = (Style){.size = 1, .color = NO_COLOR, .align = ALIGN_LEFT, .pre = !is_html(t)}; // in plain text the line ends count
    while (*t) {
        uint32_t c;
        if (*t == '<' && (isalpha((unsigned char)t[1]) || t[1] == '/' || t[1] == '!')) {
            if (!strncmp(t, "<!--", 4)) { t = strstr(t, "-->"); if (!t) break; t += 3; continue; }
            const char *end = t + 1;
            for (char quote = 0; *end && (quote || *end != '>'); end++) {
                if (quote) { if (*end == quote) quote = 0; }
                else if ((*end == '"' || *end == '\'') && end[-1] == '=') quote = *end;
            }
            char tag[12] = "";
            bool closing = t[1] == '/';
            const char *n = t + 1 + closing;
            for (int i = 0; i < 11 && isalnum((unsigned char)*n); i++) tag[i] = tolower((unsigned char)*n++);
            if (closing) { if (!strcmp(tag, "br")) new_line(p, true); else close_tag(p, tag); }
            else if (*tag) open_tag(p, tag, t + 1, end - t - 1, &value);
            t = *end ? end + 1 : end;
            if (!closing && one_of(tag, "script style")) { // what is inside is not HTML
                const char *stop = t;
                while (*stop && !(stop[0] == '<' && stop[1] == '/' && !strncasecmp(stop + 2, tag, (int)strlen(tag)))) stop++;
                t = stop;
            }
            continue;
        }
        int used = *t == '&' ? entity(t, &c) : 0;
        if (!used) used = utf8_get(t, strnlen(t, 4), &c);
        put(p, c);
        t += used;
    }
    flush(p);
    str_free(&p->text); str_free(&value);
    free(p);
    while (page->count && page->runs[page->count - 1].kind == RUN_BREAK) free(page->runs[--page->count].text);
}
void page_free(Page *g)
{
    for (int i = 0; i < g->count; i++) free(g->runs[i].text);
    free(g->runs);
    memset(g, 0, sizeof *g);
}
