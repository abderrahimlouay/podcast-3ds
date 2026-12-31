// The first page: the subscriptions, and everything that concerns all of them.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "screen.h"

enum { ROW = 52, TABS = 196, SIDE = 256 }; // TABS: where they begin. SIDE: the text beside the cover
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
    static const char *const options[] = { "New", "Not played", "Started", "Favourites", "History", "Downloaded", "All", "Search" };
    static const EpisodeFilter filters[] = { EPISODES_NEW, EPISODES_UNPLAYED, EPISODES_STARTED, EPISODES_FAVORITE, EPISODES_HISTORY, EPISODES_DOWNLOADED, EPISODES_ALL };
    static char words[100];
    int picked = choose("Episodes", options, 8, 0);
    if (picked < 0) return;
    if (picked < 7) episodes_page(&(EpisodeSource){ .title = options[picked], .filter = filters[picked] });
    else if (type_text("Words in the title", words, sizeof words, TYPE_WORDS) && *words) episodes_page(&(EpisodeSource){ .title = words, .words = words });
}

static void settings(void)
{
    static const char *const sizes[] = { "Small", "Normal", "Large", "Very large" };
    for (int at = 0; at >= 0 && !leaving; ) {
        const char *const options[] = { dark ? "Light colours" : "Dark colours", "Size of the show notes", "Save the subscriptions (OPML)",
            play_next ? "After an episode: play the next" : "After an episode: stop", delete_played ? "Files of what was played: delete" : "Files of what was played: keep" };
        at = choose("Settings", options, 5, at);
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
    static const char *const options[] = { "Refresh", "About this podcast", "Remove the \"new\" marks", "Unsubscribe" };
    int picked = choose(f->title ? f->title : f->url, options, 4, 0);
    if (picked == 0) {
        One one = { .feed = f->id };
        Work w;
        work_run("Refreshing", refresh, &one, &w);
        if (!leaving && *report_text(&one.report) && !stopped(&one.report)) ui_message("Not refreshed", report_text(&one.report));
    }
    if (picked == 1) ui_message(f->title ? f->title : f->url, f->description && *f->description ? f->description : "It does not say anything about itself.");
    if (picked == 2) storage_clear_new(ui.storage, f->id);
    if (picked == 3 && sure("Unsubscribe?", "No, keep it", "Yes, with its episodes")) {
        One one = { .feed = f->id };
        Work w;
        if (playing_feed() == f->id) playing_close();
        work_run("Unsubscribing", unsubscribe, &one, &w);
        if (!leaving && one.report.result != APP_OK) ui_message("Not removed", storage_error(ui.storage));
    }
}

static bool more(void) // true: refresh all, which needs the list of this page closed
{
    static const char *const options[] = { "Lists of episodes (Y)", "Refresh all (R)", "Settings" };
    int picked = choose("More", options, 3, 0);
    if (picked == 0) lists();
    if (picked == 2) settings();
    return picked == 1;
}

// ---- the page ----

static void draw_top(const Feed *f, const Layout *title, bool none)
{
    if (!f) {
        icon_middle(ICON_DISC_80, TOP_W / 2, 78, t.accent);
        icon_middle(ICON_PLUS, TOP_W / 2, 78, t.on);
        label(none ? "No podcasts yet" : "Add a podcast", TOP_W / 2, 132, 21, t.ink, true, TEXT_CENTER, 0);
        label("With the address of its feed,", TOP_W / 2, 164, 15, t.faint, false, TEXT_CENTER, 0);
        label("or with your list from another app", TOP_W / 2, 184, 15, t.faint, false, TEXT_CENTER, 0);
        return;
    }
    char text[60], day[24];
    const int width = TOP_W - SIDE - 14;
    layout_draw(title, SIDE, 18, 0, 150, t.ink, dark);
    box(SCREEN_H, 146, TOP_W - SCREEN_H, SCREEN_H - 146, t.paper);
    cover_draw(f->image_url, NULL, 0, 0, SCREEN_H);
    const bool rtl = text_rtl(f->title ? f->title : "");
    const int align = rtl ? TEXT_RIGHT : TEXT_LEFT, edge = rtl ? SIDE + width : SIDE;
    label(f->author ? f->author : "", edge, 148, 13, t.faint, false, align, width);
    snprintf(text, sizeof text, "%d", f->unplayed);
    const int w = label_width(text, 30, true), x = rtl ? edge - w - 6 - label_width("not played", 13, false) : SIDE;
    label(text, x, 168, 30, t.accent, true, TEXT_LEFT, 0);
    label("not played", x + w + 6, 185, 13, t.ink, false, TEXT_LEFT, 0);
    day_text(f->refreshed, day, sizeof day);
    label(f->refreshed ? day : "Press X to load", edge, 210, 13, t.faint, false, align, width);
}

static bool tab(int at, Icon i, const char *text)
{
    const int x = at * LOW_W / 4, w = LOW_W / 4;
    const uint32_t color = at ? t.faint : t.accent;
    if (touching && !dragged && inside(x, TABS, w, SCREEN_H - TABS, start_x, start_y)) box(x, TABS + 1, w, SCREEN_H - TABS - 1, t.panel);
    icon_middle(i, x + w / 2, TABS + 14, color);
    label(text, x + w / 2, TABS + 24, 12, color, !at, TEXT_CENTER, w - 2);
    return hit(x, TABS, w, SCREEN_H - TABS);
}

void feeds_page(void)
{
    enum { NOTHING, OPEN, MENU, ADD, LISTS, REFRESH, MORE, PLAYER, QUEUE, DOWNLOADS, QUIT } act;
    List list = { 0 };
    Layout title = { 0 };
    while (!leaving) {
        static int64_t selected; // stays on the same podcast when the order changes
        FeedList feeds;
        int64_t titled = 0;
        const int room = playing_id() ? TABS - STRIP : TABS;
        covers_forget();
        if (!storage_feeds(ui.storage, &feeds)) { ui_message("The library cannot be read", storage_error(ui.storage)); return; }
        for (int i = 0; i < feeds.count; i++) if (feeds.items[i].id == selected) list.at = i;
        if (list.at > feeds.count) list.at = feeds.count; // the last row adds one
        if (list.at * ROW < list.scroll) list.scroll = list.at * ROW;
        if ((list.at + 1) * ROW > list.scroll + room) list.scroll = (list.at + 1) * ROW - room;
        fresh();
        for (act = NOTHING; act == NOTHING && tick(); ) {
            const int chosen = list_move(&list, feeds.count + 1, ROW, 0, room);
            if (chosen >= 0) act = chosen < feeds.count ? OPEN : ADD;
            const Feed *f = list.at < feeds.count ? &feeds.items[list.at] : NULL;
            if (f && f->id != titled) {
                Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = f->title ? f->title : f->url };
                layout_free(&title);
                title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - SIDE - 14, 21);
                titled = selected = f->id;
            }
            if (down & KEY_X && f) act = MENU;
            if (down & KEY_Y) act = LISTS;
            if (down & KEY_R && feeds.count) act = REFRESH;
            if (down & KEY_SELECT && playing_id()) act = PLAYER;
            if (down & KEY_START) act = QUIT;
            static int shown;
            if (playing_sounds() && playing_position() != shown) { shown = playing_position(); if (!awake) awake = 1; }
            if (!begin()) continue;
            draw_top(f, &title, !feeds.count);
            lower();
            for (int i = list.scroll / ROW; i <= feeds.count && i * ROW - list.scroll < room; i++) {
                const int y = i * ROW - list.scroll;
                const bool on = i == list.at;
                if (on) box(0, y, LOW_W, ROW, t.panel);
                box(0, y + ROW - 1, LOW_W, 1, t.line);
                if (i == feeds.count) {
                    box(6, y + 6, 40, 40, on ? t.accent : t.panel);
                    icon_middle(ICON_PLUS, 26, y + 26, on ? t.on : t.accent);
                    label("Add a podcast", 58, y + 15, 16, t.ink, on, TEXT_LEFT, 0);
                    continue;
                }
                const Feed *g = &feeds.items[i];
                char count[16];
                snprintf(count, sizeof count, "%d", g->unplayed);
                cover_draw(g->image_url, NULL, 6, y + 6, 40);
                const int w = g->unplayed ? label(count, LOW_W - 12, y + 17, 14, t.accent, true, TEXT_RIGHT, 0) + 10 : 0;
                label(g->title ? g->title : g->url, 58, y + 15, 16, t.ink, on, TEXT_LEFT, LOW_W - 70 - w);
            }
            box(0, room, LOW_W, SCREEN_H - room, t.paper);
            if (playing_id()) {
                bool toggle = false;
                draw_strip(room);
                if (strip_touched(room, &toggle)) act = PLAYER;
                if (toggle) playing_toggle();
            }
            box(0, TABS, LOW_W, 1, t.line);
            char part[24] = "Downloads";
            if (downloads_running()) snprintf(part, sizeof part, "%d%%", downloads_part());
            else if (downloads_waiting()) snprintf(part, sizeof part, "%d waiting", downloads_waiting());
            tab(0, ICON_PODCASTS, "Podcasts");
            if (tab(1, ICON_QUEUE, "Queue")) act = QUEUE;
            if (tab(2, ICON_DOWNLOAD, part)) act = DOWNLOADS;
            if (tab(3, ICON_MORE, "More")) act = MORE;
            end();
        }
        const Feed *f = list.at < feeds.count ? &feeds.items[list.at] : NULL;
        if (act == OPEN && f) episodes_page(&(EpisodeSource){ .title = f->title ? f->title : f->url, .feed = f->id });
        if (act == MENU && f) feed_menu(f);
        if (act == ADD) { int64_t id = add(); if (id) selected = id; }
        if (act == LISTS) lists();
        if (act == QUEUE) episodes_page(&(EpisodeSource){ .title = "Queue", .queue = true });
        if (act == DOWNLOADS) downloads_page();
        if (act == PLAYER) player_page();
        if (act == MORE && more()) act = REFRESH;
        if (act == REFRESH) refresh_all();
        feed_list_free(&feeds);
        if (act == QUIT) break;
    }
    layout_free(&title);
}
