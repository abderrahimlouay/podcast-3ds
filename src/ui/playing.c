// The episode that is being played, on every page: remembers the place, and notices the end.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "screen.h"
#include "../platform/platform.h"

enum { SAVE_EVERY = 30 }; // seconds; more often would only wear the SD card

static struct { int64_t id, feed; char title[200], podcast[100]; int position, saved, length; bool sounding; } now;
bool library_busy, play_next = true, delete_played;
static int speed = 100; // percent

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
    fprintf(f, "%lld %s, episode %lld at %d s of %d: load %d%%, gaps %d, chip %d ms, lid %s, speed %d%%\n", (long long)time(NULL), when, (long long)now.id,
        (int)player_position(), (int)player_duration(), h.load, h.gaps, h.slowest, platform_lid_closed() ? "closed" : "open", playing_speed());
    fclose(f);
}

static void save(void)
{
    if (!now.id || !player_is_open()) return;
    now.position = (int)player_position();
    if (now.position == now.saved) return;
    platform_doing("saving the place");
    health(now.sounding ? "playing" : "paused");
    if (app_listened(ui.app, now.id, now.position, (int)(player_duration() + .5), time(NULL))) now.saved = now.position;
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
    memset(&now, 0, sizeof now);
}

static bool know(int64_t id, Episode *e)
{
    Feed f;
    bool ok = storage_episode(ui.storage, id, e) && e->file;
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
    if (last) know(atoll(last), &e);
    episode_clear(&e);
    free(last);
}

static bool open_it(int64_t id, bool quiet)
{
    if (now.id == id && player_is_open()) { sound(true); return true; }
    if (now.id != id) playing_close();
    Episode e = { 0 };
    PlayerResult r = PLAYER_NO_FILE;
    if (know(id, &e)) r = player_open(e.file, e.position);
    episode_clear(&e);
    if (r == PLAYER_OK) {
        char text[24];
        snprintf(text, sizeof text, "%lld", (long long)id);
        storage_set_setting(ui.storage, "playing", text);
        sound(true);
        health("opened");
        return true;
    }
    if (r == PLAYER_NO_FILE) { storage_set_file(ui.storage, id, NULL); memset(&now, 0, sizeof now); }
    if (!quiet) ui_message("It cannot be played", r == PLAYER_NO_FILE ? "Its file is not on the SD card any more. Please download it again."
        : r == PLAYER_UNKNOWN ? "MP3, AAC (.m4a) and Opus can be played, and this file is something else, or damaged."
        : r == PLAYER_NO_SOUND ? "The console's sound file is missing: /3ds/dspfirm.cdc. The program DSP1 makes it, once."
        : "There is not enough memory.");
    return false;
}

bool playing_start(int64_t id) { return open_it(id, false); }

// The end of an episode: the queue goes on.
static void over(void)
{
    const int64_t id = now.id;
    platform_awake(true); // or the console would fall asleep between two episodes when its lid is closed
    save();
    if (delete_played) playing_close(); // its file goes
    int64_t next = app_finished(ui.app, id, delete_played);
    if (now.sounding) sound(false);
    for (int tries = 0; play_next && next && tries < 20; tries++) {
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
    if (!now.sounding) { if (player_ended()) player_seek(0); playing_start(now.id); }
    else { sound(false); if (!library_busy) save(); }
}

bool playing_sounds(void) { return now.sounding; }

void playing_seek(double seconds)
{
    if (!player_is_open() && !playing_start(now.id)) return;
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
    if (!now.sounding) return;
    platform_doing("asking the player");
    player_step();
    now.position = (int)player_position();
    platform_doing("in a page");
    if (library_busy) return;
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
