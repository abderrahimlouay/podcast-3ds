#include "opml.h"
#include "xml.h"
#include <string.h>

typedef struct { OpmlFeed *on_feed; void *user; bool is_opml; } Reader;

static void start(void *user, const char *name, const XmlAttribute *a, int count)
{
    Reader *r = user;
    if (!strcmp(name, "opml")) r->is_opml = true;
    if (!r->is_opml || strcmp(name, "outline")) return;
    const char *url = xml_get(a, count, "xmlUrl"), *title = xml_get(a, count, "title");
    if (!url) url = xml_get(a, count, "xmlurl");
    if (!title || !*title) title = xml_get(a, count, "text");
    if (url && *url) r->on_feed(r->user, url, title);
}
static void end(void *user, const char *name) { (void)user; (void)name; }
static void text(void *user, const char *t, size_t length) { (void)user; (void)t; (void)length; }

bool opml_read(const char *data, size_t length, OpmlFeed *on_feed, void *user)
{
    Reader r = { on_feed, user, false };
    Xml *xml = xml_new((XmlHandler){ start, end, text }, &r);
    if (!xml) return false;
    if (xml_write(xml, data, length)) xml_finish(xml);
    xml_free(xml);
    return r.is_opml;
}

static void put(FILE *file, const char *s)
{
    for (; s && *s; s++) {
        if (*s == '&') fputs("&amp;", file);
        else if (*s == '<') fputs("&lt;", file);
        else if (*s == '>') fputs("&gt;", file);
        else if (*s == '"') fputs("&quot;", file);
        else if ((unsigned char)*s < ' ') fputc(' ', file);
        else fputc(*s, file);
    }
}

bool opml_write(FILE *file, const FeedList *feeds)
{
    fputs("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<opml version=\"2.0\">\n<head><title>Podcasts</title></head>\n<body>\n", file);
    for (int i = 0; i < feeds->count; i++) {
        const Feed *f = &feeds->items[i];
        const char *title = f->title ? f->title : f->url;
        fputs("<outline type=\"rss\" text=\"", file); put(file, title);
        fputs("\" title=\"", file); put(file, title);
        fputs("\" xmlUrl=\"", file); put(file, f->url);
        if (f->link) { fputs("\" htmlUrl=\"", file); put(file, f->link); }
        fputs("\"/>\n", file);
    }
    fputs("</body>\n</opml>\n", file);
    return !ferror(file);
}
