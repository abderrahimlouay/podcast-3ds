// The library: everything that is kept between two runs, in one SQLite file.
// Functions that return bool give false when the database refuses; storage_error() says why.
#pragma once
#include "../model/model.h"

typedef struct Storage Storage;
Storage *storage_open(const char *path); // creates or updates the file; NULL when it cannot be used
void storage_close(Storage *storage);
const char *storage_error(const Storage *storage);

// Many changes at once: one write to the SD card instead of hundreds.
bool storage_begin(Storage *storage);
bool storage_commit(Storage *storage);
void storage_rollback(Storage *storage);

// ---- Subscriptions ----
int64_t storage_add_feed(Storage *storage, const char *url, const char *title); // its id, also when it was there already. 0: failed
bool storage_update_feed(Storage *storage, const Feed *feed); // by id: what a refresh learned. Keeps the address
bool storage_move_feed(Storage *storage, int64_t feed, const char *url); // false also when another subscription has this address
bool storage_remove_feed(Storage *storage, int64_t feed); // with its episodes. Delete downloaded files before
bool storage_feeds(Storage *storage, FeedList *list);     // by title
bool storage_feed(Storage *storage, int64_t id, Feed *feed);

// ---- Episodes ----
typedef enum { SAVE_FAILED, SAVE_ADDED, SAVE_KNOWN } SaveResult;
// Adds an episode from a refresh, or updates the texts of the one already there. `is_new` counts only when it is added.
SaveResult storage_save_episode(Storage *storage, const Episode *episode);

typedef enum {
    EPISODES_ALL, EPISODES_NEW, EPISODES_UNPLAYED, EPISODES_STARTED, EPISODES_FAVORITE, EPISODES_DOWNLOADED,
    EPISODES_HISTORY, // last played first; every other list is newest first
} EpisodeFilter;
// feed 0: of every subscription. The show notes are left out of lists, because they are long.
bool storage_episodes(Storage *storage, int64_t feed, EpisodeFilter filter, int limit, int offset, EpisodeList *list);
bool storage_search(Storage *storage, const char *words, int limit, EpisodeList *list); // in the titles
bool storage_episode(Storage *storage, int64_t id, Episode *episode); // with the show notes

bool storage_set_position(Storage *storage, int64_t episode, int seconds, int64_t now); // also puts it in the history
bool storage_set_duration(Storage *storage, int64_t episode, int seconds); // the player knows better than the feed
bool storage_set_played(Storage *storage, int64_t episode, bool played);   // starts from the beginning next time, and leaves "new"
bool storage_set_favorite(Storage *storage, int64_t episode, bool favorite);
bool storage_set_file(Storage *storage, int64_t episode, const char *file); // NULL: not downloaded any more
bool storage_clear_new(Storage *storage, int64_t feed); // 0: all of them

// ---- Queue ----
enum { QUEUE_NEXT = 0, QUEUE_LAST = -1 };
bool storage_queue(Storage *storage, EpisodeList *list);
bool storage_queue_add(Storage *storage, int64_t episode, int place); // moves it when it is there already
bool storage_queue_remove(Storage *storage, int64_t episode);

// ---- Downloads that wait, in their order ----
bool storage_downloads(Storage *storage, EpisodeList *list);
bool storage_download_add(Storage *storage, int64_t episode); // at the end. When it is there already: tries it again
bool storage_download_remove(Storage *storage, int64_t episode);
bool storage_download_failed(Storage *storage, int64_t episode, int error); // not 0; it is not tried again by itself
int64_t storage_download_next(Storage *storage); // the first without an error; 0: none
int storage_download_error(Storage *storage, int64_t episode); // 0: it waits. -1: not in the list

// ---- Statistics: how long they really listened, by day (days since 1970) and subscription ----
typedef struct { int64_t feed, seconds; char *title; } Heard; // feed 0: subscriptions that were removed; title NULL
typedef struct { Heard *items; int count; } HeardList;
bool storage_add_heard(Storage *storage, int64_t feed, int day, int seconds);
int64_t storage_heard(Storage *storage, int from_day, int to_day); // seconds
bool storage_heard_feeds(Storage *storage, HeardList *list); // the most first
void heard_list_free(HeardList *list);
int storage_played_count(Storage *storage); // episodes

// ---- Settings ----
char *storage_setting(Storage *storage, const char *name); // the caller frees it; NULL when never set
bool storage_set_setting(Storage *storage, const char *name, const char *value);
