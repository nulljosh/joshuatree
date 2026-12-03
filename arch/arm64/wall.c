/* The ARM desktop's wallpaper. 8.9.0: on the Pi the default is a picture, Joshua Tree at dusk (park_wall.h, made by
   tools/gen/gen_park_wall.py). 13.27.0: a soft painting (art/wallpaper/park-dusk.jpg) at 960 x 540 in 256 colours, a byte a
   pixel, scaled to the screen; the 16-colour pixel scene and its scanlines are gone. Settings can pick a flat colour instead (settings.c); the QEMU builds start on the flat blue #3B6EA5, so the
   checks that read bare wallpaper see one colour. 13.27.3: the pixels ship deflated (park_z) and are unpacked once, on first
   use, into park_px; a damaged copy draws the flat blue instead. */
#include "park_wall.h"
#include "studio_wall.h"
#include "dunes_wall.h"
#include "../../drivers/inflate.h"
/* 15.1.0: two pictures. Studio (studio_wall.h: our own Nimbus in silver, a quiet tree on its front) is the Pi's default; the
   park stays in Settings. Each is unpacked on first use only, so a Pi that never shows the park never spends its 518 KB.
   15.1.0 too: Dunes (dunes_wall.h: soft glass ridges at dusk in the macOS manner, a tiny tree on the far ridge) is the
   default now; Studio and the park stay in Settings. */
struct pic { const unsigned *pal; const unsigned char *z; unsigned zn, sum; unsigned char *px; int state; unsigned lut[2][256]; };
static unsigned char park_px[PARK_W * PARK_H], studio_px[STUDIO_W * STUDIO_H], dunes_px[DUNES_W * DUNES_H];
static struct pic pics[3] = { { park_pal, park_z, sizeof park_z, PARK_Z_SUM, park_px, 0, { { 0 } } },
                              { studio_pal, studio_z, sizeof studio_z, STUDIO_Z_SUM, studio_px, 0, { { 0 } } },
                              { dunes_pal, dunes_z, sizeof dunes_z, DUNES_Z_SUM, dunes_px, 0, { { 0 } } } };
#define PIC_W 960   /* every picture are 960 x 540 (gen_park_wall.py) */
#define PIC_H 540
_Static_assert(PARK_W == PIC_W && PARK_H == PIC_H && STUDIO_W == PIC_W && STUDIO_H == PIC_H && DUNES_W == PIC_W && DUNES_H == PIC_H, "wallpaper pictures are 960 x 540");
static unsigned rb_swap(unsigned c);
static int pic_ready(struct pic *p) {   /* 0 not unpacked yet, 1 ready, -1 damaged; the colour tables in both byte orders once */
    if (!p->state) {
        p->state = inflate_checked(p->z, p->zn, p->px, PIC_W * PIC_H, p->sum) ? -1 : 1;
        if (p->state > 0) for (int k = 0; k < 256; k++) { p->lut[0][k] = p->pal[k]; p->lut[1][k] = rb_swap(p->pal[k]); }
    }
    return p->state > 0;
}
#define WALL_PARK 0x01000000u     /* settings.c's walls[]: a picture, not a colour */
#define WALL_STUDIO 0x02000000u
#define WALL_DUNES 0x03000000u   /* 15.1.0: the third picture, the default */
#define WALL_PIC 0x03000000u
#if defined(PI_BUILD) || defined(PARK_WALL)   /* 13.22.0: PARK_WALL (KFLAGS=-DPARK_WALL) films the landing clips on the Pi's own picture */
static unsigned wall_rgb = WALL_DUNES;   /* 15.1.0: Dunes, not the park */
#else
static unsigned wall_rgb = 0x003B6EA5u;   /* a calm blue (Joshua: "a nice blue, not grey") */
#endif

static unsigned rb_swap(unsigned c) { return (c & 0xFF) << 16 | (c & 0xFF00) | c >> 16; }   /* red and blue the other way round */
/* n pixels of row y from column x into dst, in the screen's byte order: the picture's row and scanline worked out once,
   each pixel a fixed-point step (the drag path repaints wallpaper every frame, so no division per pixel). */
void wall_span(unsigned *dst, int x, int y, int n, int w, int h, int swap) {
    unsigned k = (wall_rgb & WALL_PIC) >> 24;
    struct pic *p = k >= 1 && k <= 3 ? &pics[k - 1] : 0;
    if (!p || !pic_ready(p)) {
        unsigned flat = p ? 0x003B6EA5u : wall_rgb, c = swap ? rb_swap(flat) : flat;   /* a damaged picture draws the flat blue */
        for (int i = 0; i < n; i++) dst[i] = c;
        return;
    }
    const unsigned char *row = p->px + (unsigned)y * PIC_H / (unsigned)h * PIC_W;
    const unsigned *pal = p->lut[swap ? 1 : 0];
    unsigned step = (PIC_W << 16) / (unsigned)w, at = (unsigned)x * step;
    for (int i = 0; i < n; i++, at += step) dst[i] = pal[row[at >> 16]];
}
unsigned wall_px(int x, int y, int w, int h) {   /* the wallpaper's colour at screen pixel x, y of a w x h screen, 0x00RRGGBB */
    unsigned c;
    wall_span(&c, x, y, 1, w, h, 0);   /* one pixel of wall_span, so the two always agree */
    return c;
}
void wall_set(unsigned rgb) { wall_rgb = rgb & (0x00FFFFFFu | WALL_PIC); }
unsigned wall_get(void) { return wall_rgb; }

/* Paints the whole w x h screen. `swap` says red and blue are the other way round in memory. Always succeeds. */
int wall_paint(unsigned *fb, unsigned pitch, int w, int h, int swap) {
    for (int y = 0; y < h; y++) wall_span(fb + (unsigned long)y * pitch, 0, y, w, w, h, swap);
    return 1;
}
