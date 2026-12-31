// Text of any language, with the Thmanyah font when the listener put it on the SD card: FriBidi orders it, HarfBuzz joins the letters, FreeType draws them into one texture.
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_ADVANCES_H
#include <fribidi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hb.h"
#include "hb-ot.h"
#include "screen.h"

enum { LATIN, LATIN_BOLD, ARABIC, HEBREW, THAI, DEVANAGARI, SYMBOLS, CJK, OWN, OWN_BOLD, FACES };
static const char *const FILES[FACES] = {"latin.ttf", "latin-bold.ttf", "arabic.ttf", "hebrew.ttf", "thai.ttf", "devanagari.ttf", "symbols.ttf", "cjk.otf", "thmanyahsans-Regular.otf", "thmanyahsans-Bold.otf"};
#define OWN_FOLDER "sdmc:/3ds/podcast/fonts" // its licence does not allow us to give it away
static bool own;
static FT_Library library;
static FT_Face faces[FACES];
static hb_font_t *shapers[FACES];
static void *files[FACES];
static hb_buffer_t *buffer;

// ---- glyphs in the texture ----
#define SIDE 1024
#define SLOTS 4096
enum { LOOK_BOLD = 1, LOOK_ITALIC = 2 };
typedef struct { uint32_t key; int16_t x, y, w, h, left, top; } Slot; // key 0: free
static Slot *slots;
static int slot_count, pen_x, pen_y, row_height;
static bool full;
static C3D_Tex atlas;

static bool load(int i)
{
    char path[80];
    snprintf(path, sizeof path, "%s/%s", i >= OWN ? OWN_FOLDER : "romfs:/fonts", FILES[i]);
    if (i == CJK) return !FT_New_Face(library, path, 0, &faces[i]); // large: read as needed
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    files[i] = n > 0 ? malloc(n) : NULL;
    const bool whole = files[i] && fread(files[i], 1, n, f) == (size_t)n;
    fclose(f);
    if (!whole || FT_New_Memory_Face(library, files[i], n, 0, &faces[i])) return false;
    hb_blob_t *blob = hb_blob_create(files[i], n, HB_MEMORY_MODE_READONLY, NULL, NULL);
    hb_face_t *face = hb_face_create(blob, 0);
    shapers[i] = hb_font_create(face);
    hb_face_destroy(face);
    hb_blob_destroy(blob);
    return true;
}

bool text_start(void)
{
    if (FT_Init_FreeType(&library) || !(slots = calloc(SLOTS, sizeof *slots)) || !C3D_TexInit(&atlas, SIDE, SIDE, GPU_A8)) return false;
    C3D_TexSetFilter(&atlas, GPU_NEAREST, GPU_NEAREST);
    memset(atlas.data, 0, atlas.size);
    C3D_TexFlush(&atlas);
    buffer = hb_buffer_create();
    for (int i = 0; i < OWN; i++) if (!load(i)) return false;
    own = load(OWN) && load(OWN_BOLD);
    return true;
}
void text_stop(void)
{
    for (int i = 0; i < FACES; i++) {
        if (shapers[i]) hb_font_destroy(shapers[i]);
        if (faces[i]) FT_Done_Face(faces[i]);
        free(files[i]);
    }
    hb_buffer_destroy(buffer);
    FT_Done_FreeType(library);
    C3D_TexDelete(&atlas);
    free(slots);
}
void text_frame(void)
{
    if (!full) return;
    memset(slots, 0, SLOTS * sizeof *slots);
    memset(atlas.data, 0, atlas.size);
    C3D_TexFlush(&atlas);
    slot_count = pen_x = pen_y = row_height = 0;
    full = false;
}

bool text_crowded(void) { return full; }

