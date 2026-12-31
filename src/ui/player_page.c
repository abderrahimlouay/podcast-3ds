// The player: play and pause, back and forward, and the line of time.
#include <stdio.h>
#include <stdlib.h>
#include "screen.h"
#include "../platform/platform.h"

enum { BACK = 10, FORWARD = 30, LINE_X = 16, LINE_W = LOW_W - 32, SIDE = 254, SIDE_W = TOP_W - SIDE - 12 };

static void choose_chapter(void)
{
    const ChapterList *l = playing_chapters();
    typedef struct { char text[160]; } Name;
    Name *names = calloc((size_t)l->count + 1, sizeof *names);
    const char **options = calloc((size_t)l->count + 1, sizeof *options);
    const int64_t id = playing_id();
    if (names && options) {
        for (int i = 0; i < l->count; i++) {
            char time[16];
            clock_text(l->items[i].start, time, sizeof time);
            snprintf(names[i].text, sizeof names[i].text, "%s  %s", time, l->items[i].title);
            options[i] = names[i].text;
        }
        const int now = playing_chapter(), picked = choose(W("Chapters"), options, l->count, now < 0 ? 0 : now);
        l = playing_chapters(); // another episode may have begun meanwhile
        if (picked >= 0 && playing_id() == id && picked < l->count) playing_seek(l->items[picked].start);
    }
    free(names);
    free(options);
}

static void choose_sleep(void)
{
    static const int minutes[] = { SLEEP_OFF, SLEEP_END, 10, 15, 30, 45, 60, 90 };
    char texts[8][60];
    const char *options[8] = { W("Never"), W("After this episode") };
    int at = playing_sleep() == SLEEP_END;
    for (int i = 2; i < 8; i++) {
        snprintf(texts[i], sizeof texts[i], W("In %d minutes"), minutes[i]);
        options[i] = texts[i];
        if (playing_sleep() > 0 && playing_sleep() > minutes[i - 1] * 60) at = i;
    }
    if (playing_sleep() > 0 && at < 2) at = 2;
    at = choose(W("Stop playing..."), options, 8, at);
    if (at >= 0) playing_set_sleep(minutes[at]);
}

