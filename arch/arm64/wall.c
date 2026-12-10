/* The ARM desktop's wallpaper. 8.9.0: on the Pi the default is a picture, Joshua Tree at dusk (park_wall.h, made by
   tools/gen/gen_park_wall.py). 13.27.0: a soft painting (art/wallpaper/park-dusk.jpg) at 960 x 540 in 256 colours, a byte a
   pixel, scaled to the screen; the 16-colour pixel scene and its scanlines are gone. Settings can pick a flat colour instead (settings.c); the QEMU builds start on the flat blue #3B6EA5, so the
   checks that read bare wallpaper see one colour. 13.27.3: the pixels ship deflated (park_z) and are unpacked once, on first
   use, into park_px; a damaged copy draws the flat blue instead. */
#include "park_wall.h"
#include "studio_wall.h"
#include "../../drivers/inflate.h"
/* 15.1.0: two pictures. Studio (studio_wall.h: our own Nimbus in silver, a quiet tree on its front) is the Pi's default; the
   park stays in Settings. Each is unpacked on first use only, so a Pi that never shows the park never spends its 518 KB.
   15.1.0 too: Dunes, the default now, below. */
struct pic { const unsigned *pal; const unsigned char *z; unsigned zn, sum; unsigned char *px; int state; unsigned lut[2][256]; };
static unsigned char park_px[PARK_W * PARK_H], studio_px[STUDIO_W * STUDIO_H];
static struct pic pics[2] = { { park_pal, park_z, sizeof park_z, PARK_Z_SUM, park_px, 0, { { 0 } } },
                              { studio_pal, studio_z, sizeof studio_z, STUDIO_Z_SUM, studio_px, 0, { { 0 } } } };
#define PIC_W 960   /* the park and Studio are 960 x 540 in 256 colours (gen_park_wall.py) */
#define PIC_H 540
_Static_assert(PARK_W == PIC_W && PARK_H == PIC_H && STUDIO_W == PIC_W && STUDIO_H == PIC_H, "the 256-colour pictures are 960 x 540");
/* 15.1.0: Dunes (dunes_wall.h: soft glass ridges at dusk in the macOS manner, a tiny tree on the far ridge), in HD (Joshua:
   "make the wallpaper HD"): 1920 x 1080 in full colour, one pixel per screen pixel on a 1080p screen where the others are
   stretched twice over. It ships as a baseline JPEG (126 KB) that drivers/jpeg.c decodes once, on first use, one MCU row at
   a time straight into dunes_px as 0RGB; the decoder's few KB of rows go back to the heap. The 8 MB of pixels are static,
   so the heap (16 MiB) never holds them, and main.c's arena moves up past them as it does past a big heap. ARM only: the
   x86-64 desktop has no Settings and stays on its flat blue, so it carries neither the bytes nor the buffer. */
#ifdef __aarch64__
#include "dunes_wall.h"
#include "../../drivers/jpeg.h"
unsigned long heap_mark(void);
void heap_release(unsigned long m);
static unsigned dunes_px[DUNES_W * DUNES_H];
static int dunes_state;   /* 0 not decoded yet, 1 ready, -1 damaged */
static const unsigned *dunes_ready(void) {
    if (!dunes_state) {
        unsigned long m = heap_mark();
        unsigned w = 0, h = 0;
        dunes_state = inflate_adler32(dunes_jpg, sizeof dunes_jpg) == DUNES_JPG_SUM
                      && jpeg_decode_scaled32(dunes_jpg, sizeof dunes_jpg, dunes_px, DUNES_W, DUNES_H, &w, &h) == 0
                      && w == DUNES_W && h == DUNES_H ? 1 : -1;
        heap_release(m);
    }
    return dunes_state > 0 ? dunes_px : 0;
}
#endif
static unsigned rb_swap(unsigned c);
#ifdef __aarch64__
/* 18.2.0: Poster, flat shapes in the manner of a concert poster (poster_wall.h), drawn once at 960 x 540 in full colour and
   scaled like the others. Day or night by the local hour (limits_hour, desk.c: -1, no clock yet, is day); desk.c's minute
   tick asks wall_poster_tick, which says when the scene must turn and the desktop repaint. Drawn on whichever core first
   needs it: wall_paint reads one pixel on its own core before smp_for hands rows to the others. */
