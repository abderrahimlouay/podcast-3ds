// Covers on the pages. The few that were shown last stay in memory; the others are read from the SD card, and those that
// are not there yet are fetched by downloading.c, one at a time.
#include <stdio.h>
#include <string.h>
#include "screen.h"
#include "../picture/picture.h"

enum { LARGE = 4, KEPT = LARGE + 14, AGAIN = 60 * 1000 }; // ms until one that failed is tried again

typedef enum { EMPTY, READY, MISSING, FAILED } State;
static struct { char url[512]; State state; C3D_Tex texture; bool made; u32 used; u64 failed; } covers[KEPT]; // the first ones are large
static u32 turn;

static int side(bool small) { return small ? PICTURE_SMALL : 256; } // of the texture

static void fill(C3D_Tex *texture, const uint16_t *pixels, bool small)
{
    uint16_t *out = texture->data;
    const int n = small ? PICTURE_SMALL : PICTURE;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) out[texel(x, y, side(small))] = pixels[y * n + x];
    C3D_TexFlush(texture);
}

static int find(const char *url, bool small)
{
    const int first = small ? LARGE : 0, after = small ? KEPT : LARGE;
    int oldest = first;
    turn++;
    for (int i = first; i < after; i++) {
        if (covers[i].state != EMPTY && !strcmp(covers[i].url, url)) { covers[i].used = turn; return i; }
        if (covers[i].used < covers[oldest].used) oldest = i;
    }
    if (strlen(url) >= sizeof covers->url) return -1;
    strcpy(covers[oldest].url, url);
    covers[oldest].state = MISSING;
    covers[oldest].used = turn;
    static uint16_t pixels[PICTURE * PICTURE];
    char path[512];
    app_picture_path(ui.app, url, path, sizeof path);
    if (picture_read(path, small, pixels)) {
        if (!covers[oldest].made) covers[oldest].made = C3D_TexInit(&covers[oldest].texture, side(small), side(small), GPU_RGB565);
        if (covers[oldest].made) {
            C3D_TexSetFilter(&covers[oldest].texture, GPU_LINEAR, GPU_LINEAR);
            fill(&covers[oldest].texture, pixels, small);
            covers[oldest].state = READY;
        }
    }
    return oldest;
}

void cover_arrived(const char *url, bool ok) // from downloading.c
{
    for (int i = 0; i < KEPT; i++) if (covers[i].state != EMPTY && !strcmp(covers[i].url, url)) {
        if (ok) { covers[i].state = EMPTY; *covers[i].url = 0; covers[i].used = 0; } // it is read when it is drawn
        else { covers[i].state = FAILED; covers[i].failed = osGetTime(); }
    }
    awake = 3;
}

static struct { int64_t feed; char url[512]; } known[6];
void covers_forget(void) { memset(known, 0, sizeof known); }
const char *feed_cover(int64_t feed) // of a subscription, without asking the library for every picture
{
    static int next;
    for (int i = 0; i < 6; i++) if (known[i].feed == feed) return known[i].url;
    Feed f;
    storage_feed(ui.storage, feed, &f);
    const int at = next++ % 6;
    known[at].feed = feed;
    snprintf(known[at].url, sizeof known[at].url, "%s", f.image_url ? f.image_url : "");
    feed_clear(&f);
    return known[at].url;
}

bool cover_draw(const char *url, const char *otherwise, int x, int y, int size)
{
    const bool small = size <= 72;
    const int points = small ? PICTURE_SMALL : PICTURE;
    const float part = (float)points / side(small);
    const char *const either[] = { url, otherwise };
    for (int i = 0; i < 2; i++) {
        int at = either[i] && *either[i] ? find(either[i], small) : -1;
        if (at < 0) continue;
        if (covers[at].state == READY) {
            const Tex3DS_SubTexture whole = { points, points, 0, 1, part, 1 - part };
            const float scale = (float)size / points;
            C2D_DrawImageAt((C2D_Image){ &covers[at].texture, &whole }, flip(x, size), y, 0, NULL, scale, scale);
            return true;
        }
        if (covers[at].state == MISSING || osGetTime() - covers[at].failed > AGAIN) downloads_want_picture(either[i]);
    }
    box(x, y, size, size, t.line); // its place
    return false;
}

void covers_stop(void)
{
    for (int i = 0; i < KEPT; i++) if (covers[i].made) C3D_TexDelete(&covers[i].texture);
    memset(covers, 0, sizeof covers);
}
