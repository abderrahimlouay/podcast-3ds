// One episode: its show notes above, what can be done with it below.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "screen.h"

int notes_px(void) { return (const int[]){ 13, 16, 20, 25 }[ui.text_size & 3]; }

static Layout make(const Episode *e)
{
    Page page;
    page_read(&page, e->notes ? e->notes : "There are no show notes.");
    Layout l = layout_make(&page, TOP_W - 32, notes_px());
    page_free(&page);
    return l;
}

void notes_page(int64_t id)
{
    Episode e;
    if (!storage_episode(ui.storage, id, &e)) { episode_clear(&e); return; }
    Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e.title ? e.title : "?" };
    Layout title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - 32, 19), notes = make(&e);
    const int notes_y = 14 + title.height + 34, whole = notes_y + notes.height + 16;
    const int most = whole > SCREEN_H ? whole - SCREEN_H : 0;
    char day[24], length[24], text[80];
    day_text(e.published, day, sizeof day);
    length_text(e.duration, length, sizeof length);
    snprintf(text, sizeof text, "%s%s%s", day, *length ? "  \xC2\xB7  " : "", length);
    int scroll = 0;
    fresh();
    for (bool done = false; !done && tick(); ) {
        int before = scroll;
        circlePosition stick;
        hidCircleRead(&stick);
        if (held & KEY_DDOWN) scroll += 5;
        if (held & KEY_DUP) scroll -= 5;
        if (abs(stick.dy) > 25) scroll -= stick.dy / 14;
        if (down & (KEY_R | KEY_DRIGHT)) scroll += SCREEN_H - 40;
        if (down & (KEY_L | KEY_DLEFT)) scroll -= SCREEN_H - 40;
        if (touching && dragged && start_y < 170) scroll -= ty - last_y;
        if (scroll > most) scroll = most;
        if (scroll < 0) scroll = 0;
        if (scroll != before) awake = 2;
        bool star = down & KEY_X, played = down & KEY_Y;
        done = down & KEY_B;
        if (!begin()) continue;
        layout_draw(&title, 16, 14 - scroll, 0, SCREEN_H, t.ink, dark);
        label(text, 16, 14 + title.height + 6 - scroll, 14, t.faint, false, TEXT_LEFT, TOP_W - 32);
        layout_draw(&notes, 16, notes_y - scroll, 0, SCREEN_H, t.ink, dark);
        if (most) {
            int bar = SCREEN_H * SCREEN_H / whole;
            if (bar < 16) bar = 16;
            box(TOP_W - 5, (int)((int64_t)(SCREEN_H - bar) * scroll / most), 3, bar, t.faint);
        }
        lower();
        label(most ? "Move the pen here to read on" : "", LOW_W / 2, 60, 14, t.faint, false, TEXT_CENTER, LOW_W - 20);
        label(e.played ? "Played" : e.position ? "Started" : e.is_new ? "New" : "", LOW_W / 2, 96, 15, t.good, true, TEXT_CENTER, 0);
        label(e.favorite ? "\xE2\x98\x85" : "", LOW_W / 2, 120, 24, t.star, false, TEXT_CENTER, 0);
        done |= quiet_button(5, 190, 100, 44, "Back (B)");
        played |= quiet_button(110, 190, 100, 44, e.played ? "Not played" : "Played");
        star |= quiet_button(215, 190, 100, 44, "Favourite");
        end();
        if (star && storage_set_favorite(ui.storage, id, !e.favorite)) { e.favorite = !e.favorite; awake = 3; }
        if (played && storage_set_played(ui.storage, id, !e.played)) { e.played = !e.played; e.is_new = false; e.position = 0; awake = 3; }
    }
    layout_free(&title);
    layout_free(&notes);
    episode_clear(&e);
    fresh();
}
