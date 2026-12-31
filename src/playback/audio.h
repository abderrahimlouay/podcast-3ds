// An audio file as a stream of samples, with seeking. Runs on a PC too; it makes no sound itself.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "../stream/stream.h"

typedef struct Audio Audio;
typedef enum { AUDIO_OK, AUDIO_NO_FILE, AUDIO_UNKNOWN, AUDIO_NO_MEMORY, AUDIO_WAIT } AudioResult; // WAIT: not enough of it has arrived, see stream_missed. UNKNOWN: not MP3, AAC in MP4, or Opus; or broken

AudioResult audio_open(const char *path, Audio **audio);
AudioResult audio_open_stream(Stream *stream, Audio **audio); // also one that is still arriving
void audio_close(Audio *audio);
bool audio_ready(const Audio *audio, int ahead); // so many bytes behind the place it is at have arrived; or all
double audio_arrived(const Audio *audio);        // up to where it can be played now, about
int audio_rate(const Audio *audio);       // samples in a second
int audio_channels(const Audio *audio);   // 1 or 2; the same for the whole file
double audio_duration(const Audio *audio); // seconds. Not exact when the file does not say it
double audio_position(const Audio *audio); // of what audio_read gives next

enum { AUDIO_PIECE = 1152 }; // the most that one audio_read gives
int audio_read(Audio *audio, int16_t *samples); // how many for each channel, which take turns. 0: the end
void audio_seek(Audio *audio, double seconds);
