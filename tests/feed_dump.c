// Prints what the parser reads from a feed, one JSON-like line for each episode. For check_feeds.py.
#include "../src/parser/feed_parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void field(const char *name, const char *value)
{
    printf("%s=", name);
    for (; value && *value; value++) if (*value == '\\') printf("\\\\"); else if (*value == '\n') printf("\\n"); else if (*value == '\t') printf("\\t"); else putchar(*value);
    putchar('\t');
}
static void episode(void *user, Episode *e)
{
    ++*(int *)user;
    printf("E\t");
    field("guid", e->guid); field("title", e->title); field("audio", e->audio_url); field("type", e->audio_type); field("notes", e->notes);
    printf("published=%lld\tduration=%d\tsize=%lld\n", (long long)e->published, e->duration, (long long)e->audio_size);
}

int main(int argc, char **argv)
{
    static char block[16384];
    int count = 0;
    size_t n;
    FILE *file = argc > 1 ? fopen(argv[1], "rb") : stdin;
    FeedParser *p = feed_parser_new(episode, &count);
    bool ok = file && p;
    while (ok && (n = fread(block, 1, sizeof block, file))) ok = feed_parser_write(p, block, n);
    ok = ok && feed_parser_finish(p);
    Feed *f = feed_parser_feed(p);
    printf("F\t");
    field("title", f->title); field("author", f->author); field("image", f->image_url); field("language", f->language);
    printf("whole=%d\n", feed_parser_whole(p));
    feed_parser_free(p);
    if (file && file != stdin) fclose(file);
    return ok ? 0 : 1;
}
