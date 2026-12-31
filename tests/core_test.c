// Tests of the modules that need no console. Prints what is wrong and how many checks ran.
#include "../src/parser/dates.h"
#include "../src/parser/feed_parser.h"
#include "../src/parser/chapters.h"
#include "../src/parser/json.h"
#include "../src/parser/opml.h"
#include "../src/storage/storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int checks, wrong;
#define CHECK(condition) do { checks++; if (!(condition)) { wrong++; printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
static bool same(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }

// ---- Feeds ----

static const char rss[] =
    "\xEF\xBB\xBF<?xml version='1.0' encoding=\"UTF-8\"?>\n<!-- a <comment> -->\n<!DOCTYPE rss [ <!ENTITY x \"y>\"> ]>\n"
    "<rss version=\"2.0\" xmlns:itunes=\"x\"><channel>\n<title>Caf&#xE9; &amp; Science</title><link>https://example.org/</link>"
    "<atom:link href=\"https://example.org/feed\" rel=\"self\"/>"
    "<image><url>https://example.org/small.png</url><title>Not the title</title></image><itunes:image href=\"https://example.org/big.jpg?a=1&amp;b=2\"/>"
    "<itunes:author>Ali</itunes:author><language>fr</language><description><![CDATA[About <b>things</b>]]></description>"
    "<item><title>  \xD8\xA7\xD9\x84\xD8\xAD\xD9\x84\xD9\x82\xD8\xA9 1\n</title><guid isPermaLink='false'>one</guid><pubDate>Wed, 02 Oct 2024 15:00:00 +0200</pubDate>"
    "<itunes:duration>1:02:03</itunes:duration><description>short</description><content:encoded><![CDATA[<p>Long &amp; full ]] > notes</p>]]></content:encoded>"
    "<enclosure url=\"https://example.org/1.mp3?x=1&amp;y=2\" length=\"12345678\" type=\"audio/mpeg\"/><podcast:chapters url='https://example.org/1.json' type='application/json'/></item>"
    "<item><title>Only text</title><guid>two</guid></item>"
    "<item><title>Video</title><enclosure url='https://example.org/v.mp4' type='video/mp4'/></item>"
    "<item><title>No guid &nbsp;&unknown; & done</title><itunes:summary>From itunes</itunes:summary><enclosure url='https://example.org/3.M4A' type=''/></item>"
    "</channel></rss>\n";

static const char atom[] =
    "<feed xmlns='http://www.w3.org/2005/Atom'><title>Atom cast</title><author><name>Sara</name></author><logo>https://example.org/l.png</logo>"
    "<link rel='self' href='https://example.org/atom'/><link href='https://example.org/site'/>"
    "<entry><id>urn:1</id><title type='html'>First</title><updated>2024-10-03T00:00:00Z</updated><published>2024-10-02T13:00:00.250Z</published>"
    "<link href='https://example.org/post'/><link rel='enclosure' type='audio/ogg' length='99' href='https://example.org/a.ogg'/><summary>Notes</summary></entry></feed>";

typedef struct { Episode items[8]; int count; } Collected;
static void collect(void *user, Episode *e)
{
    Collected *c = user;
    if (c->count < 8) { c->items[c->count++] = *e; *e = (Episode){ 0 }; }
}
static void collected_free(Collected *c) { while (c->count) episode_clear(&c->items[--c->count]); }

static void check_rss(const Collected *c, const Feed *f)
{
    CHECK(same(f->title, "Caf\xC3\xA9 & Science"));
    CHECK(same(f->link, "https://example.org/"));
    CHECK(same(f->image_url, "https://example.org/big.jpg?a=1&b=2"));
    CHECK(same(f->author, "Ali") && same(f->language, "fr") && same(f->description, "About <b>things</b>"));
    CHECK(c->count == 2);
    if (c->count != 2) return;
    const Episode *a = &c->items[0], *b = &c->items[1];
    CHECK(same(a->title, "\xD8\xA7\xD9\x84\xD8\xAD\xD9\x84\xD9\x82\xD8\xA9 1") && same(a->guid, "one"));
    CHECK(a->published == 1727874000 && a->duration == 3723 && a->audio_size == 12345678);
    CHECK(same(a->audio_url, "https://example.org/1.mp3?x=1&y=2") && same(a->audio_type, "audio/mpeg"));
    CHECK(same(a->notes, "<p>Long &amp; full ]] > notes</p>") && same(a->chapters_url, "https://example.org/1.json"));
    CHECK(same(b->guid, "https://example.org/3.M4A") && same(b->audio_url, b->guid) && same(b->notes, "From itunes"));
    CHECK(same(b->title, "No guid \xC2\xA0&unknown; & done") && b->published == 0);
}

