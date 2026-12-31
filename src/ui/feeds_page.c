// The first page: the subscriptions, and everything that concerns all of them.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "screen.h"

enum { ROW = 36, BAR = 191, STRIP = 34 }; // BAR: where the buttons below the list begin. STRIP: what is playing, above them
#define FOLDER "sdmc:/3ds/podcast"

// ---- actions ----

typedef struct { const char *address; int64_t feed; AppReport report; } One;
static void subscribe(Work *w) { One *o = w->argument; o->report = app_subscribe(ui.app, o->address, (AppProgress){ work_progress, w }); }
static void refresh(Work *w) { One *o = w->argument; o->report = app_refresh(ui.app, o->feed, (AppProgress){ work_progress, w }); }

static void unsubscribe(Work *w)
{
    One *o = w->argument;
    o->report.result = app_unsubscribe(ui.app, o->feed) ? APP_OK : APP_STORAGE;
}

static bool stopped(const AppReport *r) { return r->result == APP_NETWORK && r->net == NET_CANCELLED; }

static int64_t add_address(void) // the feed, or 0
{
    static char address[1024] = "https://";
    Work w;
    while (type_text("Address of the podcast's feed", address, sizeof address, TYPE_ADDRESS) && !leaving) {
        One one = { .address = address };
        work_run("Subscribing", subscribe, &one, &w);
        if (one.report.result == APP_OK || one.report.result == APP_NOTHING_NEW) { strcpy(address, "https://"); return one.report.feed; }
        if (stopped(&one.report)) return 0;
        ui_message("Not added", report_text(&one.report)); // and back to the keyboard, to correct it
    }
    return 0;
}

typedef struct { int failed, added; char *names; size_t size; bool offline; } All;
static bool each(void *user, const AppReport *r, int done, int total)
{
    Work *w = user;
    All *all = w->argument;
    w->feed = done; w->feeds = total; w->done = w->total = 0;
    all->added += r->added;
    if (r->result == APP_OK || r->result == APP_NOTHING_NEW || stopped(r)) return !w->cancelled;
    all->failed++;
    Feed f;
    if (storage_feed(ui.storage, r->feed, &f)) {
        size_t used = strlen(all->names);
        if (all->failed <= 4) snprintf(all->names + used, all->size - used, "\n%.60s", f.title ? f.title : f.url);
    }
    feed_clear(&f);
    return !w->cancelled;
}
static void refresh_each(Work *w)
{
    FeedList feeds;
    if (storage_feeds(ui.storage, &feeds)) { w->feeds = feeds.count; feed_list_free(&feeds); }
    app_refresh_all(ui.app, (AppProgress){ work_progress, w }, each, w);
}

void refresh_all(void)
{
    char names[400] = "", text[500];
    All all = { .names = names, .size = sizeof names };
    Work w;
    work_run("Refreshing", refresh_each, &all, &w);
    if (leaving) return;
    if (all.failed) {
        snprintf(text, sizeof text, "%d could not be refreshed:%s", all.failed, names);
        ui_message(all.added ? "Some are new" : "Refreshed", text);
    } else if (!w.cancelled) {
        snprintf(text, sizeof text, all.added == 1 ? "%d new episode" : all.added ? "%d new episodes" : "Nothing new", all.added);
        ui_message("Refreshed", text);
    }
}

static void import_file(void)
{
    char *names[40];
    int count = 0;
    DIR *folder = opendir(FOLDER);
    for (struct dirent *e; folder && count < 40 && (e = readdir(folder)); ) {
        size_t n = strlen(e->d_name);
        if (n > 5 && (!strcasecmp(e->d_name + n - 5, ".opml") || !strcasecmp(e->d_name + n - 4, ".xml")) && (names[count] = strdup(e->d_name))) count++;
    }
    if (folder) closedir(folder);
    if (!count) ui_message("No list found", "Other podcast apps can export your subscriptions as an OPML file. Put it on the SD card, in the folder /3ds/podcast.");
    else {
        int at = choose("Which list?", (const char *const *)names, count, 0);
        if (at >= 0) {
            char path[400], text[100];
            snprintf(path, sizeof path, FOLDER "/%s", names[at]);
            int added = app_import_opml(ui.app, path);
            if (added < 0) ui_message("Not imported", "This file is not a list of subscriptions.");
            else {
                snprintf(text, sizeof text, "%d added. Load episodes?", added);
                if (!added) ui_message("Nothing to add", "You have all of these already.");
                else if (sure(text, "Later", "Yes, now")) refresh_all();
            }
        }
    }
    while (count) free(names[--count]);
}

static int64_t add(void)
{
    static const char *const options[] = { "Type an address", "From a file (OPML)" };
    int picked = choose("Add podcasts", options, 2, 0);
    if (picked == 0) return add_address();
    if (picked == 1) import_file();
    return 0;
}

