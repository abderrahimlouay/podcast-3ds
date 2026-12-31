// The sound is cut into pieces of 40 ms, taken from places further apart or closer together than that. Each piece may begin
// up to 15 ms later, where its wave fits best to the end of the one before, and the two are blended over 10 ms.
#include "stretch.h"
#include <stdlib.h>
#include <string.h>

enum { MOST_SPEED = 3 };

struct Stretch {
    Audio *audio;
    double speed, rest;     // rest: the part of a sample that the last step left over
    int rate, channels;
    int piece, blend, search; // in samples of each channel
    int16_t *in, *tail, *out;
    int room, used, filled; // of in
    int ready, given;       // of out
    bool has_tail, ended;
};

Stretch *stretch_new(Audio *audio)
{
    Stretch *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->audio = audio;
    s->speed = 1;
    s->rate = audio_rate(audio); s->channels = audio_channels(audio);
    s->piece = s->rate / 25; s->blend = s->rate / 100; s->search = s->rate * 15 / 1000;
    s->room = s->piece * (MOST_SPEED + 1) + s->search + s->blend + AUDIO_PIECE;
    const size_t sample = (size_t)s->channels * sizeof(int16_t);
    s->in = malloc((size_t)s->room * sample);
    s->tail = malloc((size_t)s->blend * sample);
    s->out = malloc((size_t)s->room * sample);
    if (!s->in || !s->tail || !s->out) { stretch_free(s); return NULL; }
    return s;
}

void stretch_free(Stretch *s)
{
    if (!s) return;
    free(s->in); free(s->tail); free(s->out);
    free(s);
}

static void forget(Stretch *s) { s->used = s->filled = s->ready = s->given = 0; s->rest = 0; s->has_tail = s->ended = false; }
void stretch_set_speed(Stretch *s, double speed) { s->speed = speed < .5 ? .5 : speed > MOST_SPEED ? MOST_SPEED : speed; }
void stretch_seek(Stretch *s, double seconds) { forget(s); audio_seek(s->audio, seconds); }

double stretch_position(const Stretch *s)
{
    double at = audio_position(s->audio) - (s->filled - s->used + (s->ready - s->given) * s->speed) / s->rate;
    return at < 0 ? 0 : at;
}

static int have(Stretch *s, int wanted) // samples in `in`, wanted if there are as many
{
    if (s->filled - s->used < wanted && !s->ended) {
        const int c = s->channels;
        memmove(s->in, s->in + s->used * c, (size_t)((s->filled - s->used) * c) * sizeof *s->in);
        s->filled -= s->used;
        s->used = 0;
        while (s->filled < wanted) {
            int n = audio_read(s->audio, s->in + s->filled * c);
            if (n <= 0) { s->ended = true; break; }
            s->filled += n;
        }
    }
    return s->filled - s->used;
}

// How well the wave at `from` continues the tail; every `stride`th sample is compared.
static float fit(const Stretch *s, const int16_t *from, int stride)
{
    const int c = s->channels;
    int64_t same = 0, energy = 1;
    for (int i = 0; i < s->blend; i += stride) {
        int a = s->tail[i * c], b = from[i * c];
        if (c == 2) { a = (a + s->tail[i * 2 + 1]) >> 1; b = (b + from[i * 2 + 1]) >> 1; }
        same += (int64_t)a * b;
        energy += (int64_t)b * b;
    }
    float f = (float)same;
    return f * (f < 0 ? -f : f) / (float)energy;
}

static int best(const Stretch *s, const int16_t *from)
{
    const int stride = s->rate / 8000 > 1 ? s->rate / 8000 : 1;
    int at = 0;
    float most = fit(s, from, stride), f;
    for (int i = stride; i <= s->search; i += stride)
        if ((f = fit(s, from + i * s->channels, stride)) > most) { most = f; at = i; }
    if (stride == 1) return at;
    const int rough = at;
    most = fit(s, from + at * s->channels, 2);
    for (int i = rough - stride + 1; i < rough + stride; i++) // now exactly
        if (i >= 0 && i <= s->search && i != rough && (f = fit(s, from + i * s->channels, 2)) > most) { most = f; at = i; }
    return at;
}

static bool make(Stretch *s) // the next piece, into `out`
{
    const int c = s->channels;
    const double advance = s->piece * s->speed + s->rest;
    const int step = (int)advance;
    const int least = s->search + s->piece + s->blend, wanted = step > least ? step : least;
    const int n = have(s, wanted);
    if (n <= 0) return false;
    const int16_t *from = s->in + s->used * c;
    const bool last = n < wanted;
    const int length = last ? n : s->piece;
    if (!last && s->has_tail) from += best(s, from) * c;
    memcpy(s->out, from, (size_t)(length * c) * sizeof *from);
    if (s->has_tail) for (int i = 0; i < s->blend && i < length; i++) for (int k = 0; k < c; k++)
        s->out[i * c + k] = (int16_t)((s->tail[i * c + k] * (s->blend - i) + from[i * c + k] * i) / s->blend);
    s->has_tail = !last;
    if (last) s->used = s->filled; // the very end goes at its own speed
    else {
        memcpy(s->tail, from + length * c, (size_t)(s->blend * c) * sizeof *from);
        s->used += step;
        s->rest = advance - step;
    }
    s->ready = length;
    s->given = 0;
    return true;
}

int stretch_read(Stretch *s, int16_t *samples, int frames)
{
    const int c = s->channels;
    int done = 0;
    const bool plain = s->speed > .999 && s->speed < 1.001;
    while (done < frames) {
        int n;
        const int16_t *from;
        if (plain) {
            if (!(n = have(s, 1))) break;
            from = s->in + s->used * c;
        } else {
            if (s->given >= s->ready && !make(s)) break;
            n = s->ready - s->given;
            from = s->out + s->given * c;
        }
        if (n > frames - done) n = frames - done;
        memcpy(samples + done * c, from, (size_t)(n * c) * sizeof *samples);
        if (plain) s->used += n; else s->given += n;
        done += n;
    }
    return done;
}
