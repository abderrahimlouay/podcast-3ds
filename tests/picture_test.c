// picture_test IMAGE OUT: for check_picture.py. Prints the colours in the middle of the four quarters.
#include "../src/picture/picture.h"
#include <stdio.h>

int main(int argc, char **argv)
{
    static uint16_t p[PICTURE * PICTURE];
    if (argc < 3) return 2;
    if (!picture_make(argv[1], argv[2]) || !picture_read(argv[2], p)) { puts("[]"); return 0; }
    putchar('[');
    for (int i = 0; i < 4; i++) {
        const int v = p[(i / 2 ? 96 : 32) * PICTURE + (i % 2 ? 96 : 32)];
        printf("%s[%d, %d, %d]", i ? ", " : "", (v >> 11) << 3, (v >> 5 & 63) << 2, (v & 31) << 3);
    }
    puts("]");
    return 0;
}
