// MP3. dr_mp3 decodes single frames; finding them, the duration and seeking are here, because its own seeking
// reads the file from the start, which takes the console minutes in a long episode.
#include "decoder.h"
#include <stdlib.h>
#include <string.h>
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "dr_mp3.h"
#pragma GCC diagnostic pop

enum { BLOCK = 32 << 10, SECOND_LIMIT = 24 * 3600 };

typedef struct {
    Audio audio;
    int64_t next;          // file offset behind data[filled]
    int64_t start, end;    // where the frames are in the file
    int64_t at;            // file offset of data[used]
    int used, filled;
    int samples;           // in a frame
    uint32_t frame_kind;   // the bits that all frames of a file share
    int64_t frame;         // number of the next one
    bool constant;         // every frame has the same bit rate
    bool has_table;
    uint8_t table[100];    // where each hundredth of the time is, in 256ths of the file
    double bytes_per_frame;
    uint32_t *seen;        // offset of the first frame of each second that was read, from `start`. 0: not read
    int seconds;
    drmp3dec decoder;
    int16_t pcm[1152 * 2];
    uint8_t data[BLOCK];
} Mp3;

typedef struct { int size, rate, channels, samples, kbps; } Frame;

static bool parse(const uint8_t *h, Frame *f)
{
    static const short rates[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };  // MPEG 1
    static const short low_rates[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 }; // 2 and 2.5
    static const int hertz[] = { 44100, 48000, 32000 };
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return false;
    int version = h[1] >> 3 & 3, layer = h[1] >> 1 & 3, bits = h[2] >> 4, rate = h[2] >> 2 & 3;
    if (version == 1 || layer != 1 || bits == 0 || bits == 15 || rate == 3) return false;
    f->kbps = (version == 3 ? rates : low_rates)[bits];
    f->rate = hertz[rate] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    f->samples = version == 3 ? 1152 : 576;
    f->channels = h[3] >> 6 == 3 ? 1 : 2;
    f->size = f->samples / 8 * f->kbps * 1000 / f->rate + (h[2] >> 1 & 1);
    return true;
}
static uint32_t kind(const uint8_t *h) { return h[1] & 0xFE ? (uint32_t)(h[1] & 0xFE) << 8 | (h[2] & 0x0C) : 0; }
static uint32_t big(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// ---- reading ----

static void go(Mp3 *a, int64_t offset)
{
    int64_t inside = offset - a->at + a->used;
    if (inside >= 0 && inside <= a->filled) a->used = (int)inside; // it is in memory
    else { a->next = offset; a->used = a->filled = 0; }
    a->at = offset;
}

static bool have(Mp3 *a, int bytes) // at data + used
{
    if (a->filled - a->used >= bytes) return true;
    memmove(a->data, a->data + a->used, (size_t)(a->filled - a->used));
    a->filled -= a->used;
    a->used = 0;
    // Whole sectors: the SD card is much faster that way.
    const size_t got = stream_read(a->audio.stream, a->next, a->data + a->filled, (size_t)(BLOCK - a->filled) & ~(size_t)511);
    a->filled += (int)got;
    a->next += (int64_t)got;
    return a->filled >= bytes;
}

static void step(Mp3 *a, int bytes) { a->used += bytes; a->at += bytes; }

// Goes to the next real frame; what looks like one must be followed by another. false: there is none.
static bool find(Mp3 *a, Frame *f)
{
    for (; a->at < a->end && have(a, 4); step(a, 1)) {
        const uint8_t *h = a->data + a->used;
        Frame next;
        if (!parse(h, f) || (a->frame_kind && kind(h) != a->frame_kind)) continue;
        if (a->at + f->size >= a->end) return a->at + f->size == a->end && have(a, f->size); // the last one
        if (!have(a, f->size + 4)) continue;
        h = a->data + a->used;
        if (parse(h + f->size, &next) && kind(h + f->size) == kind(h)) return true;
        if (a->frame_kind && !memcmp(h + f->size, "TAG", 3)) return true; // the end of a file that had not arrived when it was opened
        // A cut or damaged place: enough when it goes on from a frame we knew.
        if (a->frame_kind && a->at + f->size + 4 >= a->end) return true;
    }
    return false;
}

// ---- opening ----

static void skip_tags(Mp3 *a) // ID3 at the beginning; the cover picture in it can be larger than a minute of sound
{
    while (have(a, 10) && !memcmp(a->data + a->used, "ID3", 3)) {
        const uint8_t *t = a->data + a->used;
        int64_t size = 10 + ((int64_t)(t[6] & 127) << 21 | (t[7] & 127) << 14 | (t[8] & 127) << 7 | (t[9] & 127)) + (t[5] & 16 ? 10 : 0);
        go(a, a->at + size);
    }
}

// The first frame can hold a description of the file instead of sound.
static bool describe(Mp3 *a, const Frame *f, int64_t *frames)
{
    const uint8_t *h = a->data + a->used;
    int side = f->samples == 1152 ? (f->channels == 2 ? 32 : 17) : (f->channels == 2 ? 17 : 9);
    const uint8_t *x = h + 4 + side + (h[1] & 1 ? 0 : 2), *v = h + 4 + 32, *end = h + f->size;
    if (x + 120 <= end && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4))) {
        uint32_t flags = big(x + 4);
        a->constant = *x == 'I';
        const uint8_t *p = x + 8;
        if (flags & 1) { *frames = big(p); p += 4; }
        if (flags & 2) p += 4;
        if (flags & 4) { memcpy(a->table, p, 100); a->has_table = !a->constant; }
        return true;
    }
    if (v + 26 <= end && !memcmp(v, "VBRI", 4)) { *frames = big(v + 14); a->constant = false; return true; }
    return false;
}

