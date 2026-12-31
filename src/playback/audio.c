// Chooses the decoder by what is in the file: the names and types that publishers give are often wrong.
#include "decoder.h"
#include <string.h>

enum { BEHIND = 128 << 10 }; // what must have arrived behind a place before it can be played from there

AudioResult audio_open_stream(Stream *stream, Audio **audio)
{
    char head[12] = "";
    *audio = NULL;
    stream_missed(stream, true);
    if (!stream_complete(stream) && !stream_size(stream)) return AUDIO_WAIT;
    const size_t n = stream_read(stream, 0, head, sizeof head);
    const bool full = n == sizeof head;
    AudioResult r = full && !memcmp(head + 4, "ftyp", 4) ? mp4_open(stream, audio) : full && !memcmp(head, "OggS", 4) ? opus_open(stream, audio) : mp3_open(stream, audio);
    if (r == AUDIO_OK) stream_hold(stream);
    if (r == AUDIO_UNKNOWN && stream_missed(stream, false)) r = AUDIO_WAIT;
    return r;
}

AudioResult audio_open(const char *path, Audio **audio)
{
    *audio = NULL;
    Stream *s = stream_file(path);
    if (!s) return AUDIO_NO_FILE;
    AudioResult r = audio_open_stream(s, audio);
    stream_release(s);
    return r;
}

void audio_close(Audio *a)
{
    if (!a) return;
    Stream *s = a->stream;
    a->decoder->close(a);
    stream_release(s);
}
bool audio_ready(const Audio *a, int ahead) { return stream_complete(a->stream) || (a->decoder->offset && a->decoder->offset(a) + ahead <= stream_have(a->stream)); }
double audio_arrived(const Audio *a)
{
    if (stream_complete(a->stream)) return a->duration;
    const int64_t have = stream_have(a->stream) - BEHIND, whole = stream_size(a->stream);
    return have > 0 && whole > 0 ? a->duration * (double)have / (double)whole : 0;
}
int audio_rate(const Audio *a) { return a->rate; }
int audio_channels(const Audio *a) { return a->channels; }
double audio_duration(const Audio *a) { return a->duration; }
double audio_position(const Audio *a) { return a->decoder->position(a); }
int audio_read(Audio *a, int16_t *samples) { return a->decoder->read(a, samples); }
void audio_seek(Audio *a, double seconds) { a->decoder->seek(a, seconds < 0 ? 0 : seconds > a->duration ? a->duration : seconds); }
