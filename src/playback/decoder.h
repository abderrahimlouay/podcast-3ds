// What each kind of file gives to audio.c. Private to this folder.
#pragma once
#include "audio.h"

typedef struct {
    void (*close)(Audio *);
    int (*read)(Audio *, int16_t *samples);
    void (*seek)(Audio *, double seconds); // already between 0 and the duration
    double (*position)(const Audio *);
    int64_t (*offset)(const Audio *); // in the file, of what is read next. NULL: it only opens complete files
} Decoder;

struct Audio { // the first member of each decoder's own struct
    const Decoder *decoder;
    Stream *stream; // held by audio.c
    int rate, channels;
    double duration;
};

AudioResult mp3_open(Stream *stream, Audio **audio);
AudioResult mp4_open(Stream *stream, Audio **audio);  // AAC in .m4a, .mp4
AudioResult opus_open(Stream *stream, Audio **audio); // Opus in .opus, .ogg
