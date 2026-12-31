// The two screens, touch, and the few shapes every page is made of.
#include <stdlib.h>
#include "screen.h"
#include "../platform/platform.h"

static const Theme LIGHT = {0xFFFFFF, 0xF3F0EF, 0xE0DBD9, 0x171314, 0x675E60, 0xC8202E, 0xFFFFFF};
static const Theme NIGHT = {0x171314, 0x272122, 0x3F3738, 0xF6F2F1, 0xB5ABAC, 0xF2606A, 0x171314};
Theme t;
bool dark;
int screen_w = TOP_W;
C3D_RenderTarget *top_target, *low_target;
u32 down, held;
bool touching, tapped, dragged;
int tx, ty, start_x, start_y, last_y;
int awake = 3;
bool came_back;
bool leaving; // the HOME menu or the power button asked us to stop

static u32 rgba(uint32_t c, int alpha) { return C2D_Color32(c >> 16, c >> 8 & 255, c & 255, alpha); }
void box(int x, int y, int w, int h, uint32_t c) { C2D_DrawRectSolid(flip(x, w), y, 0, w, h, rgba(c, 255)); }
void panel(int x, int y, int w, int h, uint32_t c) // with cut corners
{
    box(x + 2, y, w - 4, h, c);
    box(x + 1, y + 1, w - 2, h - 2, c);
    box(x, y + 2, w, h - 4, c);
}

// ---- one turn of a screen's loop ----
bool tick(void)
{
    platform_beat();
    platform_doing("with the system (HOME menu, sleep)");
    if (leaving || !aptMainLoop()) { leaving = true; return false; }
    platform_doing("in a page");
    hidScanInput();
    down = hidKeysDown(); held = hidKeysHeld();
    u32 up = hidKeysUp();
    if (came_back) { // until everything is released
        came_back = held != 0;
        down = held = up = 0;
        touching = tapped = false;
        awake = 3;
    }
    tapped = false;
    if (down & KEY_TOUCH) {
        touchPosition p; hidTouchRead(&p);
        tx = start_x = p.px; ty = start_y = last_y = p.py; dragged = false; touching = true;
    } else if (held & KEY_TOUCH) {
        touchPosition p; hidTouchRead(&p);
        last_y = ty; tx = p.px; ty = p.py;
        if (abs(tx - start_x) > 8 || abs(ty - start_y) > 8) dragged = true;
    } else {
        last_y = ty;
        if (up & KEY_TOUCH) tapped = !dragged;
        touching = false;
    }
    if (down || held || up) awake = 3;
    playing_step();
    downloads_step();
    return true;
}
bool begin(void) // false when nothing changed: the last picture stays and the battery rests
{
    if (!awake) { platform_doing("waiting for the screen"); gspWaitForVBlank(); platform_doing("in a page"); return false; }
    awake--;
    platform_doing("waiting to draw");
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    platform_doing("drawing");
    text_frame();
    C2D_TargetClear(top_target, rgba(t.paper, 255));
    C2D_TargetClear(low_target, rgba(t.paper, 255));
    C2D_SceneBegin(top_target);
    screen_w = TOP_W;
    return true;
}
void lower(void) { C2D_SceneBegin(low_target); screen_w = LOW_W; }
void end(void) { if (text_crowded()) awake = 2; C3D_FrameEnd(0); platform_doing("in a page"); }
void fresh(void) { tapped = touching = false; down = 0; awake = 3; }

