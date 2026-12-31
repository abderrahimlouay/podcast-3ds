#include "feed_parser.h"
#include "dates.h"
#include "xml.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { MAX_TEXT = 512 << 10 }; // longer show notes are cut

struct FeedParser {
    Xml *xml;
    FeedEpisode *on_episode;
    void *user;
    Feed feed;
    Episode episode;
    char *summary;       // of the episode: used when there are no longer notes
    char *text;          // of the innermost element
    size_t length, capacity;
    int channel_depth, item_depth; // 0: not inside one
    bool is_feed, whole, failed;
};

static bool is(const char *a, const char *b) { return !strcmp(a, b); }

static void set_if_empty(char **field, const char *value) { if (!*field) text_set(field, value); }

// ---- Audio ----

static bool sounds_like_audio(const char *type, const char *url)
{
    static const char *const endings[] = { ".mp3", ".m4a", ".aac", ".ogg", ".oga", ".opus", ".wav", ".flac" };
    if (type && !strncasecmp(type, "audio/", 6)) return true;
    if (type && (!strncasecmp(type, "video/", 6) || !strncasecmp(type, "image/", 6) || !strncasecmp(type, "text/", 5))) return false;
    size_t length = strcspn(url, "?#");
    for (size_t i = 0; i < sizeof endings / sizeof *endings; i++) {
        size_t n = strlen(endings[i]);
        if (length > n && !strncasecmp(url + length - n, endings[i], n)) return true;
    }
    return false;
}

static void enclosure(FeedParser *f, const char *url, const char *type, const char *size)
{
    Episode *e = &f->episode;
    if (!url || !*url || e->audio_url || !sounds_like_audio(type, url)) return;
    text_set(&e->audio_url, url);
    text_set(&e->audio_type, type);
    long long bytes = size ? atoll(size) : 0;
    e->audio_size = bytes > 0 ? bytes : 0;
}

// ---- Elements ----

static void start(void *user, const char *name, const XmlAttribute *a, int count)
{
    FeedParser *f = user;
    int depth = xml_depth(f->xml);
    f->length = 0;

    if (!f->channel_depth && (is(name, "channel") || (is(name, "feed") && depth == 1))) {
        f->channel_depth = depth;
        f->is_feed = true;
        return;
    }
    if (!f->channel_depth) return;
    if (!f->item_depth && (is(name, "item") || is(name, "entry"))) { f->item_depth = depth; return; }

    bool in_item = f->item_depth && depth == f->item_depth + 1;
    bool in_channel = !f->item_depth && depth == f->channel_depth + 1;
    if (!in_item && !in_channel) return;

    if (is(name, "itunes:image")) {
        const char *href = xml_get(a, count, "href");
        if (href && *href) text_set(in_item ? &f->episode.image_url : &f->feed.image_url, href);
    } else if (in_item && is(name, "enclosure")) {
        enclosure(f, xml_get(a, count, "url"), xml_get(a, count, "type"), xml_get(a, count, "length"));
    } else if (in_item && is(name, "podcast:chapters")) {
        text_set(&f->episode.chapters_url, xml_get(a, count, "url"));
    } else if (is(name, "link")) { // Atom keeps the address in an attribute
        const char *rel = xml_get(a, count, "rel"), *href = xml_get(a, count, "href");
        if (!href) return;
        if (in_item && rel && is(rel, "enclosure")) enclosure(f, href, xml_get(a, count, "type"), xml_get(a, count, "length"));
        else if (!rel || is(rel, "alternate")) set_if_empty(in_item ? &f->episode.link : &f->feed.link, href);
    }
}

static void add_text(void *user, const char *text, size_t length)
{
    FeedParser *f = user;
    if (!f->channel_depth || f->failed) return;
    if (f->length + length > MAX_TEXT) { // cut between two characters
        length = MAX_TEXT - f->length;
        while (length && ((unsigned char)text[length] & 0xC0) == 0x80) length--;
    }
    if (f->length + length + 1 > f->capacity) {
        size_t capacity = (f->length + length + 1) * 2;
        char *bigger = realloc(f->text, capacity);
        if (!bigger) { f->failed = true; return; }
        f->text = bigger;
        f->capacity = capacity;
    }
    memcpy(f->text + f->length, text, length);
    f->length += length;
}

