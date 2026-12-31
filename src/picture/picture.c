// The image is read row by row and never kept whole: covers have up to 3000 x 3000 points, 27 MB.
#include "picture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <jpeglib.h>
#include <png.h>

enum { MOST_SIDE = 8000, MOST_MEMORY = 28 << 20 }; // progressive JPEG and interlaced PNG do need all of it
static const char MARK[4] = { 'P', 'I', 'C', '2' };

// ---- making it small: each point is the average of those that fall on it ----

typedef struct { int width, height, side, left, top; uint32_t sum[PICTURE * PICTURE][3], count[PICTURE * PICTURE]; } Small;

static bool begin(Small *s, int width, int height)
{
    if (width < 1 || height < 1 || width > MOST_SIDE || height > MOST_SIDE) return false;
    s->width = width; s->height = height;
    s->side = width < height ? width : height; // the middle, when it is not square
    s->left = (width - s->side) / 2; s->top = (height - s->side) / 2;
    return true;
}

static void add_row(Small *s, int y, const uint8_t *row, int parts) // 3 or 4 bytes for each point; the 4th is how solid it is
{
    y -= s->top;
    if (y < 0 || y >= s->side) return;
    const bool larger = s->side >= PICTURE; // otherwise its rows and points are used more than once
    const int first = y * PICTURE / s->side, after = larger ? first + 1 : (y + 1) * PICTURE / s->side;
    for (int to = first; to < after; to++) {
        for (int x = 0; x < (larger ? s->side : PICTURE); x++) {
            const int from = larger ? x : x * s->side / PICTURE, at = to * PICTURE + (larger ? x * PICTURE / s->side : x);
            const uint8_t *p = row + (size_t)(from + s->left) * (size_t)parts;
            const uint32_t solid = parts == 4 ? p[3] : 255;
            for (int k = 0; k < 3; k++) s->sum[at][k] += (p[k] * solid + 255 * (255 - solid)) / 255; // on white
            s->count[at]++;
        }
    }
}

// Writes a square of `side` points, each the average of those of `from` that fall on it.
static bool write_square(FILE *f, const uint8_t (*from)[3], int side)
{
    static const uint8_t even[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } }; // hides the steps between few colours
    uint32_t (*sum)[4] = calloc((size_t)(side * side), sizeof *sum);
    uint16_t *pixels = malloc((size_t)(side * side) * sizeof *pixels);
    bool ok = sum && pixels;
    for (int i = 0; ok && i < PICTURE * PICTURE; i++) {
        uint32_t *to = sum[i / PICTURE * side / PICTURE * side + i % PICTURE * side / PICTURE];
        for (int k = 0; k < 3; k++) to[k] += from[i][k];
        to[3]++;
    }
    for (int i = 0; ok && i < side * side; i++) {
        const uint32_t n = sum[i][3], e = even[i / side & 3][i % side & 3];
        uint32_t r = sum[i][0] / n + e / 2, g = sum[i][1] / n + e / 4, b = sum[i][2] / n + e / 2;
        r = r > 255 ? 255 : r; g = g > 255 ? 255 : g; b = b > 255 ? 255 : b;
        pixels[i] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
    }
    ok = ok && fwrite(pixels, sizeof *pixels, (size_t)(side * side), f) == (size_t)(side * side);
    free(sum); free(pixels);
    return ok;
}

static bool finish(const Small *s, const char *path)
{
    uint8_t (*points)[3] = malloc(PICTURE * PICTURE * sizeof *points);
    if (!points) return false;
    for (int i = 0; i < PICTURE * PICTURE; i++) for (int k = 0; k < 3; k++) points[i][k] = (uint8_t)(s->sum[i][k] / (s->count[i] ? s->count[i] : 1));
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(MARK, sizeof MARK, 1, f) == 1 && write_square(f, points, PICTURE_SMALL) && write_square(f, points, PICTURE);
    if (f && fclose(f)) ok = false;
    if (!ok) remove(path);
    free(points);
    return ok;
}

// ---- JPEG ----

typedef struct { struct jpeg_error_mgr manager; jmp_buf back; } JpegError;
static void jpeg_failed(j_common_ptr j) { longjmp(((JpegError *)j->err)->back, 1); }
static void jpeg_silent(j_common_ptr j) { (void)j; }

