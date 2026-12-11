#ifndef WEBTEXT_H
#define WEBTEXT_H
/* 26.0.0: the browser engine's text, shared by the Pi (arch/arm64/web.c) and the host check (tools/web/jtlayout.c), so
   the code browser-ref-check.py holds to Chrome is the code Blackcomb runs. The six embedded faces (Tree Sans, DejaVu
   Serif and Mono, regular and bold) picked from a computed style; widths and line metrics in 1/64 px from font units with
   no rounding per glyph; drawing places each glyph at its exact pen, a fraction of a pixel included, through the caller's
   rasterizer (a cache on the Pi). Integer only. */
#include "css.h"
#include "paint.h"
#include "ttf.h"

struct webtext_glyph { const unsigned char *cov; int w, h, xoff, yoff; };
/* the glyph for cp in face f at size64 / 64 px, shifted shift64 / 64 px right; 0 when there is none */
typedef int (*webtext_raster)(void *u, ttf_font_t *f, unsigned cp, int size64, int shift64, struct webtext_glyph *g);
int webtext_init(void);   /* loads the faces; 0 when one is missing */
int webtext_width(void *u, const struct css_style *s, const char *t, unsigned n);
void webtext_metrics(void *u, const struct css_style *s, int *a, int *d, int *g);
/* t[0..n) at whole pixel x and baseline base of the target, zoomed by its zoom */
void webtext_draw(const struct css_style *s, const char *t, unsigned n, int x, int base, unsigned color, const struct paint_target *tg,
                  webtext_raster r, void *ru);
#endif
