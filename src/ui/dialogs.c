// Questions, messages, and waiting for something long.
#include <stdio.h>
#include <string.h>
#include "screen.h"
#include "../platform/platform.h"

void ui_message(const char *title, const char *text)
{
    Page page;
    page_read(&page, text);
    for (int i = 0; i < page.count; i++) page.runs[i].align = ALIGN_CENTER;
    Layout l = layout_make(&page, TOP_W - 40, 16);
    page_free(&page);
    int scroll = 0, most = 78 + l.height + 12 - SCREEN_H;
    fresh();
    for (bool done = false; !done && tick(); ) {
        if (held & KEY_DOWN) scroll += 4;
        if (held & KEY_UP) scroll -= 4;
        if (touching && dragged) scroll -= ty - last_y;
        if (scroll > most) scroll = most;
        if (scroll < 0) scroll = 0;
        done = down & (KEY_A | KEY_B | KEY_START);
        if (!begin()) continue;
        layout_draw(&l, 20, 78 - scroll, 40, SCREEN_H, t.ink, dark);
        box(0, 0, TOP_W, 68, t.paper);
        label(title, TOP_W / 2, 34, 21, t.ink, true, TEXT_CENTER, TOP_W - 20);
        lower();
        done |= button(60, 90, 200, 56, W("OK (A)"), t.accent, t.on);
        end();
    }
    layout_free(&l);
    fresh();
}

int choose(const char *title, const char *const *options, int count, int at)
{
    enum { ROW = 38, Y = 38 };
    List list = { .at = at };
    int picked = -2;
    fresh();
    while (picked == -2 && tick()) {
        int row = list_move(&list, count, ROW, Y, SCREEN_H - Y);
        if (row >= 0) picked = row;
        if (down & KEY_B) picked = -1;
        if (!begin()) continue;
        label(title, TOP_W / 2, 100, 20, t.ink, true, TEXT_CENTER, TOP_W - 20);
        lower();
        for (int i = 0; i < count; i++) {
            int y = Y + i * ROW - list.scroll;
            bool on = i == list.at;
            panel(8, y, LOW_W - 16, ROW - 4, on ? t.accent : t.panel);
            title_label(options[i], 20, y + 7, LOW_W - 40, 15, on ? t.on : t.ink, false);
        }
        box(0, 0, LOW_W, Y - 2, t.paper);
        label(title, 12, 9, 14, t.faint, true, TEXT_LEFT, 210);
        if (quiet_button(LOW_W - 78, 5, 70, 26, W("Back (B)"))) picked = -1;
        end();
    }
    fresh();
    return picked < 0 ? -1 : picked;
}

bool sure(const char *title, const char *no, const char *yes) { return choose(title, (const char *const[]){ no, yes }, 2, 0) == 1; }

// ---- something long ----

bool work_progress(void *user, int64_t done, int64_t total)
{
    Work *w = user;
    w->progressed = true;
    w->done = (int)(done >> 10);
    w->total = (int)(total >> 10);
    return !w->cancelled;
}

typedef struct { void (*action)(Work *); Work *work; } Start;
static void thread(void *start)
{
    Start *s = start;
    downloads_hold(true); // one at a time: the library, the Wi-Fi and the memory
    s->action(s->work);
    downloads_hold(false);
    s->work->finished = true;
}

void work_run(const char *title, void (*action)(Work *), void *argument, Work *w)
{
    *w = (Work){ .argument = argument };
    Start start = { action, w };
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    platform_awake(true); // closing the lid would cut the connection
    library_busy = true;
    Thread worker = threadCreate(thread, &start, 192 << 10, priority + 1, -2, false); // after us: the screens stay quick
    if (!worker) thread(&start);
    int first = -1;
    u64 since = 0;
    fresh();
    for (int frame = 0; !w->finished; frame++) {
        if (!tick()) w->cancelled = true; // the program ends, but not before the library is at rest
        if (leaving) { svcSleepThread(10 * 1000 * 1000); continue; }
        if (down & KEY_B) w->cancelled = true;
        if (frame % 6 == 0 && !platform_lid_closed()) awake = 1;
        if (!begin()) continue;
        char text[120] = "";
        label(title, TOP_W / 2, 70, 20, t.ink, true, TEXT_CENTER, TOP_W - 20);
        if (w->feeds) snprintf(text, sizeof text, W("%d of %d"), w->feed + 1 < w->feeds ? w->feed + 1 : w->feeds, w->feeds);
        label(text, TOP_W / 2, 104, 15, t.faint, false, TEXT_CENTER, TOP_W - 20);
        int done = w->done, total = w->total;
        if (w->cancelled) snprintf(text, sizeof text, W("Stopping..."));
        else if (!w->progressed) snprintf(text, sizeof text, W("One moment..."));
        else if (total && done >= total) snprintf(text, sizeof text, W("One moment..."));
        else if (!done) snprintf(text, sizeof text, W("Connecting..."));
        else if (total > 4096) { // an episode
            if (first < 0) { first = done; since = osGetTime(); }
            int seconds = (int)((osGetTime() - since) / 1000), speed = seconds > 5 ? (done - first) / seconds : 0;
            snprintf(text, sizeof text, W("%d of %d MB"), done >> 10, total >> 10);
            if (speed) {
                strcat(text, "  \xC2\xB7  ");
                snprintf(text + strlen(text), sizeof text - strlen(text), W("%d min left"), (total - done) / speed / 60 + 1);
            }
        } else if (total) snprintf(text, sizeof text, W("%d of %d KB"), done, total);
        else snprintf(text, sizeof text, W("%d KB"), done);
        label(text, TOP_W / 2, 130, 15, t.faint, false, TEXT_CENTER, TOP_W - 20);
        box(100, 164, 200, 4, t.line);
        if (w->feeds > 1) box(100, 164, 200 * w->feed / w->feeds, 4, t.accent);
        else if (total) box(100, 164, done < total ? (int)(200LL * done / total) : 200, 4, t.accent);
        else box(100 + frame * 2 % 160, 164, 40, 4, t.accent);
        lower();
        if (w->progressed && quiet_button(60, 90, 200, 56, W("Cancel (B)"))) w->cancelled = true;
        end();
    }
    if (worker) { threadJoin(worker, U64_MAX); threadFree(worker); }
    library_busy = false;
    platform_awake(false);
    fresh();
}

const char *report_text(const AppReport *r)
{
    static char text[240];
    switch (r->result) {
    case APP_OK: case APP_NOTHING_NEW: return "";
    case APP_NOT_A_FEED: return W("There is no podcast at this address. It must be the address of the feed (RSS), not of a web page.");
    case APP_UNKNOWN: return W("It is not there any more.");
    case APP_STORAGE: snprintf(text, sizeof text, W("The library could not be written. Is the SD card full?\n%s"), r->message); return text;
    case APP_NETWORK: break;
    }
    switch (r->net) {
    case NET_NO_CONNECTION: return W("No connection. Is Wi-Fi on, and is the address right?");
    case NET_NOT_SECURE: return W("The connection is not safe. A wrong date on the console causes this too: please check it.");
    case NET_REFUSED: snprintf(text, sizeof text, W("The server refused.\n%s"), r->message); return text;
    case NET_TOO_LARGE: return W("This feed is too large.");
    case NET_NO_SPACE: return W("The SD card is full, or cannot be written.");
    default: return W("It was stopped.");
    }
}
