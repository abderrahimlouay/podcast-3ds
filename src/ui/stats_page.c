// How long they listened: by day above, by podcast below.
#include <stdio.h>
#include <time.h>
#include "screen.h"

enum { ROW = 46, DAYS = 7, CHART_X = 214, CHART_Y = 190, CHART_H = 110, STEP = 24 };

static void number(const char *what, int64_t seconds, int y)
{
    char length[40];
    length_text((int)seconds, length, sizeof length);
    label(W(what), 20, y, 14, t.faint, false, TEXT_LEFT, 180);
    label(seconds ? length : "-", 20, y + 18, 22, t.ink, true, TEXT_LEFT, 180);
}

void stats_page(void)
{
    const int today = (int)(time(NULL) / 86400);
    HeardList list;
    List place = { 0 };
    int64_t days[DAYS], most = 1, week = 0;
    for (int i = 0; i < DAYS; i++) {
        days[i] = storage_heard(ui.storage, today - DAYS + 1 + i, today - DAYS + 1 + i);
        week += days[i];
        if (days[i] > most) most = days[i];
    }
    const int64_t all = storage_heard(ui.storage, 0, today + 1);
    char played[60];
    snprintf(played, sizeof played, W("Episodes played: %d"), storage_played_count(ui.storage));
    storage_heard_feeds(ui.storage, &list);
    fresh();
    for (bool done = false; !done && tick(); ) {
        list_move(&place, list.count, ROW, HEADER, SCREEN_H - HEADER);
        done = down & KEY_B;
        if (!begin()) continue;
        number(W("Today"), days[DAYS - 1], 18);
        number(W("Last 7 days"), week, 74);
        number(W("In all"), all, 130);
        label(played, 20, 200, 14, t.faint, false, TEXT_LEFT, 0);
        for (int i = 0; i < DAYS; i++) {
            const int h = (int)(CHART_H * days[i] / most), x = CHART_X + i * STEP;
            char day[8];
            const time_t when = (time_t)(today - DAYS + 1 + i) * 86400;
            snprintf(day, sizeof day, "%d", gmtime(&when)->tm_mday);
            box(x, CHART_Y - h, 14, h, i == DAYS - 1 ? t.accent : t.faint);
            label(day, x + 7, CHART_Y + 6, 12, i == DAYS - 1 ? t.accent : t.faint, i == DAYS - 1, TEXT_CENTER, 0);
        }
        box(CHART_X - 6, CHART_Y, DAYS * STEP + 2, 1, t.line);
        lower();
        if (!list.count) label(W("Listen to something first"), LOW_W / 2, 120, 15, t.faint, false, TEXT_CENTER, 0);
        for (int i = place.scroll / ROW; i < list.count && HEADER + i * ROW - place.scroll < SCREEN_H; i++) {
            const int y = HEADER + i * ROW - place.scroll;
            const Heard *h = &list.items[i];
            char length[40];
            length_text((int)h->seconds, length, sizeof length);
            if (i == place.at) box(0, y, LOW_W, ROW, t.panel);
            const int w = label(length, LOW_W - 12, y + 8, 14, t.accent, true, TEXT_RIGHT, 0) + 10;
            title_label(h->title ? h->title : W("Podcasts you removed"), 12, y + 7, LOW_W - 24 - w, 15, t.ink, false);
            bar(12, y + 33, LOW_W - 24, 4, (int)h->seconds, (int)list.items[0].seconds);
        }
        done |= header(W("Statistics"), 0);
        end();
    }
    heard_list_free(&list);
    fresh();
}
