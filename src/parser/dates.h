// Dates and lengths, in all the ways feeds write them.
#pragma once
#include <stdint.h>

int64_t date_parse(const char *text);   // RFC 822 (RSS) or ISO 8601 (Atom), as Unix seconds. 0 when not understood
int duration_parse(const char *text);   // "3723", "62:03" or "1:02:03", in seconds. 0 when not understood
