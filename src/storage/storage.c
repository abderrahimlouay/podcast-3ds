#include "storage.h"
#include <sqlite3.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

struct Storage { sqlite3 *db; };

// Each entry brings the file from version i to i + 1. Never change one that was released: add another.
static const char *const migrations[] = {
    "CREATE TABLE feed (id INTEGER PRIMARY KEY, url TEXT NOT NULL UNIQUE, title TEXT, author TEXT, description TEXT, link TEXT,"
    " language TEXT, image_url TEXT, etag TEXT, modified TEXT, refreshed INTEGER NOT NULL DEFAULT 0);"
    "CREATE TABLE episode (id INTEGER PRIMARY KEY, feed_id INTEGER NOT NULL REFERENCES feed ON DELETE CASCADE, guid TEXT NOT NULL,"
    " title TEXT, notes TEXT, link TEXT, audio_url TEXT NOT NULL, audio_type TEXT, image_url TEXT, chapters_url TEXT,"
    " published INTEGER NOT NULL DEFAULT 0, audio_size INTEGER NOT NULL DEFAULT 0, duration INTEGER NOT NULL DEFAULT 0,"
    " is_new INTEGER NOT NULL DEFAULT 0, played INTEGER NOT NULL DEFAULT 0, favorite INTEGER NOT NULL DEFAULT 0,"
    " position INTEGER NOT NULL DEFAULT 0, last_played INTEGER NOT NULL DEFAULT 0, file TEXT, UNIQUE (feed_id, guid));"
    "CREATE INDEX episode_audio ON episode (feed_id, audio_url);"
    "CREATE INDEX episode_date ON episode (published);"
    "CREATE INDEX episode_feed_date ON episode (feed_id, published);"
    "CREATE INDEX episode_unplayed ON episode (feed_id) WHERE played = 0;"
    "CREATE TABLE queue (episode_id INTEGER PRIMARY KEY REFERENCES episode ON DELETE CASCADE, place INTEGER NOT NULL);"
    "CREATE TABLE setting (name TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;",
    "CREATE TABLE download (episode_id INTEGER PRIMARY KEY REFERENCES episode ON DELETE CASCADE, place INTEGER NOT NULL, error INTEGER NOT NULL DEFAULT 0);",
    "CREATE TABLE heard (day INTEGER NOT NULL, feed_id INTEGER NOT NULL, seconds INTEGER NOT NULL, PRIMARY KEY (day, feed_id)) WITHOUT ROWID;", // feed_id 0: removed ones
};
enum { VERSION = sizeof migrations / sizeof *migrations };

// ---- Statements ----

// Prepares a statement and binds its values: i int, l int64_t, t text. NULL when the database refuses.
static sqlite3_stmt *prepare(Storage *s, const char *sql, const char *types, va_list values)
{
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(s->db, sql, -1, &q, NULL) != SQLITE_OK) return NULL;
    for (int i = 1; *types; types++, i++) {
        int result = *types == 'i' ? sqlite3_bind_int(q, i, va_arg(values, int))
            : *types == 'l' ? sqlite3_bind_int64(q, i, va_arg(values, int64_t))
            : sqlite3_bind_text(q, i, va_arg(values, const char *), -1, SQLITE_TRANSIENT);
        if (result != SQLITE_OK) { sqlite3_finalize(q); return NULL; }
    }
    return q;
}

static sqlite3_stmt *query(Storage *s, const char *sql, const char *types, ...)
{
    va_list values;
    va_start(values, types);
    sqlite3_stmt *q = prepare(s, sql, types, values);
    va_end(values);
    return q;
}

static bool run(Storage *s, const char *sql, const char *types, ...)
{
    va_list values;
    va_start(values, types);
    sqlite3_stmt *q = prepare(s, sql, types, values);
    va_end(values);
    if (!q) return false;
    int result = sqlite3_step(q);
    return sqlite3_finalize(q) == SQLITE_OK && (result == SQLITE_DONE || result == SQLITE_ROW);
}

// The first number of the first row; `missing` when there is no row or an error.
static int64_t number(Storage *s, int64_t missing, const char *sql, const char *types, ...)
{
    va_list values;
    va_start(values, types);
    sqlite3_stmt *q = prepare(s, sql, types, values);
    va_end(values);
    int64_t result = q && sqlite3_step(q) == SQLITE_ROW ? sqlite3_column_int64(q, 0) : missing;
    sqlite3_finalize(q);
    return result;
}

