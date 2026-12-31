// Chooses the decoder by what is in the file: the names and types that publishers give are often wrong.
#include "decoder.h"
#include <stdio.h>
#include <string.h>

AudioResult audio_open(const char *path, Audio **audio)
{
    char head[12] = "";
    *audio = NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return AUDIO_NO_FILE;
    size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    if (n == sizeof head && !memcmp(head + 4, "ftyp", 4)) return mp4_open(path, audio);
    if (n == sizeof head && !memcmp(head, "OggS", 4)) return opus_open(path, audio);
    return mp3_open(path, audio);
}

void audio_close(Audio *a) { if (a) a->decoder->close(a); }
int audio_rate(const Audio *a) { return a->rate; }
int audio_channels(const Audio *a) { return a->channels; }
double audio_duration(const Audio *a) { return a->duration; }
double audio_position(const Audio *a) { return a->decoder->position(a); }
int audio_read(Audio *a, int16_t *samples) { return a->decoder->read(a, samples); }
void audio_seek(Audio *a, double seconds) { a->decoder->seek(a, seconds < 0 ? 0 : seconds > a->duration ? a->duration : seconds); }
