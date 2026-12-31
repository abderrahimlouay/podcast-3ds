#include "model.h"
#include <stdlib.h>
#include <string.h>

void text_set(char **field, const char *value)
{
    char *copy = value && *value ? strdup(value) : NULL; // copied first: value may be the old string
    free(*field);
    *field = copy;
}

void feed_clear(Feed *f)
{
    char *owned[] = { f->url, f->new_url, f->title, f->author, f->description, f->link, f->language, f->image_url, f->etag, f->modified };
    for (size_t i = 0; i < sizeof owned / sizeof *owned; i++) free(owned[i]);
    *f = (Feed){ 0 };
}

void episode_clear(Episode *e)
{
    char *owned[] = { e->guid, e->title, e->notes, e->link, e->audio_url, e->audio_type, e->image_url, e->chapters_url, e->file };
    for (size_t i = 0; i < sizeof owned / sizeof *owned; i++) free(owned[i]);
    *e = (Episode){ 0 };
}

void feed_list_free(FeedList *list)
{
    for (int i = 0; i < list->count; i++) feed_clear(&list->items[i]);
    free(list->items);
    *list = (FeedList){ 0 };
}

void episode_list_free(EpisodeList *list)
{
    for (int i = 0; i < list->count; i++) episode_clear(&list->items[i]);
    free(list->items);
    *list = (EpisodeList){ 0 };
}

void chapter_list_free(ChapterList *list)
{
    for (int i = 0; i < list->count; i++) free(list->items[i].title);
    free(list->items);
    *list = (ChapterList){ 0 };
}
