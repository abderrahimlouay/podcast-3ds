// AAC in an MP4 file. The boxes and tables of the file are read here; the frames are decoded by Fraunhofer's library.
#include "decoder.h"
#include <aacdecoder_lib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST_FRAMES = 4 << 20, MOST_SIZE = 8192, WARM_UP = 2 }; // a frame needs the ones before it

typedef struct {
    Audio audio;
    FILE *file;
    int64_t size, at;    // of the file, and where it is read
    HANDLE_AACDECODER aac;
    uint32_t frames, chunks, frame; // frame: the next to decode
    uint16_t *sizes;     // of each frame
    uint32_t *offsets, *firsts; // of each chunk: where it is, and its first frame
    uint32_t chunk, inside; // the chunk of `frame`, and where in it the frame begins
    int length;          // samples in a frame, each channel
    int skip;            // frames that are decoded only to warm up
    int ready, given;    // samples in pcm, and how many of them audio_read gave
    int16_t pcm[2048 * 8]; // the library needs room for more channels than it gives
} Mp4;

static uint32_t big(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static bool get(Mp4 *m, int64_t at, void *out, size_t n)
{
    if (at < 0 || at > m->size || (int64_t)n > m->size - at) return false; // the console gives an error for reading past the end
    if (at != m->at && fseek(m->file, (long)at, SEEK_SET)) return false;
    size_t got = fread(out, 1, n, m->file);
    m->at = at + (int64_t)got;
    return got == n;
}

// ---- boxes ----

typedef struct { int64_t begin, end; } Box;

static bool next_box(Mp4 *m, int64_t *at, int64_t end, const char *type, Box *box)
{
    uint8_t h[16];
    while (*at + 8 <= end && get(m, *at, h, 8)) {
        int64_t size = big(h), head = 8;
        if (size == 1) {
            if (!get(m, *at + 8, h + 8, 8)) return false;
            size = (int64_t)((uint64_t)(big(h + 8) & 0x7FFFFFFF) << 32 | big(h + 12));
            head = 16;
        } else if (size == 0) size = end - *at;
        if (size < head || size > end - *at) return false;
        *box = (Box){ *at + head, *at + size };
        *at += size;
        if (!memcmp(h + 4, type, 4)) return true;
    }
    return false;
}

static bool inner(Mp4 *m, Box outer, const char *type, Box *box)
{
    int64_t at = outer.begin;
    return next_box(m, &at, outer.end, type, box);
}

// ---- tables ----

// The rows of a table are read in blocks; one by one would take the SD card minutes.
typedef struct { Mp4 *m; int64_t at, end; int row, used, filled; uint8_t data[6000]; } Rows;
static const uint8_t *row(Rows *r)
{
    if (r->used + r->row > r->filled) {
        int64_t n = r->end - r->at, most = (int64_t)(sizeof r->data) / r->row * r->row;
        if (n > most) n = most;
        if (n < r->row || !get(r->m, r->at, r->data, (size_t)n)) return NULL;
        r->at += n; r->used = 0; r->filled = (int)n;
    }
    r->used += r->row;
    return r->data + r->used - r->row;
}

static AudioResult tables(Mp4 *m, Box list)
{
    uint8_t h[12];
    Box box;
    AudioResult result = AUDIO_UNKNOWN;
    Rows *r = malloc(sizeof *r);
    const uint8_t *p;
    if (!r) return AUDIO_NO_MEMORY;

    if (!inner(m, list, "stsz", &box) || !get(m, box.begin, h, 12)) goto out;
    uint32_t same = big(h + 4);
    m->frames = big(h + 8);
    if (!m->frames || m->frames > MOST_FRAMES || same > MOST_SIZE) goto out;
    if (!(m->sizes = malloc(m->frames * sizeof *m->sizes))) { result = AUDIO_NO_MEMORY; goto out; }
    *r = (Rows){ .m = m, .at = box.begin + 12, .end = box.end, .row = 4 };
    for (uint32_t i = 0; i < m->frames; i++) {
        uint32_t size = same;
        if (!same) { if (!(p = row(r))) goto out; size = big(p); }
        if (size > MOST_SIZE) goto out;
        m->sizes[i] = (uint16_t)size;
    }

    bool wide = false;
    if (!inner(m, list, "stco", &box)) { wide = true; if (!inner(m, list, "co64", &box)) goto out; }
    if (!get(m, box.begin, h, 8)) goto out;
    m->chunks = big(h + 4);
    if (!m->chunks || m->chunks > m->frames) goto out;
    m->offsets = malloc(m->chunks * sizeof *m->offsets);
    m->firsts = malloc(m->chunks * sizeof *m->firsts);
    if (!m->offsets || !m->firsts) { result = AUDIO_NO_MEMORY; goto out; }
    *r = (Rows){ .m = m, .at = box.begin + 8, .end = box.end, .row = wide ? 8 : 4 };
    for (uint32_t i = 0; i < m->chunks; i++) {
        if (!(p = row(r)) || (wide && big(p))) goto out; // the SD card holds no file over 4 GB
        m->offsets[i] = big(p + (wide ? 4 : 0));
    }

    if (!inner(m, list, "stsc", &box) || !get(m, box.begin, h, 8)) goto out;
    uint32_t rows = big(h + 4), chunk = 0, first = 0, each = 0;
    *r = (Rows){ .m = m, .at = box.begin + 8, .end = box.end, .row = 12 };
    for (uint32_t i = 0; i <= rows; i++) { // each row holds until the chunk that the next one names
        uint32_t until = m->chunks, next = 0;
        if (i < rows) {
            if (!(p = row(r)) || !big(p)) goto out;
            until = big(p) - 1; next = big(p + 4);
        }
        for (; chunk < until && chunk < m->chunks; chunk++) {
            if (first > m->frames || each > m->frames) goto out;
            m->firsts[chunk] = first;
            first += each;
        }
        each = next;
    }
    if (m->firsts[0] || first < m->frames) goto out;
    result = AUDIO_OK;
out:
    free(r);
    return result;
}

// The settings of the decoder are deep inside the "esds" box, whose parts have a tag and a length of 1 to 4 bytes.
static bool settings(Mp4 *m, Box list, uint8_t *out, unsigned *size)
{
    uint8_t d[1024];
    Box box;
    if (!inner(m, list, "stsd", &box)) return false;
    size_t n = (size_t)(box.end - box.begin < (int64_t)sizeof d ? box.end - box.begin : (int64_t)sizeof d);
    if (!get(m, box.begin, d, n)) return false;
    size_t i = 0;
    while (i + 8 < n && memcmp(d + i, "esds", 4)) i++;
    for (i += 8; i + 2 < n; ) {
        uint8_t tag = d[i++];
        size_t length = 0;
        for (int k = 0; k < 4 && i < n; k++) { length = length << 7 | (d[i] & 127); if (!(d[i++] & 128)) break; }
        if (tag == 3) { // the outer part; its flags say what comes before the next one
            if (i + 3 > n) return false;
            uint8_t flags = d[i + 2];
            i += 3 + (flags & 0x80 ? 2 : 0);
            if (flags & 0x40) { if (i >= n) return false; i += 1 + (size_t)d[i]; }
            if (flags & 0x20) i += 2;
        } else if (tag == 4) i += 13;
        else if (tag == 5) {
            if (!length || length > 64 || i + length > n) return false;
            memcpy(out, d + i, length);
            *size = (unsigned)length;
            return true;
        } else i += length;
    }
    return false;
}

// ---- playing ----

static void go(Mp4 *m, uint32_t frame)
{
    uint32_t low = 0, high = m->chunks;
    if (frame > m->frames) frame = m->frames;
    while (high - low > 1) { uint32_t middle = (low + high) / 2; if (m->firsts[middle] <= frame) low = middle; else high = middle; }
    m->chunk = low;
    m->inside = 0;
    for (uint32_t i = m->firsts[low]; i < frame; i++) m->inside += m->sizes[i];
    m->frame = frame;
    m->ready = m->given = 0;
}

static bool decode(Mp4 *m, bool restart) // the next frame, into pcm. false: the end
{
    while (m->frame < m->frames) {
        uint8_t data[MOST_SIZE], *bytes = data;
        const uint32_t frame = m->frame;
        UINT size = m->sizes[frame], left = size;
        while (m->chunk + 1 < m->chunks && m->firsts[m->chunk + 1] <= frame) { m->chunk++; m->inside = 0; }
        if (!get(m, (int64_t)m->offsets[m->chunk] + m->inside, data, size)) { m->frame = m->frames; return false; }
        m->inside += size;
        m->frame++;
        m->ready = m->given = 0;
        if (!size || aacDecoder_Fill(m->aac, &bytes, &size, &left) != AAC_DEC_OK) continue;
        AAC_DECODER_ERROR e = aacDecoder_DecodeFrame(m->aac, m->pcm, sizeof m->pcm / sizeof *m->pcm, restart ? AACDEC_INTR : 0);
        restart = false;
        const CStreamInfo *info = aacDecoder_GetStreamInfo(m->aac);
        if (!IS_OUTPUT_VALID(e) || !info) continue; // damaged
        if (m->audio.rate && (info->sampleRate != m->audio.rate || info->numChannels != m->audio.channels || info->frameSize != m->length)) continue;
        m->audio.rate = info->sampleRate; m->audio.channels = info->numChannels; m->length = info->frameSize; // the first time
        m->ready = info->frameSize;
        return true;
    }
    return false;
}

static int read_it(Audio *a, int16_t *samples)
{
    Mp4 *m = (Mp4 *)a;
    if (m->given >= m->ready && !decode(m, false)) return 0;
    int n = m->ready - m->given;
    if (n > AUDIO_PIECE) n = AUDIO_PIECE;
    memcpy(samples, m->pcm + m->given * a->channels, (size_t)(n * a->channels) * sizeof *samples);
    m->given += n;
    return n;
}

static void seek_it(Audio *a, double seconds)
{
    Mp4 *m = (Mp4 *)a;
    uint32_t wanted = (uint32_t)(seconds * a->rate / m->length), from = wanted > WARM_UP ? wanted - WARM_UP : 0;
    go(m, from);
    for (bool first = true; m->frame < wanted && decode(m, first); first = false) {}
    m->given = m->ready;
}

static double position(const Audio *a)
{
    const Mp4 *m = (const Mp4 *)a;
    return ((double)m->frame * m->length - (m->ready - m->given)) / a->rate;
}

static void close_it(Audio *a)
{
    Mp4 *m = (Mp4 *)a;
    if (m->aac) aacDecoder_Close(m->aac);
    fclose(m->file);
    free(m->sizes); free(m->offsets); free(m->firsts);
    free(m);
}

static const Decoder MP4 = { close_it, read_it, seek_it, position };

AudioResult mp4_open(const char *path, Audio **audio)
{
    Mp4 *m = calloc(1, sizeof *m);
    Box movie, track, media, box, list;
    uint8_t h[12], config[64], *bytes = config;
    unsigned size = 0;
    AudioResult result = AUDIO_UNKNOWN;
    if (!m) return AUDIO_NO_MEMORY;
    if (!(m->file = fopen(path, "rb"))) { free(m); return AUDIO_NO_FILE; }
    setvbuf(m->file, NULL, _IOFBF, 32 << 10);
    fseek(m->file, 0, SEEK_END);
    m->size = m->at = ftell(m->file);
    m->audio.decoder = &MP4;
    if (inner(m, (Box){ 0, m->size }, "moov", &movie))
        for (int64_t at = movie.begin; next_box(m, &at, movie.end, "trak", &track); ) { // chapters and pictures have tracks too
            if (!inner(m, track, "mdia", &media) || !inner(m, media, "hdlr", &box) || !get(m, box.begin, h, 12) || memcmp(h + 8, "soun", 4)) continue;
            if (!inner(m, media, "minf", &box) || !inner(m, box, "stbl", &list) || !settings(m, list, config, &size)) continue;
            result = tables(m, list);
            break;
        }
    if (result == AUDIO_OK) {
        m->aac = aacDecoder_Open(TT_MP4_RAW, 1);
        if (!m->aac) result = AUDIO_NO_MEMORY;
        else if (aacDecoder_ConfigRaw(m->aac, &bytes, &size) != AAC_DEC_OK) result = AUDIO_UNKNOWN;
        else {
            aacDecoder_SetParam(m->aac, AAC_PCM_MAX_OUTPUT_CHANNELS, 2);
            aacDecoder_SetParam(m->aac, AAC_PCM_LIMITER_ENABLE, 0); // it costs time and delays the sound
            go(m, 0);
            if (!decode(m, true) || m->audio.channels < 1 || m->audio.channels > 2) result = AUDIO_UNKNOWN; // tells rate and channels
        }
    }
    if (result != AUDIO_OK) { close_it(&m->audio); return result; }
    m->audio.duration = (double)m->frames * m->length / m->audio.rate;
    seek_it(&m->audio, 0);
    *audio = &m->audio;
    return AUDIO_OK;
}
