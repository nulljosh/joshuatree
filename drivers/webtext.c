/* webtext.c (26.0.0): see webtext.h. */
#include "webtext.h"

static ttf_font_t *face[6]; static int upem[6], asc[6], desc[6], gap[6];
static int which(const struct css_style *s) { int f = s->family == CSS_MONO ? 4 : s->family == CSS_SERIF ? 2 : 0; return f + (s->weight >= 600); }
static unsigned next_cp(const char **p, const char *e) {
    const unsigned char *s = (const unsigned char *)*p; unsigned c = *s++;
    if (c >= 0xC0 && c < 0xE0 && (const char *)s < e) c = (c & 31) << 6 | (*s++ & 63);
    else if (c >= 0xE0 && c < 0xF0 && (const char *)s + 1 < e) { c = (c & 15) << 12 | (s[0] & 63) << 6 | (s[1] & 63); s += 2; }
    else if (c >= 0xF0 && (const char *)s + 2 < e) { c = (c & 7) << 18 | (s[0] & 63) << 12 | (s[1] & 63) << 6 | (s[2] & 63); s += 3; }
    *p = (const char *)s; return c == 0xA0 ? ' ' : c;
}
int webtext_init(void) {
    for (int i = 0; i < 6; i++) {
        if (face[i]) continue;
        face[i] = ttf_load_face((ttf_face_t)i);
        if (!face[i]) return 0;
        upem[i] = ttf_units_per_em(face[i]); ttf_vmetrics_units(face[i], &asc[i], &desc[i], &gap[i]);
        if (!upem[i]) return 0;
    }
    return 1;
}
int webtext_width(void *u, const struct css_style *s, const char *t, unsigned n) {
    (void)u; int w = which(s); long units = 0; unsigned prev = 0; const char *e = t + n;
    while (t < e) { unsigned cp = next_cp(&t, e); units += ttf_advance_units(face[w], cp); if (prev) units += ttf_kern_units(face[w], prev, cp); prev = cp; }
    return (int)(units * s->font_size / upem[w]);
}
static int round_px(long units, int fs, int em) { long v = units * fs / em; return (int)((v + 32) / 64 * 64); }
void webtext_metrics(void *u, const struct css_style *s, int *a, int *d, int *g) {
    (void)u; int w = which(s);
    *a = round_px(asc[w], s->font_size, upem[w]); *d = round_px(-desc[w], s->font_size, upem[w]); *g = round_px(gap[w], s->font_size, upem[w]);
}
void webtext_draw(const struct css_style *s, const char *t, unsigned n, int x, int base, unsigned color, const struct paint_target *tg,
                  webtext_raster r, void *ru) {
    int w = which(s), z = tg->zoom2 > 0 ? tg->zoom2 : 2; long fs = (long)s->font_size * z / 2, pen = 0; unsigned prev = 0; const char *e = t + n;
    while (t < e) {
        unsigned cp = next_cp(&t, e);
        if (prev) pen += ttf_kern_units(face[w], prev, cp);
        long p64 = pen * fs / upem[w];   /* the pen in 1/64 px: glyphs sit at fractions of a pixel, as Skia places them */
        struct webtext_glyph g;
        if (cp != ' ' && r(ru, face[w], cp, (int)fs, (int)(p64 % CSS_FX), &g)) {
            int gx = x + (int)(p64 / CSS_FX) + g.xoff, gy = base + g.yoff;
            for (int j = 0; j < g.h; j++) {
                int Y = gy + j; if (Y < 0 || Y >= tg->h) continue;
                int sl = s->italic ? (base - Y) / 4 : 0;   /* no italic face: slanted a quarter, as Skia fakes it */
                unsigned *row = tg->px + (long)Y * tg->pitch;
                for (int i = 0; i < g.w; i++) {
                    int X = gx + i + sl; unsigned a = g.cov[j * g.w + i];
                    if (X < 0 || X >= tg->w || !a) continue;
                    unsigned dv = row[X];
                    unsigned rr = ((color >> 16 & 255) * a + (dv >> 16 & 255) * (255 - a)) / 255, gg = ((color >> 8 & 255) * a + (dv >> 8 & 255) * (255 - a)) / 255, b = ((color & 255) * a + (dv & 255) * (255 - a)) / 255;
                    row[X] = rr << 16 | gg << 8 | b;
                }
            }
        }
        pen += ttf_advance_units(face[w], cp); prev = cp;
    }
}