static Slot *glyph_slot(int face, uint32_t glyph, int px, int look)
{
    uint32_t key = 0x80000000u | (uint32_t)face << 24 | (uint32_t)look << 22 | (uint32_t)px << 16 | glyph;
    uint32_t i = key * 2654435761u >> 20;
    for (; slots[i].key; i = (i + 1) % SLOTS) if (slots[i].key == key) return &slots[i];
    if (full || slot_count > SLOTS * 3 / 4) { full = true; return NULL; }
    Slot s = {.key = key};
    FT_Face f = faces[face];
    FT_Set_Pixel_Sizes(f, 0, px);
    if (!FT_Load_Glyph(f, glyph, FT_LOAD_TARGET_LIGHT | FT_LOAD_NO_BITMAP)) {
        if (f->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
            if (look & LOOK_BOLD) FT_Outline_Embolden(&f->glyph->outline, px * 64 / 24);
            if (look & LOOK_ITALIC) { FT_Matrix m = {0x10000, 0x3800, 0, 0x10000}; FT_Outline_Transform(&f->glyph->outline, &m); }
        }
        if (!FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL)) {
            FT_Bitmap *b = &f->glyph->bitmap;
            if ((int)b->width < SIDE && (int)b->rows < 128 && b->width && b->rows) {
                if (pen_x + (int)b->width + 1 > SIDE) { pen_x = 0; pen_y += row_height + 1; row_height = 0; }
                if (pen_y + (int)b->rows + 1 > SIDE) { full = true; return NULL; }
                s.x = pen_x; s.y = pen_y; s.w = b->width; s.h = b->rows;
                s.left = f->glyph->bitmap_left; s.top = f->glyph->bitmap_top;
                uint8_t *data = atlas.data;
                for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
                    int u = s.x + x, v = s.y + y;
                    int in = (u & 1) | (v & 1) << 1 | (u & 2) << 1 | (v & 2) << 2 | (u & 4) << 2 | (v & 4) << 3;
                    data[(v / 8 * (SIDE / 8) + u / 8) * 64 + in] = b->buffer[y * b->pitch + x];
                }
                int first = s.y / 8 * SIDE * 8, last = (s.y + s.h + 7) / 8 * SIDE * 8;
                GSPGPU_FlushDataCache(data + first, last - first);
                pen_x += s.w + 1;
                if (s.h > row_height) row_height = s.h;
            }
        }
    }
    slot_count++;
    slots[i] = s;
    return &slots[i];
}

static void draw_glyph(int face, uint32_t glyph, int px, int look, int x, int y, uint32_t rgb)
{
    Slot *s = glyph_slot(face, glyph, px, look);
    if (!s || !s->w) return;
    Tex3DS_SubTexture sub = {s->w, s->h, s->x / (float)SIDE, 1 - s->y / (float)SIDE, (s->x + s->w) / (float)SIDE, 1 - (s->y + s->h) / (float)SIDE};
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, C2D_Color32(rgb >> 16, rgb >> 8 & 255, rgb & 255, 255), 1);
    C2D_DrawImageAt((C2D_Image){&atlas, &sub}, x + s->left, y - s->top, 0, &tint, 1, 1);
}

// ---- shaping ----
static bool arabic(uint32_t c) { return (c >= 0x600 && c < 0x700) || (c >= 0x750 && c < 0x780) || (c >= 0x8A0 && c < 0x900) || (c >= 0xFB50 && c < 0xFE00) || (c >= 0xFE70 && c < 0xFEFF); }
static int face_for(uint32_t c, int before, bool bold, bool mine) // mine: the listener's font may be used
{
    int latin = bold ? LATIN_BOLD : LATIN;
    if (c >= 0x2E80 && FT_Get_Char_Index(faces[CJK], c)) return CJK;
    // Marks and invisible characters stay with the letter they follow.
    if (before >= 0 && ((c >= 0x300 && c < 0x370) || (c >= 0x200B && c <= 0x200F) || c == 0x25CC) && before != CJK && FT_Get_Char_Index(faces[before], c)) return before;
    if (mine && FT_Get_Char_Index(faces[bold ? OWN_BOLD : OWN], c)) return bold ? OWN_BOLD : OWN;
    if (FT_Get_Char_Index(faces[latin], c)) return latin;
    static const uint8_t OTHERS[] = {ARABIC, HEBREW, THAI, DEVANAGARI, SYMBOLS, CJK};
    for (int i = 0; i < 6; i++) if (FT_Get_Char_Index(faces[OTHERS[i]], c)) return OTHERS[i];
    return latin;
}

typedef struct { int16_t run, face, px, level, width; int first, count; int rise; bool space; } Item; // glyphs with x from the item's start
typedef struct { Item *p; int n, cap; } Items;
typedef struct { Glyph *p; int n, cap; } Glyphs;
#define GROW(a, need) ((a)->n + (need) <= (a)->cap || grow((void **)&(a)->p, &(a)->cap, (a)->n + (need), sizeof *(a)->p))
static bool grow(void **p, int *cap, int need, size_t size)
{
    int c = need + need / 2 + 16;
    void *q = realloc(*p, c * size);
    if (!q) return false;
    *p = q; *cap = c;
    return true;
}