static void test_feeds(void)
{
    size_t length = sizeof rss - 1;
    for (size_t step = 1; step <= length; step += step < 40 ? 1 : 97) { // however the network cuts it
        Collected c = { 0 };
        FeedParser *p = feed_parser_new(collect, &c);
        bool ok = true;
        for (size_t at = 0; at < length; at += step) ok = ok && feed_parser_write(p, rss + at, length - at < step ? length - at : step);
        CHECK(ok && feed_parser_finish(p) && feed_parser_whole(p));
        check_rss(&c, feed_parser_feed(p));
        collected_free(&c);
        feed_parser_free(p);
    }
    for (size_t cut = 0; cut < length; cut++) { // the connection breaks
        Collected c = { 0 };
        FeedParser *p = feed_parser_new(collect, &c);
        bool ok = feed_parser_write(p, rss, cut) && feed_parser_finish(p);
        bool has_first = cut >= (size_t)(strstr(rss, "<item><title>Only") - rss);
        CHECK(!feed_parser_whole(p) || cut >= length - 1);
        CHECK(!has_first || (ok && c.count >= 1 && same(c.items[0].guid, "one")));
        CHECK(has_first || c.count == 0);
        collected_free(&c);
        feed_parser_free(p);
    }

    Collected c = { 0 };
    FeedParser *p = feed_parser_new(collect, &c);
    CHECK(feed_parser_write(p, atom, sizeof atom - 1) && feed_parser_finish(p));
    Feed *f = feed_parser_feed(p);
    CHECK(same(f->title, "Atom cast") && same(f->author, "Sara") && same(f->link, "https://example.org/site") && same(f->image_url, "https://example.org/l.png"));
    CHECK(c.count == 1 && same(c.items[0].guid, "urn:1") && c.items[0].published == 1727874000 && c.items[0].audio_size == 99);
    CHECK(c.count == 1 && same(c.items[0].audio_url, "https://example.org/a.ogg") && same(c.items[0].link, "https://example.org/post") && same(c.items[0].notes, "Notes"));
    collected_free(&c);
    feed_parser_free(p);

    static const char latin[] = "<?xml version='1.0' encoding='ISO-8859-1'?><rss><channel><title>\xE9t\xE9 \x92</title></channel></rss>";
    static const char broken[] = "<rss><channel><title>bad \xFF\xC3 end</title><description>a\r\nb\rc&#13;</description><item><title>a<b>c</title><enclosure url='x.mp3'></item></channel></rss>";
    static const char html[] = "<!DOCTYPE html><html><body><p>Not found</p></body></html>";
    p = feed_parser_new(collect, &c);
    CHECK(feed_parser_write(p, latin, sizeof latin - 1) && feed_parser_finish(p) && same(feed_parser_feed(p)->title, "\xC3\xA9t\xC3\xA9 \xE2\x80\x99"));
    feed_parser_free(p);
    p = feed_parser_new(collect, &c);
    CHECK(feed_parser_write(p, broken, sizeof broken - 1) && feed_parser_finish(p) && same(feed_parser_feed(p)->title, "bad \xEF\xBF\xBD\xEF\xBF\xBD end") && c.count == 1);
    CHECK(same(feed_parser_feed(p)->description, "a\nb\nc"));
    collected_free(&c);
    feed_parser_free(p);
    p = feed_parser_new(collect, &c);
    feed_parser_write(p, html, sizeof html - 1);
    CHECK(!feed_parser_finish(p) && c.count == 0);
    feed_parser_free(p);

    srand(1);
    for (int round = 0; round < 20000; round++) { // damaged in random places: must not crash
        char copy[sizeof rss];
        memcpy(copy, rss, sizeof rss);
        for (int i = rand() % 8; i >= 0; i--) copy[(size_t)rand() % length] = "<>&;\"'/=![]- \xC3\0a"[rand() % 17];
        p = feed_parser_new(collect, &c);
        size_t half = (size_t)rand() % length;
        if (feed_parser_write(p, copy, half)) feed_parser_write(p, copy + half, length - half);
        feed_parser_finish(p);
        collected_free(&c);
        feed_parser_free(p);
    }
    checks++;
}

