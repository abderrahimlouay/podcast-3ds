// Plays faster or slower without changing the pitch. Stands between the decoder and the sound chip.
#pragma once
#include "audio.h"

typedef struct Stretch Stretch;
Stretch *stretch_new(Audio *audio); // the audio stays yours, but read and seek it only through here. NULL: no memory
void stretch_free(Stretch *s);
void stretch_set_speed(Stretch *s, double speed); // 0.5 to 3; seek afterwards
void stretch_seek(Stretch *s, double seconds);
int stretch_read(Stretch *s, int16_t *samples, int frames); // fewer than asked: the end
double stretch_position(const Stretch *s); // of what stretch_read gives next
