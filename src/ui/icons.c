// The icons, in one texture of coverage, drawn in any colour.
#include <stdio.h>
#include <stdlib.h>
#include "screen.h"

static C3D_Tex texture;
static const struct { uint8_t x, y, size; } places[ICONS] = ICON_PLACES;

bool icons_start(void)
{
    uint8_t *from = malloc(ICONS_W * ICONS_H);
    FILE *f = fopen("romfs:/icons.bin", "rb");
    bool ok = from && f && fread(from, 1, ICONS_W * ICONS_H, f) == ICONS_W * ICONS_H && C3D_TexInit(&texture, ICONS_W, ICONS_H, GPU_A8);
    if (f) fclose(f);
    if (ok) {
        uint8_t *to = texture.data;
        for (int y = 0; y < ICONS_H; y++) for (int x = 0; x < ICONS_W; x++) to[texel(x, y, ICONS_W)] = from[y * ICONS_W + x];
        C3D_TexSetFilter(&texture, GPU_NEAREST, GPU_NEAREST);
        C3D_TexFlush(&texture);
    }
    free(from);
    return ok;
}
void icons_stop(void) { C3D_TexDelete(&texture); }

int icon_size(Icon i) { return places[i].size; }
void icon(Icon i, int x, int y, uint32_t c)
{
    const float px = places[i].x, py = places[i].y;
    const int n = places[i].size;
    const float left = px / ICONS_W, right = (px + n) / ICONS_W;
    const bool turned = mirror && (i == ICON_BACK || i == ICON_QUEUE);
    const Tex3DS_SubTexture part = { n, n, turned ? right : left, 1 - py / ICONS_H, turned ? left : right, 1 - (py + n) / ICONS_H };
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, C2D_Color32(c >> 16, c >> 8 & 255, c & 255, 255), 1);
    C2D_DrawImageAt((C2D_Image){ &texture, &part }, flip(x, n), y, 0, &tint, 1, 1);
}
void icon_middle(Icon i, int x, int y, uint32_t color) { icon(i, x - places[i].size / 2, y - places[i].size / 2, color); }
