// picture_test IMAGE OUT: for check_picture.py. Prints the colours in the middle of the four quarters, of the large and the small one.
#include "../src/picture/picture.h"
#include <stdio.h>

int main(int argc, char **argv)
{
    static uint16_t p[PICTURE * PICTURE];
    if (argc < 3) return 2;
    if (!picture_make(argv[1], argv[2])) { puts("[]"); return 0; }
    putchar('[');
    for (int small = 0; small < 2; small++) {
        const int side = small ? PICTURE_SMALL : PICTURE;
        if (!picture_read(argv[2], small, p)) return 1;
        for (int i = 0; i < 4; i++) {
            const int v = p[(i / 2 ? side * 3 / 4 : side / 4) * side + (i % 2 ? side * 3 / 4 : side / 4)];
            printf("%s[%d, %d, %d]", i || small ? ", " : "", (v >> 11) << 3, (v >> 5 & 63) << 2, (v & 31) << 3);
        }
    }
    puts("]");
    return 0;
}
