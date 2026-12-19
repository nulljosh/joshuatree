#ifndef PAINT_H
#define PAINT_H
/* 25.3.0, toward 26: draws layout.c's items into a pixel buffer: backgrounds and borders (with alpha), text through the
   caller's glyphs with underline and line-through, list markers, images through the caller's decoder, and form controls
   drawn the way Chrome's light theme draws them (a 1 px grey frame, a white field, a grey button, a blue checked box).
   The buffer is 0x00RRGGBB; the target's sx, sy is the page position at its top left (scrolling), and its zoom draws
   every CSS px as that many buffer pixels (the Pi at 1080p uses 2). Integer only.
   tools/checks/browser-ref-check.py compares each saved page's render with Chrome's screenshot. */
#include "layout.h"

struct paint_target { unsigned *px; int w, h, pitch; int sx, sy; int zoom2; };   /* sx, sy in buffer pixels; zoom2: half buffer pixels per CSS px (0 is 2, one for one) */
struct paint_cb {
    void *u;
    /* a word at whole buffer pixels x and baseline; returns nothing, clips to t */
    void (*text)(void *u, const struct css_style *st, const char *s, unsigned n, int x, int base, unsigned color, const struct paint_target *t);
    /* an image's pixels into x, y, w, h (buffer pixels); may draw nothing */
    void (*image)(void *u, int node, int x, int y, int w, int h, const struct paint_target *t);
    int (*checked)(void *u, int node);   /* a checkbox or radio is on */
};
void paint(const struct lay *o, const struct paint_target *t, const struct paint_cb *cb);
void paint_rect(const struct paint_target *t, int x, int y, int w, int h, unsigned argb);   /* buffer pixels, blended by alpha */
/* 26.26.0: a picture of sw by sh drawn w by h, smoothed, what is see-through let through. ch 1 to 4: that many bytes a pixel;
   0: words of 0xTTRRGGBB, T how see-through, which is also what paint_shrink makes of one to keep it smaller. */
void paint_image(const struct paint_target *t, const void *px, int ch, int sw, int sh, int x, int y, int w, int h);
/* 28.1.0: the same, kept in shape inside the box as the page's object-fit asks */
void paint_fit(const struct paint_target *t, const struct css_style *st, const void *px, int ch, int sw, int sh, int x, int y, int w, int h);
void paint_shrink(const void *px, int ch, int sw, int sh, unsigned *out, int w, int h);
#endif
