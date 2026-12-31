// One episode: its show notes above, what can be done with it below: download, play, marks.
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
    Layout title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - 32, 19), notes = make(&e);
    const int notes_y = 14 + title.height + 34, whole = notes_y + notes.height + 16;
    const int most = whole > SCREEN_H ? whole - SCREEN_H : 0;
    char day[24], length[24], text[80];
    day_text(e.published, day, sizeof day);
    length_text(e.duration, length, sizeof length);
    snprintf(text, sizeof text, "%s%s%s", day, *length ? "  \xC2\xB7  " : "", length);
    Feed f;
    storage_feed(ui.storage, e.feed_id, &f);
    int scroll = 0, changes = -1, error = -1;
    bool queued = in_queue(id);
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
        if (touching && dragged && start_y < 118) scroll -= ty - last_y;
        if (scroll > most) scroll = most;
        if (scroll < 0) scroll = 0;
        if (scroll != before) awake = 2;
        bool star = down & KEY_X, played = down & KEY_Y, main = down & KEY_A, drop = false, queue = down & KEY_SELECT;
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
        cover_draw(e.image_url, f.image_url, 8, 8, 104);
        label(most ? "Move the pen here" : "", 216, 18, 14, t.faint, false, TEXT_CENTER, 190);
        label(most ? "to read on" : "", 216, 36, 14, t.faint, false, TEXT_CENTER, 190);
        label(e.played ? "Played" : e.position ? "Started" : e.is_new ? "New" : "", 216, 66, 15, t.good, true, TEXT_CENTER, 0);
        label(e.favorite ? "\xE2\x98\x85" : "", 216, 86, 22, t.star, false, TEXT_CENTER, 0);
        if (e.file) {
            main |= button(5, 122, 205, 60, playing_id() == id && playing_sounds() ? "Open the player (A)" : e.position ? "Go on playing (A)" : "Play (A)", t.accent, 0xFFFFFF);
            drop = quiet_button(215, 154, 100, 28, "Delete file");
        } else if (error >= 0) { // it is among the downloads
            char what[60] = "Download failed (A)";
            if (downloads_running() == id) snprintf(what, sizeof what, "Downloading, %d%% (A)", downloads_part());
            else if (!error) snprintf(what, sizeof what, downloads_paused() ? "Download is paused (A)" : "Download is waiting (A)");
            main |= quiet_button(5, 122, 205, 60, what);
        } else {
            char what[60] = "Download (A)";
            if (e.audio_size > 1 << 20) snprintf(what, sizeof what, "Download, %d MB (A)", (int)(e.audio_size >> 20));
            main |= button(5, 122, 205, 60, what, t.accent, 0xFFFFFF);
        }
        queue |= quiet_button(215, 122, 100, e.file ? 28 : 60, queued ? "Queued" : "Queue");
        done |= quiet_button(5, 190, 100, 44, "Back (B)");
        played |= quiet_button(110, 190, 100, 44, e.played ? "Not played" : "Played");
        star |= quiet_button(215, 190, 100, 44, "Favourite");
        end();
        if (queue) {
            if (queued) storage_queue_remove(ui.storage, id);
            else if (storage_queue_add(ui.storage, id, QUEUE_LAST) && !e.file && error < 0) downloads_add(id); // it cannot play otherwise
            queued = in_queue(id);
            awake = 3;
        }
        if (main && !e.file) { if (error >= 0) downloads_page(); else downloads_add(id); }
        else if (main && playing_start(id)) {
            if (from_player) done = true; else { player_page(); reload(&e); queued = in_queue(id); fresh(); }
        } else if (main) reload(&e);
        if (drop && sure("Delete the file?", "No, keep it", "Yes, the episode stays")) {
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