static int shape(Glyphs *out, const uint32_t *text, int count, int face, int px, int look, bool rtl)
{
    if (face == LATIN_BOLD || face == OWN_BOLD) look &= ~LOOK_BOLD;
    if (face == CJK) {
        int x = 0;
        FT_Face f = faces[CJK];
        if (!GROW(out, count)) return 0;
        for (int i = 0; i < count; i++) {
            uint32_t g = FT_Get_Char_Index(f, text[i]);
            FT_Fixed wide = 0;
            FT_Get_Advance(f, g, FT_LOAD_NO_SCALE, &wide);
            out->p[out->n++] = (Glyph){.glyph = g, .face = face, .look = look, .px = px, .x = x, .advance = (wide * px + f->units_per_EM / 2) / f->units_per_EM, .at = i};
            x += out->p[out->n - 1].advance;
        }
        return x;
    }
    hb_buffer_clear_contents(buffer);
    hb_buffer_add_utf32(buffer, text, count, 0, count);
    hb_buffer_set_direction(buffer, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_guess_segment_properties(buffer);
    hb_font_set_scale(shapers[face], px * 64, px * 64);
    hb_shape(shapers[face], buffer, NULL, 0);
    unsigned n;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buffer, &n);
    hb_glyph_position_t *at = hb_buffer_get_glyph_positions(buffer, &n);
    if (!GROW(out, (int)n)) return 0;
    int x = 0;
    for (unsigned i = 0; i < n; i++) {
        out->p[out->n++] = (Glyph){.glyph = info[i].codepoint, .face = face, .look = look, .px = px, .x = (x + at[i].x_offset + 32) >> 6, .y = -((at[i].y_offset + 32) >> 6),
            .advance = (at[i].x_advance + 32) >> 6, .rtl = rtl, .at = info[i].cluster};
        x += at[i].x_advance;
    }
    return (x + 32) >> 6;
}

static void metrics(int face, int px, int *up, int *down)
{
    FT_Face f = faces[face];
    *up = (f->ascender * px + f->units_per_EM - 1) / f->units_per_EM;
    *down = (-f->descender * px + f->units_per_EM - 1) / f->units_per_EM;
    if (face == CJK || face == SYMBOLS) { *up = px; *down = px * 3 / 10; }
}

// ---- layout ----
typedef struct { uint32_t c; int16_t run; int at; } Char;
typedef struct { Char *p; int n, cap; } Chars;

static bool wide(uint32_t c) { return (c >= 0x2E80 && c < 0xAC00) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFE30 && c < 0xFE50) || (c >= 0xFF00 && c < 0xFF61) || c >= 0x20000; }
static bool closes(uint32_t c) // must not start a line
{
    static const uint16_t LIST[] = {0x3001, 0x3002, 0xFF0C, 0xFF0E, 0xFF01, 0xFF1F, 0x300D, 0x300F, 0x3011, 0xFF09, 0x3015, 0x3009, 0x300B, 0x30FC, 0x3063, 0x3083, 0x3085, 0x3087,
        0x30C3, 0x30E3, 0x30E5, 0x30E7, 0xFF1A, 0xFF1B, 0x2019, 0x201D, 0x30FB, 0x3005, ')', ',', '.', '!', '?', ':', ';', ']', '}'};
    for (size_t i = 0; i < sizeof LIST / 2; i++) if (LIST[i] == c) return true;
    return false;
}
static bool opens(uint32_t c) { return c == 0x300C || c == 0x300E || c == 0x3010 || c == 0xFF08 || c == 0x3014 || c == 0x3008 || c == 0x300A || c == '(' || c == '[' || c == 0x201C || c == 0x2018; }
static bool can_break(const Chars *t, int i) // between i - 1 and i
{
    uint32_t a = t->p[i - 1].c, b = t->p[i].c;
    if (a == ' ' || a == 0x200B) return b != ' ';
    if (b == ' ') return true; // spaces are items of their own
    if (closes(b) || opens(a)) return false;
    return wide(a) || wide(b) || (a == '-' && b >= 0x41) || a == 0x2014;
}

typedef struct { Layout *out; int width; } Builder;
static void add_mark(Layout *l, Mark m)
{
    if (l->mark_count == l->mark_cap && !grow((void **)&l->marks, &l->mark_cap, l->mark_count + 1, sizeof m)) return;
    l->marks[l->mark_count++] = m;
}

