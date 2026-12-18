/* libjt arcade pieces (26.21.2): what Paddle's colour pass drew, shared so every game looks like one family. Header-only
   static inline, window coordinates, on top of hires.h's jt_fill and jt_disc (sharp at the Pi's 2x, plain at 1x).
   - jt_mix: a colour t of n of the way to another.
   - jt_rrect: a rounded panel.
   - jt_digit / jt_number / jt_numw: scoreboard digits, seven rounded bars each, as heavy at 1x as at 2x (the DISPLAY
     face is thin and digits only).
   - jt_round_corners: cut a rectangle's corners into the colour round it, at device resolution. */
#ifndef LIBJT_ARCADE_H
#define LIBJT_ARCADE_H
#include "hires.h"

static inline unsigned jt_mix(unsigned a, unsigned b, int t, int n) {
    unsigned out = 0;
    for (int sh = 0; sh < 24; sh += 8) { int u = (int)(a >> sh & 255), v = (int)(b >> sh & 255); out |= (unsigned)(u + (v - u) * t / n) << sh; }
    return out;
}
static inline void jt_rrect(struct jt_window_info *w, int x, int y, int cw, int ch, int r, unsigned c) {
    jt_fill(w, x + r, y, cw - 2 * r, ch, c);
    jt_fill(w, x, y + r, r, ch - 2 * r, c);
    jt_fill(w, x + cw - r, y + r, r, ch - 2 * r, c);
    jt_disc(w, x + r, y + r, r, c);          jt_disc(w, x + cw - 1 - r, y + r, r, c);
    jt_disc(w, x + r, y + ch - 1 - r, r, c); jt_disc(w, x + cw - 1 - r, y + ch - 1 - r, r, c);
}
#define JT_DW 30   /* a digit's width, height and bar */
#define JT_DH 44
#define JT_DT 8
static inline void jt_digit(struct jt_window_info *w, int x, int y, int d, unsigned c) {
    static const unsigned char SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};   /* a b c d e f g, bit 0 first */
    unsigned m = SEG[d % 10]; int r = JT_DT / 2, half = (JT_DH + JT_DT) / 2, mid = (JT_DH - JT_DT) / 2;
    if (d == 1) x -= (JT_DW - JT_DT) / 2;   /* a one is drawn by its right bars: pull them back to the middle of its cell */
    if (m & 1)  jt_rrect(w, x, y, JT_DW, JT_DT, r, c);
    if (m & 2)  jt_rrect(w, x + JT_DW - JT_DT, y, JT_DT, half, r, c);
    if (m & 4)  jt_rrect(w, x + JT_DW - JT_DT, y + mid, JT_DT, half, r, c);
    if (m & 8)  jt_rrect(w, x, y + JT_DH - JT_DT, JT_DW, JT_DT, r, c);
    if (m & 16) jt_rrect(w, x, y + mid, JT_DT, half, r, c);
    if (m & 32) jt_rrect(w, x, y, JT_DT, half, r, c);
    if (m & 64) jt_rrect(w, x, y + mid, JT_DW, JT_DT, r, c);
}
static inline int jt_numdigits(unsigned v) { int n = 1; while (v >= 10) { v /= 10; n++; } return n; }
static inline int jt_numw(unsigned v) { int n = jt_numdigits(v); return n * JT_DW + (n - 1) * 8; }
static inline int jt_number(struct jt_window_info *w, int x, int y, unsigned v, unsigned c) {   /* returns the width drawn */
    int n = jt_numdigits(v);
    for (int i = n - 1; i >= 0; i--) { jt_digit(w, x + i * (JT_DW + 8), y, (int)(v % 10), c); v /= 10; }
    return n * JT_DW + (n - 1) * 8;
}
/* The corners of the logical rectangle x0..x1, y0..y1 cut round with radius r, filled with c outside the curve. */
static inline void jt_round_corners(struct jt_window_info *w, int x0, int y0, int x1, int y1, int r, unsigned c) {
    int k = jt_scale(w), R = r * k;
    x0 *= k; x1 *= k; y0 *= k; y1 *= k;
    for (int j = 0; j < R; j++) {
        int dy = 2 * R - 2 * j - 1, q = 4 * R * R - dy * dy, s2 = 0;   /* the half chord at this row, doubled */
        while ((s2 + 1) * (s2 + 1) <= q) s2++;
        int cut = R - s2 / 2; if (cut <= 0) continue;
        jt_fill_dev(w, x0, y0 + j, cut, 1, c);      jt_fill_dev(w, x1 - cut, y0 + j, cut, 1, c);
        jt_fill_dev(w, x0, y1 - 1 - j, cut, 1, c);  jt_fill_dev(w, x1 - cut, y1 - 1 - j, cut, 1, c);
    }
}
#endif