static bool show(int64_t id) // true: another episode began
{
    Episode e = { 0 };
    if (!id || !storage_episode(ui.storage, id, &e)) { episode_clear(&e); return false; }
    Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e.title ? e.title : "?" };
    Layout title = layout_make(&(Page){ &run, 1, 1 }, SIDE_W, 20);
    const bool rtl = text_far(e.title ? e.title : "");
    const int edge = rtl ? SIDE + SIDE_W : SIDE, align = rtl ? TEXT_RIGHT : TEXT_LEFT;
    Feed f;
    storage_feed(ui.storage, e.feed_id, &f);
    bool left = false; // they went back
    int shown = -1, wanted = -1; // wanted: where the pen is on the line of time
    fresh();
    for (bool done = false, notes = false, speed = false, sleep = false, list = false; !done && tick() && playing_id() == id; ) {
        int at = playing_position(), whole = player_is_open() ? (int)(player_duration() + .5) : e.duration, jump = 0;
        bool toggle = down & KEY_A;
        u32 again = hidKeysDownRepeat();
        if (again & (KEY_LEFT | KEY_L)) jump = -BACK;
        if (again & (KEY_RIGHT | KEY_R)) jump = FORWARD;
        notes = down & KEY_X;
        speed = down & KEY_Y;
        sleep = down & KEY_START;
        list = down & KEY_SELECT;
        const ChapterList *chapters = playing_chapters();
        const int chapter = playing_chapter();
        if (down & KEY_DOWN && chapter + 1 < chapters->count) playing_seek(at = chapters->items[chapter + 1].start);
        if (down & KEY_UP && chapter >= 0) playing_seek(at = chapters->items[at - chapters->items[chapter].start < 4 && chapter ? chapter - 1 : chapter].start);
        const bool turned = mirror;
        mirror = false; // time goes to the right, also in Arabic
        done = down & KEY_B;
        if (touching && inside(0, 6, LOW_W, 32, start_x, start_y)) {
            int x = tx < LINE_X ? 0 : tx > LINE_X + LINE_W ? LINE_W : tx - LINE_X;
            wanted = (int)((int64_t)whole * x / LINE_W);
        } else if (wanted >= 0) { playing_seek(wanted); at = wanted; wanted = -1; }
        mirror = turned;
        if (at != shown) { shown = at; if (!awake && !platform_lid_closed()) awake = 1; }
        if (begin()) {
            char now[16], rest[20];
            int place = wanted >= 0 ? wanted : at;
            clock_text(place, now, sizeof now);
            rest[0] = '-';
            clock_text(whole - place, rest + 1, sizeof rest - 1);
            layout_draw(&title, SIDE, 42, 0, 150, t.ink, dark);
            box(SCREEN_H, 150, TOP_W - SCREEN_H, SCREEN_H - 150, t.paper);
            cover_draw(e.image_url, f.image_url, 0, 0, SCREEN_H);
            title_label(playing_podcast(), SIDE, 16, SIDE_W, 14, t.accent, true);
            label(playing_loads() ? W("Loading...") : playing_sounds() ? "" : player_ended() ? W("Finished") : W("Paused"), edge, 156, 14, t.accent, true, align, 0);
            label(now, edge, 172, place >= 3600 ? 27 : 32, t.ink, true, align, 0);
            char of[40], length[16];
            clock_text(whole, length, sizeof length);
            snprintf(of, sizeof of, W("of %s"), length);
            label(whole ? of : "", edge, 212, 14, t.faint, false, align, 0);
            lower();
            mirror = false;
            bar(LINE_X, 24, LINE_W, 8, place, whole);
            const int arrived = playing_arrived();
            if (arrived > place && whole > 0) { // so far it can go already
                const int x = (int)((int64_t)LINE_W * place / whole), end = (int)((int64_t)LINE_W * (arrived < whole ? arrived : whole) / whole);
                box(LINE_X + x, 24, end - x, 8, t.faint);
            }
            for (int i = 0; i < chapters->count && whole > 0; i++) if (chapters->items[i].start > 0 && chapters->items[i].start < whole)
                box(LINE_X + (int)((int64_t)LINE_W * chapters->items[i].start / whole), 24, 2, 8, t.paper);
            const int knob = whole > 0 ? (int)((int64_t)LINE_W * (place < whole ? place : whole) / whole) : 0;
            icon_middle(ICON_DISC_24, LINE_X + knob, 28, t.accent);
            label(now, LINE_X, 44, 14, t.ink, true, TEXT_LEFT, 0);
            label(rest, LINE_X + LINE_W, 44, 14, t.faint, true, TEXT_RIGHT, 0);
            if (chapters->count) list |= quiet_button(82, 41, 156, 28, chapter >= 0 && *chapters->items[chapter].title ? chapters->items[chapter].title : W("Chapters"));
            if (button(26, 88, 76, 68, "", t.paper, t.ink)) jump = -BACK;
            toggle |= round_button(LOW_W / 2, 122, playing_sounds() ? ICON_PAUSE_38 : ICON_PLAY_38);
            if (button(218, 88, 76, 68, "", t.paper, t.ink)) jump = FORWARD;
            label("-10", 64, 100, 22, t.ink, true, TEXT_CENTER, 0);
            label("+30", 256, 100, 22, t.ink, true, TEXT_CENTER, 0);
            label(W("seconds"), 64, 130, 12, t.faint, false, TEXT_CENTER, 0);
            label(W("seconds"), 256, 130, 12, t.faint, false, TEXT_CENTER, 0);
            mirror = turned;
            done |= quiet_button(12, 184, 69, 44, W("Back (B)"));
            char rate[24], left_text[32];
            snprintf(rate, sizeof rate, "%d.%02dx (Y)", playing_speed() / 100, playing_speed() % 100);
            speed |= quiet_button(88, 184, 69, 44, rate);
            const int rest_of = playing_sleep();
            if (rest_of > 0) snprintf(left_text, sizeof left_text, W("%d min"), (rest_of + 59) / 60);
            sleep |= button(164, 184, 69, 44, rest_of > 0 ? left_text : rest_of ? W("At the end") : W("Sleep"), t.panel, rest_of ? t.accent : t.ink);
            notes |= quiet_button(240, 184, 69, 44, W("Notes (X)"));
            end();
        }
        left = done;
        if (toggle) playing_toggle();
        if (speed) {
            static const char *const names[] = { "0.75x", "1x", "1.25x", "1.5x", "1.75x", "2x", "2.5x" };
            static const int percent[] = { 75, 100, 125, 150, 175, 200, 250 };
            int now = 1, count = sizeof percent / sizeof *percent;
            for (int i = 0; i < count; i++) if (percent[i] == playing_speed()) now = i;
            if ((now = choose(W("Speed"), names, count, now)) >= 0) playing_set_speed(percent[now]);
            fresh();
        }
        if (sleep) { choose_sleep(); fresh(); }
        if (list && playing_chapters()->count) { choose_chapter(); fresh(); }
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