bool inside(int x, int y, int w, int h, int px, int py) { if (mirror) x = LOW_W - x - w; return px >= x && px < x + w && py >= y && py < y + h; }
static bool pressed(int x, int y, int w, int h) { return touching && !dragged && inside(x, y, w, h, start_x, start_y); }
bool hit(int x, int y, int w, int h) { return tapped && inside(x, y, w, h, start_x, start_y); }
static uint32_t shade(uint32_t c) { return (c >> 1 & 0x7F7F7F) + (c >> 2 & 0x3F3F3F); }
bool button(int x, int y, int w, int h, const char *text, uint32_t color, uint32_t ink)
{
    int px = 14; // a long word gets smaller letters before it is cut
    panel(x, y, w, h, pressed(x, y, w, h) ? shade(color) : color);
    while (px > 11 && label_width(text, px, true) > w - 6) px--;
    label(text, x + w / 2, y + h / 2 - 10 + (14 - px) / 2, px, ink, true, TEXT_CENTER, w - 4);
    return hit(x, y, w, h);
}
bool quiet_button(int x, int y, int w, int h, const char *text) { return button(x, y, w, h, text, t.panel, t.ink); }
bool icon_button(int x, int y, int w, int h, Icon i, const char *text, bool on)
{
    const uint32_t color = on ? t.accent : t.ink;
    panel(x, y, w, h, pressed(x, y, w, h) ? t.line : t.panel);
    icon_middle(i, x + w / 2, y + h / 2 - 9, color);
    int px = 13;
    while (px > 10 && label_width(text, px, false) > w - 4) px--;
    label(text, x + w / 2, y + h / 2 + 5 + (13 - px) / 2, px, color, false, TEXT_CENTER, w - 2);
    return hit(x, y, w, h);
}
bool round_button(int x, int y, Icon i)
{
    icon_middle(ICON_DISC_80, x, y, pressed(x - 40, y - 40, 80, 80) ? shade(t.accent) : t.accent);
    icon_middle(i, x, y, t.on);
    return hit(x - 40, y - 40, 80, 80);
}
bool header(const char *title, int room)
{
    box(0, 0, LOW_W, HEADER, t.paper);
    box(0, HEADER - 1, LOW_W, 1, t.line);
    if (pressed(0, 0, 44, HEADER)) box(0, 0, 44, HEADER - 1, t.panel);
    icon_middle(ICON_BACK, 22, HEADER / 2, t.ink);
    title_label(title, 46, 11, LOW_W - 58 - room, 16, t.ink, true);
    return hit(0, 0, 44, HEADER);
}
void bar(int x, int y, int w, int h, int at, int whole)
{
    box(x, y, w, h, t.line);
    if (whole > 0 && at > 0) box(x, y, (int)((int64_t)w * (at < whole ? at : whole) / whole), h, t.accent);
}
void title_label(const char *text, int x, int y, int w, int px, uint32_t color, bool bold)
{
    if (text_far(text)) label(text, x + w, y, px, color, bold, TEXT_RIGHT, w);
    else label(text, x, y, px, color, bold, TEXT_LEFT, w);
}
void draw_strip(int y)
{
    char left[20] = "-";
    const int at = playing_position(), whole = playing_length();
    if (whole > at) clock_text(whole - at, left + 1, sizeof left - 1); else *left = 0;
    box(0, y, LOW_W, STRIP, t.ink);
    icon(playing_sounds() ? ICON_PAUSE_16 : ICON_PLAY_16, 12, y + 10, t.paper);
    const int w = *left ? label(left, LOW_W - 12, y + 9, 13, t.paper, true, TEXT_RIGHT, 0) + 10 : 0;
    title_label(playing_title(), 40, y + 8, LOW_W - 52 - w, 14, t.paper, false);
    box(0, y + STRIP - 3, LOW_W, 3, t.faint);
    if (whole > 0) box(0, y + STRIP - 3, (int)((int64_t)LOW_W * (at < whole ? at : whole) / whole), 3, t.accent);
}
bool strip_touched(int y, bool *toggle)
{
    if (hit(0, y, 38, STRIP)) *toggle = true;
    return hit(38, y, LOW_W - 38, STRIP);
}
void set_theme(bool night) { dark = night; t = night ? NIGHT : LIGHT; awake = 3; }

int list_move(List *l, int count, int row, int y, int room)
{
    u32 again = hidKeysDownRepeat();
    int before = l->at, page = room / row, most = count * row - room, chosen = -1;
    if (again & KEY_DOWN) l->at++;
    if (again & KEY_UP) l->at--;
    if (again & KEY_RIGHT) l->at += page;
    if (again & KEY_LEFT) l->at -= page;
    if (l->at >= count) l->at = count - 1;
    if (l->at < 0) l->at = 0;
    if (l->at != before) {
        if (l->at * row < l->scroll) l->scroll = l->at * row;
        if ((l->at + 1) * row > l->scroll + room) l->scroll = (l->at + 1) * row - room;
    }
    if (touching && dragged && start_y >= y && start_y < y + room) l->scroll -= ty - last_y;
    if (l->scroll > most) l->scroll = most;
    if (l->scroll < 0) l->scroll = 0;
    if (down & KEY_A && count) chosen = l->at;
    if (hit(0, y, LOW_W, room) && (start_y - y + l->scroll) / row < count) chosen = l->at = (start_y - y + l->scroll) / row;
    return chosen;
}
