// A list of episodes: of one podcast, of a kind, or found by a search.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "screen.h"

enum { ROW = 44, BAR = 199, PIECE = 60, MOST_FOUND = 200 }; // read in pieces: some podcasts have thousands

void day_text(int64_t when, char *out, size_t size)
{
    static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    time_t at = (time_t)when;
    struct tm *d = when ? gmtime(&at) : NULL;
    if (d) snprintf(out, size, "%d %s %d", d->tm_mday, months[d->tm_mon % 12], d->tm_year + 1900);
    else snprintf(out, size, "no date");
}

void length_text(int seconds, char *out, size_t size)
{
    int minutes = (seconds + 30) / 60;
    if (seconds <= 0) *out = 0;
    else if (minutes >= 60) snprintf(out, size, "%d h %02d", minutes / 60, minutes % 60);
    else snprintf(out, size, "%d min", minutes ? minutes : 1);
}

static void under_title(const Episode *e, char *out, size_t size)
{
    char day[24], length[24];
    day_text(e->published, day, sizeof day);
    length_text(e->duration, length, sizeof length);
    snprintf(out, size, "%s%s%s%s%s", day, *length ? "  \xC2\xB7  " : "", length, e->file ? "  \xC2\xB7  downloaded" : "", e->played ? "  \xC2\xB7  played" : e->position ? "  \xC2\xB7  started" : "");
}

// Adds the next piece to the list. false: there is no more.
static bool load(const EpisodeSource *from, EpisodeList *list)
{
    EpisodeList piece;
    if (from->queue) return !list->count && storage_queue(ui.storage, list) && false;
    if (from->words) return !list->count && storage_search(ui.storage, from->words, MOST_FOUND, list) && false;
    if (!storage_episodes(ui.storage, from->feed, from->filter, PIECE, list->count, &piece)) return false;
    Episode *longer = piece.count ? realloc(list->items, (size_t)(list->count + piece.count) * sizeof *longer) : NULL;
    if (!longer) { episode_list_free(&piece); return false; }
    memcpy(longer + list->count, piece.items, (size_t)piece.count * sizeof *longer);
    list->items = longer;
    list->count += piece.count;
    free(piece.items); // its texts belong to the list now
    return piece.count == PIECE;
}

static void again(Episode *e) // it may have changed on its own page
{
    Episode new;
    if (!storage_episode(ui.storage, e->id, &new)) { episode_clear(&new); return; }
    char *file = e->file;
    e->file = new.file; new.file = file;
    e->is_new = new.is_new; e->played = new.played; e->favorite = new.favorite; e->position = new.position;
    episode_clear(&new);
}

static void draw_top(const EpisodeSource *from, const Episode *e, const Layout *title, const char *podcast)
{
    char text[100];
    if (!e) label(from->words ? "Nothing found" : from->queue ? "The queue is empty" : "No episodes here", TOP_W / 2, 108, 18, t.faint, true, TEXT_CENTER, 0);
    else {
        int y = 44;
        layout_draw(title, 16, y, 30, 160, t.ink, dark);
        y += title->height < 118 ? title->height : 118;
        under_title(e, text, sizeof text);
        label(text, 16, y + 8, 14, t.faint, false, TEXT_LEFT, TOP_W - 32);
        label(podcast, 16, y + 30, 14, t.faint, true, TEXT_LEFT, TOP_W - 32);
        label(e->favorite ? "\xE2\x98\x85" : "", TOP_W - 16, y + 6, 16, t.star, false, TEXT_RIGHT, 0);
        label(from->queue ? "A  open     Y  move up     X  remove" : "A  open     Y  played     X  favourite", 16, SCREEN_H - 24, 13, t.faint, false, TEXT_LEFT, 0);
    }
    box(0, 0, TOP_W, 29, t.panel);
    box(0, 29, TOP_W, 1, t.line);
    label(from->title, 16, 6, 14, t.faint, true, TEXT_LEFT, TOP_W - 32);
}

