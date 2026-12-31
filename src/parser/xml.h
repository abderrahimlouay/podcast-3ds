// A small XML reader that takes the document in pieces, as they arrive from the network.
// It forgives what real feeds get wrong: unclosed tags, HTML entities, bad UTF-8.
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct { const char *name, *value; } XmlAttribute;
typedef struct {
    void (*start)(void *user, const char *name, const XmlAttribute *attributes, int count);
    void (*end)(void *user, const char *name);
    void (*text)(void *user, const char *text, size_t length); // UTF-8; one element can give several
} XmlHandler;

typedef struct Xml Xml;
Xml *xml_new(XmlHandler handler, void *user);
bool xml_write(Xml *xml, const char *data, size_t length); // false: not XML that can be read
bool xml_finish(Xml *xml);                                 // false also when the document was cut short
void xml_free(Xml *xml);

int xml_depth(const Xml *xml);                 // open elements; inside start and end it counts that element
const char *xml_open(const Xml *xml, int up);  // name of an open element: 0 the innermost, 1 its parent. "" when none
const char *xml_get(const XmlAttribute *attributes, int count, const char *name); // NULL when missing
