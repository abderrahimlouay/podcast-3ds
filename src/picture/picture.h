// Cover pictures: turns a JPEG or PNG of any size into a small square that is quick to read and to draw.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { PICTURE = 128 }; // pixels on each side

bool picture_make(const char *image, const char *path); // false: not a picture we can read, too large, or `path` cannot be written
bool picture_read(const char *path, uint16_t pixels[PICTURE * PICTURE]); // RGB565, row by row from the top