static void place_line(Layout *l, const Page *page, Items *items, Glyphs *glyphs, int from, int to, int width, bool rtl, int px)
{
    while (to > from && items->p[to - 1].space) to--;
    while (from < to && items->p[from].space) from++;
    int up = 0, down = 0, total = 0, most = 0, least = 99, n = to - from;
    for (int i = from; i < to; i++) {
        Item *t = &items->p[i];
        int a, d;
        metrics(t->face, t->px, &a, &d);
        a += t->rise; d -= t->rise;
        if (a > up) up = a;
        if (d > down) down = d;
        total += t->width;
        if (t->level > most) most = t->level;
        if (t->level < least) least = t->level;
    }
    if (n < 1) { l->height += px * 5 / 4; return; }
    int *order = malloc(n * sizeof *order);
    if (!order) return;
    for (int i = 0; i < n; i++) order[i] = from + i;
    for (int level = most; level >= (least | 1); level--) // the Unicode rule: turn every stretch at this level or above
        for (int i = 0; i < n; i++) if (items->p[order[i]].level >= level) {
            int j = i;
            while (j < n && items->p[order[j]].level >= level) j++;
            for (int a = i, b = j - 1; a < b; a++, b--) { int k = order[a]; order[a] = order[b]; order[b] = k; }
            i = j;
        }
    int align = page->runs[items->p[from].run].align;
    if (align == ALIGN_LEFT && rtl) align = ALIGN_RIGHT;
    int x = align == ALIGN_CENTER ? (width - total) / 2 : align == ALIGN_RIGHT ? width - total : 0, base = l->height + up;
    if (total > l->width) l->width = total;
    for (int i = 0; i < n; i++) {
        Item *t = &items->p[order[i]];
        const Run *r = &page->runs[t->run];
        if (l->glyph_count + t->count > l->glyph_cap && !grow((void **)&l->glyphs, &l->glyph_cap, l->glyph_count + t->count, sizeof(Glyph))) break;
        for (int j = 0; j < t->count; j++) {
            Glyph g = glyphs->p[t->first + j];
            g.x += x; g.y += base - t->rise; g.color = r->color;
            l->glyphs[l->glyph_count++] = g;
        }
        if (r->underline) add_mark(l, (Mark){RUN_TEXT, x, base + 2, t->width, 1, r->color});
        if (r->strike) add_mark(l, (Mark){RUN_TEXT, x, base - t->px * 3 / 10, t->width, 1, r->color});
        x += t->width;
    }
    free(order);
    l->height += up + down;
}

static void add_items(Items *items, Glyphs *glyphs, const Page *page, const Chars *t, const uint32_t *codes, const FriBidiLevel *levels, int from, int to, int px)
{
    bool mine = own; // but not for a word with a letter it lacks: its letters could not join
    for (int i = from; mine && i < to; i++) if (arabic(codes[i]) && !FT_Get_Char_Index(faces[OWN], codes[i])) mine = false;
    for (int i = from; i < to; ) {
        const Run *r = &page->runs[t->p[i].run];
        if (!GROW(items, 1)) return;
        Item *it = &items->p[items->n];
        *it = (Item){.run = t->p[i].run, .level = levels[i], .first = glyphs->n, .space = codes[i] == ' '};
        int size = (int)(px * r->size * (r->script ? .7f : 1) + .5f), j = i + 1;
        it->px = size < 9 ? 9 : size > 60 ? 60 : size;
        it->rise = r->script > 0 ? px * 35 / 100 : r->script < 0 ? -px * 15 / 100 : 0;
        it->face = face_for(codes[i], -1, r->bold, mine);
        if (it->face == ARABIC) it->px = it->px * 13 / 10 > 60 ? 60 : it->px * 13 / 10; // its letters are small for their size, and carry marks
        while (j < to && t->p[j].run == it->run && levels[j] == it->level && face_for(codes[j], it->face, r->bold, mine) == it->face) j++;
        it->width = shape(glyphs, codes + i, j - i, it->face, it->px, (r->bold ? LOOK_BOLD : 0) | (r->italic ? LOOK_ITALIC : 0), it->level & 1);
        it->count = glyphs->n - it->first;
        for (int k = it->first; k < glyphs->n; k++) glyphs->p[k].at = t->p[i + glyphs->p[k].at].at;
        items->n++;
        i = j;
    }
}
static int width_of(const Items *items, int from)
{
    int w = 0;
    for (int i = from; i < items->n; i++) w += items->p[i].width;
    return w;
}

