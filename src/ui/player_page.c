// The player: play and pause, back and forward, and the line of time.
#include <stdio.h>
#include "screen.h"
#include "../platform/platform.h"

enum { BACK = 10, FORWARD = 30, LINE_X = 16, LINE_W = LOW_W - 32 };

static void line(int x, int y, int w, int h, int at, int whole)
{
    int done = whole > 0 ? (int)((int64_t)w * (at < whole ? at : whole) / whole) : 0;
    box(x, y, w, h, t.line);
    box(x, y, done, h, t.accent);
}

void player_page(void)
{
    Episode e = { 0 };
    if (!playing_id() || !storage_episode(ui.storage, playing_id(), &e)) { episode_clear(&e); return; }
    Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e.title ? e.title : "?" };
    Layout title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - 32, 20);
    int shown = -1, wanted = -1; // wanted: where the pen is on the line of time
    fresh();
    for (bool done = false, notes = false; !done && tick(); ) {
        int at = playing_position(), whole = player_is_open() ? (int)(player_duration() + .5) : e.duration, jump = 0;
        bool toggle = down & KEY_A;
        u32 again = hidKeysDownRepeat();
        if (again & (KEY_LEFT | KEY_L)) jump = -BACK;
        if (again & (KEY_RIGHT | KEY_R)) jump = FORWARD;
        notes = down & KEY_X;
        done = down & KEY_B;
        if (touching && inside(0, 22, LOW_W, 44, start_x, start_y)) {
            int x = tx < LINE_X ? 0 : tx > LINE_X + LINE_W ? LINE_W : tx - LINE_X;
            wanted = (int)((int64_t)whole * x / LINE_W);
        } else if (wanted >= 0) { playing_seek(wanted); at = wanted; wanted = -1; }
        if (at != shown) { shown = at; if (!awake && !platform_lid_closed()) awake = 1; }
        if (begin()) {
            char now[16], rest[20];
            int place = wanted >= 0 ? wanted : at;
            clock_text(place, now, sizeof now);
            rest[0] = '-';
            clock_text(whole - place, rest + 1, sizeof rest - 1);
            label(playing_podcast(), 16, 14, 14, t.faint, true, TEXT_LEFT, TOP_W - 32);
            layout_draw(&title, 16, 42, 0, 165, t.ink, dark);
            box(0, 170, TOP_W, SCREEN_H - 170, t.paper);
            line(16, 192, TOP_W - 32, 6, place, whole);
            label(now, 16, 204, 15, t.ink, true, TEXT_LEFT, 0);
            label(rest, TOP_W - 16, 204, 15, t.faint, false, TEXT_RIGHT, 0);
            label(playing_sounds() ? "" : player_ended() ? "Finished" : "Paused", TOP_W / 2, 204, 15, t.good, true, TEXT_CENTER, 0);
            lower();
            line(LINE_X, 40, LINE_W, 8, place, whole);
            int knob = whole > 0 ? (int)((int64_t)LINE_W * (place < whole ? place : whole) / whole) : 0;
            panel(LINE_X + knob - 5, 33, 10, 22, t.accent);
            if (quiet_button(10, 84, 84, 72, "-10 s")) jump = -BACK;
            toggle |= button(102, 84, 116, 72, playing_sounds() ? "Pause (A)" : "Play (A)", t.accent, 0xFFFFFF);
            if (quiet_button(226, 84, 84, 72, "+30 s")) jump = FORWARD;
            done |= quiet_button(10, 190, 146, 42, "Back (B)");
            notes |= quiet_button(164, 190, 146, 42, "Show notes (X)");
            end();
        }
        if (toggle) playing_toggle();
        if (jump) playing_seek(at + jump);
        if (notes && !done) { notes_page(playing_id(), true); done = !playing_id(); fresh(); }
    }
    layout_free(&title);
    episode_clear(&e);
    fresh();
}
