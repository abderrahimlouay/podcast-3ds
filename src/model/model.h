// The things the app is about. Plain data: every other module may use it, and it uses none of them.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Strings are UTF-8, belong to the struct, and are NULL when unknown. Times are Unix seconds, 0 when unknown.

typedef struct {
    int64_t id;          // 0 until it is stored
    char *url;           // where the feed is read from
    char *new_url;       // the feed says it moved here
    char *title, *author, *description, *link, *language;
    char *image_url;
    char *etag, *modified; // from the last answer of the server, to ask "anything new?"
    int64_t refreshed;   // last successful refresh
    int unplayed;        // counted when read from storage
} Feed;

typedef struct {
    int64_t id, feed_id;
    char *guid;          // the publisher's name for it; the audio address when there is none
    char *title;
    char *notes;         // show notes, HTML
    char *link;
    char *audio_url, *audio_type;
    char *image_url;     // NULL: use the feed's
    char *chapters_url;
    int64_t published;
    int64_t audio_size;  // bytes, 0 when unknown
    int duration;        // seconds, 0 when unknown

    // What the listener did with it. A refresh never changes these.
    bool is_new, played, favorite;
    int position;        // seconds
    int64_t last_played;
    char *file;          // the downloaded audio, NULL when not downloaded
} Episode;

void feed_clear(Feed *feed);          // frees the strings and zeroes the struct
void episode_clear(Episode *episode);

typedef struct { Feed *items; int count; } FeedList;
typedef struct { Episode *items; int count; } EpisodeList;
void feed_list_free(FeedList *list);
void episode_list_free(EpisodeList *list);

typedef struct { int start; char *title; } Chapter; // start: seconds
typedef struct { Chapter *items; int count; } ChapterList; // the earliest first
void chapter_list_free(ChapterList *list);

void text_set(char **field, const char *value); // replaces a string by a copy; "" and NULL become NULL