static void lists(void)
{
    static const char *const options[] = { "Queue", "Downloads", "New", "Not played", "Started", "Favourites", "History", "Downloaded", "All", "Search" };
    static const EpisodeFilter filters[] = { EPISODES_NEW, EPISODES_UNPLAYED, EPISODES_STARTED, EPISODES_FAVORITE, EPISODES_HISTORY, EPISODES_DOWNLOADED, EPISODES_ALL };
    static char words[100];
    int picked = choose("Episodes", options, 10, 0) - 2;
    if (picked == -2) episodes_page(&(EpisodeSource){ .title = options[0], .queue = true });
    if (picked == -1) downloads_page();
    if (picked < 0) return;
    if (picked < 7) episodes_page(&(EpisodeSource){ .title = options[picked + 2], .filter = filters[picked] });
    else if (type_text("Words in the title", words, sizeof words, TYPE_WORDS) && *words) episodes_page(&(EpisodeSource){ .title = words, .words = words });
}

static void more(void)
{
    static const char *const sizes[] = { "Small", "Normal", "Large", "Very large" };
    for (int at = 0; at >= 0 && !leaving; ) {
        const char *const options[] = { dark ? "Light colours" : "Dark colours", "Size of the show notes", "Save the subscriptions (OPML)",
            play_next ? "After an episode: play the next" : "After an episode: stop", delete_played ? "Files of what was played: delete" : "Files of what was played: keep" };
        at = choose("More", options, 5, at);
        if (at == 3) { play_next = !play_next; storage_set_setting(ui.storage, "play_next", play_next ? "1" : "0"); }
        if (at == 4) { delete_played = !delete_played; storage_set_setting(ui.storage, "delete_played", delete_played ? "1" : "0"); }
        if (at == 0) { set_theme(!dark); storage_set_setting(ui.storage, "dark", dark ? "1" : "0"); }
        if (at == 1) {
            int size = choose(options[1], sizes, 4, ui.text_size);
            if (size >= 0) { ui.text_size = size; storage_set_setting(ui.storage, "text_size", (const char *const[]){ "0", "1", "2", "3" }[size]); }
        }
        if (at == 2) {
            if (app_export_opml(ui.app, FOLDER "/podcasts.opml")) ui_message("Saved", "The list is in /3ds/podcast/podcasts.opml. Any podcast app can read it.");
            else ui_message("Not saved", "The SD card is full, or cannot be written.");
        }
    }
}

static void feed_menu(const Feed *f)
{
    static const char *const options[] = { "Refresh", "Remove the \"new\" marks", "Unsubscribe" };
    int picked = choose(f->title ? f->title : f->url, options, 3, 0);
    if (picked == 0) {
        One one = { .feed = f->id };
        Work w;
        work_run("Refreshing", refresh, &one, &w);
        if (!leaving && *report_text(&one.report) && !stopped(&one.report)) ui_message("Not refreshed", report_text(&one.report));
    }
    if (picked == 1) storage_clear_new(ui.storage, f->id);
    if (picked == 2 && sure("Unsubscribe?", "No, keep it", "Yes, with its episodes")) {
        One one = { .feed = f->id };
        Work w;
        if (playing_feed() == f->id) playing_close();
        work_run("Unsubscribing", unsubscribe, &one, &w);
        if (!leaving && one.report.result != APP_OK) ui_message("Not removed", storage_error(ui.storage));
    }
}

// ---- the page ----

static void about(const Feed *f, Layout *l)
{
    Page page;
    layout_free(l);
    page_read(&page, f->description ? f->description : "");
    *l = layout_make(&page, TOP_W - 32, 15);
    page_free(&page);
}

static void draw_top(const Feed *f, const Layout *description)
{
    if (!f) {
        label("No podcasts yet", TOP_W / 2, 84, 20, t.ink, true, TEXT_CENTER, 0);
        label("Add one with the address of its feed,", TOP_W / 2, 118, 15, t.faint, false, TEXT_CENTER, 0);
        label("or bring your list from another app.", TOP_W / 2, 138, 15, t.faint, false, TEXT_CENTER, 0);
        return;
    }
    char text[120], day[24];
    layout_draw(description, 16, 86, 86, SCREEN_H, t.ink, dark);
    box(0, 0, TOP_W, 79, t.panel);
    box(0, 79, TOP_W, 1, t.line);
    cover_draw(f->image_url, NULL, 8, 8, 64);
    label(f->title ? f->title : f->url, 84, 8, 19, t.ink, true, TEXT_LEFT, TOP_W - 96);
    label(f->author ? f->author : "", 84, 33, 14, t.faint, false, TEXT_LEFT, TOP_W - 96);
    day_text(f->refreshed, day, sizeof day);
    if (f->refreshed) snprintf(text, sizeof text, "%d not played  \xC2\xB7  refreshed %s", f->unplayed, day);
    else snprintf(text, sizeof text, "Not loaded yet: press X, then Refresh");
    label(text, 84, 54, 13, t.faint, false, TEXT_LEFT, TOP_W - 96);
}