static bool read_jpeg(FILE *f, Small *s)
{
    struct jpeg_decompress_struct j;
    JpegError error;
    uint8_t *volatile row = NULL;
    j.err = jpeg_std_error(&error.manager);
    error.manager.error_exit = jpeg_failed;
    error.manager.output_message = jpeg_silent;
    jpeg_create_decompress(&j);
    if (setjmp(error.back)) { jpeg_destroy_decompress(&j); free(row); return false; }
    j.mem->max_memory_to_use = MOST_MEMORY;
    jpeg_stdio_src(&j, f);
    jpeg_read_header(&j, TRUE);
    const int side = (int)(j.image_width < j.image_height ? j.image_width : j.image_height);
    if (jpeg_has_multiple_scans(&j) && (int64_t)j.image_width * j.image_height * j.num_components * 2 > 2LL * MOST_MEMORY) longjmp(error.back, 1);
    j.out_color_space = JCS_RGB;
    j.dct_method = JDCT_IFAST;
    j.scale_num = 1; // the decoder itself can leave out what nobody will see, which is much faster
    for (j.scale_denom = 8; j.scale_denom > 1 && side / (int)j.scale_denom < PICTURE; j.scale_denom /= 2) {}
    jpeg_start_decompress(&j);
    if (j.output_components != 3 || !begin(s, (int)j.output_width, (int)j.output_height)) longjmp(error.back, 1);
    row = malloc((size_t)j.output_width * 3);
    if (!row) longjmp(error.back, 1);
    while (j.output_scanline < j.output_height) {
        JSAMPROW rows[1] = { row };
        const int y = (int)j.output_scanline;
        if (jpeg_read_scanlines(&j, rows, 1) == 1) add_row(s, y, row, 3);
    }
    jpeg_destroy_decompress(&j);
    free(row);
    return true;
}

// ---- PNG ----

static void png_failed(png_structp p, png_const_charp text) { (void)text; longjmp(png_jmpbuf(p), 1); }
static void png_silent(png_structp p, png_const_charp text) { (void)p; (void)text; }

static bool read_png(FILE *f, Small *s)
{
    png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, png_failed, png_silent);
    png_infop info = p ? png_create_info_struct(p) : NULL;
    uint8_t *volatile data = NULL;
    if (!info || setjmp(png_jmpbuf(p))) { if (p) png_destroy_read_struct(&p, &info, NULL); free(data); return false; }
    png_set_user_limits(p, MOST_SIDE, MOST_SIDE);
    png_init_io(p, f);
    png_read_info(p, info);
    const int width = (int)png_get_image_width(p, info), height = (int)png_get_image_height(p, info);
    png_set_expand(p);
    png_set_scale_16(p);
    png_set_gray_to_rgb(p);
    png_set_filler(p, 255, PNG_FILLER_AFTER);
    const int passes = png_set_interlace_handling(p);
    png_read_update_info(p, info);
    const size_t line = png_get_rowbytes(p, info), rows = passes > 1 ? (size_t)height : 1;
    if (line != (size_t)width * 4 || line * rows > MOST_MEMORY || !begin(s, width, height)) png_error(p, "size");
    data = calloc(rows, line);
    if (!data) png_error(p, "memory");
    for (int pass = 0; pass < passes; pass++) for (int y = 0; y < height; y++) {
        uint8_t *row = data + (rows > 1 ? (size_t)y * line : 0);
        png_read_row(p, row, NULL);
        if (pass == passes - 1) add_row(s, y, row, 4);
    }
    png_destroy_read_struct(&p, &info, NULL);
    free(data);
    return true;
}

bool picture_make(const char *image, const char *path)
{
    uint8_t head[8] = { 0 };
    FILE *f = fopen(image, "rb");
    Small *s = calloc(1, sizeof *s);
    bool ok = f && s && fread(head, 1, sizeof head, f) == sizeof head;
    if (ok) {
        rewind(f);
        ok = head[0] == 0xFF && head[1] == 0xD8 ? read_jpeg(f, s) : !png_sig_cmp(head, 0, sizeof head) && read_png(f, s);
    }
    if (f) fclose(f);
    ok = ok && finish(s, path);
    free(s);
    return ok;
}

bool picture_read(const char *path, bool small, uint16_t *pixels)
{
    char mark[sizeof MARK];
    const size_t count = small ? PICTURE_SMALL * PICTURE_SMALL : PICTURE * PICTURE;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    bool ok = fread(mark, sizeof mark, 1, f) == 1 && !memcmp(mark, MARK, sizeof mark)
        && (small || !fseek(f, PICTURE_SMALL * PICTURE_SMALL * 2, SEEK_CUR)) && fread(pixels, sizeof *pixels, count, f) == count;
    fclose(f);
    return ok;
}