static void test_dates(void)
{
    static const struct { const char *text; int64_t time; } dates[] = {
        { "Wed, 02 Oct 2024 15:00:00 +0200", 1727874000 }, { "2 Oct 2024 13:00 GMT", 1727874000 }, { "Wed, 02 Oct 2024 09:00:00 EDT", 1727874000 },
        { "Wednesday, 02 October 2024 13:00:00 Z", 1727874000 }, { "02 Oct 24 13:00:00 UT", 1727874000 }, { "2024-10-02T13:00:00Z", 1727874000 },
        { "2024-10-02T18:30:00.123+05:30", 1727874000 }, { "2024-10-02 13:00:00", 1727874000 }, { "2024-10-02", 1727827200 },
        { "Thu, 29 Feb 2024 00:00:00 GMT", 1709164800 }, { "Thu, 01 Jan 1970 00:00:01 GMT", 1 }, { "Sun, 31 Dec 2045 23:59:59 GMT", 2398377599 },
        { "", 0 }, { "yesterday", 0 }, { "32 Foo 2024", 0 }, { "2024-13-01", 0 }, { NULL, 0 } };
    for (size_t i = 0; i < sizeof dates / sizeof *dates; i++) {
        checks++;
        if (date_parse(dates[i].text) != dates[i].time) { wrong++; printf("date '%s': %lld\n", dates[i].text, (long long)date_parse(dates[i].text)); }
    }
    CHECK(duration_parse("3723") == 3723 && duration_parse("62:03") == 3723 && duration_parse("01:02:03") == 3723 && duration_parse(" 90.5 ") == 90);
    CHECK(duration_parse("") == 0 && duration_parse("1 hour") == 1 && duration_parse("abc") == 0 && duration_parse("99999999999999") == 0 && duration_parse(NULL) == 0);
}

// ---- Storage ----

static Episode make(int64_t feed, const char *guid, const char *audio, const char *title, int64_t published)
{
    return (Episode){ .feed_id = feed, .guid = (char *)guid, .audio_url = (char *)audio, .title = (char *)title, .notes = "<p>n</p>", .published = published, .is_new = true };
}
static int count(Storage *s, int64_t feed, EpisodeFilter filter)
{
    EpisodeList list;
    CHECK(storage_episodes(s, feed, filter, 1000, 0, &list));
    int n = list.count;
    episode_list_free(&list);
    return n;
}
static bool queue_is(Storage *s, const char *titles) // "abc": the titles in order, one letter each
{
    EpisodeList list;
    if (!storage_queue(s, &list)) return false;
    bool ok = list.count == (int)strlen(titles);
    for (int i = 0; ok && i < list.count; i++) ok = list.items[i].title[0] == titles[i];
    episode_list_free(&list);
    return ok;
}
static void add_from_opml(void *user, const char *url, const char *title) { storage_add_feed(user, url, title); }

