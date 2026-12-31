// Downloads in the background, one after the other, on every page. A thread only moves bytes, with a connection of its own;
// everything about the library is done here, from tick, by the first thread.
#include <stdio.h>
#include <string.h>
#include "screen.h"
#include "../platform/platform.h"

enum { TRIES = 5, SPARE = 10 << 20 }; // tries in a row without a byte; room that must stay free on the card

static struct {
    Thread thread;            // NULL: nothing runs
    volatile bool cancel, finished;
    volatile int done, total; // KB
    Net *net;
    AppTransfer job;
    AppReport report;
    int tries, before;        // before: KB at the last failure
    u64 again;                // ms: not before this
    u64 since; int from;      // to know the speed
} d;
static Stream *stream;        // of the download that ran last: whoever listens reads from it
static int64_t streamed, first; // its episode; and the one that someone waits for
static char wanted[512], picture[512]; // covers: the next one, and the one that is fetched now
static char picture_path[512];
static bool picture_ok;
static volatile bool on_hold;    // a long action uses the library and the Wi-Fi: we go on afterwards
static bool paused, awake_for_it, look = true; // look: something may wait in the list
static int changes, waiting;
static int64_t finished;
static bool watched;          // a page showed how far it is

int downloads_changes(void) { return changes; }
int64_t downloads_finished(void) { return finished; }
int64_t downloads_running(void) { return d.thread && !*picture ? d.job.episode : 0; }
bool downloads_paused(void) { return paused; }
int downloads_waiting(void) { return waiting; }

static bool progress(void *unused, int64_t done, int64_t total)
{
    (void)unused;
    d.done = (int)(done >> 10); d.total = (int)(total >> 10);
    return !d.cancel;
}

static void work(void *unused)
{
    (void)unused;
    if (!d.net) d.net = app_new_net(ui.app);
    if (*picture) picture_ok = d.net && app_picture_fetch(d.net, picture, picture_path, (AppProgress){ progress, NULL });
    else if (d.net) d.report = app_transfer_run(d.net, &d.job, (AppProgress){ progress, NULL });
    else { d.report = (AppReport){ .result = APP_NETWORK, .net = NET_NO_CONNECTION }; }
    d.finished = true;
}

static void changed(void) { look = true; changes++; awake = 3; }

static bool begin_thread(void)
{
    d.cancel = d.finished = false;
    d.done = d.total = d.from = 0;
    d.since = 0;
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    d.thread = threadCreate(work, NULL, 192 << 10, priority + 1, -2, false); // after the screens and the player
    return d.thread != NULL;
}

void downloads_want_picture(const char *url)
{
    if (strlen(url) < sizeof wanted && strcmp(url, picture)) strcpy(wanted, url);
}

static void start_picture(void)
{
    strcpy(picture, wanted);
    *wanted = 0;
    app_picture_path(ui.app, picture, picture_path, sizeof picture_path);
    if (!begin_thread()) { cover_arrived(picture, false); *picture = 0; }
}

Stream *downloads_stream(int64_t id) { return streamed == id ? stream : NULL; }

bool downloads_first(int64_t id) // someone wants to listen to it now
{
    if (!storage_download_add(ui.storage, id)) return false;
    first = id;
    paused = false;
    *wanted = 0;
    if (d.job.episode == id) d.tries = 0;
    if (d.thread && downloads_running() != id) d.cancel = true; // it goes on afterwards
    d.again = 0;
    changed();
    return true;
}

static void start(int64_t id)
{
    AppTransfer job;
    AppReport r = app_transfer_start(ui.app, id, &job);
    const int64_t space = platform_free_space(false); // only when it is known: a full card is noticed when it is written too
    if (r.result == APP_OK && space >= 0 && space < job.size + SPARE) { r.result = APP_NETWORK; r.net = NET_NO_SPACE; }
    if (r.result != APP_OK) {
        app_transfer_end(ui.app, &job, r);
        if (r.result == APP_NOTHING_NEW || r.result == APP_UNKNOWN) storage_download_remove(ui.storage, id);
        else storage_download_failed(ui.storage, id, r.result << 8 | r.net);
        changed();
        return;
    }
    if (d.job.episode != id) d.tries = d.before = 0;
    d.job = job;
    if (streamed != id) { // the same one goes on where it was, also for the listener
        stream_release(stream);
        stream = stream_new();
        streamed = stream ? id : 0;
    }
    d.job.stream = stream;
    d.job.at_once = first == id;
    if (!begin_thread()) { app_transfer_end(ui.app, &d.job, (AppReport){ .result = APP_NETWORK }); d.again = osGetTime() + 10000; }
    changed();
}

