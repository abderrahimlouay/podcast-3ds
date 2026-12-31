// Covers on the pages. The few that were shown last stay in memory; the others are read from the SD card, and those that
// are not there yet are fetched by downloading.c, one at a time.
#include <string.h>
#include "screen.h"
#include "../picture/picture.h"

enum { KEPT = 8, AGAIN = 60 * 1000 }; // ms until one that failed is tried again

typedef enum { EMPTY, READY, MISSING, FAILED } State;
static struct { char url[512]; State state; C3D_Tex texture; bool made; u32 used; u64 failed; } covers[KEPT];
static u32 turn;

// A texture is stored in blocks of 8 x 8, in the order of a Z.
static void fill(C3D_Tex *texture, const uint16_t *pixels)
{
    uint16_t *out = texture->data;
    for (int y = 0; y < PICTURE; y++) for (int x = 0; x < PICTURE; x++) {
        int inside = 0;
        for (int bit = 0; bit < 3; bit++) inside |= (x >> bit & 1) << 2 * bit | (y >> bit & 1) << (2 * bit + 1);
        out[(y / 8 * (PICTURE / 8) + x / 8) * 64 + inside] = pixels[y * PICTURE + x];
    }
    C3D_TexFlush(texture);
}

static int find(const char *url)
{
    int oldest = 0;
    turn++;
    for (int i = 0; i < KEPT; i++) {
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
    if (picture_read(path, pixels)) {
        if (!covers[oldest].made) covers[oldest].made = C3D_TexInit(&covers[oldest].texture, PICTURE, PICTURE, GPU_RGB565);
        if (covers[oldest].made) {
            C3D_TexSetFilter(&covers[oldest].texture, GPU_LINEAR, GPU_LINEAR);
            fill(&covers[oldest].texture, pixels);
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

bool cover_draw(const char *url, const char *otherwise, int x, int y, int size)
{
    const char *const either[] = { url, otherwise };
    for (int i = 0; i < 2; i++) {
        int at = either[i] && *either[i] ? find(either[i]) : -1;
        if (at < 0) continue;
        if (covers[at].state == READY) {
            const Tex3DS_SubTexture whole = { PICTURE, PICTURE, 0, 1, 1, 0 };
            const float scale = (float)size / PICTURE;
            C2D_DrawImageAt((C2D_Image){ &covers[at].texture, &whole }, x, y, 0, NULL, scale, scale);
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
