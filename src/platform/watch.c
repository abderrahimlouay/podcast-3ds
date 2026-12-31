// Notices when the screens stand still, and writes down what the app was doing: a frozen console cannot be asked.
#include "platform.h"
#include <3ds.h>
#include <stdio.h>

enum { STILL = 5000 }; // ms

static Thread thread;
static LightEvent stop;
static const char *volatile doing = "starting";
static volatile u32 beats;
static const char *path;

void platform_doing(const char *what) { doing = what; }
void platform_beat(void) { beats++; }

static void note(const char *text, int seconds)
{
    FILE *f = fopen(path, "a");
    if (!f) return;
    fprintf(f, "%s for %d s: %s; player: %s\n", text, seconds, doing, player_doing());
    fclose(f);
}

void platform_note(const char *what, int ms)
{
    FILE *f = path ? fopen(path, "a") : NULL;
    if (!f) return;
    fprintf(f, "%s: %d ms\n", what, ms);
    fclose(f);
}

static void work(void *unused)
{
    (void)unused;
    u32 seen = beats;
    u64 since = osGetTime();
    bool still = false;
    while (LightEvent_WaitTimeout(&stop, 500 * 1000 * 1000LL)) { // not 0: the time ran out
        const u32 now = beats;
        const int ms = (int)(osGetTime() - since);
        if (now != seen) {
            if (still) note("moves again, stood", ms / 1000);
            seen = now; since = osGetTime(); still = false;
        } else if (!still && ms >= STILL) { still = true; note("STANDS STILL", ms / 1000); }
    }
}

void platform_watch_start(const char *log)
{
    path = log;
    LightEvent_Init(&stop, RESET_STICKY);
    thread = threadCreate(work, NULL, 16 << 10, 0x20, -2, false); // before the player and the screens, whatever they do
}

void platform_watch_stop(void)
{
    if (!thread) return;
    LightEvent_Signal(&stop);
    threadJoin(thread, U64_MAX);
    threadFree(thread);
    thread = NULL;
}