static char *column(sqlite3_stmt *q, int i)
{
    const char *text = (const char *)sqlite3_column_text(q, i);
    return text ? strdup(text) : NULL;
}

// ---- Open and close ----

Storage *storage_open(const char *path)
{
    Storage *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    if (sqlite3_open(path, &s->db) != SQLITE_OK || !run(s, "PRAGMA foreign_keys = ON", "")) goto failed;
    int64_t version = number(s, -1, "PRAGMA user_version", "");
    if (version < 0 || version > VERSION) goto failed; // broken, or written by a later version of the app
    for (; version < VERSION; version++) {
        char set[40];
        sqlite3_snprintf(sizeof set, set, "PRAGMA user_version = %d", (int)version + 1);
        if (!storage_begin(s) || sqlite3_exec(s->db, migrations[version], NULL, NULL, NULL) != SQLITE_OK || !run(s, set, "") || !storage_commit(s))
            goto failed;
    }
    return s;
failed:
    storage_close(s);
    return NULL;
}

void storage_close(Storage *s)
{
    if (!s) return;
    sqlite3_close(s->db);
    free(s);
}

const char *storage_error(const Storage *s) { return sqlite3_errmsg(s->db); }
bool storage_begin(Storage *s) { return run(s, "BEGIN IMMEDIATE", ""); }
void storage_rollback(Storage *s) { if (!sqlite3_get_autocommit(s->db)) run(s, "ROLLBACK", ""); }
bool storage_commit(Storage *s)
{
    if (run(s, "COMMIT", "")) return true;
    storage_rollback(s);
    return false;
}

// ---- Subscriptions ----

int64_t storage_add_feed(Storage *s, const char *url, const char *title)
{
    if (!url || !*url || !run(s, "INSERT INTO feed (url, title) VALUES (?, ?) ON CONFLICT (url) DO NOTHING", "tt", url, title)) return 0;
    return number(s, 0, "SELECT id FROM feed WHERE url = ?", "t", url);
}

bool storage_update_feed(Storage *s, const Feed *f)
{
    return run(s, "UPDATE feed SET title = ifnull(?, title), author = ?, description = ?, link = ?, language = ?, image_url = ?,"
        " etag = ?, modified = ?, refreshed = ? WHERE id = ?", "ttttttttll",
        f->title, f->author, f->description, f->link, f->language, f->image_url, f->etag, f->modified, f->refreshed, f->id);
}

bool storage_move_feed(Storage *s, int64_t feed, const char *url)
{
    return url && *url && run(s, "UPDATE feed SET url = ? WHERE id = ?", "tl", url, feed);
}

bool storage_remove_feed(Storage *s, int64_t feed) // the time they listened to it stays, without a name: its number can be given to another one
{
    return run(s, "INSERT INTO heard (day, feed_id, seconds) SELECT day, 0, seconds FROM heard WHERE feed_id = ?"
            " ON CONFLICT (day, feed_id) DO UPDATE SET seconds = seconds + excluded.seconds", "l", feed)
        && run(s, "DELETE FROM heard WHERE feed_id = ?", "l", feed) && run(s, "DELETE FROM feed WHERE id = ?", "l", feed);
}

#define FEED "SELECT id, url, title, author, description, link, language, image_url, etag, modified, refreshed," \
    " (SELECT count(*) FROM episode WHERE feed_id = feed.id AND played = 0) FROM feed "

static Feed read_feed(sqlite3_stmt *q)
{
    return (Feed){ .id = sqlite3_column_int64(q, 0), .url = column(q, 1), .title = column(q, 2), .author = column(q, 3),
        .description = column(q, 4), .link = column(q, 5), .language = column(q, 6), .image_url = column(q, 7),
        .etag = column(q, 8), .modified = column(q, 9), .refreshed = sqlite3_column_int64(q, 10), .unplayed = sqlite3_column_int(q, 11) };
}

// Room for one more item in a list that grows by doubling.
static void *room(void *items, int count, size_t size)
{
    return count == 0 || (count >= 8 && !(count & (count - 1))) ? realloc(items, size * (size_t)(count ? count * 2 : 8)) : items;
}

