/* 15.1.0: the HD Dunes wallpaper as the kernel draws it, for tools/checks/parkwall.py. Reads arch/arm64/dunes_wall.h's
   JPEG through drivers/jpeg.c (host clang, this folder's shims) with the very call wall.c makes, and writes the
   1920 x 1080 0RGB words to stdout, little-endian. The decoder is integer only, so these are the kernel's pixels. */
#include <stdio.h>
#include <stdlib.h>
#include "jpeg.h"
#include "../../arch/arm64/dunes_wall.h"
int main(void) {
    static unsigned px[DUNES_W * DUNES_H];
    unsigned w = 0, h = 0;
    int r = jpeg_decode_scaled32(dunes_jpg, sizeof dunes_jpg, px, DUNES_W, DUNES_H, &w, &h);
    if (r || w != DUNES_W || h != DUNES_H) { fprintf(stderr, "dunes: decode failed (%d, %u x %u)\n", r, w, h); return 1; }
    return fwrite(px, 4, DUNES_W * DUNES_H, stdout) == DUNES_W * DUNES_H ? 0 : 1;
}
