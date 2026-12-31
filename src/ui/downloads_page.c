// The downloads that run, wait or failed.
#include <stdio.h>
#include "screen.h"
#include "../platform/platform.h"

enum { ROW = 44, BAR = 199, MOST = 200 };

static int errors[MOST];
static void load(EpisodeList *list)
{
    episode_list_free(list);
    storage_downloads(ui.storage, list);
    for (int i = 0; i < list->count && i < MOST; i++) errors[i] = storage_download_error(ui.storage, list->items[i].id);
}

void downloads_page(void)
{
    EpisodeList list = { 0 };
    List place = { 0 };
    char space[60] = "", text[240];
    int known = -1;
    fresh();
    for (bool done = false; !done && tick(); ) {
        if (known != downloads_changes()) {
            known = downloads_changes();
            load(&list);
            int64_t left = platform_free_space();
            if (left >= 0) snprintf(space, sizeof space, "%d.%d GB free on the SD card", (int)(left >> 30), (int)((left & 0x3FFFFFFF) * 10 >> 30));
        }
        const int count = list.count < MOST ? list.count : MOST;
        int chosen = list_move(&place, count, ROW, 0, BAR);
        const Episode *e = count ? &list.items[place.at] : NULL;
        const int error = e ? errors[place.at] : 0;
        bool pause = down & KEY_Y, drop = down & KEY_X;
        done = down & KEY_B;
        if (begin()) {
            if (e) {
                downloads_text(e->id, error, text, sizeof text);
                label(e->title ? e->title : "?", TOP_W / 2, 70, 18, t.ink, true, TEXT_CENTER, TOP_W - 32);
                label(text, TOP_W / 2, 104, 15, t.faint, false, TEXT_CENTER, TOP_W - 32);
                if (error > 0) label("Press A to try again", TOP_W / 2, 130, 15, t.accent, true, TEXT_CENTER, 0);
                if (downloads_running() == e->id) { box(60, 140, 280, 6, t.line); box(60, 140, 280 * downloads_part() / 100, 6, t.accent); }
            } else label("Nothing to download", TOP_W / 2, 100, 18, t.faint, true, TEXT_CENTER, 0);
            label(space, TOP_W / 2, SCREEN_H - 28, 14, t.faint, false, TEXT_CENTER, 0);
            box(0, 0, TOP_W, 29, t.panel);
            box(0, 29, TOP_W, 1, t.line);
            label("Downloads", 16, 6, 14, t.faint, true, TEXT_LEFT, 0);
            lower();
            for (int i = place.scroll / ROW; i < count && i * ROW - place.scroll < BAR; i++) {
                int y = i * ROW - place.scroll;
                const Episode *g = &list.items[i];
                if (i == place.at) { box(0, y, LOW_W, ROW, t.panel); box(0, y, 4, ROW, t.accent); }
                label(g->title ? g->title : "?", 14, y + 4, 14, t.ink, false, TEXT_LEFT, LOW_W - 24);
                downloads_text(g->id, errors[i], text, sizeof text);
                label(errors[i] > 0 ? "Failed" : text, 14, y + 23, 12, errors[i] > 0 ? t.star : t.faint, false, TEXT_LEFT, LOW_W - 24);
                box(0, y + ROW - 1, LOW_W, 1, t.line);
                if (downloads_running() == g->id) box(0, y + ROW - 2, LOW_W * downloads_part() / 100, 2, t.accent);
            }
            box(0, BAR, LOW_W, SCREEN_H - BAR, t.paper);
            box(0, BAR, LOW_W, 1, t.line);
            done |= quiet_button(5, BAR + 5, 100, 32, "Back (B)");
            if (e || downloads_paused()) pause |= quiet_button(110, BAR + 5, 100, 32, downloads_paused() ? "Go on (Y)" : "Pause (Y)");
            if (e) drop |= quiet_button(215, BAR + 5, 100, 32, "Remove (X)");
            end();
        }
        if (pause) downloads_pause(!downloads_paused());
        else if (e && drop) { if (sure("Stop this download?", "No, go on", "Yes, remove it")) downloads_remove(e->id); }
        else if (chosen >= 0 && errors[chosen] > 0) downloads_add(list.items[chosen].id);
    }
    episode_list_free(&list);
    fresh();
}