static void paragraph(Layout *l, const Page *page, Chars *t, int width, int px)
{
    const int n = t->n;
    if (n < 1) { l->height += px * 5 / 4; return; }
    uint32_t *codes = malloc(n * sizeof *codes);
    FriBidiCharType *types = malloc(n * sizeof *types);
    FriBidiBracketType *brackets = malloc(n * sizeof *brackets);
    FriBidiLevel *levels = malloc(n);
    Items items = {0};
    Glyphs glyphs = {0};
    if (codes && types && brackets && levels) {
        for (int i = 0; i < n; i++) codes[i] = t->p[i].c;
        fribidi_get_bidi_types(codes, n, types);
        fribidi_get_bracket_types(codes, n, types, brackets);
        FriBidiParType direction = FRIBIDI_PAR_ON;
        if (!fribidi_get_par_embedding_levels_ex(types, brackets, n, &direction, levels)) memset(levels, 0, n);
        bool rtl = FRIBIDI_IS_RTL(direction);
        int x = 0, start = 0;
        for (int i = 0; i < n; ) {
            int end = i + 1, first_glyph = glyphs.n, first = items.n;
            while (end < n && !can_break(t, end)) end++;
            add_items(&items, &glyphs, page, t, codes, levels, i, end, px);
            int w = width_of(&items, first);
            bool space = codes[i] == ' ';
            if (!space && x + w > width && first > start) { place_line(l, page, &items, &glyphs, start, first, width, rtl, px); start = first; x = 0; }
            if (!space && w > width && end - i > 1) {
                // One word wider than the screen: as many letters as fit.
                int keep = (end - i) * width / w;
                for (; keep > 1; keep--) {
                    items.n = first; glyphs.n = first_glyph;
                    add_items(&items, &glyphs, page, t, codes, levels, i, i + keep, px);
                    if (width_of(&items, first) <= width) break;
                }
                if (keep <= 1) { keep = 1; items.n = first; glyphs.n = first_glyph; add_items(&items, &glyphs, page, t, codes, levels, i, i + 1, px); }
                end = i + keep;
                w = width_of(&items, first);
            }
            x += w;
            i = end;
        }
        place_line(l, page, &items, &glyphs, start, items.n, width, rtl, px);
    }
    free(codes); free(types); free(brackets); free(levels); free(items.p); free(glyphs.p);
    t->n = 0;
}

Layout layout_make(const Page *page, int width, int px)
{
    Layout l = {.room = width};
    Chars t = {0};
    bool pending = false; // something on this line that is not a character
    for (int i = 0; i < page->count; i++) {
        const Run *r = &page->runs[i];
        const char *text = r->text;
        if (r->kind == RUN_BREAK) { if (t.n || !pending) paragraph(&l, page, &t, width, px); pending = false; continue; }
        if (r->kind == RUN_RULE) {
            if (t.n) paragraph(&l, page, &t, width, px);
            l.height += 6;
            add_mark(&l, (Mark){RUN_RULE, 0, l.height, width, 1, NO_COLOR});
            l.height += 7;
            pending = true;
            continue;
        }
        size_t left = strlen(text);
        for (const char *p = text; left; ) {
            uint32_t c;
            int used = utf8_get(p, left, &c);
            int at = p - text;
            p += used; left -= used;
            if (c == 0xAD || c == 0xFEFF || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x202A && c <= 0x202E)) continue;
            if (GROW(&t, 1)) t.p[t.n++] = (Char){c, i, at};
        }
    }
    if (t.n) paragraph(&l, page, &t, width, px);
    free(t.p);
    return l;
}
void layout_free(Layout *l)
{
    free(l->glyphs); free(l->marks);
    memset(l, 0, sizeof *l);
}

