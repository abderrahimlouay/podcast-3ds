// The episode that is being played, on every page: remembers the place, and notices the end.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "screen.h"
#include "../platform/platform.h"

enum { SAVE_EVERY = 30 }; // seconds; more often would only wear the SD card

static struct { int64_t id, feed; char title[200], podcast[100]; int position, saved, length; bool sounding, loading; int restarts, changes; int64_t need; Stream *stream; ChapterList chapters; bool chapters_known; double heard; } now; // loading: it begins when `need` bytes have arrived
bool library_busy, play_next = true, delete_played;
static int speed = 100; // percent
static double sleep_left; // seconds until it stops; 0: it does not
static bool sleep_end;    // or with the episode

int playing_speed(void) { return speed; }
void playing_set_speed(int percent)
{
    char text[12];
    speed = percent;
    player_set_speed(speed / 100.);
    snprintf(text, sizeof text, "%d", speed);
    storage_set_setting(ui.storage, "speed", text);
}

int64_t playing_id(void) { return now.id; }
int64_t playing_feed(void) { return now.feed; }
const char *playing_title(void) { return now.title; }
const char *playing_podcast(void) { return now.podcast; }

static void health(const char *when) // to see how hard the console has to work; written as it plays, or a frozen console would leave nothing
{
    PlayerHealth h = player_health();
    FILE *f = fopen("sdmc:/3ds/podcast/player.txt", "a");
    if (!f) return;
    fprintf(f, "%lld %s, episode %lld at %d s of %d: load %d%%, gaps %d, chip %d ms, waits %d, lid %s, speed %d%%, arrived %d KB, slowest write %d ms\n", (long long)time(NULL), when, (long long)now.id,
        (int)player_position(), (int)player_duration(), h.load, h.gaps, h.slowest, h.waits, platform_lid_closed() ? "closed" : "open", playing_speed(), now.stream ? (int)(stream_have(now.stream) >> 10) : 0, now.stream ? stream_slowest(now.stream) : 0);
    fclose(f);
}

static void save(void)
{
    if (!now.id || !player_is_open()) return;
    now.position = (int)player_position();
    if (now.position == now.saved && now.heard < 1) return;
    platform_doing("saving the place");
    health(now.sounding ? "playing" : "paused");
    if (app_listened(ui.app, now.id, now.position, (int)(player_duration() + .5), (int)now.heard, time(NULL))) { now.saved = now.position; now.heard -= (int)now.heard; }
    platform_doing("in a page");
}

static void sound(bool on) // keeps the console awake for as long as it plays
{
    const bool before = now.sounding;
    if (on && !before) platform_awake(true);
    now.sounding = on;
    platform_doing("starting or stopping the sound");
    player_pause(!on);
    if (!on && before) platform_awake(false); // after the pause: it may fall asleep now
    platform_doing("in a page");
    awake = 3;
}

void playing_close(void)
{
    if (now.sounding) sound(false);
    if (!library_busy) save();
    const bool open = player_is_open();
    if (open) health("closing");
    platform_doing("closing the player");
    player_close();
    if (open) health("closed");
    stream_release(now.stream);
    chapter_list_free(&now.chapters);
    memset(&now, 0, sizeof now);
}

static bool know(int64_t id, Episode *e)
{
    Feed f;
    const bool ok = storage_episode(ui.storage, id, e);
    if (ok) {
        now.id = id; now.feed = e->feed_id; now.position = now.saved = e->position; now.length = e->duration;
        snprintf(now.title, sizeof now.title, "%s", e->title ? e->title : "?");
        storage_feed(ui.storage, e->feed_id, &f);
        snprintf(now.podcast, sizeof now.podcast, "%s", f.title ? f.title : "");
        feed_clear(&f);
    }
    return ok;
}

void playing_restore(void) // the one of the last time; its file is opened when they press play
{
    char *last = storage_setting(ui.storage, "speed");
    if (last && atoi(last) >= 50 && atoi(last) <= 300) speed = atoi(last);
    player_set_speed(speed / 100.);
    free(last);
    last = storage_setting(ui.storage, "playing");
    Episode e = { 0 };
    if (last && know(atoll(last), &e) && !e.file && (e.played || !e.position)) memset(&now, 0, sizeof now); // over, and its file is gone
    episode_clear(&e);
    free(last);
}

