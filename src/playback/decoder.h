// What each kind of file gives to audio.c. Private to this folder.
#pragma once
#include "audio.h"

typedef struct {
    void (*close)(Audio *);
    int (*read)(Audio *, int16_t *samples);
    void (*seek)(Audio *, double seconds); // already between 0 and the duration
    double (*position)(const Audio *);
} Decoder;

struct Audio { // the first member of each decoder's own struct
    const Decoder *decoder;
    int rate, channels;
    double duration;
};

AudioResult mp3_open(const char *path, Audio **audio);
AudioResult mp4_open(const char *path, Audio **audio);  // AAC in .m4a, .mp4
AudioResult opus_open(const char *path, Audio **audio); // Opus in .opus, .ogg