bool storage_feeds(Storage *s, FeedList *list)
{
    *list = (FeedList){ 0 };
    sqlite3_stmt *q = query(s, FEED "ORDER BY ifnull(title, url) COLLATE NOCASE, id", "");
    if (!q) return false;
    int result;
    while ((result = sqlite3_step(q)) == SQLITE_ROW) {
        Feed *items = room(list->items, list->count, sizeof *items);
        if (!items) break;
        list->items = items;
        items[list->count++] = read_feed(q);
    }
    sqlite3_finalize(q);
    if (result != SQLITE_DONE) feed_list_free(list);
    return result == SQLITE_DONE;
}

bool storage_feed(Storage *s, int64_t id, Feed *feed)
{
    *feed = (Feed){ 0 };
    sqlite3_stmt *q = query(s, FEED "WHERE id = ?", "l", id);
    bool found = q && sqlite3_step(q) == SQLITE_ROW;
    if (found) *feed = read_feed(q);
    sqlite3_finalize(q);
    return found;
}

// ---- Episodes ----

SaveResult storage_save_episode(Storage *s, const Episode *e)
{
    if (!e->guid || !e->audio_url) return SAVE_FAILED;
    int64_t id = number(s, 0, "SELECT id FROM episode WHERE feed_id = ? AND guid = ?", "lt", e->feed_id, e->guid);
    // Some publishers change every guid when they move. The same audio is then the same episode.
    if (!id) id = number(s, 0, "SELECT id FROM episode WHERE feed_id = ? AND audio_url = ?", "lt", e->feed_id, e->audio_url);
    if (id) // the player's own duration stays when the feed gives none
        return run(s, "UPDATE episode SET guid = ?1, title = ?2, notes = ?3, link = ?4, audio_url = ?5, audio_type = ?6, image_url = ?7, chapters_url = ?8,"
            " published = ?9, audio_size = ?10, duration = CASE WHEN ?11 > 0 THEN ?11 ELSE duration END WHERE id = ?12"
            " AND (guid, title, notes, link, audio_url, audio_type, image_url, chapters_url, published, audio_size, CASE WHEN ?11 > 0 THEN duration ELSE 0 END)"
            " IS NOT (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, max(?11, 0))", // most did not change: spare the SD card
            "ttttttttllil",
            e->guid, e->title, e->notes, e->link, e->audio_url, e->audio_type, e->image_url, e->chapters_url,
            e->published, e->audio_size, e->duration, id) ? SAVE_KNOWN : SAVE_FAILED;
    return run(s, "INSERT INTO episode (feed_id, guid, title, notes, link, audio_url, audio_type, image_url, chapters_url,"
        " published, audio_size, duration, is_new) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", "lttttttttllii",
        e->feed_id, e->guid, e->title, e->notes, e->link, e->audio_url, e->audio_type, e->image_url, e->chapters_url,
        e->published, e->audio_size, e->duration, (int)e->is_new) ? SAVE_ADDED : SAVE_FAILED;
}

#define COLUMNS "e.id, e.feed_id, e.guid, e.title, e.link, e.audio_url, e.audio_type, e.image_url, e.chapters_url, e.published, e.audio_size," \
    " e.duration, e.is_new, e.played, e.favorite, e.position, e.last_played, e.file"

static Episode read_episode(sqlite3_stmt *q)
{
    return (Episode){ .id = sqlite3_column_int64(q, 0), .feed_id = sqlite3_column_int64(q, 1), .guid = column(q, 2), .title = column(q, 3),
        .link = column(q, 4), .audio_url = column(q, 5), .audio_type = column(q, 6), .image_url = column(q, 7), .chapters_url = column(q, 8),
        .published = sqlite3_column_int64(q, 9), .audio_size = sqlite3_column_int64(q, 10), .duration = sqlite3_column_int(q, 11),
        .is_new = sqlite3_column_int(q, 12), .played = sqlite3_column_int(q, 13), .favorite = sqlite3_column_int(q, 14),
        .position = sqlite3_column_int(q, 15), .last_played = sqlite3_column_int64(q, 16), .file = column(q, 17) };
}

