// A small JSON reader for the answers of servers. It keeps nothing: every value is handed over with its place.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// path: such as "results.0.feedUrl". text: UTF-8; numbers, true, false and null as they are written. "" for an object or a list that begins
typedef void JsonValue(void *user, const char *path, const char *text);
bool json_read(const char *data, size_t length, JsonValue *on_value, void *user); // false: broken. What came before was handed over
