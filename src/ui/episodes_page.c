// A list of episodes: of one podcast, of a kind, or found by a search.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "screen.h"

enum { ROW = 52, BAR = 199, COVER = 112, PIECE = 60, MOST_FOUND = 200 }; // read in pieces: some podcasts have thousands

void day_text(int64_t when, char *out, size_t size)
{
    static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    time_t at = (time_t)when;
    struct tm *d = when ? gmtime(&at) : NULL;
    if (d) snprintf(out, size, "%d %s %d", d->tm_mday, W(months[d->tm_mon % 12]), d->tm_year + 1900);
    else snprintf(out, size, "%s", W("no date"));
}

void length_text(int seconds, char *out, size_t size)
{
    const int minutes = (seconds + 30) / 60;
    if (seconds <= 0) *out = 0;
    else if (minutes >= 60) snprintf(out, size, W("%d h %02d"), minutes / 60, minutes % 60);
    else snprintf(out, size, W("%d min"), minutes ? minutes : 1);
}

static void under_title(const Episode *e, char *out, size_t size)
{
    char day[40], length[32];
    day_text(e->published, day, sizeof day);
    length_text(e->duration, length, sizeof length);
    const char *mark = e->played ? W("played") : e->position ? W("started") : e->is_new ? W("new") : "";
    snprintf(out, size, "%s%s%s%s%s%s", day, *length ? " \xC2\xB7 " : "", length, *mark ? " \xC2\xB7 " : "", mark, e->favorite ? " \xE2\x98\x85" : "");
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

static Layout beginning(int64_t id) // of the show notes
{
    Episode e;
    char some[900] = "";
    Page page;
    if (storage_episode(ui.storage, id, &e) && e.notes) snprintf(some, sizeof some, "%s", e.notes);
    char *tag = strrchr(some, '<'); // cut in the middle
    if (tag && !strchr(tag, '>')) *tag = 0;
    episode_clear(&e);
    page_read(&page, some);
    Layout l = layout_make(&page, TOP_W - COVER - 48, 14);
    page_free(&page);
    return l;
}

static void draw_top(const EpisodeSource *from, const Episode *e, const Layout *title, const Layout *notes, const char *podcast)
{
    if (!e) {
        label(from->words ? W("Nothing found") : W("No episodes here"), TOP_W / 2, 104, 19, t.faint, true, TEXT_CENTER, 0);
        return;
    }
    const int width = TOP_W - COVER - 48;
    char text[140];
    int y = 14;
    if (*podcast) { title_label(podcast, 16, y, width, 13, t.accent, true); y += 20; }
    layout_draw(title, 16, y, 0, 130, t.ink, dark);
    y += title->height < 84 ? title->height : 84;
    box(0, y, TOP_W, SCREEN_H - y, t.paper);
    under_title(e, text, sizeof text);
    label(text, text_far(e->title ? e->title : "") ? 16 + width : 16, y + 4, 13, t.faint, false, text_far(e->title ? e->title : "") ? TEXT_RIGHT : TEXT_LEFT, width);
    Layout part = *notes; // whole lines only
    while (part.glyph_count && y + 30 + part.glyphs[part.glyph_count - 1].y + 5 > SCREEN_H - 28) part.glyph_count--;
    layout_draw(&part, 16, y + 30, 0, SCREEN_H - 28, t.ink, dark);
    label(W("A  open     Y  played     X  favourite"), 16, SCREEN_H - 24, 13, t.faint, false, TEXT_LEFT, 0);
    cover_draw(e->image_url, feed_cover(e->feed_id), TOP_W - COVER - 16, 16, COVER);
}

static void draw_queue(const EpisodeList *list) // the upper screen
{
    static const int sizes[] = { 112, 80, 80 };
    int left = 0;
    for (int i = 0; i < list->count; i++) {
        const Episode *e = &list->items[i];
        const int at = e->id == playing_id() ? playing_position() : e->position;
        if (e->duration > at) left += e->duration - at;
    }
    box(0, 0, TOP_W, SCREEN_H, t.accent);
    label(W("Queue"), 20, 16, 26, t.on, true, TEXT_LEFT, 0);
    char text[140], length[32];
    length_text(left, length, sizeof length);
    if (!list->count) snprintf(text, sizeof text, "%s", W("Empty. Add episodes with SELECT on their page."));
    else snprintf(text, sizeof text, W("Episodes: %d"), list->count);
    if (list->count && left) {
        strcat(text, "  \xC2\xB7  ");
        snprintf(text + strlen(text), sizeof text - strlen(text), W("%s left to hear"), length);
    }
    label(text, 20, 52, 15, t.on, false, TEXT_LEFT, TOP_W - 40);
    for (int i = 0, x = 20; i < list->count && i < 3; x += sizes[i++] + 12)
        cover_draw(list->items[i].image_url, feed_cover(list->items[i].feed_id), x, SCREEN_H - 20 - sizes[i], sizes[i]);
}

static void draw_row(const Episode *g, int y, bool on, bool queue)
{
    char text[140];
    const char *name = g->title ? g->title : "?";
    if (on) box(0, y, LOW_W, ROW, t.panel);
    box(0, y + ROW - 1, LOW_W, 1, t.line);
    under_title(g, text, sizeof text);
    if (downloads_running() == g->id) bar(0, y + ROW - 3, LOW_W, 3, downloads_part(), 100);
    if (queue) {
        cover_draw(g->image_url, feed_cover(g->feed_id), 6, y + 6, 40);
        title_label(name, 58, y + 5, LOW_W - 70, 15, t.ink, on);
        if (g->id == playing_id()) snprintf(text, sizeof text, "%s", playing_sounds() ? W("Playing") : W("Paused"));
        else if (!g->file) snprintf(text, sizeof text, "%s", W("Not downloaded yet"));
        const bool far = text_far(name);
        label(text, far ? LOW_W - 12 : 58, y + 27, 13, g->id == playing_id() ? t.accent : t.faint, false, far ? TEXT_RIGHT : TEXT_LEFT, LOW_W - 70);
        return;
    }
    if (g->file) { icon_middle(ICON_DISC_28, 26, y + 26, t.accent); icon_middle(g->id == playing_id() && playing_sounds() ? ICON_PAUSE_16 : ICON_PLAY_14, 26, y + 26, t.on); }
    else if (downloads_running() == g->id) {
        char part[8];
        snprintf(part, sizeof part, "%d%%", downloads_part());
        label_middle(part, 26, y + 25, 13, t.accent, true);
    } else icon_middle(ICON_DOWNLOAD, 26, y + 26, t.faint);
    const bool rtl = text_far(name);
    title_label(name, 52, y + 5, LOW_W - 64, 15, g->played ? t.faint : t.ink, on || g->is_new);
    label(text, rtl ? LOW_W - 12 : 52, y + 27, 13, g->is_new ? t.accent : t.faint, false, rtl ? TEXT_RIGHT : TEXT_LEFT, LOW_W - 64);
}

void episodes_page(const EpisodeSource *source)
{
    const char *const kinds[] = { W("All"), W("Not played"), W("Started"), W("Downloaded"), W("Favourites") };
    static const EpisodeFilter filters[] = { EPISODES_ALL, EPISODES_UNPLAYED, EPISODES_STARTED, EPISODES_DOWNLOADED, EPISODES_FAVORITE };
    EpisodeSource here = *source;
    const EpisodeSource *const from = &here;
    int kind = 0; // of one podcast
    if (here.feed) here.filter = filters[kind];
    const int top = here.queue ? 0 : HEADER, room = here.queue ? BAR : SCREEN_H - HEADER;
    EpisodeList list = { 0 };
    List place = { 0 };
    Layout title = { 0 }, notes = { 0 };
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
        int open = list_move(&place, list.count, ROW, top, room);
        const bool at_once = open >= 0 && tapped && inside(0, 0, 50, SCREEN_H, start_x, start_y) && !from->queue; // the sign at the left: play or download
        if (left && (place.scroll + 2 * room) / ROW >= list.count) left = load(from, &list);
        Episode *e = list.count ? &list.items[place.at] : NULL;
        if (e && e->id != titled && !from->queue) {
            Run run = { .kind = RUN_TEXT, .bold = 1, .align = ALIGN_LEFT, .size = 1, .color = NO_COLOR, .text = e->title ? e->title : "?" };
            layout_free(&title);
            layout_free(&notes);
            title = layout_make(&(Page){ &run, 1, 1 }, TOP_W - COVER - 48, 20);
            notes = beginning(e->id);
            titled = e->id;
            Feed f = { 0 };
            if (!from->feed && storage_feed(ui.storage, e->feed_id, &f)) snprintf(podcast, sizeof podcast, "%s", f.title ? f.title : f.url);
            feed_clear(&f);
        }
        bool star = down & KEY_X, played = down & KEY_Y, filter = false;
        done = down & KEY_B;
        if (begin()) {
            if (from->queue) draw_queue(&list); else draw_top(from, e, &title, &notes, podcast);
            lower();
            for (int i = place.scroll / ROW; i < list.count && i * ROW - place.scroll < room; i++) draw_row(&list.items[i], top + i * ROW - place.scroll, i == place.at, from->queue);
            if (from->queue) {
                box(0, BAR, LOW_W, SCREEN_H - BAR, t.paper);
                box(0, BAR, LOW_W, 1, t.line);
                done |= quiet_button(5, BAR + 5, 100, 32, W("Back (B)"));
                if (e) {
                    played |= quiet_button(110, BAR + 5, 100, 32, W("Move up (Y)"));
                    star |= quiet_button(215, BAR + 5, 100, 32, W("Remove (X)"));
                }
            } else {
                done |= header(from->title, from->feed ? 104 : 0);
                if (from->feed) filter = button(LOW_W - 106, 6, 100, 32, kinds[kind], t.panel, t.accent);
            }
            end();
        }
        if (e && from->queue && (star || (played && place.at > 0))) {
            if (star) storage_queue_remove(ui.storage, e->id);
            else storage_queue_add(ui.storage, e->id, --place.at);
            open = -1;
            episode_list_free(&list);
            load(from, &list);
            e = NULL;
            awake = 3;
        }
        if (from->queue) star = played = false;
        if (filter) {
            const int picked = choose(W("Which episodes?"), kinds, 5, kind);
            if (picked >= 0) {
                kind = picked;
                here.filter = filters[kind];
                episode_list_free(&list);
                left = load(from, &list);
                place = (List){ 0 };
                titled = 0;
            }
            fresh();
            continue;
        }
        if (e && star && storage_set_favorite(ui.storage, e->id, !e->favorite)) { again(e); awake = 3; }
        if (e && played && storage_set_played(ui.storage, e->id, !e->played)) { again(e); awake = 3; }
        if (open >= 0 && !done) {
            const int64_t id = list.items[open].id;
            if (at_once && !list.items[open].file) {
                if (storage_download_error(ui.storage, id) >= 0) downloads_page(); else downloads_add(id);
            } else if (at_once) { if (playing_id() == id && playing_sounds()) playing_toggle(); else if (playing_start(id)) player_page(); }
            else notes_page(id, false);
            if (from->queue) { episode_list_free(&list); load(from, &list); } else again(&list.items[open]);
            fresh();
        }
    }
    layout_free(&title);
    layout_free(&notes);
    episode_list_free(&list);
    fresh();
}