void episodes_page(const EpisodeSource *from)
{
    EpisodeList list = { 0 };
    List place = { 0 };
    Layout title = { 0 };
    char podcast[100] = ""; // named when the list has more than one
    int64_t titled = 0;
    bool left = load(from, &list);
    int changes = downloads_changes();
    int64_t playing = playing_id();
    fresh();
    for (bool done = false; !done && tick(); ) {
        if (from->queue && playing != playing_id()) { playing = playing_id(); episode_list_free(&list); load(from, &list); awake = 3; } // the next one began
        if (changes != downloads_changes()) {
            changes = downloads_changes();
            for (int i = 0; i < list.count; i++) if (list.items[i].id == downloads_finished()) again(&list.items[i]);
        }
        int open = list_move(&place, list.count, ROW, 0, BAR);
        if (left && (place.scroll + 2 * BAR) / ROW >= list.count) left = load(from, &list);
        Episode *e = list.count ? &list.items[place.at] : NULL;
        if (e && e->id != titled) {
            Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e->title ? e->title : "?" };
            layout_free(&title);
            title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - 32, 19);
            titled = e->id;
            Feed f = { 0 };
            if (!from->feed && storage_feed(ui.storage, e->feed_id, &f)) snprintf(podcast, sizeof podcast, "%s", f.title ? f.title : f.url);
            feed_clear(&f);
        }
        bool star = down & KEY_X, played = down & KEY_Y;
        done = down & KEY_B;
        if (begin()) {
            draw_top(from, e, &title, podcast);
            lower();
            for (int i = place.scroll / ROW; i < list.count && i * ROW - place.scroll < BAR; i++) {
                int y = i * ROW - place.scroll;
                const Episode *g = &list.items[i];
                char text[100];
                if (i == place.at) { box(0, y, LOW_W, ROW, t.panel); box(0, y, 4, ROW, t.accent); }
                box(0, y + ROW - 1, LOW_W, 1, t.line);
                if (g->is_new) panel(9, y + 12, 6, 6, t.good);
                label(g->title ? g->title : "?", 20, y + 4, 14, g->played ? t.faint : t.ink, g->is_new, TEXT_LEFT, LOW_W - 30);
                under_title(g, text, sizeof text);
                label(text, 20, y + 23, 12, t.faint, false, TEXT_LEFT, LOW_W - 50);
                if (g->favorite) label("\xE2\x98\x85", LOW_W - 10, y + 21, 13, t.star, false, TEXT_RIGHT, 0);
            }
            box(0, BAR, LOW_W, SCREEN_H - BAR, t.paper);
            box(0, BAR, LOW_W, 1, t.line);
            done |= quiet_button(5, BAR + 5, 100, 32, "Back (B)");
            if (e && from->queue) {
                played |= quiet_button(110, BAR + 5, 100, 32, "Move up");
                star |= quiet_button(215, BAR + 5, 100, 32, "Remove");
            } else if (e) {
                played |= quiet_button(110, BAR + 5, 100, 32, e->played ? "Not played" : "Played");
                star |= quiet_button(215, BAR + 5, 100, 32, "Favourite");
            }
            end();
        }
        if (e && from->queue && (star || (played && place.at > 0))) {
            if (star) storage_queue_remove(ui.storage, e->id);
            else storage_queue_add(ui.storage, e->id, --place.at);
            star = played = false;
            open = -1;
            episode_list_free(&list);
            load(from, &list);
            e = NULL;
            titled = 0;
            awake = 3;
        }
        if (from->queue) star = played = false;
        if (e && star && storage_set_favorite(ui.storage, e->id, !e->favorite)) { again(e); awake = 3; }
        if (e && played && storage_set_played(ui.storage, e->id, !e->played)) { again(e); awake = 3; }
        if (open >= 0 && !done) {
            notes_page(list.items[open].id, false);
            if (from->queue) { episode_list_free(&list); load(from, &list); titled = 0; } else again(&list.items[open]);
            fresh();
        }
    }
    layout_free(&title);
    episode_list_free(&list);
    fresh();
}
