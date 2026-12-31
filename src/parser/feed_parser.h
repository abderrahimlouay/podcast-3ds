// Reads RSS and Atom podcast feeds while they download. Episodes are handed over one by one,
// so a feed with thousands of them never has to fit in memory.
#pragma once
#include "../model/model.h"

typedef struct FeedParser FeedParser;
// The episode is cleared after the call; take a string by setting the field to NULL.
typedef void FeedEpisode(void *user, Episode *episode);

FeedParser *feed_parser_new(FeedEpisode *on_episode, void *user);
bool feed_parser_write(FeedParser *parser, const char *data, size_t length); // false: not a feed that can be read
bool feed_parser_finish(FeedParser *parser); // false: not a feed. A feed cut short gives the episodes that arrived
bool feed_parser_whole(const FeedParser *parser); // after finish: false when it was cut short
Feed *feed_parser_feed(FeedParser *parser);  // what is known of the feed so far; belongs to the parser
void feed_parser_free(FeedParser *parser);