#include "poster_wall.h"
static unsigned poster_px[960 * 540];
static int poster_night = -1;   /* the scene in poster_px, -1 none yet */
int limits_hour(void);
static int poster_want(void) { int h = limits_hour(); return h >= 0 && (h >= 19 || h < 7); }
static const unsigned *poster_ready(void) {
    if (poster_night < 0) { int n = poster_want(); poster_draw(poster_px, 960, 540, n); poster_night = n; }
    return poster_px;
}
#endif
static int pic_ready(struct pic *p) {   /* 0 not unpacked yet, 1 ready, -1 damaged; the colour tables in both byte orders once */
    if (!p->state) {
        p->state = inflate_checked(p->z, p->zn, p->px, PIC_W * PIC_H, p->sum) ? -1 : 1;
        if (p->state > 0) for (int k = 0; k < 256; k++) { p->lut[0][k] = p->pal[k]; p->lut[1][k] = rb_swap(p->pal[k]); }
    }
    return p->state > 0;
}
#define WALL_PARK 0x01000000u     /* settings.c's walls[]: a picture, not a colour */
#define WALL_STUDIO 0x02000000u
#define WALL_DUNES 0x03000000u   /* 15.1.0: the third picture, the default, in HD */
#define WALL_POSTER 0x04000000u  /* 18.2.0: Poster, drawn in code (poster_wall.h) */
#define WALL_PIC 0x07000000u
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
#ifdef __aarch64__
    const unsigned *hd = k == 3 ? dunes_ready() : k == 4 ? poster_ready() : 0;
    if (hd) {   /* 15.1.0: Dunes, full colour; the same fixed-point walk as below, a word a pixel instead of a palette byte. 18.2.0: Poster too */
        unsigned sw = k == 4 ? 960 : DUNES_W, sh = k == 4 ? 540 : DUNES_H;
        const unsigned *row = hd + (unsigned)y * sh / (unsigned)h * sw;
        unsigned step = (sw << 16) / (unsigned)w, at = (unsigned)x * step;
        if (swap) for (int i = 0; i < n; i++, at += step) dst[i] = rb_swap(row[at >> 16]);
        else for (int i = 0; i < n; i++, at += step) dst[i] = row[at >> 16];
        return;
    }
#endif
    struct pic *p = k == 1 || k == 2 ? &pics[k - 1] : 0;
    if (!p || !pic_ready(p)) {
        unsigned flat = p || k == 3 ? 0x003B6EA5u : wall_rgb, c = swap ? rb_swap(flat) : flat;   /* a damaged picture draws the flat blue */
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
int wall_poster_tick(void) {   /* desk.c, once a minute: 1 when Poster must turn from day to night or back (then repaint) */
#ifdef __aarch64__
    if ((wall_rgb & WALL_PIC) != WALL_POSTER || poster_night < 0 || poster_want() == poster_night) return 0;
    poster_night = -1;
    return 1;
#else
    return 0;
#endif
}
unsigned wall_get(void) { return wall_rgb; }

/* 16.1.0: the whole screen, WALL_BAND rows an item, on every free core (kernel/smpwork.h) */
#define WALL_BAND 32
void smp_for(void (*fn)(void *, int), void *arg, int n);
struct wall_job { unsigned *fb; unsigned pitch; int w, h, swap; };
static void wall_band(void *arg, int i) {
    const struct wall_job *j = arg;
    for (int y = i * WALL_BAND; y < j->h && y < (i + 1) * WALL_BAND; y++) wall_span(j->fb + (unsigned long)y * j->pitch, 0, y, j->w, j->w, j->h, j->swap);
}
/* Paints the whole w x h screen. `swap` says red and blue are the other way round in memory. Always succeeds. */
int wall_paint(unsigned *fb, unsigned pitch, int w, int h, int swap) {
    struct wall_job j = { fb, pitch, w, h, swap };
    wall_px(0, 0, w, h);                              /* the picture is unpacked here, on this core, before any other reads it */
    smp_for(wall_band, &j, (h + WALL_BAND - 1) / WALL_BAND);
    return 1;
}