static uint32_t readable(uint32_t rgb, bool dark) // the colours of show notes were chosen for white paper
{
    int r = rgb >> 16, g = rgb >> 8 & 255, b = rgb & 255;
    for (int i = 0; i < 12; i++) {
        int light = (r * 54 + g * 183 + b * 19) >> 8;
        if (dark ? light >= 130 : light <= 150) break;
        if (dark) { r += (255 - r) / 6 + 1; g += (255 - g) / 6 + 1; b += (255 - b) / 6 + 1; }
        else { r = r * 7 / 8; g = g * 7 / 8; b = b * 7 / 8; }
    }
    return (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}
static void draw(const Layout *l, int x, int y, int top, int bottom, uint32_t ink, bool dark)
{
    for (int i = 0; i < l->mark_count; i++) {
        Mark *m = &l->marks[i];
        if (y + m->y + m->height < top || y + m->y > bottom) continue;
        uint32_t c = m->color == NO_COLOR ? ink : readable(m->color, dark);
        C2D_DrawRectSolid(x + m->x, y + m->y, 0, m->width, m->height, C2D_Color32(c >> 16, c >> 8 & 255, c & 255, m->kind == RUN_RULE ? 70 : 255));
    }
    for (int i = 0; i < l->glyph_count; i++) {
        Glyph *g = &l->glyphs[i];
        if (y + g->y + g->px < top || y + g->y - g->px * 2 > bottom) continue;
        draw_glyph(g->face, g->glyph, g->px, g->look, x + g->x, y + g->y, g->color == NO_COLOR ? ink : readable(g->color, dark));
    }
}

void layout_draw(const Layout *l, int x, int y, int top, int bottom, uint32_t ink, bool dark) { draw(l, flip(x, l->room), y, top, bottom, ink, dark); }

// ---- interface text ----
enum { LABEL = 176 }; // bytes
// The same labels are drawn frame after frame, so the last ones are kept ready.
typedef struct { char text[LABEL]; int px, bold, max; Layout layout; uint32_t used; } Kept;
#define KEEP 160
static Kept kept[KEEP];
static uint32_t clock_now;

static Kept *keep(const char *text, int px, bool bold, int max)
{
    char cut[LABEL + 4];
    size_t n = strlen(text);
    if (n > LABEL - 1) { n = LABEL - 1; while (n && ((uint8_t)text[n] >> 6) == 2) n--; }
    memcpy(cut, text, n);
    cut[n] = 0;
    Kept *k = NULL, *oldest = kept;
    for (int i = 0; i < KEEP && !k; i++) {
        if (kept[i].px == px && kept[i].bold == bold && kept[i].max == max && !strcmp(kept[i].text, cut)) k = &kept[i];
        if (kept[i].used < oldest->used) oldest = &kept[i];
    }
    if (!k) {
        k = oldest;
        layout_free(&k->layout);
        strcpy(k->text, cut);
        k->px = px; k->bold = bold; k->max = max;
        for (bool shortened = false;;) {
            Run r = {.kind = RUN_TEXT, .bold = bold, .align = ALIGN_CENTER, .size = 1, .color = NO_COLOR, .text = cut};
            Page page = {&r, 1, 1};
            k->layout = layout_make(&page, 4000, px);
            if (!max || k->layout.width <= max || n < 5) break;
            layout_free(&k->layout);
            n -= shortened ? 4 : 1; // the dots of the last try, and one more letter
            shortened = true;
            while (n && ((uint8_t)cut[n] >> 6) == 2) n--;
            strcpy(cut + n, "...");
            n += 3;
        }
    }
    k->used = ++clock_now;
    return k;
}
int label(const char *text, int x, int y, int px, uint32_t color, bool bold, int align, int max)
{
    Kept *k = keep(text, px, bold, max);
    if (mirror) { x = screen_w - x; align = align == TEXT_CENTER ? align : align == TEXT_LEFT ? TEXT_RIGHT : TEXT_LEFT; }
    int w = k->layout.width, left = align == TEXT_CENTER ? x - w / 2 : align == TEXT_RIGHT ? x - w : x;
    // Arabic is drawn larger, on a taller line: keep its middle where Latin letters have theirs.
    y -= (k->layout.height - keep("A", px, bold, 0)->layout.height) / 2;
    draw(&k->layout, left - (4000 - w) / 2, y, -100, 1000, color, false);
    return w;
}
bool text_rtl(const char *text) // as its first letter
{
    for (size_t left = strlen(text); left; ) {
        uint32_t c;
        const int used = utf8_get(text, left, &c);
        text += used; left -= used;
        if ((c >= 0x590 && c < 0x900) || (c >= 0xFB1D && c < 0xFEFF)) return !(c >= 0x660 && c < 0x66A);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c >= 0xC0) return false;
    }
    return false;
}
int label_width(const char *text, int px, bool bold) { return keep(text, px, bold, 0)->layout.width; }
void label_middle(const char *text, int x, int y, int px, uint32_t color, bool bold)
{
    Kept *k = keep(text, px, bold, 0);
    draw(&k->layout, flip(x, 0) - 2000, y - k->layout.height / 2, -100, 1000, color, false);
}
