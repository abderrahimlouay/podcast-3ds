// Our own keyboard: the console's has no Arabic, and no keys for web addresses. The text is on the upper screen, the keys on the lower one.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "screen.h"

#define COLUMNS 11
#define KEY_W 29
#define KEY_H 38
#define ROW(y) (5 + (y) * 39)
#define BACK "\b"
#define SHIFT "\x01"
#define SYSTEM "\x02"
enum { ARABIC_KEYS, LATIN_KEYS, CAPITAL_KEYS, NUMBER_KEYS, ADDRESS_KEYS, LAYERS };

// Five rows of eleven keys. An empty string makes the key before it wider.
static const char *const KEYS[LAYERS][5][COLUMNS] = {
    {{"َ", "ُ", "ِ", "ْ", "ّ", "ً", "ٌ", "ٍ", "ـ", "،", "؟"},
     {"ض", "ص", "ث", "ق", "ف", "غ", "ع", "ه", "خ", "ح", "ج"},
     {"ش", "س", "ي", "ب", "ل", "ا", "ت", "ن", "م", "ك", "ط"},
     {"ذ", "د", "ز", "ر", "و", "ة", "ى", "ظ", "ء", "ؤ", "ئ"},
     {"أ", "إ", "آ", "لا", ".", ":", "؛", "(", ")", BACK, ""}},
    {{"é", "è", "ê", "ë", "à", "â", "ç", "ù", "î", "ô", "œ"},
     {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "'"},
     {"a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "-"},
     {"z", "x", "c", "v", "b", "n", "m", ",", ".", ":", "?"},
     {SHIFT, "", "û", "ï", "ü", "ñ", "(", ")", "!", BACK, ""}},
    {{"É", "È", "Ê", "Ë", "À", "Â", "Ç", "Ù", "Î", "Ô", "Œ"},
     {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "'"},
     {"A", "S", "D", "F", "G", "H", "J", "K", "L", ";", "-"},
     {"Z", "X", "C", "V", "B", "N", "M", ",", ".", ":", "?"},
     {SHIFT, "", "Û", "Ï", "Ü", "Ñ", "(", ")", "!", BACK, ""}},
    {{"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "°"},
     {"١", "٢", "٣", "٤", "٥", "٦", "٧", "٨", "٩", "٠", "%"},
     {"+", "-", "×", "÷", "=", "<", ">", "/", "\\", "^", "~"},
     {"@", "#", "&", "*", "_", "|", "\"", "€", "$", "…", "→"},
     {"[", "]", "{", "}", "«", "»", SYSTEM, "", "", BACK, ""}},
    {{"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-"},
     {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "_"},
     {"a", "s", "d", "f", "g", "h", "j", "k", "l", "?", "="},
     {"z", "x", "c", "v", "b", "n", "m", ".", "/", ":", "&"},
     {SHIFT, "", ".com", "", "feed", "", "rss", "", ".xml", BACK, ""}}};

typedef struct { char *text; size_t size, length, at; Layout *lines; int count; } Editor; // one layout for each line they typed

static bool is_mark(const char *key) { return (uint8_t)key[0] == 0xD9 && (uint8_t)key[1] >= 0x8B && (uint8_t)key[1] <= 0x92; }

static void lines_free(Editor *e)
{
    for (int i = 0; i < e->count; i++) layout_free(&e->lines[i]);
    free(e->lines);
    e->lines = NULL; e->count = 0;
}
static void lines_make(Editor *e)
{
    lines_free(e);
    int n = 1;
    for (const char *p = e->text; *p; p++) n += *p == '\n';
    if (!(e->lines = calloc(n, sizeof *e->lines))) return;
    e->count = n;
    const char *p = e->text;
    for (int i = 0; i < n; i++) {
        size_t length = strcspn(p, "\n");
        Run r = {.kind = RUN_TEXT, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = strndup(p, length)};
        Page page = {&r, 1, 1};
        if (r.text) e->lines[i] = layout_make(&page, TOP_W - 32, 22);
        free(r.text);
        if (e->lines[i].height < 28) e->lines[i].height = 28;
        p += length + (p[length] != 0);
    }
    awake = 3;
}
static void insert(Editor *e, const char *text)
{
    size_t n = strlen(text);
    if (e->length + n + 1 > e->size) return;
    memmove(e->text + e->at + n, e->text + e->at, e->length - e->at + 1);
    memcpy(e->text + e->at, text, n);
    e->at += n; e->length += n;
    lines_make(e);
}
static void step(Editor *e, int way) // over one character
{
    if (way < 0 && e->at > 0) do e->at--; while (e->at > 0 && ((uint8_t)e->text[e->at] >> 6) == 2);
    if (way > 0 && e->at < e->length) do e->at++; while (((uint8_t)e->text[e->at] >> 6) == 2);
    awake = 3;
}
static void erase(Editor *e)
{
    size_t end = e->at;
    step(e, -1);
    memmove(e->text + e->at, e->text + end, e->length - end + 1);
    e->length -= end - e->at;
    lines_make(e);
}

// Where the cursor stands in its line. True when the text around it goes from right to left.
static bool cursor(const Editor *e, bool arabic, int *line, int *x, int *y, int *height)
{
    size_t start = e->at;
    while (start > 0 && e->text[start - 1] != '\n') start--;
    *line = 0;
    for (size_t i = 0; i < start; i++) *line += e->text[i] == '\n';
    *x = arabic ? TOP_W - 33 : 0; *y = 2; *height = 24;
    if (*line >= e->count) return arabic;
    const Layout *l = &e->lines[*line];
    int at = (int)(e->at - start), before = -1, after = 1 << 30;
    for (int i = 0; i < l->glyph_count; i++) {
        int a = l->glyphs[i].at;
        if (a < at && a > before) before = a;
        if (a >= at && a < after) after = a;
    }
    int wanted = before >= 0 ? before : after, low = 1 << 20, high = -(1 << 20), base = 0;
    if (wanted == 1 << 30) return arabic; // nothing on this line yet
    bool rtl = false;
    for (int i = 0; i < l->glyph_count; i++) {
        const Glyph *g = &l->glyphs[i];
        if (g->at != wanted) continue;
        if (g->x < low) low = g->x;
        if (g->x + g->advance > high) high = g->x + g->advance;
        if (g->y > base) base = g->y; // a mark stands above its letter
        rtl = g->rtl;
    }
    *x = rtl == (before >= 0) ? low : high;
    if (before >= 0) { // spaces at the end of a line are not drawn
        int spaces = 0;
        for (int i = at - 1; i > before && e->text[start + i] == ' '; i--) spaces++;
        *x += rtl ? -6 * spaces : 6 * spaces;
    }
    if (*x < 0) *x = 0;
    if (*x > TOP_W - 30) *x = TOP_W - 30;
    *y = base - 20;
    return rtl;
}

static void system_keyboard(Editor *e, const char *hint) // for Japanese and the like: what is typed there goes in at the cursor
{
    static SwkbdState k;
    char typed[600] = "";
    swkbdInit(&k, SWKBD_TYPE_NORMAL, 2, 190);
    swkbdSetHintText(&k, hint);
    swkbdSetFeatures(&k, SWKBD_DARKEN_TOP_SCREEN | SWKBD_ALLOW_HOME | SWKBD_ALLOW_RESET | SWKBD_ALLOW_POWER | SWKBD_DEFAULT_QWERTY);
    if (swkbdInputText(&k, typed, sizeof typed) == SWKBD_BUTTON_RIGHT) insert(e, typed);
    awake = 3;
}

static bool key(int x, int y, int w, int h, const char *text, int px, uint32_t color, uint32_t ink)
{
    bool on = touching && inside(x, y, w, h, start_x, start_y);
    panel(x, y, w, h, on ? t.accent : color);
    while (px > 11 && label_width(text, px, false) > w - 4) px--;
    label_middle(text, x + w / 2, y + h / 2, px, on ? t.on : ink, false);
    return down & KEY_TOUCH && inside(x - 1, y - 1, w + 2, h + 2, start_x, start_y); // at once, not when the pen leaves
}

bool type_text(const char *hint, char *text, size_t size, TypeKind kind)
{
    static int last = LATIN_KEYS; // what they used last for words
    const bool address = kind == TYPE_ADDRESS;
    int language = address ? ADDRESS_KEYS : last, layer = language, scroll = 0, pressed_for = 0;
    Editor e = {.text = calloc(1, size), .size = size};
    if (!e.text) return false;
    snprintf(e.text, size, "%s", text);
    e.length = e.at = strlen(e.text);
    lines_make(&e);
    const bool turned = mirror;
    mirror = false; // it has its own order
    int done = 0; // 1 keeps the text, -1 throws it away
    awake = 3;
    while (!done && tick()) {
        const char *typed = NULL;
        bool arabic = language == ARABIC_KEYS, rtl;
        int line, cx, cy, ch;
        rtl = cursor(&e, arabic, &line, &cx, &cy, &ch);
        u32 again = hidKeysDownRepeat();
        if (again & KEY_LEFT) step(&e, rtl ? 1 : -1);
        if (again & KEY_RIGHT) step(&e, rtl ? -1 : 1);
        if (again & KEY_B) typed = BACK;
        if (again & KEY_Y && !address) typed = " ";
        if (down & KEY_L) typed = SHIFT;
        if (down & KEY_X && !address) layer = language = arabic ? LATIN_KEYS : ARABIC_KEYS;
        if (down & KEY_START) done = 1;
        if (down & KEY_SELECT) done = -1;
        if (begin()) {
            rtl = cursor(&e, language == ARABIC_KEYS, &line, &cx, &cy, &ch);
            int top = 34, y = top, at = 0;
            for (int i = 0; i < line; i++) at += e.lines[i].height;
            // Keep the cursor in sight.
            if (at + cy + ch - scroll > SCREEN_H - top - 6) scroll = at + cy + ch - (SCREEN_H - top - 6);
            if (at + cy < scroll) scroll = at + cy;
            if (scroll < 0) scroll = 0;
            y -= scroll;
            for (int i = 0; i < e.count; i++) { layout_draw(&e.lines[i], 16, y, top - 30, SCREEN_H, t.ink, dark); y += e.lines[i].height; }
            box(16 + cx, top + at + cy - scroll, 2, ch, t.accent);
            box(0, 0, TOP_W, 28, t.panel);
            box(0, 28, TOP_W, 1, t.line);
            label(hint, 16, 5, 14, t.faint, true, TEXT_LEFT, TOP_W - 32);
            lower();
            for (int r = 0; r < 5; r++) for (int c = 0; c < COLUMNS; c++) {
                const char *k = KEYS[layer][r][c];
                if (!*k) continue;
                int wide = 1;
                while (c + wide < COLUMNS && !*KEYS[layer][r][c + wide]) wide++;
                int x = 1 + c * KEY_W, w = wide * KEY_W - 2;
                char shown[12];
                bool special = *k == *BACK || *k == *SHIFT || *k == *SYSTEM;
                snprintf(shown, sizeof shown, "%s%s", is_mark(k) ? "ـ" : "", *k == *BACK ? "⌫" : *k == *SHIFT ? "⇧" : *k == *SYSTEM ? "3DS" : k);
                bool on = *k == *SHIFT && layer == CAPITAL_KEYS;
                if (key(x, ROW(r), w, KEY_H - 1, shown, *k == *SYSTEM ? 14 : is_mark(k) ? 26 : 18, on ? t.accent : special ? t.line : t.panel, on ? t.on : t.ink)) typed = k;
            }
            int y5 = ROW(5);
            const int H = SCREEN_H - 2 - y5;
            if (key(1, y5, 50, H, W("Cancel"), 13, t.line, t.ink)) done = -1;
            if (address) {
                if (key(53, y5, 40, H, layer == NUMBER_KEYS ? "abc" : "#%+", 14, t.line, t.ink)) layer = layer == NUMBER_KEYS ? language : NUMBER_KEYS;
                if (key(95, y5, 82, H, "https://", 13, t.panel, t.ink)) typed = "https://";
                if (key(179, y5, 86, H, "www.", 13, t.panel, t.ink)) typed = "www.";
            } else {
                if (key(53, y5, 40, H, language == ARABIC_KEYS ? "ABC" : "عربي", 14, t.line, t.ink)) layer = language = language == ARABIC_KEYS ? LATIN_KEYS : ARABIC_KEYS;
                if (key(95, y5, 36, H, layer != NUMBER_KEYS ? "123" : language == ARABIC_KEYS ? "ابت" : "abc", 14, t.line, t.ink)) layer = layer == NUMBER_KEYS ? language : NUMBER_KEYS;
                if (key(133, y5, 132, H, language == ARABIC_KEYS ? "مسافة" : "space", 13, t.panel, t.faint)) typed = " ";
            }
            if (key(267, y5, 52, H, "OK", 15, t.accent, t.on)) done = 1;
            end();
        }
        // Holding the pen on the delete key goes on deleting.
        bool on_back = touching && inside(1 + 9 * KEY_W, ROW(4), 2 * KEY_W, KEY_H, start_x, start_y);
        pressed_for = on_back ? pressed_for + 1 : 0;
        if (pressed_for > 24 && pressed_for % 4 == 0) typed = BACK;
        if (!typed) continue;
        if (*typed == *BACK) { if (e.at) erase(&e); }
        else if (*typed == *SHIFT) layer = layer == CAPITAL_KEYS ? language : layer == NUMBER_KEYS || layer == ARABIC_KEYS ? layer : CAPITAL_KEYS;
        else if (*typed == *SYSTEM) system_keyboard(&e, hint);
        else { insert(&e, typed); if (layer == CAPITAL_KEYS) layer = language; }
        awake = 3;
    }
    mirror = turned;
    if (done > 0) snprintf(text, size, "%s", e.text);
    if (!address) last = language;
    lines_free(&e);
    free(e.text);
    fresh();
    return done > 0;
}