static bool read_episodes(sqlite3_stmt *q, EpisodeList *list)
{
    *list = (EpisodeList){ 0 };
    if (!q) return false;
    int result;
    while ((result = sqlite3_step(q)) == SQLITE_ROW) {
        Episode *items = room(list->items, list->count, sizeof *items);
        if (!items) break;
        list->items = items;
        items[list->count++] = read_episode(q);
    }
    sqlite3_finalize(q);
    if (result != SQLITE_DONE) episode_list_free(list);
    return result == SQLITE_DONE;
}

bool storage_episodes(Storage *s, int64_t feed, EpisodeFilter filter, int limit, int offset, EpisodeList *list)
{
    static const char *const conditions[] = {
        [EPISODES_ALL] = "1", [EPISODES_NEW] = "e.is_new", [EPISODES_UNPLAYED] = "e.played = 0",
        [EPISODES_STARTED] = "e.position > 0 AND e.played = 0", [EPISODES_FAVORITE] = "e.favorite",
        [EPISODES_DOWNLOADED] = "e.file IS NOT NULL", [EPISODES_HISTORY] = "e.last_played > 0" };
    char sql[600];
    sqlite3_snprintf(sizeof sql, sql, "SELECT " COLUMNS " FROM episode e WHERE %s%s ORDER BY %s DESC, e.id LIMIT ?2 OFFSET ?3",
        feed ? "e.feed_id = ?1 AND " : "?1 = 0 AND ", conditions[filter], filter == EPISODES_HISTORY ? "e.last_played" : "e.published");
    return read_episodes(query(s, sql, "lii", feed, limit, offset), list);
}

bool storage_search(Storage *s, const char *words, int limit, EpisodeList *list)
{
    return read_episodes(query(s, "SELECT " COLUMNS " FROM episode e WHERE instr(lower(e.title), lower(?)) > 0"
        " ORDER BY e.published DESC, e.id LIMIT ?", "ti", words, limit), list);
}

bool storage_episode(Storage *s, int64_t id, Episode *e)
{
    *e = (Episode){ 0 };
    sqlite3_stmt *q = query(s, "SELECT " COLUMNS ", e.notes FROM episode e WHERE e.id = ?", "l", id);
    bool found = q && sqlite3_step(q) == SQLITE_ROW;
    if (found) { *e = read_episode(q); e->notes = column(q, 18); }
    sqlite3_finalize(q);
    return found;
}

bool storage_set_position(Storage *s, int64_t id, int seconds, int64_t now)
{
    return run(s, "UPDATE episode SET position = ?, last_played = ?, is_new = 0 WHERE id = ?", "ill", seconds, now, id);
}
bool storage_set_duration(Storage *s, int64_t id, int seconds) { return run(s, "UPDATE episode SET duration = ? WHERE id = ?", "il", seconds, id); }
bool storage_set_played(Storage *s, int64_t id, bool played)
{
    return run(s, "UPDATE episode SET played = ?, position = 0, is_new = 0 WHERE id = ?", "il", (int)played, id);
}
bool storage_set_favorite(Storage *s, int64_t id, bool favorite) { return run(s, "UPDATE episode SET favorite = ? WHERE id = ?", "il", (int)favorite, id); }
bool storage_set_file(Storage *s, int64_t id, const char *file) { return run(s, "UPDATE episode SET file = ? WHERE id = ?", "tl", file, id); }
bool storage_clear_new(Storage *s, int64_t feed) { return run(s, "UPDATE episode SET is_new = 0 WHERE is_new AND (?1 = 0 OR feed_id = ?1)", "l", feed); }

// ---- Queue ----

bool storage_queue(Storage *s, EpisodeList *list)
{
    return read_episodes(query(s, "SELECT " COLUMNS " FROM queue q JOIN episode e ON e.id = q.episode_id ORDER BY q.place", ""), list);
}

bool storage_queue_remove(Storage *s, int64_t episode) { return run(s, "DELETE FROM queue WHERE episode_id = ?", "l", episode); }