// The text of the element that ends, without the space around it.
static const char *trimmed(FeedParser *f)
{
    if (!f->length) return "";
    while (f->length && isspace((unsigned char)f->text[f->length - 1])) f->length--;
    f->text[f->length] = 0;
    char *p = f->text;
    while (isspace((unsigned char)*p)) p++;
    return p;
}

static void feed_field(FeedParser *f, const char *name, const char *text)
{
    Feed *feed = &f->feed;
    if (is(name, "title")) set_if_empty(&feed->title, text);
    else if (is(name, "link")) set_if_empty(&feed->link, text);
    else if (is(name, "description") || is(name, "subtitle")) text_set(&feed->description, text);
    else if (is(name, "itunes:summary")) set_if_empty(&feed->description, text);
    else if (is(name, "language")) set_if_empty(&feed->language, text);
    else if (is(name, "itunes:author")) text_set(&feed->author, text);
    else if (is(name, "logo")) set_if_empty(&feed->image_url, text);
    else if (is(name, "itunes:new-feed-url")) text_set(&feed->new_url, text);
}

static void episode_field(FeedParser *f, const char *name, const char *text)
{
    Episode *e = &f->episode;
    if (is(name, "title")) set_if_empty(&e->title, text);
    else if (is(name, "itunes:title")) { if (*text) text_set(&e->title, text); }
    else if (is(name, "guid") || is(name, "id")) set_if_empty(&e->guid, text);
    else if (is(name, "link")) set_if_empty(&e->link, text);
    else if (is(name, "pubDate") || is(name, "published")) { int64_t date = date_parse(text); if (date) e->published = date; }
    else if (is(name, "dc:date") || is(name, "updated")) { if (!e->published) e->published = date_parse(text); } // when nothing better comes
    else if (is(name, "itunes:duration")) e->duration = duration_parse(text);
    else if (is(name, "description") || is(name, "summary") || is(name, "content:encoded") || is(name, "content")) {
        if (!e->notes || strlen(text) > strlen(e->notes)) text_set(&e->notes, text); // the longest one is the full one
    } else if (is(name, "itunes:summary")) set_if_empty(&f->summary, text);
}

static void episode_ends(FeedParser *f)
{
    Episode *e = &f->episode;
    if (e->audio_url) { // a post without audio is not an episode
        set_if_empty(&e->guid, e->audio_url);
        set_if_empty(&e->notes, f->summary);
        f->on_episode(f->user, e);
    }
    episode_clear(e);
    text_set(&f->summary, NULL);
}

static void end(void *user, const char *name)
{
    FeedParser *f = user;
    int depth = xml_depth(f->xml);
    const char *text = trimmed(f);
    if (f->item_depth) {
        if (depth == f->item_depth) { episode_ends(f); f->item_depth = 0; }
        else if (depth == f->item_depth + 1) episode_field(f, name, text);
    } else if (f->channel_depth) {
        const char *parent = xml_open(f->xml, 1);
        if (depth == f->channel_depth) f->channel_depth = 0;
        else if (depth == f->channel_depth + 1) feed_field(f, name, text);
        else if (depth == f->channel_depth + 2 && is(parent, "image") && is(name, "url")) set_if_empty(&f->feed.image_url, text);
        else if (depth == f->channel_depth + 2 && is(parent, "author") && is(name, "name")) set_if_empty(&f->feed.author, text);
    }
    f->length = 0;
}

// ---- Interface ----

FeedParser *feed_parser_new(FeedEpisode *on_episode, void *user)
{
    FeedParser *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    f->on_episode = on_episode;
    f->user = user;
    f->xml = xml_new((XmlHandler){ start, end, add_text }, f);
    if (!f->xml) { free(f); return NULL; }
    return f;
}

bool feed_parser_write(FeedParser *f, const char *data, size_t length)
{
    return !f->failed && xml_write(f->xml, data, length) && !f->failed;
}

bool feed_parser_finish(FeedParser *f)
{
    f->item_depth = f->item_depth ? -1 : 0; // an episode cut in the middle is dropped
    f->whole = xml_finish(f->xml) && !f->failed;
    return f->is_feed && !f->failed;
}

bool feed_parser_whole(const FeedParser *f) { return f->whole; }
Feed *feed_parser_feed(FeedParser *f) { return &f->feed; }

void feed_parser_free(FeedParser *f)
{
    if (!f) return;
    xml_free(f->xml);
    feed_clear(&f->feed);
    episode_clear(&f->episode);
    free(f->summary);
    free(f->text);
    free(f);
}
