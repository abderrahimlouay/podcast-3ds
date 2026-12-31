// Podcasts found by their name, to subscribe to.
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "screen.h"

enum { ROW = 52, BAR = 199, COVER = 112 };

typedef struct { const char *words; FoundList *list; AppReport report; } Search;
static void search(Work *w) { Search *s = w->argument; s->report = app_search(ui.app, s->words, (AppProgress){ work_progress, w }, s->list); }

static bool ask(FoundList *list) // false: they went back
{
    static char words[100];
    while (type_text(W("Name of the podcast"), words, sizeof words, TYPE_WORDS) && !leaving) {
        if (!*words) continue;
        Search s = { .words = words, .list = list };
        Work w;
        work_run(W("Searching"), search, &s, &w);
        if (s.report.result == APP_OK && list->count) return true;
        const bool stopped = w.cancelled;
        found_list_free(list);
        if (leaving) return false;
        if (!stopped) ui_message(W(s.report.result == APP_OK ? "Not found" : "The search did not work"), s.report.result == APP_OK ? W("Try fewer words, or type the address of its feed.") : report_text(&s.report));
    }
    return false;
}

static void forget(FoundList *list) // the pictures too: most were seen once
{
    for (int i = 0; i < list->count; i++) if (list->items[i].image) {
        char path[512];
        app_picture_path(ui.app, list->items[i].image, path, sizeof path);
        unlink(path);
    }
    found_list_free(list);
}

static int64_t subscribed(const FeedList *feeds, const Found *f)
{
    for (int i = 0; i < feeds->count; i++) if (!strcmp(feeds->items[i].url, f->url)) return feeds->items[i].id;
    return 0;
}

int64_t find_page(void)
{
    FoundList list = { 0 };
    FeedList feeds = { 0 };
    List place = { 0 };
    Layout title = { 0 };
    int titled = -1;
    int64_t chosen = 0;
    if (!ask(&list)) return 0;
    storage_feeds(ui.storage, &feeds);
    fresh();
    for (bool done = false; !done && !chosen && tick(); ) {
        int open = list_move(&place, list.count, ROW, 0, BAR);
        const bool tap = open >= 0 && tapped;
        const Found *f = &list.items[place.at];
        if (titled != place.at) {
            Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = f->title };
            layout_free(&title);
            title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - COVER - 48, 22);
            if (titled >= 0 && tap) open = -1; // the first tap shows it
            titled = place.at;
        }
        bool again = down & KEY_Y;
        const int64_t have = subscribed(&feeds, f);
        done = down & KEY_B;
        if (begin()) {
            char text[60];
            const int width = TOP_W - COVER - 48;
            cover_draw(f->image, NULL, TOP_W - COVER - 16, 16, COVER);
            layout_draw(&title, 16, 14, 0, 130, t.ink, dark);
            box(0, 134, TOP_W, SCREEN_H - 134, t.paper);
            title_label(f->author ? f->author : "", 16, 142, TOP_W - 32, 15, t.accent, true);
            snprintf(text, sizeof text, W("Episodes: %d"), f->episodes);
            const bool far = text_far(f->title);
            if (f->episodes) label(text, far ? 16 + width : 16, 168, 14, t.faint, false, far ? TEXT_RIGHT : TEXT_LEFT, 0);
            if (f->kind) label(f->kind, far ? 16 + width : 16, 190, 14, t.faint, false, far ? TEXT_RIGHT : TEXT_LEFT, width);
            lower();
            for (int i = place.scroll / ROW; i < list.count && i * ROW - place.scroll < BAR; i++) {
                const int y = i * ROW - place.scroll;
                const Found *g = &list.items[i];
                const bool mine = subscribed(&feeds, g);
                if (i == place.at) box(0, y, LOW_W, ROW, t.panel);
                box(0, y + ROW - 1, LOW_W, 1, t.line);
                cover_draw(g->image, NULL, 6, y + 6, 40);
                title_label(g->title, 58, y + 5, LOW_W - 70 - (mine ? 26 : 0), 15, t.ink, i == place.at);
                title_label(g->author ? g->author : "", 58, y + 27, LOW_W - 70 - (mine ? 26 : 0), 13, t.faint, false);
                if (mine) icon_middle(ICON_CHECK, LOW_W - 20, y + 26, t.accent);
            }
            box(0, BAR, LOW_W, SCREEN_H - BAR, t.paper);
            box(0, BAR, LOW_W, 1, t.line);
            done |= quiet_button(5, BAR + 5, 92, 32, W("Back (B)"));
            again |= quiet_button(102, BAR + 5, 102, 32, W("Search again (Y)"));
            if (button(209, BAR + 5, 106, 32, W(have ? "Open (A)" : "Subscribe (A)"), t.accent, t.on)) open = place.at;
            end();
        }
        if (again) {
            FoundList next = { 0 };
            if (ask(&next)) {
                forget(&list);
                list = next;
                place = (List){ 0 };
                titled = -1;
            }
            fresh();
        } else if (open >= 0 && !done && !(chosen = have)) {
            chosen = subscribe_to(list.items[place.at].url);
            fresh();
        }
    }
    layout_free(&title);
    feed_list_free(&feeds);
    forget(&list);
    fresh();
    return chosen;
}
