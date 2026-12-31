// Decodes ahead into a ring of buffers that the sound chip plays one after the other.
#include "platform.h"
#include "../playback/stretch.h"
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

enum { AHEAD = 64 << 10, AGAIN = 256 << 10 }; // bytes that must be there to decode on; and after the sound had to stop, twice that after the first time
enum { BUFFERS = 48, FRAMES = 4608 }; // 5 s at 44100 Hz: the SD card pauses at times, and holds up everything

static struct {
    LightLock lock; // for everything below, between the thread and the rest of the app
    Thread thread;
    Audio *audio;
    Stretch *stretch;
    ndspWaveBuf buffers[BUFFERS];
    double starts[BUFFERS]; // the place in the episode where each begins
    int16_t *samples;
    int next;
    double place;           // when nothing plays
    volatile bool stop, paused, ended;
    volatile bool chip;      // we have the sound chip
    volatile bool changing;  // it is being taken or given back
    volatile bool suspended; // the HOME menu is open
    int slowest;             // ms to get the chip
    bool drained;           // the file is read to its end
    bool started;           // something was heard since the last seek
    volatile bool hungry;   // the sound stopped, because the network is too slow
    int gaps, waits;
    u64 busy, decoded;      // ticks spent, and ticks of sound made
} p;
static double speed = 1;
static const char *volatile doing = "none";
const char *player_doing(void) { return doing; }

static bool waiting(const ndspWaveBuf *b) { return b->status == NDSP_WBUF_QUEUED || b->status == NDSP_WBUF_PLAYING; }

static int queued(void)
{
    int n = 0;
    for (int i = 0; i < BUFFERS; i++) n += waiting(&p.buffers[i]);
    return n;
}

static void fill(ndspWaveBuf *b, int index)
{
    const int channels = audio_channels(p.audio), rate = audio_rate(p.audio);
    int16_t *out = p.samples + (size_t)index * FRAMES * 2;
    u64 before = svcGetSystemTick();
    p.starts[index] = stretch_position(p.stretch);
    const int frames = stretch_read(p.stretch, out, FRAMES);
    p.busy += svcGetSystemTick() - before;
    p.decoded += (u64)frames * SYSCLOCK_ARM11 / (u32)rate;
    if (!frames) {
        if (audio_ready(p.audio, 1 << 30)) p.drained = true; // all of it is there: this is the end
        else { stretch_seek(p.stretch, p.starts[index]); p.hungry = true; }
        return;
    }
    memset(b, 0, sizeof *b);
    b->data_vaddr = out;
    b->nsamples = (u32)frames;
    DSP_FlushDataCache(out, (u32)(frames * channels) * sizeof *out);
    ndspChnWaveBufAdd(0, b);
    p.next = (index + 1) % BUFFERS;
}

// ---- the sound chip ----
// We have it only while something plays: the HOME menu wants it when it opens, and the console when it goes to sleep, and
// the app froze when they had to take it. Getting it can last seconds after the HOME menu, so the thread below does that,
// without the lock. Only player_open and player_close do it themselves, when there is no thread.

