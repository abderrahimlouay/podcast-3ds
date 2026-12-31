// Decodes ahead into a ring of buffers that the sound chip plays one after the other.
#include "platform.h"
#include "../playback/stretch.h"
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

enum { BUFFERS = 16, FRAMES = 4608 }; // 1.6 s at 44100 Hz: the SD card pauses at times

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
    bool chip;              // we have the sound chip
    bool interrupted;       // the HOME menu came while it played
    bool drained;           // the file is read to its end
    bool started;           // something was heard since the last seek
    int gaps;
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
    if (!frames) { p.drained = true; return; }
    memset(b, 0, sizeof *b);
    b->data_vaddr = out;
    b->nsamples = (u32)frames;
    DSP_FlushDataCache(out, (u32)(frames * channels) * sizeof *out);
    ndspChnWaveBufAdd(0, b);
    p.next = (index + 1) % BUFFERS;
}

// ---- the sound chip ----
// We have it only while something plays. The HOME menu wants it when it opens, and the console when it goes to sleep;
// taking it away from under a paused player is where the app froze.

static bool take_chip(void) // with the lock
{
    if (p.chip) return true;
    if (R_FAILED(ndspInit())) return false;
    float mix[12] = { 1, 1 };
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_POLYPHASE);
    ndspChnSetRate(0, (float)audio_rate(p.audio));
    ndspChnSetFormat(0, audio_channels(p.audio) == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
    ndspChnSetMix(0, mix);
    ndspChnSetPaused(0, p.paused);
    return p.chip = true;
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

static void leave_chip(void) // with the lock
{
    if (!p.chip) return;
    const double place = place_now();
    ndspChnSetPaused(0, true);
    go_to(place); // what was decoded ahead is lost
    ndspExit();
    p.chip = false;
}

static void hook(APT_HookType type, void *unused)
{
    (void)unused;
    if (type == APTHOOK_ONSUSPEND) { // the first thread, before the HOME menu opens
        platform_doing("HOME: giving the sound chip back");
        if (p.audio) {
            LightLock_Lock(&p.lock);
            if (p.chip && !p.paused) p.interrupted = true;
            leave_chip();
            LightLock_Unlock(&p.lock);
        }
        platform_doing("HOME: the menu is open");
    }
    if (type == APTHOOK_ONRESTORE) platform_doing("HOME: coming back");
}

void player_step(void)
{
    if (!p.interrupted) return;
    LightLock_Lock(&p.lock);
    p.interrupted = false;
    take_chip();
    LightLock_Unlock(&p.lock);
}

static void work(void *unused)
{
    (void)unused;
    while (!p.stop) {
        bool rest = true;
        doing = "waits for its lock";
        LightLock_Lock(&p.lock);
        if (p.chip && !p.ended && !p.drained && !waiting(&p.buffers[p.next])) {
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
    Audio *audio;
    AudioResult result = audio_open(path, &audio);
    if (result != AUDIO_OK) return result == AUDIO_NO_FILE ? PLAYER_NO_FILE : result == AUDIO_UNKNOWN ? PLAYER_UNKNOWN : PLAYER_NO_MEMORY;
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
    if (!take_chip()) { player_close(); return PLAYER_NO_SOUND; }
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
    leave_chip();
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
    p.interrupted = false;
    if (paused) leave_chip();
    else if (take_chip()) ndspChnSetPaused(0, false);
    LightLock_Unlock(&p.lock);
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

void player_seek(double seconds) { seek(seconds, speed); }
void player_set_speed(double wanted) { if (wanted != speed) seek(player_position(), wanted); }

PlayerHealth player_health(void)
{
    return (PlayerHealth){ p.decoded ? (int)(p.busy * 100 / p.decoded) : 0, p.gaps };
}