static void test_storage(const char *path)
{
    unlink(path);
    Storage *s = storage_open(path);
    CHECK(s);
    if (!s) return;
    int64_t one = storage_add_feed(s, "https://example.org/1", "Zebra"), two = storage_add_feed(s, "https://example.org/2", NULL);
    CHECK(one && two && one != two && storage_add_feed(s, "https://example.org/1", "Other") == one && storage_add_feed(s, "", NULL) == 0);

    Feed learned = { .id = two, .title = "apple", .author = "A", .etag = "\"e\"", .refreshed = 5 }, feed;
    CHECK(storage_update_feed(s, &learned) && storage_feed(s, two, &feed));
    CHECK(same(feed.title, "apple") && same(feed.url, "https://example.org/2") && same(feed.etag, "\"e\"") && feed.refreshed == 5);
    feed_clear(&feed);
    learned.title = NULL;
    CHECK(storage_update_feed(s, &learned) && storage_feed(s, two, &feed) && same(feed.title, "apple")); // a feed without a title keeps the old one
    feed_clear(&feed);
    CHECK(!storage_move_feed(s, two, "https://example.org/1") && storage_move_feed(s, two, "https://example.org/3"));

    Episode a = make(one, "a", "u/a", "a", 100), b = make(one, "b", "u/b", "b", 300), c = make(two, "a", "u/a", "c", 200);
    CHECK(storage_save_episode(s, &a) == SAVE_ADDED && storage_save_episode(s, &b) == SAVE_ADDED && storage_save_episode(s, &c) == SAVE_ADDED);
    EpisodeList list;
    CHECK(storage_episodes(s, 0, EPISODES_ALL, 10, 0, &list) && list.count == 3);
    CHECK(same(list.items[0].title, "b") && same(list.items[1].title, "c") && same(list.items[2].title, "a") && list.items[0].notes == NULL);
    int64_t ia = list.items[2].id, ib = list.items[0].id, ic = list.items[1].id;
    episode_list_free(&list);
    CHECK(storage_episodes(s, 0, EPISODES_ALL, 1, 1, &list) && list.count == 1 && list.items[0].id == ic);
    episode_list_free(&list);

    // What the listener did stays after a refresh, also when the publisher changes the guid.
    CHECK(storage_set_position(s, ia, 42, 1000) && storage_set_favorite(s, ia, true) && storage_set_file(s, ia, "a.mp3") && storage_set_duration(s, ia, 60));
    Episode again = make(one, "a-moved", "u/a", "a better title", 150);
    CHECK(storage_save_episode(s, &again) == SAVE_KNOWN);
    Episode e;
    CHECK(storage_episode(s, ia, &e) && same(e.title, "a better title") && same(e.guid, "a-moved") && same(e.notes, "<p>n</p>") && e.published == 150);
    CHECK(e.position == 42 && e.favorite && !e.is_new && e.last_played == 1000 && same(e.file, "a.mp3") && e.duration == 60);
    episode_clear(&e);
    CHECK(count(s, one, EPISODES_ALL) == 2 && count(s, 0, EPISODES_NEW) == 2 && count(s, 0, EPISODES_STARTED) == 1);
    CHECK(count(s, 0, EPISODES_FAVORITE) == 1 && count(s, 0, EPISODES_DOWNLOADED) == 1 && count(s, 0, EPISODES_HISTORY) == 1 && count(s, two, EPISODES_HISTORY) == 0);
    CHECK(storage_set_played(s, ib, true) && count(s, 0, EPISODES_UNPLAYED) == 2 && count(s, 0, EPISODES_NEW) == 1);
    CHECK(storage_clear_new(s, one) && count(s, 0, EPISODES_NEW) == 1 && storage_clear_new(s, 0) && count(s, 0, EPISODES_NEW) == 0);
    CHECK(storage_search(s, "BETTER", 10, &list) && list.count == 1 && list.items[0].id == ia);
    episode_list_free(&list);
    CHECK(storage_search(s, "100%", 10, &list) && list.count == 0);
    episode_list_free(&list);

    FeedList feeds;
    CHECK(storage_feeds(s, &feeds) && feeds.count == 2 && same(feeds.items[0].title, "apple") && feeds.items[1].unplayed == 1);

    CHECK(storage_queue_add(s, ib, QUEUE_LAST) && storage_queue_add(s, ic, QUEUE_LAST) && queue_is(s, "bc"));
    CHECK(storage_queue_add(s, ia, QUEUE_NEXT) && queue_is(s, "abc") && storage_queue_add(s, ia, 1) && queue_is(s, "bac"));
    CHECK(storage_queue_add(s, ib, QUEUE_LAST) && queue_is(s, "acb") && storage_queue_add(s, ib, 99) && queue_is(s, "acb"));
    CHECK(storage_download_next(s) == 0 && storage_download_error(s, ia) == -1);
    CHECK(storage_download_add(s, ib) && storage_download_add(s, ia) && storage_download_next(s) == ib && storage_download_error(s, ib) == 0);
    CHECK(storage_download_failed(s, ib, 7) && storage_download_next(s) == ia && storage_download_error(s, ib) == 7);
    CHECK(storage_download_add(s, ib) && storage_download_next(s) == ib && !storage_download_add(s, 9999));
    EpisodeList waiting;
    CHECK(storage_downloads(s, &waiting) && waiting.count == 2 && waiting.items[0].id == ib);
    episode_list_free(&waiting);
    CHECK(storage_download_remove(s, ib) && storage_download_next(s) == ia);
    CHECK(storage_queue_remove(s, ic) && queue_is(s, "ab") && !storage_queue_add(s, 9999, 0) && queue_is(s, "ab"));

    CHECK(storage_begin(s) && storage_remove_feed(s, one));
    storage_rollback(s);
    CHECK(count(s, one, EPISODES_ALL) == 2 && queue_is(s, "ab"));

    // How long they listened
    HeardList heard;
    CHECK(storage_add_heard(s, one, 100, 60) && storage_add_heard(s, one, 100, 30) && storage_add_heard(s, two, 101, 500));
    CHECK(storage_heard(s, 100, 100) == 90 && storage_heard(s, 0, 200) == 590 && storage_heard(s, 102, 200) == 0);
    CHECK(storage_heard_feeds(s, &heard) && heard.count == 2 && heard.items[0].feed == two && heard.items[1].seconds == 90 && heard.items[1].title);
    heard_list_free(&heard);

    // Settings and everything else are there after closing.
    CHECK(storage_set_setting(s, "speed", "1.0") && storage_set_setting(s, "speed", "1.5"));
    storage_close(s);
    s = storage_open(path);
    char *speed = s ? storage_setting(s, "speed") : NULL, *missing = s ? storage_setting(s, "nothing") : NULL;
    CHECK(s && same(speed, "1.5") && !missing && queue_is(s, "ab"));
    free(speed);
    CHECK(storage_remove_feed(s, one) && queue_is(s, "") && count(s, 0, EPISODES_ALL) == 1);
    CHECK(storage_heard(s, 100, 100) == 90 && storage_heard_feeds(s, &heard) && heard.count == 2 && heard.items[1].feed == 0 && !heard.items[1].title);
    heard_list_free(&heard);

    // OPML there and back
    text_set(&feeds.items[0].title, "Q&A \"<\xD8\xA8>\"");
    FILE *file = tmpfile();
    CHECK(file && opml_write(file, &feeds));
    static char data[4096];
    rewind(file);
    size_t length = fread(data, 1, sizeof data, file);
    fclose(file);
    storage_close(s);
    unlink(path);
    s = storage_open(path);
    CHECK(opml_read(data, length, add_from_opml, s) && !opml_read("<rss/>", 6, add_from_opml, s) && !opml_read("", 0, add_from_opml, s));
    FeedList back;
    CHECK(storage_feeds(s, &back) && back.count == 2 && same(back.items[0].title, feeds.items[0].title) && same(back.items[1].url, feeds.items[1].url));
    feed_list_free(&back);
    feed_list_free(&feeds);
    storage_close(s);

    // A file that is no database is refused and left as it is.
    file = fopen(path, "wb");
    fputs("this is not a database, it is a text that is long enough to be looked at by SQLite, which reads one hundred bytes first.", file);
    fclose(file);
    CHECK(storage_open(path) == NULL && access(path, F_OK) == 0);
    unlink(path);
}

