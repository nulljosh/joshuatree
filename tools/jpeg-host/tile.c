/* 15.4.1: one JPEG on stdin through drivers/jpeg.c's jpeg_decode, the very call kernel/wallmap.c makes for a satellite
   tile, and its RGB bytes on stdout, for tools/checks/satellite-wallpaper-check.py. Integer only: the kernel's pixels. */
#include <stdio.h>
#include <stdlib.h>
#include "jpeg.h"
int main(void) {
    static unsigned char in[1 << 20];
    size_t n = fread(in, 1, sizeof in, stdin);
    unsigned char *px = 0; unsigned w = 0, h = 0, ch = 0;
    int r = jpeg_decode(in, (unsigned)n, &px, &w, &h, &ch);
    if (r || ch != 3) { fprintf(stderr, "tile: decode failed (%d, %u x %u x %u)\n", r, w, h, ch); return 1; }
    fprintf(stderr, "%u %u\n", w, h);
    return fwrite(px, 1, (size_t)w * h * 3, stdout) == (size_t)w * h * 3 ? 0 : 1;
}
