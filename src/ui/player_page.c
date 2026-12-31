// The player: play and pause, back and forward, and the line of time.
#include <stdio.h>
#include "screen.h"
#include "../platform/platform.h"

enum { BACK = 10, FORWARD = 30, LINE_X = 16, LINE_W = LOW_W - 32, COVER = 128 };

static void line(int x, int y, int w, int h, int at, int whole)
{
    int done = whole > 0 ? (int)((int64_t)w * (at < whole ? at : whole) / whole) : 0;
    box(x, y, w, h, t.line);
    box(x, y, done, h, t.accent);
}

static bool show(int64_t id) // true: another episode began
{
    Episode e = { 0 };
    if (!id || !storage_episode(ui.storage, id, &e)) { episode_clear(&e); return false; }
    Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e.title ? e.title : "?" };
    Layout title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - 32 - COVER - 12, 20);
    Feed f;
    storage_feed(ui.storage, e.feed_id, &f);
    bool left = false; // they went back
    int shown = -1, wanted = -1; // wanted: where the pen is on the line of time
    fresh();
    for (bool done = false, notes = false, speed = false; !done && tick() && playing_id() == id; ) {
        int at = playing_position(), whole = player_is_open() ? (int)(player_duration() + .5) : e.duration, jump = 0;
        bool toggle = down & KEY_A;
        u32 again = hidKeysDownRepeat();
        if (again & (KEY_LEFT | KEY_L)) jump = -BACK;
        if (again & (KEY_RIGHT | KEY_R)) jump = FORWARD;
        notes = down & KEY_X;
        speed = down & KEY_Y;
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
            cover_draw(e.image_url, f.image_url, 16, 24, COVER);
            label(playing_podcast(), COVER + 28, 22, 14, t.faint, true, TEXT_LEFT, TOP_W - COVER - 44);
            layout_draw(&title, COVER + 28, 46, 0, 165, t.ink, dark);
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
            done |= quiet_button(10, 190, 84, 42, "Back (B)");
            char rate[24];
            snprintf(rate, sizeof rate, "%d.%02dx (Y)", playing_speed() / 100, playing_speed() % 100);
            speed |= quiet_button(102, 190, 116, 42, rate);
            notes |= quiet_button(226, 190, 84, 42, "Notes (X)");
            end();
        }
        left = done;
        if (toggle) playing_toggle();
        if (speed) {
            static const char *const names[] = { "0.75x", "1x", "1.25x", "1.5x", "1.75x", "2x", "2.5x" };
            static const int percent[] = { 75, 100, 125, 150, 175, 200, 250 };
            int now = 1, count = sizeof percent / sizeof *percent;
            for (int i = 0; i < count; i++) if (percent[i] == playing_speed()) now = i;
            if ((now = choose("Speed", names, count, now)) >= 0) playing_set_speed(percent[now]);
            fresh();
        }
        if (jump) playing_seek(at + jump);
        if (notes && !done) { notes_page(playing_id(), true); left = done = !playing_id(); fresh(); }
    }
    layout_free(&title);
    episode_clear(&e);
    feed_clear(&f);
    fresh();
    return !left && !leaving && playing_id() && playing_id() != id;
}

void player_page(void) { while (show(playing_id())) {} }