// ---- JSON and chapters ----

static void write_down(void *user, const char *path, const char *text)
{
    char *out = user;
    snprintf(out + strlen(out), 1000 - strlen(out), "%s=%s;", path, text);
}

static void test_json(void)
{
    char out[1000] = "";
    const char *good = " {\"a\": [1, -2.5e3, {\"b\":\"x\\\"\\n\\u0628\\ud83d\\ude00\\/\"}], \"c\":{}, \"d\" : null , \"e\":[]} ";
    CHECK(json_read(good, strlen(good), write_down, out));
    CHECK(same(out, "=;a=;a.0=1;a.1=-2.5e3;a.2=;a.2.b=x\"\n\xD8\xA8\xF0\x9F\x98\x80/;c=;d=null;e=;"));
    for (size_t n = 0; n < strlen(good) - 1; n++) { // cut anywhere: no harm
        char *part = malloc(n + 1);
        memcpy(part, good, n);
        *out = 0;
        CHECK(!json_read(part, n, write_down, out));
        free(part);
    }
    static const char *const bad[] = { "", "{", "[1,]", "{\"a\"}", "[1 2]", "\"\\u12\"", "[]]", "<html>" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!json_read(bad[i], strlen(bad[i]), write_down, out));
    char deep[200];
    memset(deep, '[', sizeof deep);
    CHECK(!json_read(deep, sizeof deep, write_down, out));
}