static void remember(void)
{
    char text[24];
    snprintf(text, sizeof text, "%lld", (long long)now.id);
    storage_set_setting(ui.storage, "playing", text);
}

static void cannot(PlayerResult r)
{
    ui_message(W("It cannot be played"), r == PLAYER_NO_FILE ? W("Its file is not on the SD card any more. Please download it again.")
        : r == PLAYER_UNKNOWN ? W("MP3, AAC (.m4a) and Opus can be played, and this file is something else, or damaged.")
        : r == PLAYER_NO_SOUND ? W("The console's sound file is missing: /3ds/dspfirm.cdc. The program DSP1 makes it, once.")
        : W("There is not enough memory."));
}

// ---- chapters ----

static void look_for_chapters(void)
{
    platform_doing("looking for chapters");
    chapter_list_free(&now.chapters);
    app_chapters(ui.app, now.id, now.stream, &now.chapters);
    platform_doing("in a page");
    now.chapters_known = true;
    awake = 3;
}

const ChapterList *playing_chapters(void)
{
    if (now.id && !now.chapters_known && !library_busy) look_for_chapters();
    return &now.chapters;
}
int playing_chapter(void)
{
    const int at = playing_position();
    int in = -1;
    for (int i = 0; i < now.chapters.count && now.chapters.items[i].start <= at; i++) in = i;
    return in;
}

// ---- the time to sleep ----

void playing_set_sleep(int minutes)
{
    sleep_end = minutes == SLEEP_END;
    sleep_left = minutes > 0 ? minutes * 60 : 0;
    awake = 3;
}
int playing_sleep(void) { return sleep_end ? SLEEP_END : (int)(sleep_left + .99); }

static bool time_passes(void) // true: they sleep now
{
    static u64 before;
    const u64 time = osGetTime();
    const double passed = time - before < 2000 ? (time - before) / 1000. : 0; // longer: the HOME menu was open
    before = time;
    if (!now.sounding || player_waiting() || player_ended()) return false;
    now.heard += passed;
    if (sleep_left <= 0) return false;
    sleep_left -= passed;
    if (sleep_left > 0) return false;
    sleep_left = 0;
    return true;
}

// ---- while it arrives ----

static bool load(int64_t id) // plays it as soon as enough is there
{
    if (now.sounding) sound(false);
    if (!downloads_first(id)) return false;
    now.loading = true;
    now.need = 0;
    now.changes = -1;
    awake = 3;
    return true;
}

static void loading_step(void)
{
    Stream *s = downloads_stream(now.id);
    if (now.changes != downloads_changes()) { // did it fail?
        now.changes = downloads_changes();
        const int error = storage_download_error(ui.storage, now.id);
        if (error > 0) {
            char text[240];
            now.loading = false;
            downloads_text(now.id, error, text, sizeof text);
            ui_message(W("It cannot be loaded"), text);
            return;
        }
    }
    if (!s || !stream_size(s) || (stream_have(s) < now.need && !stream_complete(s))) return;
    platform_doing("opening what has arrived");
    const PlayerResult r = player_open_stream(s, now.position);
    platform_doing("in a page");
    if (r == PLAYER_WAIT) { // the first time it tells how much is needed: the beginning, up to the place they were at, or tables at the end
        const int64_t have = stream_have(s), size = stream_size(s), missed = stream_missed(s, true), place = now.length > 0 ? size * now.position / now.length : 0;
        int64_t need = have + (64 << 10);
        if (missed > need) need = missed;
        if (place + (144 << 10) > need) need = place + (144 << 10);
        now.need = need < size ? need : size;
        return;
    }
    now.loading = false;
    if (r != PLAYER_OK) { cannot(r); return; }
    stream_release(now.stream);
    now.stream = stream_hold(s);
    now.restarts = stream_restarts(s);
    now.chapters_known = false; // they may have arrived
    remember();
    sound(true);
    health("streams");
    now.changes = downloads_changes();
}

bool playing_loads(void) { return now.loading || (now.sounding && player_waiting()); }
int playing_arrived(void)
{
    if (player_is_open()) return !now.stream || stream_complete(now.stream) ? -1 : (int)player_arrived();
    Stream *s = now.loading ? downloads_stream(now.id) : NULL;
    return s && stream_size(s) ? (int)(now.length * stream_have(s) / stream_size(s)) : now.loading ? 0 : -1;
}

