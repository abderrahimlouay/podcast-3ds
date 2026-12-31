// Cover pictures: turns a JPEG or PNG of any size into two small squares that are quick to read and to draw.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { PICTURE = 240, PICTURE_SMALL = 64 }; // pixels on each side: as high as the screen, and for lists

bool picture_make(const char *image, const char *path); // false: not a picture we can read, too large, or `path` cannot be written
bool picture_read(const char *path, bool small, uint16_t *pixels); // RGB565, row by row from the top; room for the size asked for
