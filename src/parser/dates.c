#include "dates.h"
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int64_t seconds(int year, int month, int day, int hour, int minute, int second, int offset)
{
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 24 || minute > 59 || second > 60 || year < 1970 || year > 9999) return 0;
    // Days since 1970, counting years from March so that the leap day comes last.
    int y = month > 2 ? year : year - 1, era = y / 400, of_era = y - era * 400;
    int of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int64_t days = (int64_t)era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 719468;
    int64_t result = days * 86400 + hour * 3600 + minute * 60 + second - offset;
    return result > 0 ? result : 0;
}

static int zone(const char *p)
{
    static const struct { const char *name; int hours; } known[] = {
        { "EST", -5 }, { "EDT", -4 }, { "CST", -6 }, { "CDT", -5 }, { "MST", -7 }, { "MDT", -6 }, { "PST", -8 }, { "PDT", -7 },
        { "CET", 1 }, { "CEST", 2 }, { "BST", 1 } };
    while (*p == ' ') p++;
    if (*p == '+' || *p == '-') {
        int sign = *p++ == '-' ? -1 : 1, digits[4] = { 0 }, n = 0;
        for (; n < 4 && *p; p++) {
            if (*p == ':') continue;
            if (!isdigit((unsigned char)*p)) break;
            digits[n++] = *p - '0';
        }
        return n < 2 ? 0 : sign * ((digits[0] * 10 + digits[1]) * 3600 + (digits[2] * 10 + digits[3]) * 60);
    }
    for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
        size_t n = strlen(known[i].name);
        if (!strncasecmp(p, known[i].name, n) && !isalpha((unsigned char)p[n])) return known[i].hours * 3600;
    }
    return 0; // GMT, UTC, Z or unknown
}

static int month_number(const char *name)
{
    static const char *const names[] = { "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec" };
    for (int i = 0; i < 12; i++) if (!strncasecmp(name, names[i], 3)) return i + 1;
    return 0;
}

int64_t date_parse(const char *p)
{
    int year, month, day, hour = 0, minute = 0, second = 0, used = 0;
    if (!p) return 0;
    while (isspace((unsigned char)*p)) p++;

    if (sscanf(p, "%4d-%2d-%2d%n", &year, &month, &day, &used) == 3 && used >= 8) {
        p += used;
        if (*p == 'T' || *p == 't' || *p == ' ') {
            used = 0;
            if (sscanf(++p, "%2d:%2d%n", &hour, &minute, &used) != 2) return seconds(year, month, day, 0, 0, 0, 0);
            p += used;
            if (*p == ':') { used = 0; if (sscanf(p, ":%2d%n", &second, &used) == 1) p += used; }
            if (*p == '.') for (p++; isdigit((unsigned char)*p); p++) { }
        }
        if (hour < 0 || minute < 0 || second < 0) return 0;
        return seconds(year, month, day, hour, minute, second, zone(p));
    }

    char name[16];
    while (*p && !isdigit((unsigned char)*p)) p++; // the day of the week adds nothing
    if (sscanf(p, "%2d%*1[ -]%15[A-Za-z]%*1[ -]%4d%n", &day, name, &year, &used) != 3) return 0;
    p += used;
    month = month_number(name);
    if (year < 70) year += 2000;
    else if (year < 100) year += 1900;
    used = 0;
    if (sscanf(p, " %2d:%2d%n", &hour, &minute, &used) == 2) {
        p += used;
        if (*p == ':') { used = 0; if (sscanf(p, ":%2d%n", &second, &used) == 1) p += used; }
    }
    if (hour < 0 || minute < 0 || second < 0) return 0;
    return seconds(year, month, day, hour, minute, second, zone(p));
}

int duration_parse(const char *p)
{
    long total = 0, part = 0;
    bool digits = false;
    if (!p) return 0;
    while (isspace((unsigned char)*p)) p++;
    for (; *p; p++) {
        if (isdigit((unsigned char)*p)) { part = part * 10 + *p - '0'; digits = true; }
        else if (*p == ':') { total = (total + part) * 60; part = 0; }
        else if (*p == '.' || isspace((unsigned char)*p)) break;
        else return 0;
        if (total + part > 10000000) return 0;
    }
    return digits ? (int)(total + part) : 0;
}