static bool chapters_are(const ChapterList *l, const char *expected)
{
    char out[1000] = "";
    for (int i = 0; i < l->count; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%d %s;", l->items[i].start, l->items[i].title);
    if (!strcmp(out, expected)) return true;
    printf("chapters: %s\n", out);
    return false;
}

typedef struct { const char *data; size_t size; } Bytes;
static size_t read_bytes(void *user, int64_t at, void *out, size_t size)
{
    const Bytes *b = user;
    if (at < 0 || at >= (int64_t)b->size) return 0;
    if (size > b->size - (size_t)at) size = b->size - (size_t)at;
    memcpy(out, b->data + at, size);
    return size;
}

static void test_chapters(void)
{
    ChapterList l;
    const char *json = "{\"version\":\"1.2.0\",\"chapters\":[{\"startTime\":90.5,\"title\":\"Two\"},{\"title\":\"One\",\"startTime\":0},{\"startTime\":100,\"toc\":false}]}";
    chapters_from_json(json, strlen(json), &l);
    CHECK(chapters_are(&l, "0 One;90 Two;"));
    chapter_list_free(&l);
    chapters_from_text("Hello at 12:30 we met\n00:00 Start\n(12:05) - Middle: part\n\xE2\x80\xA2 1:02:03 | End\n11:00 back in time\nCall 0555:12\n", &l);
    CHECK(chapters_are(&l, "0 Start;725 Middle: part;3723 End;"));
    chapter_list_free(&l);
    chapters_from_text("\xD9\x85\xD9\x82\xD8\xAF\xD9\x85\xD8\xA9 \xE2\x80\x93 \xD9\xA0\xD9\xA0:\xD9\xA1\xD9\xA5\nB 2:00\nC (3:00)", &l); // Arabic digits, the time last
    CHECK(chapters_are(&l, "15 \xD9\x85\xD9\x82\xD8\xAF\xD9\x85\xD8\xA9;120 B;180 C;"));
    chapter_list_free(&l);
    chapters_from_text("At 10:00 and\n12:00 two\n13:00 three", &l);
    CHECK(l.count == 0);
    // ID3 2.3: a frame that is passed over, a chapter in UTF-16, one in Latin
    static const char id3[] = "ID3\3\0\0\0\0\1\x20" "TIT2\0\0\0\3\0\0\0hi"
        "CHAP\0\0\0\x27\0\0" "c2\0" "\0\1\x86\xA0\0\2\0\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF" "TIT2\0\0\0\7\0\0\1\xFF\xFE\x28\x06\x41\0" "XX\0"
        "CHAP\0\0\0\x20\0\0" "c1\0" "\0\0\0\0\0\2\0\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF" "TIT2\0\0\0\3\0\0\0\xE9t" "\0\0\0\0\0\0\0\0\0\0\0\0";
    Bytes file = { id3, sizeof id3 - 1 };
    chapters_from_audio(read_bytes, &file, (int64_t)file.size, &l);
    CHECK(chapters_are(&l, "0 \xC3\xA9t;100 \xD8\xA8" "A;"));
    chapter_list_free(&l);
    for (file.size = 0; file.size < sizeof id3 - 1; file.size++) { // cut anywhere: no harm
        char *part = malloc(file.size + 1);
        memcpy(part, id3, file.size);
        Bytes cut = { part, file.size };
        chapters_from_audio(read_bytes, &cut, (int64_t)cut.size, &l);
        CHECK(l.count <= 2);
        chapter_list_free(&l);
        free(part);
    }
}

int main(int argc, char **argv)
{
    test_dates();
    test_feeds();
    test_json();
    test_chapters();
    test_storage(argc > 1 ? argv[1] : "core_test.db");
    printf("core: %d checks, %d wrong\n", checks, wrong);
    return wrong != 0;
}
