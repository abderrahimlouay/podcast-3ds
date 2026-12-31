// One episode: its show notes above, what can be done with it below: download, play, marks.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "screen.h"

int notes_px(void) { return (const int[]){ 13, 16, 20, 25 }[ui.text_size & 3]; }

static Layout make(const Episode *e)
{
    Page page;
    page_read(&page, e->notes ? e->notes : W("There are no show notes."));
    Layout l = layout_make(&page, TOP_W - 36, notes_px());
    page_free(&page);
    return l;
}

static void reload(Episode *e)
{
    int64_t id = e->id;
    episode_clear(e);
    storage_episode(ui.storage, id, e);
    awake = 3;
}

static bool in_queue(int64_t id)
{
    EpisodeList queue;
    bool found = false;
    if (storage_queue(ui.storage, &queue)) for (int i = 0; i < queue.count; i++) found |= queue.items[i].id == id;
    episode_list_free(&queue);
    return found;
}

void notes_page(int64_t id, bool from_player)
{
    Episode e;
    if (!storage_episode(ui.storage, id, &e)) { episode_clear(&e); return; }
    Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e.title ? e.title : "?" };
    Layout title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - 36, 22), notes = make(&e);
    const int notes_y = 14 + title.height + 32, whole = notes_y + notes.height + 16;
    const int most = whole > SCREEN_H ? whole - SCREEN_H : 0;
    char day[40], length[32], text[120];
    day_text(e.published, day, sizeof day);
    length_text(e.duration, length, sizeof length);
    snprintf(text, sizeof text, "%s%s%s", day, *length ? "  \xC2\xB7  " : "", length);
    Feed f;
    storage_feed(ui.storage, e.feed_id, &f);
    int scroll = 0, changes = -1, error = -1;
    bool queued = in_queue(id);
    const bool rtl = text_far(e.title ? e.title : "");
    fresh();
    for (bool done = false; !done && tick(); ) {
        int before = scroll;
        if (changes != downloads_changes()) { changes = downloads_changes(); error = storage_download_error(ui.storage, id); reload(&e); }
        circlePosition stick;
        hidCircleRead(&stick);
        if (held & KEY_DDOWN) scroll += 5;
        if (held & KEY_DUP) scroll -= 5;
        if (abs(stick.dy) > 25) scroll -= stick.dy / 14;
        if (down & (KEY_R | KEY_DRIGHT)) scroll += SCREEN_H - 40;
        if (down & (KEY_L | KEY_DLEFT)) scroll -= SCREEN_H - 40;
        if (touching && dragged) scroll -= ty - last_y;
        if (scroll > most) scroll = most;
        if (scroll < 0) scroll = 0;
        if (scroll != before) awake = 2;
        bool star = down & KEY_X, played = down & KEY_Y, main = down & KEY_A, drop = false, queue = down & KEY_SELECT;
        done = down & KEY_B;
        if (!begin()) continue;
        layout_draw(&title, 16, 14 - scroll, 0, SCREEN_H, t.ink, dark);
        label(text, rtl ? TOP_W - 20 : 16, 14 + title.height + 4 - scroll, 14, t.faint, false, rtl ? TEXT_RIGHT : TEXT_LEFT, TOP_W - 36);
        layout_draw(&notes, 16, notes_y - scroll, 0, SCREEN_H, t.ink, dark);
        if (most) {
            int bar = SCREEN_H * SCREEN_H / whole;
            if (bar < 16) bar = 16;
            box(TOP_W - 8, 0, 4, SCREEN_H, t.panel);
            box(TOP_W - 8, (int)((int64_t)(SCREEN_H - bar) * scroll / most), 4, bar, t.accent);
        }
        lower();
        done |= header(f.title ? f.title : "", 0);
        cover_draw(e.image_url, f.image_url, 12, 56, 72);
        char what[80], left_text[80] = "", size[60] = "";
        if (e.file) snprintf(what, sizeof what, "%s", playing_id() == id && playing_sounds() ? W("Open the player (A)") : e.position ? W("Go on playing (A)") : W("Play (A)"));
        else snprintf(what, sizeof what, "%s", playing_id() == id && playing_sounds() ? W("Open the player (A)") : e.position ? W("Go on, online (A)") : W("Play online (A)"));
        main |= button(96, 56, 212, 72, what, t.accent, t.on);
        if (!e.file && error >= 0) {
            if (downloads_running() == id) snprintf(left_text, sizeof left_text, W("Downloading, %d%%"), downloads_part());
            else snprintf(left_text, sizeof left_text, "%s", error ? W("Download failed") : downloads_paused() ? W("Download paused") : W("Download waits"));
        } else if (e.played) snprintf(left_text, sizeof left_text, "%s", W("Played"));
        else if (e.position && e.duration > e.position) {
            char rest[32];
            length_text(e.duration - e.position, rest, sizeof rest);
            snprintf(left_text, sizeof left_text, W("%s left"), rest);
        } else if (e.is_new) snprintf(left_text, sizeof left_text, "%s", W("New"));
        if (e.audio_size > 1 << 20) snprintf(size, sizeof size, e.file ? W("%d MB on the SD card") : W("%d MB"), (int)(e.audio_size >> 20));
        label(left_text, 12, 138, 14, t.accent, true, TEXT_LEFT, 0);
        label(size, LOW_W - 12, 138, 14, t.faint, false, TEXT_RIGHT, 0);
        const int w = 69, step = w + 7;
        queue |= icon_button(12, 170, w, 58, ICON_QUEUE, queued ? W("Queued") : W("Queue"), queued);
        star |= icon_button(12 + step, 170, w, 58, e.favorite ? ICON_STAR_FULL : ICON_STAR, W("Favourite"), e.favorite);
        played |= icon_button(12 + 2 * step, 170, w, 58, ICON_CHECK, W("Played"), e.played);
        bool fetch = false;
        if (e.file) drop = icon_button(12 + 3 * step, 170, w, 58, ICON_DELETE, W("Delete"), false);
        else fetch = icon_button(12 + 3 * step, 170, w, 58, ICON_DOWNLOAD, W("Download"), error >= 0);
        end();
        if (queue) {
            if (queued) storage_queue_remove(ui.storage, id);
            else if (storage_queue_add(ui.storage, id, QUEUE_LAST) && !e.file && error < 0) downloads_add(id); // it cannot play otherwise
            queued = in_queue(id);
            awake = 3;
        }
        if (fetch) { if (error >= 0) downloads_page(); else downloads_add(id); }
        if (main && playing_start(id)) {
            if (from_player) done = true; else { player_page(); reload(&e); queued = in_queue(id); fresh(); }
        } else if (main) reload(&e);
        if (drop && sure(W("Delete the file?"), W("No, keep it"), W("Yes, the episode stays"))) {
            if (playing_id() == id) playing_close();
            app_delete_download(ui.app, id);
            reload(&e);
        }
        if (star && storage_set_favorite(ui.storage, id, !e.favorite)) { e.favorite = !e.favorite; awake = 3; }
        if (played && storage_set_played(ui.storage, id, !e.played)) { e.played = !e.played; e.is_new = false; e.position = 0; awake = 3; }
    }
    layout_free(&title);
    layout_free(&notes);
    episode_clear(&e);
    feed_clear(&f);
    fresh();
}
