/* 18.2.0, the first step of 20 (the poster redesign): Poster, a wallpaper drawn in code from flat shapes and nothing else, in
   the manner of a mid-century concert poster (docs/brand/v20-reference.jpg): no gradients, no shading, no photo. By day a
   cobalt sky, a red sun, a row of white dots for clouds and green hills along the bottom; by night (19:00 to 07:00, wall.c)
   the sky goes black, a yellow crescent stands where the sun was and the dots are stars. Seven colours in all.
   poster_draw paints a w x h 0x00RRGGBB buffer; wall.c draws it once at 960 x 540 and scales it as it does the other
   pictures. Integer arithmetic only (the kernel has no FPU code). The positions are on a 960 x 540 grid, scaled to w x h.
   Check: tools/checks/poster-wall-check.py renders both on the host and checks the shapes and the palette. */
#ifndef POSTER_WALL_H
#define POSTER_WALL_H

#define POSTER_COBALT 0x001F4CB0u
#define POSTER_BLACK  0x000E0E10u
#define POSTER_RED    0x00E2382Bu
#define POSTER_YELLOW 0x00F3D03Eu
#define POSTER_WHITE  0x00F7F7F4u
#define POSTER_GREEN  0x003E9B47u
#define POSTER_DEEP   0x00287A36u   /* the far hills, one step darker: still a flat colour */

/* dots, on the 960 x 540 grid: x, y, radius, and for the night which of white (0) or yellow (1) */
static const short poster_clouds[][3] = {
    { 70, 70, 26 }, { 118, 58, 26 }, { 166, 72, 26 }, { 214, 60, 26 }, { 262, 74, 26 }, { 310, 62, 26 }, { 358, 76, 26 },
    { 94, 104, 24 }, { 142, 98, 24 }, { 190, 108, 24 }, { 238, 100, 24 }, { 286, 110, 24 }, { 334, 102, 24 },
};
static const short poster_stars[][4] = {
    { 60, 60, 13, 0 }, { 150, 110, 11, 1 }, { 250, 50, 12, 0 }, { 330, 150, 10, 1 }, { 90, 210, 12, 1 }, { 210, 260, 11, 0 },
    { 400, 70, 12, 1 }, { 470, 190, 10, 0 }, { 540, 60, 13, 0 }, { 880, 60, 12, 1 }, { 900, 170, 11, 0 }, { 860, 300, 12, 1 },
    { 300, 330, 11, 1 }, { 120, 330, 10, 0 }, { 440, 300, 12, 0 }, { 920, 380, 10, 1 }, { 30, 400, 11, 1 }, { 380, 400, 10, 0 },
};
#define POSTER_N(a) (int)(sizeof a / sizeof a[0])

static inline int poster_in_circle(int x, int y, int cx, int cy, int r) { int dx = x - cx, dy = y - cy; return dx * dx + dy * dy <= r * r; }

/* the hills: a row of flat triangles, peaks every `span` pixels, `tall` high, standing on the bottom edge; 1 inside */
static inline int poster_hill(int x, int y, int base, int span, int tall, int shift) {
    int p = (x + shift) % span; if (p < 0) p += span;
    int d = p < span / 2 ? p : span - p;          /* distance from the nearest valley, 0 to span/2 */
    return y >= base - tall * d * 2 / span;
}

static inline unsigned poster_pixel(int gx, int gy, int night) {   /* one pixel on the 960 x 540 grid */
    if (poster_hill(gx, gy, 540, 160, 96, 0)) return POSTER_GREEN;              /* near hills */
    if (poster_hill(gx, gy, 540, 220, 150, 110)) return POSTER_DEEP;             /* far hills, behind */
    if (!night) {
        if (poster_in_circle(gx, gy, 650, 250, 150)) return POSTER_RED;
        for (int i = 0; i < POSTER_N(poster_clouds); i++)
            if (poster_in_circle(gx, gy, poster_clouds[i][0], poster_clouds[i][1], poster_clouds[i][2])) return POSTER_WHITE;
        return POSTER_COBALT;
    }
    if (poster_in_circle(gx, gy, 650, 250, 150) && !poster_in_circle(gx, gy, 712, 196, 128)) return POSTER_YELLOW;   /* a crescent */
    for (int i = 0; i < POSTER_N(poster_stars); i++)
        if (poster_in_circle(gx, gy, poster_stars[i][0], poster_stars[i][1], poster_stars[i][2])) return poster_stars[i][3] ? POSTER_YELLOW : POSTER_WHITE;
    return POSTER_BLACK;
}

static inline void poster_draw(unsigned *px, int w, int h, int night) {
    for (int y = 0; y < h; y++) {
        int gy = y * 540 / h;
        for (int x = 0; x < w; x++) px[y * w + x] = poster_pixel(x * 960 / w, gy, night);
    }
}
#endif