static void finish(void) // the thread is over
{
    threadJoin(d.thread, U64_MAX);
    threadFree(d.thread);
    d.thread = NULL;
    if (*picture) {
        if (d.cancel && !picture_ok) *wanted = 0; // the page asks again
        else cover_arrived(picture, picture_ok);
        *picture = 0;
        return;
    }
    const int64_t id = d.job.episode;
    AppReport r = app_transfer_end(ui.app, &d.job, d.report);
    if (r.result == APP_OK) { storage_download_remove(ui.storage, id); finished = id; if (first == id) first = 0; }
    else if (r.result == APP_NETWORK && r.net == NET_CANCELLED) {} // it stays in the list
    else if (r.result == APP_NETWORK && r.net == NET_NO_CONNECTION && (d.done > d.before || d.tries < TRIES)) { // the Wi-Fi of the console has gaps
        d.tries = d.done > d.before ? 1 : d.tries + 1;
        d.before = d.done;
        d.again = osGetTime() + 2000 * d.tries;
    } else storage_download_failed(ui.storage, id, r.result << 8 | r.net);
    changed();
}

void downloads_step(void) // from tick
{
    if (library_busy) return;
    if (d.thread && d.finished) finish();
    int64_t next = 0;
    if (look) {
        EpisodeList list;
        waiting = 0;
        if (storage_downloads(ui.storage, &list)) {
            for (int i = 0; i < list.count; i++) waiting += storage_download_error(ui.storage, list.items[i].id) == 0;
            episode_list_free(&list);
        }
        look = false;
    }
    if (!d.thread && !on_hold && *wanted && !first) start_picture(); // takes seconds, a download minutes
    if (!d.thread && !paused && !on_hold && waiting && osGetTime() >= d.again) {
        if (first && storage_download_error(ui.storage, first)) first = 0; // it failed, or is not wanted any more
        if ((next = first ? first : storage_download_next(ui.storage))) start(next); else look = true;
    }
    const bool on = downloads_running() || (waiting && !paused); // closing the lid would cut the connection
    if (on != awake_for_it) { platform_awake(on); awake_for_it = on; }
    static u64 drawn;
    if (watched && downloads_running() && osGetTime() - drawn > 700 && !platform_lid_closed()) { drawn = osGetTime(); watched = false; awake = awake ? awake : 1; }
}

static void stop(void)
{
    if (!d.thread) return;
    d.cancel = true;
    platform_doing("stopping a download");
    while (!d.finished) svcSleepThread(5 * 1000 * 1000);
    finish();
    platform_doing("in a page");
}

void downloads_hold(bool on) // from the thread of a long action
{
    on_hold = on;
    if (!on) return;
    d.cancel = true;
    while (d.thread && !d.finished) svcSleepThread(10 * 1000 * 1000);
}

bool downloads_add(int64_t id)
{
    if (!storage_download_add(ui.storage, id)) return false;
    d.again = 0;
    if (d.job.episode == id) d.tries = 0;
    changed();
    return true;
}

void downloads_remove(int64_t id)
{
    if (playing_id() == id) playing_close();
    if (downloads_running() == id) stop();
    if (first == id) first = 0;
    if (streamed == id) { stream_release(stream); stream = NULL; streamed = 0; }
    storage_download_remove(ui.storage, id);
    app_delete_download(ui.app, id); // also what arrived so far
    changed();
}

void downloads_pause(bool on)
{
    paused = on;
    if (on) stop();
    changed();
}

void downloads_stop(void) // the program ends; the list stays for the next time
{
    stop();
    if (awake_for_it) platform_awake(false);
    awake_for_it = false;
    stream_release(stream);
    stream = NULL;
    streamed = 0;
    net_free(d.net);
    d.net = NULL;
}

int downloads_part(void) { watched = true; return d.total > 0 ? (int)(100LL * d.done / d.total) : 0; }

void downloads_text(int64_t id, int error, char *out, size_t size)
{
    if (error > 0) {
        AppReport r = { .result = error >> 8, .net = error & 255 };
        snprintf(out, size, "%s", report_text(&r));
    } else if (downloads_running() != id) snprintf(out, size, paused ? W("Paused") : W("Waiting"));
    else {
        watched = true;
        const int done = d.done, total = d.total;
        if (!done) { snprintf(out, size, W("Connecting...")); return; }
        if (!d.since) { d.since = osGetTime(); d.from = done; }
        const int seconds = (int)((osGetTime() - d.since) / 1000), speed = seconds > 5 ? (done - d.from) / seconds : 0;
        if (total > 0 && total < 10 << 10) snprintf(out, size, W("%d of %d KB"), done, total);
        else snprintf(out, size, total ? W("%d of %d MB") : W("%d MB"), done >> 10, total >> 10);
        if (speed && total) {
            char rest[40];
            snprintf(rest, sizeof rest, W("%d min left"), (total - done) / speed / 60 + 1);
            const size_t n = strlen(out);
            snprintf(out + n, size - n, "  \xC2\xB7  %s", rest);
        }
    }
}
