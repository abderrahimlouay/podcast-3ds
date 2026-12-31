// The chapters of an episode, from the places where publishers put them. Every function leaves an empty list when there are none.
#pragma once
#include "../model/model.h"

typedef size_t ChapterRead(void *file, int64_t at, void *out, size_t size); // fewer than asked at the end
void chapters_from_audio(ChapterRead *read, void *file, int64_t size, ChapterList *list); // ID3 in MP3, "chpl" in MP4, comments in Ogg
void chapters_from_json(const char *data, size_t length, ChapterList *list); // the file of <podcast:chapters>
void chapters_from_text(const char *text, ChapterList *list); // lines with a time at one end, as in many show notes. Plain text