static bool open_it(int64_t id, bool quiet)
{
    if (now.id == id && player_is_open()) { sound(true); return true; }
    if (now.id == id && now.loading) return true;
    if (now.id != id) playing_close();
    Episode e = { 0 };
    PlayerResult r = PLAYER_NO_FILE;
    const bool known = know(id, &e);
    if (known && e.file) r = player_open(e.file, e.position);
    episode_clear(&e);
    if (r == PLAYER_OK) {
        remember();
        sound(true);
        health("opened");
        return true;
    }
    if (r == PLAYER_NO_FILE) {
        storage_set_file(ui.storage, id, NULL);
        if (known && !quiet && load(id)) return true;
        memset(&now, 0, sizeof now);
    }
    if (!quiet) cannot(r);
    return false;
}

bool playing_start(int64_t id) { return open_it(id, false); }

// The end of an episode: the queue goes on.
static void over(void)
{
    const int64_t id = now.id;
    platform_awake(true); // or the console would fall asleep between two episodes when its lid is closed
    save();
    const bool stay = sleep_end;
    sleep_end = false;
    if (delete_played) playing_close(); // its file goes
    int64_t next = app_finished(ui.app, id, delete_played);
    if (now.sounding) sound(false);
    for (int tries = 0; play_next && !stay && next && tries < 20; tries++) {
        if (open_it(next, true)) break;
        storage_queue_remove(ui.storage, next); // its file is gone, or cannot be played
        next = app_finished(ui.app, id, false);
    }
    platform_awake(false);
    awake = 3;
}

void playing_toggle(void)
{
    if (!now.id) return;
    if (now.loading) { now.loading = false; awake = 3; } // the download goes on
    else if (!now.sounding) { if (player_ended()) player_seek(0); playing_start(now.id); }
    else { sound(false); if (!library_busy) save(); }
}

bool playing_sounds(void) { return now.sounding || now.loading; }

void playing_seek(double seconds)
{
    if (now.loading) return;
    if (!player_is_open() && (!playing_start(now.id) || now.loading)) return;
    double most = player_duration() - 1;
    platform_doing("skipping");
    player_seek(seconds > most ? most : seconds < 0 ? 0 : seconds);
    awake = 3;
}

void playing_step(void) // from tick, on every page
{
    static bool shown_closed;
    platform_doing("asking about the lid");
    bool closed = platform_lid_closed();
    platform_doing("in a page");
    if (closed != shown_closed) { shown_closed = closed; awake = 3; }
    if (closed) awake = 0;
    static u64 drawn;
    if (playing_loads() && !closed && !awake && osGetTime() - drawn > 700) { drawn = osGetTime(); awake = 1; }
    if (now.loading && !library_busy) loading_step();
    if (time_passes()) { sound(false); if (!library_busy) save(); }
    static int64_t finished;
    if (finished != downloads_finished() && !library_busy) { // it may have brought a file with chapters
        finished = downloads_finished();
        if (finished == now.id && !now.chapters.count) now.chapters_known = false;
    }
    if (!now.sounding) return;
    if (now.stream && stream_restarts(now.stream) != now.restarts) { // the publisher changed the file meanwhile: begin again at this place
        now.position = (int)player_position();
        sound(false);
        player_close();
        load(now.id);
        return;
    }
    platform_doing("asking the player");
    player_step();
    now.position = (int)player_position();
    platform_doing("in a page");
    if (library_busy) return;
    if (player_waiting() && now.changes != downloads_changes()) {
        now.changes = downloads_changes();
        const int error = storage_download_error(ui.storage, now.id);
        if (error > 0) {
            char text[240];
            sound(false);
            save();
            downloads_text(now.id, error, text, sizeof text);
            ui_message(W("The rest cannot be loaded"), text);
            return;
        }
    }
    if (player_ended()) over();
    else if (abs(now.position - now.saved) >= SAVE_EVERY) save();
}

int playing_position(void) { return player_is_open() ? (int)player_position() : now.position; }

int playing_length(void) { return player_is_open() ? (int)(player_duration() + .5) : now.length; }

void clock_text(int seconds, char *out, size_t size)
{
    if (seconds < 0) seconds = 0;
    if (seconds >= 3600) snprintf(out, size, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else snprintf(out, size, "%d:%02d", seconds / 60, seconds % 60);
}
