// Show notes, written in HTML, as a list of runs: pieces of text of one style. Knows nothing about fonts or screens.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { RUN_TEXT, RUN_BREAK, RUN_RULE } RunKind; // RULE: a line across the page
enum { ALIGN_CENTER, ALIGN_LEFT, ALIGN_RIGHT };         // LEFT: from where the text begins, so to the right for Arabic
#define NO_COLOR 0xFFFFFFFFu
typedef struct {
    uint8_t kind, bold, italic, underline, strike, align;
    int8_t script;  // 1 above the line, -1 below
    float size;     // 1 is normal
    uint32_t color; // 0xRRGGBB or NO_COLOR
    char *text;
} Run;
typedef struct { Run *runs; int count, cap; } Page;

void page_read(Page *page, const char *html); // plain text is understood too
void page_free(Page *page);

// Text that grows
typedef struct { char *p; size_t n, cap; } Str;
void str_add(Str *s, const char *text, size_t length);
void str_puts(Str *s, const char *text);
void str_putc(Str *s, char c);
void str_utf8(Str *s, uint32_t code);
void str_free(Str *s);
int utf8_get(const char *text, size_t length, uint32_t *code); // bytes used, at least 1