// Places need not follow each other: only their order counts.
bool storage_queue_add(Storage *s, int64_t episode, int place)
{
    if (!run(s, "SAVEPOINT queue_add", "")) return false;
    bool ok = storage_queue_remove(s, episode);
    int64_t at = place < 0 ? -1 : number(s, -1, "SELECT place FROM queue ORDER BY place LIMIT 1 OFFSET ?", "i", place);
    if (at < 0) at = number(s, 0, "SELECT ifnull(max(place), -1) + 1 FROM queue", ""); // at the end
    else ok = ok && run(s, "UPDATE queue SET place = place + 1 WHERE place >= ?", "l", at);
    ok = ok && run(s, "INSERT INTO queue (episode_id, place) VALUES (?, ?)", "ll", episode, at);
    if (!ok) run(s, "ROLLBACK TO queue_add", "");
    return run(s, "RELEASE queue_add", "") && ok;
}

// ---- Downloads ----

bool storage_downloads(Storage *s, EpisodeList *list)
{
    return read_episodes(query(s, "SELECT " COLUMNS " FROM download d JOIN episode e ON e.id = d.episode_id ORDER BY d.place", ""), list);
}
bool storage_download_add(Storage *s, int64_t id)
{
    return run(s, "INSERT INTO download (episode_id, place) VALUES (?, (SELECT ifnull(max(place), 0) + 1 FROM download))"
        " ON CONFLICT (episode_id) DO UPDATE SET error = 0", "l", id);
}
bool storage_download_remove(Storage *s, int64_t id) { return run(s, "DELETE FROM download WHERE episode_id = ?", "l", id); }
bool storage_download_failed(Storage *s, int64_t id, int error) { return run(s, "UPDATE download SET error = ? WHERE episode_id = ?", "il", error, id); }
int64_t storage_download_next(Storage *s) { return number(s, 0, "SELECT episode_id FROM download WHERE error = 0 ORDER BY place LIMIT 1", ""); }
int storage_download_error(Storage *s, int64_t id) { return (int)number(s, -1, "SELECT error FROM download WHERE episode_id = ?", "l", id); }

// ---- Statistics ----

bool storage_add_heard(Storage *s, int64_t feed, int day, int seconds)
{
    return run(s, "INSERT INTO heard (day, feed_id, seconds) VALUES (?, ?, ?) ON CONFLICT (day, feed_id) DO UPDATE SET seconds = seconds + excluded.seconds", "ili", day, feed, seconds);
}
int64_t storage_heard(Storage *s, int from, int to) { return number(s, 0, "SELECT ifnull(sum(seconds), 0) FROM heard WHERE day BETWEEN ? AND ?", "ii", from, to); }
int storage_played_count(Storage *s) { return (int)number(s, 0, "SELECT count(*) FROM episode WHERE played = 1 AND last_played > 0", ""); }
bool storage_heard_feeds(Storage *s, HeardList *list)
{
    *list = (HeardList){ 0 };
    sqlite3_stmt *q = query(s, "SELECT feed_id, sum(seconds) AS n, (SELECT ifnull(title, url) FROM feed WHERE id = feed_id) FROM heard GROUP BY feed_id ORDER BY n DESC", "");
    if (!q) return false;
    int result;
    while ((result = sqlite3_step(q)) == SQLITE_ROW) {
        Heard *items = room(list->items, list->count, sizeof *items);
        if (!items) break;
        list->items = items;
        items[list->count++] = (Heard){ sqlite3_column_int64(q, 0), sqlite3_column_int64(q, 1), column(q, 2) };
    }
    sqlite3_finalize(q);
    if (result != SQLITE_DONE) heard_list_free(list);
    return result == SQLITE_DONE;
}
void heard_list_free(HeardList *list)
{
    for (int i = 0; i < list->count; i++) free(list->items[i].title);
    free(list->items);
    *list = (HeardList){ 0 };
}

// ---- Settings ----

char *storage_setting(Storage *s, const char *name)
{
    sqlite3_stmt *q = query(s, "SELECT value FROM setting WHERE name = ?", "t", name);
    char *value = q && sqlite3_step(q) == SQLITE_ROW ? column(q, 0) : NULL;
    sqlite3_finalize(q);
    return value;
}

bool storage_set_setting(Storage *s, const char *name, const char *value)
{
    return run(s, "INSERT INTO setting (name, value) VALUES (?, ?) ON CONFLICT (name) DO UPDATE SET value = excluded.value", "tt", name, value);
}