static void take_chip(void)
{
    p.changing = true;
    const u64 before = osGetTime();
    const bool ok = R_SUCCEEDED(ndspInit());
    const int ms = (int)(osGetTime() - before);
    if (ms > p.slowest) p.slowest = ms;
    LightLock_Lock(&p.lock);
    if (ok) {
        float mix[12] = { 1, 1 };
        ndspSetOutputMode(NDSP_OUTPUT_STEREO);
        ndspChnReset(0);
        ndspChnSetInterp(0, NDSP_INTERP_POLYPHASE);
        ndspChnSetRate(0, (float)audio_rate(p.audio));
        ndspChnSetFormat(0, audio_channels(p.audio) == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        ndspChnSetMix(0, mix);
        ndspChnSetPaused(0, p.paused);
        p.chip = true;
    }
    p.changing = false;
    LightLock_Unlock(&p.lock);
}

static double place_now(void) // with the lock
{
    for (int i = 0; i < BUFFERS && p.chip && !p.ended; i++) if (p.buffers[i].status == NDSP_WBUF_PLAYING)
        p.place = p.starts[i] + ndspChnGetSamplePos(0) * speed / audio_rate(p.audio);
    return p.place;
}

static void go_to(double seconds) // with the lock: decodes from here
{
    if (p.chip) ndspChnWaveBufClear(0);
    memset(p.buffers, 0, sizeof p.buffers);
    p.next = 0;
    stretch_seek(p.stretch, seconds);
    p.drained = p.started = false;
}

static void leave_chip(void)
{
    LightLock_Lock(&p.lock);
    const double place = place_now();
    ndspChnSetPaused(0, true);
    go_to(place); // what was decoded ahead is lost
    p.changing = true;
    p.chip = false;
    LightLock_Unlock(&p.lock);
    ndspExit();
    p.changing = false;
}

static void hook(APT_HookType type, void *unused)
{
    (void)unused;
    if (type == APTHOOK_ONSUSPEND) { // the first thread, before the HOME menu opens
        platform_doing("HOME: giving the sound chip back");
        p.suspended = true;
        while (p.thread && (p.chip || p.changing)) svcSleepThread(2 * 1000 * 1000);
        platform_doing("HOME: the menu is open");
    }
    if (type == APTHOOK_ONRESTORE) platform_doing("HOME: coming back");
}

void player_step(void) { p.suspended = false; }

static void work(void *unused)
{
    (void)unused;
    while (!p.stop) {
        bool rest = true;
        p.changing = true; // before looking: the HOME menu waits until this is false
        const bool wanted = !p.paused && !p.suspended;
        if (wanted != p.chip) {
            doing = wanted ? "takes the sound chip" : "gives the sound chip back";
            if (wanted) take_chip(); else leave_chip();
            p.changing = false;
            if (wanted && !p.chip) svcSleepThread(500 * 1000 * 1000); // and tries again
        }
        p.changing = false;
        doing = "waits for its lock";
        LightLock_Lock(&p.lock);
        doing = "asks what has arrived";
        const bool room = p.chip && !p.ended && !p.drained && !waiting(&p.buffers[p.next]);
        const bool fed = room && audio_ready(p.audio, p.hungry ? AGAIN << (p.waits > 1) : AHEAD);
        if (room && !fed && !p.hungry && !queued()) { p.hungry = true; p.waits++; p.started = false; }
        if (fed) {
            p.hungry = false;
            if (p.started && !p.paused && !queued()) p.gaps++;
            doing = "decodes";
            fill(&p.buffers[p.next], p.next);
            if (queued() >= BUFFERS / 2) p.started = true;
            rest = false;
        }
        if (p.chip && p.drained && !p.ended && !queued()) { p.ended = true; p.paused = true; p.place = audio_duration(p.audio); }
        if (queued() >= BUFFERS / 4) rest = true; // enough for now: the screens get their turn
        LightLock_Unlock(&p.lock);
        doing = "rests";
        svcSleepThread(rest ? 20 * 1000 * 1000 : 100 * 1000);
    }
    doing = "none";
}

PlayerResult player_open(const char *path, double seconds)
{
    player_close();
    Stream *s = stream_file(path);
    if (!s) return PLAYER_NO_FILE;
    PlayerResult r = player_open_stream(s, seconds);
    stream_release(s);
    return r;
}

PlayerResult player_open_stream(Stream *stream, double seconds)
{
    player_close();
    Audio *audio;
    AudioResult result = audio_open_stream(stream, &audio);
    if (result == AUDIO_OK && seconds > audio_arrived(audio) && !stream_complete(stream)) { audio_close(audio); return PLAYER_WAIT; }
    if (result != AUDIO_OK) return result == AUDIO_WAIT ? PLAYER_WAIT : result == AUDIO_NO_FILE ? PLAYER_NO_FILE : result == AUDIO_UNKNOWN ? PLAYER_UNKNOWN : PLAYER_NO_MEMORY;
    static aptHookCookie cookie;
    static bool hooked;
    if (!hooked) aptHook(&cookie, hook, NULL);
    hooked = true;
    memset(&p, 0, sizeof p);
    LightLock_Init(&p.lock);
    p.audio = audio;
    p.samples = linearAlloc(BUFFERS * FRAMES * 2 * sizeof *p.samples);
    p.stretch = stretch_new(audio);
    if (!p.samples || !p.stretch) { player_close(); return PLAYER_NO_MEMORY; }
    stretch_set_speed(p.stretch, speed);
    stretch_seek(p.stretch, seconds);
    p.place = audio_position(audio);
    p.paused = true;
    take_chip(); // here, to know at once when it cannot be had
    if (!p.chip) { player_close(); return PLAYER_NO_SOUND; }
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    p.thread = threadCreate(work, NULL, 128 << 10, priority - 1, -2, false); // before the screens: they can wait, the sound cannot
    if (!p.thread) { player_close(); return PLAYER_NO_MEMORY; }
    return PLAYER_OK;
}

void player_close(void)
{
    if (!p.audio) return;
    p.stop = true;
    if (p.thread) { threadJoin(p.thread, U64_MAX); threadFree(p.thread); }
    if (p.chip) leave_chip();
    stretch_free(p.stretch);
    audio_close(p.audio);
    linearFree(p.samples);
    memset(&p, 0, sizeof p);
}

bool player_is_open(void) { return p.audio != NULL; }
bool player_paused(void) { return p.paused; }
bool player_ended(void) { return p.ended; }
double player_duration(void) { return p.audio ? audio_duration(p.audio) : 0; }

void player_pause(bool paused)
{
    if (!p.audio || (p.ended && !paused)) return;
    LightLock_Lock(&p.lock);
    p.paused = paused;
    if (p.chip) ndspChnSetPaused(0, paused);
    if (paused) place_now();
    LightLock_Unlock(&p.lock);
    while (paused && p.thread && p.chip) svcSleepThread(2 * 1000 * 1000); // the console may go to sleep right after this
}

double player_position(void)
{
    if (!p.audio) return 0;
    LightLock_Lock(&p.lock);
    double place = place_now();
    LightLock_Unlock(&p.lock);
    return place;
}

static void seek(double seconds, double at_speed)
{
    if (!p.audio) { speed = at_speed; return; }
    LightLock_Lock(&p.lock);
    speed = at_speed;
    stretch_set_speed(p.stretch, speed);
    go_to(seconds);
    p.place = audio_position(p.audio);
    p.ended = false;
    LightLock_Unlock(&p.lock);
}

bool player_waiting(void) { return p.audio && p.hungry && !p.paused; }
double player_arrived(void) { return p.audio ? audio_arrived(p.audio) : 0; }

void player_seek(double seconds)
{
    const double most = player_arrived();
    seek(seconds > most ? most : seconds, speed);
}
void player_set_speed(double wanted) { if (wanted != speed) seek(player_position(), wanted); }

PlayerHealth player_health(void)
{
    return (PlayerHealth){ p.decoded ? (int)(p.busy * 100 / p.decoded) : 0, p.gaps, p.slowest, p.waits };
}