void feeds_page(void)
{
    enum { NOTHING, OPEN, MENU, ADD, LISTS, REFRESH, MORE, PLAYER, QUIT } act;
    List list = { 0 };
    Layout description = { 0 };
    while (!leaving) {
        static int64_t selected; // stays on the same podcast when the order changes
        FeedList feeds;
        int64_t described = 0;
        const int room = playing_id() ? BAR - STRIP : BAR;
        if (!storage_feeds(ui.storage, &feeds)) { ui_message("The library cannot be read", storage_error(ui.storage)); return; }
        for (int i = 0; i < feeds.count; i++) if (feeds.items[i].id == selected) list.at = i;
        if (list.at >= feeds.count) list.at = feeds.count ? feeds.count - 1 : 0;
        if (list.at * ROW < list.scroll) list.scroll = list.at * ROW;
        if ((list.at + 1) * ROW > list.scroll + room) list.scroll = (list.at + 1) * ROW - room;
        fresh();
        for (act = NOTHING; act == NOTHING && tick(); ) {
            if (list_move(&list, feeds.count, ROW, 0, room) >= 0) act = OPEN;
            const Feed *f = feeds.count ? &feeds.items[list.at] : NULL;
            if (f && f->id != described) { about(f, &description); described = selected = f->id; }
            if (down & KEY_X && f) act = MENU;
            if (down & KEY_Y) act = LISTS;
            if (down & KEY_R && f) act = REFRESH;
            if (down & KEY_SELECT && playing_id()) act = PLAYER;
            if (down & KEY_START) act = QUIT;
            if (!begin()) continue;
            draw_top(f, &description);
            if (downloads_waiting()) {
                char some[40];
                if (downloads_running()) snprintf(some, sizeof some, "\xE2\x86\x93 %d%%", downloads_part());
                else snprintf(some, sizeof some, "\xE2\x86\x93 %d", downloads_waiting());
                label(some, TOP_W - 12, SCREEN_H - 24, 14, t.accent, true, TEXT_RIGHT, 0);
            }
            lower();
            for (int i = list.scroll / ROW; i < feeds.count && i * ROW - list.scroll < room; i++) {
                int y = i * ROW - list.scroll;
                const Feed *g = &feeds.items[i];
                char count[16];
                if (i == list.at) { box(0, y, LOW_W, ROW, t.panel); box(0, y, 4, ROW, t.accent); }
                box(0, y + ROW - 1, LOW_W, 1, t.line);
                snprintf(count, sizeof count, "%d", g->unplayed);
                int w = g->unplayed ? label(count, LOW_W - 10, y + 9, 13, t.accent, true, TEXT_RIGHT, 0) : 0;
                label(g->title ? g->title : g->url, 14, y + 8, 15, t.ink, false, TEXT_LEFT, LOW_W - 34 - w);
            }
            box(0, BAR, LOW_W, SCREEN_H - BAR, t.paper);
            if (playing_id()) {
                box(0, room, LOW_W, STRIP, t.panel);
                box(0, room, LOW_W, 1, t.line);
                label(playing_sounds() ? "\xE2\x96\xB6" : "\xE2\x80\x96", 12, room + 7, 14, t.accent, true, TEXT_LEFT, 0);
                label(playing_title(), 34, room + 7, 14, t.ink, false, TEXT_LEFT, LOW_W - 46);
                if (hit(0, room, LOW_W, STRIP)) act = PLAYER;
            }
            box(0, BAR, LOW_W, 1, t.line);
            if (button(5, BAR + 7, 75, 36, "Add", t.accent, 0xFFFFFF)) act = ADD;
            if (quiet_button(83, BAR + 7, 75, 36, "Episodes")) act = LISTS;
            if (quiet_button(161, BAR + 7, 75, 36, "Refresh")) act = f ? REFRESH : ADD;
            if (quiet_button(239, BAR + 7, 75, 36, "More")) act = MORE;
            end();
        }
        const Feed *f = feeds.count ? &feeds.items[list.at] : NULL;
        if (act == OPEN) episodes_page(&(EpisodeSource){ .title = f->title ? f->title : f->url, .feed = f->id });
        if (act == MENU) feed_menu(f);
        if (act == ADD) { int64_t id = add(); if (id) selected = id; }
        if (act == LISTS) lists();
        if (act == PLAYER) player_page();
        if (act == REFRESH) refresh_all();
        if (act == MORE) more();
        feed_list_free(&feeds);
        if (act == QUIT) break;
    }
    layout_free(&description);
}