// ---- playing ----

static void remember(Mp3 *a)
{
    int second = (int)(a->frame * a->samples / a->audio.rate);
    if (second < a->seconds && !a->seen[second]) a->seen[second] = (uint32_t)(a->at - a->start) + 1;
}

static int read_it(Audio *audio, int16_t *out)
{
    Mp3 *a = (Mp3 *)audio;
    Frame f;
    while (find(a, &f)) {
        drmp3dec_frame_info info = { 0 };
        remember(a);
        int n = drmp3dec_decode_frame(&a->decoder, a->data + a->used, f.size, a->pcm, &info);
        step(a, f.size);
        a->frame++;
        if (n <= 0) continue; // the first frames after a seek need the ones before them
        if (info.channels == a->audio.channels) memcpy(out, a->pcm, (size_t)n * (size_t)a->audio.channels * sizeof *out);
        else if (a->audio.channels == 2) for (int i = 0; i < n; i++) out[i * 2] = out[i * 2 + 1] = a->pcm[i];
        else for (int i = 0; i < n; i++) out[i] = (int16_t)((a->pcm[i * 2] + a->pcm[i * 2 + 1]) / 2);
        return n;
    }
    return 0;
}

static void seek_it(Audio *audio, double seconds)
{
    Mp3 *a = (Mp3 *)audio;
    int64_t wanted = (int64_t)(seconds * a->audio.rate / a->samples);
    int second = (int)seconds;
    double ahead = (double)(wanted - a->frame) * a->samples / a->audio.rate;
    if (wanted == 0) { go(a, a->start); a->frame = 0; }
    else if (a->constant) {
        go(a, a->start + (int64_t)(wanted * a->bytes_per_frame)); // padding makes frames differ by one byte: find() corrects it
        a->frame = wanted;
        if (a->at > a->start) go(a, a->at - 1);
    } else {
        // Known places first, so that going back and forth by some seconds is exact.
        while (second > 0 && (second >= a->seconds || !a->seen[second]) && second > (int)seconds - 60) second--;
        if (second < a->seconds && a->seen[second]) {
            if (ahead < 0 || ahead > seconds - second) {
                go(a, a->start + a->seen[second] - 1);
                a->frame = ((int64_t)second * a->audio.rate + a->samples - 1) / a->samples;
            }
        } else if (ahead < 0 || ahead > 60) {
            double part = seconds / a->audio.duration;
            if (a->has_table) {
                int i = (int)(part * 100);
                if (i > 99) i = 99;
                double low = a->table[i], high = i < 99 ? a->table[i + 1] : 256;
                part = (low + (high - low) * (part * 100 - i)) / 256;
            }
            go(a, a->start + (int64_t)(part * (double)(a->end - a->start)));
            a->frame = wanted;
        }
        Frame f; // the rest from frame to frame
        while (a->frame < wanted && find(a, &f)) { remember(a); step(a, f.size); a->frame++; }
    }
    drmp3dec_init(&a->decoder);
}

static double position(const Audio *audio) { const Mp3 *a = (const Mp3 *)audio; return (double)a->frame * a->samples / audio->rate; }

static void close_it(Audio *audio)
{
    Mp3 *a = (Mp3 *)audio;
    free(a->seen);
    free(a);
}

static int64_t offset(const Audio *audio) { return ((const Mp3 *)audio)->at; }

static const Decoder MP3 = { close_it, read_it, seek_it, position, offset };

AudioResult mp3_open(Stream *stream, Audio **out)
{
    Frame f;
    Mp3 *a = calloc(1, sizeof *a);
    *out = NULL;
    if (!a) return AUDIO_NO_MEMORY;
    a->audio.decoder = &MP3;
    a->audio.stream = stream;
    a->end = stream_size(stream);
    if (a->end > 128) {
        uint8_t tag[3];
        if (stream_read(stream, a->end - 128, tag, 3) == 3 && !memcmp(tag, "TAG", 3)) a->end -= 128;
    }
    skip_tags(a);
    int64_t search_end = a->end, sound = a->at, frames = 0;
    if (a->end > sound + (1 << 20)) a->end = sound + (1 << 20); // a video or a web page: do not search all of it
    bool found = find(a, &f);
    a->end = search_end;
    if (!found) { close_it(&a->audio); return AUDIO_UNKNOWN; }
    a->frame_kind = kind(a->data + a->used);
    a->audio.rate = f.rate; a->audio.channels = f.channels; a->samples = f.samples;
    a->constant = true;
    a->start = a->at;
    if (describe(a, &f, &frames)) {
        step(a, f.size);
        if (!find(a, &f)) { close_it(&a->audio); return AUDIO_UNKNOWN; }
        a->start = a->at;
    }
    a->bytes_per_frame = a->samples / 8.0 * f.kbps * 1000 / f.rate;
    if (frames > 0 && !a->constant) a->bytes_per_frame = (double)(a->end - a->start) / frames;
    if (frames <= 0 || a->constant) frames = (int64_t)((a->end - a->start) / a->bytes_per_frame + 0.5);
    a->audio.duration = (double)frames * a->samples / a->audio.rate;
    a->seconds = a->audio.duration < SECOND_LIMIT ? (int)a->audio.duration + 2 : SECOND_LIMIT;
    a->seen = calloc((size_t)a->seconds, sizeof *a->seen);
    if (!a->seen) { close_it(&a->audio); return AUDIO_NO_MEMORY; }
    drmp3dec_init(&a->decoder);
    *out = &a->audio;
    return AUDIO_OK;
}
