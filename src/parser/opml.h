// OPML: the file other podcast apps export their subscriptions to.
#pragma once
#include "../model/model.h"
#include <stdio.h>

typedef void OpmlFeed(void *user, const char *url, const char *title); // title can be NULL
bool opml_read(const char *data, size_t length, OpmlFeed *on_feed, void *user); // false: not an OPML file
bool opml_write(FILE *file, const FeedList *feeds);
