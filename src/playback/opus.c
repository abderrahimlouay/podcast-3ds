// Opus, with opusfile, which looks for the length at the end of the file: so it plays only when it is complete. It always gives 48000 samples in a second, and two channels.
#include "decoder.h"
#include <opusfile.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { Audio audio; OggOpusFile *opus; int64_t at; } Opus;

static int file_read(void *user, unsigned char *out, int n)
{
    Opus *o = user;
    if (n <= 0 || o->at >= stream_size(o->audio.stream)) return 0;
    int got = (int)stream_read(o->audio.stream, o->at, out, (size_t)n);
    o->at += got;
    return got ? got : OP_EREAD;
}
static int file_seek(void *user, opus_int64 offset, int from)
{
    Opus *o = user;
    int64_t to = from == SEEK_SET ? offset : from == SEEK_CUR ? o->at + offset : stream_size(o->audio.stream) + offset;
    if (to < 0 || to > stream_size(o->audio.stream)) return -1;
    o->at = to;
    return 0;
}
static opus_int64 file_tell(void *user) { return ((Opus *)user)->at; }

static void close_it(Audio *a)
{
    Opus *o = (Opus *)a;
    if (o->opus) op_free(o->opus);
    free(o);
}

static int read_it(Audio *a, int16_t *samples)
{
    for (int tries = 0; tries < 1000; tries++) {
        int n = op_read_stereo(((Opus *)a)->opus, samples, AUDIO_PIECE * 2);
        if (n != OP_HOLE) return n > 0 ? n : 0; // a hole is a damaged place: go on behind it
    }
    return 0;
}

static void seek_it(Audio *a, double seconds) { op_pcm_seek(((Opus *)a)->opus, (ogg_int64_t)(seconds * a->rate)); }

static double position(const Audio *a)
{
    ogg_int64_t at = op_pcm_tell(((const Opus *)a)->opus);
    return at < 0 ? 0 : (double)at / a->rate;
}

static const Decoder OPUS = { close_it, read_it, seek_it, position, NULL };

AudioResult opus_open(Stream *stream, Audio **audio)
{
    int error;
    Opus *o = calloc(1, sizeof *o);
    if (!o) return AUDIO_NO_MEMORY;
    o->audio = (Audio){ &OPUS, stream, 48000, 2, 0 };
    o->opus = op_open_callbacks(o, &(OpusFileCallbacks){ file_read, file_seek, file_tell, NULL }, NULL, 0, &error);
    ogg_int64_t length = o->opus ? op_pcm_total(o->opus, -1) : -1;
    if (length <= 0) { close_it(&o->audio); return error == OP_EFAULT ? AUDIO_NO_MEMORY : AUDIO_UNKNOWN; }
    o->audio.duration = (double)length / 48000;
    *audio = &o->audio;
    return AUDIO_OK;
}
