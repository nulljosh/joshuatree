/* tools/web/jtlayout.c (25.2.0): the browser engine on the host. Parses an HTML file (and the stylesheets it links,
   from beside it), cascades, lays it out at a viewport width with the Pi's own fonts (drivers/ttf.c and its embedded
   faces), and prints every box and every line of text as JSON, in CSS px. tools/checks/browser-ref-check.py compares
   that with what Chrome lays out for the same page and fonts.
   Usage: jtlayout page.html [width [--ppm out.ppm]] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dom.h"
#include "css.h"
#include "layout.h"
#include "ttf.h"
#include "paint.h"
#include "png.h"

static ttf_font_t *face[6]; static int upem[6], asc[6], desc[6], gap[6];
static int which(const struct css_style *s) { int f = s->family == CSS_MONO ? 4 : s->family == CSS_SERIF ? 2 : 0; return f + (s->weight >= 600); }
static unsigned next_cp(const char **p, const char *e) {
    const unsigned char *s = (const unsigned char *)*p; unsigned c = *s++;
    if (c >= 0xC0 && c < 0xE0 && (const char *)s < e) c = (c & 31) << 6 | (*s++ & 63);
    else if (c >= 0xE0 && c < 0xF0 && (const char *)s + 1 < e) { c = (c & 15) << 12 | (s[0] & 63) << 6 | (s[1] & 63); s += 2; }
    else if (c >= 0xF0 && (const char *)s + 2 < e) { c = (c & 7) << 18 | (s[0] & 63) << 12 | (s[1] & 63) << 6 | (s[2] & 63); s += 3; }
    *p = (const char *)s; return c == 0xA0 ? ' ' : c;
}
static int f_width(void *u, const struct css_style *s, const char *t, unsigned n) {
    (void)u; int w = which(s); long units = 0; unsigned prev = 0; const char *e = t + n;
    while (t < e) { unsigned cp = next_cp(&t, e); units += ttf_advance_units(face[w], cp); if (prev) units += ttf_kern_units(face[w], prev, cp); prev = cp; }
    return (int)(units * s->font_size / upem[w]);
}
static int round_px(long units, int fs, int em) { long v = units * fs / em; return (int)((v + 32) / 64 * 64); }
static void f_metrics(void *u, const struct css_style *s, int *a, int *d, int *g) {
    (void)u; int w = which(s);
    *a = round_px(asc[w], s->font_size, upem[w]); *d = round_px(-desc[w], s->font_size, upem[w]); *g = round_px(gap[w], s->font_size, upem[w]);
}
static char dir[1024];
static const struct dom *D;
static int f_image(void *u, int k, int *w, int *h) {   /* a PNG's size from its IHDR */
    (void)u; const char *src; unsigned sn; *w = *h = 0;
    if (!dom_attr(D, k, "src", &src, &sn) || sn > 900) return 0;
    char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)sn, src);
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    unsigned char b[24]; size_t got = fread(b, 1, 24, f); fclose(f);
    if (got < 24 || memcmp(b + 1, "PNG", 3)) return 0;
    *w = (int)((unsigned)b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19]) * CSS_FX; *h = (int)((unsigned)b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23]) * CSS_FX;
    return 1;
}
static char *slurp(const char *path, unsigned *n) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long z = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)z + 1); *n = (unsigned)fread(b, 1, (size_t)z, f); fclose(f); b[*n] = 0; return b;
}
/* --ppm: the page painted, with stb_truetype's glyphs at exact advances (rounded per glyph, as Skia positions them) */
static void p_text(void *u, const struct css_style *s, const char *t, unsigned n, int x, int base, unsigned color, const struct paint_target *tg) {
    (void)u; int w = which(s); float size = (float)s->font_size / CSS_FX; const char *e = t + n; long pen = 0; unsigned prev = 0;
    while (t < e) {
        unsigned cp = next_cp(&t, e);
        if (prev) pen += ttf_kern_units(face[w], prev, cp);
        ttf_glyph_t g;
        long p64 = pen * s->font_size / upem[w];   /* the pen in 1/64 px: glyphs sit at fractions of a pixel, as Skia places them */
        if (cp != ' ' && ttf_glyph_at(face[w], cp, size, (int)(p64 % CSS_FX), &g) == 0) {
            int gx = x + (int)(p64 / CSS_FX) + g.xoff, gy = base + g.yoff;
            for (int j = 0; j < g.height; j++) for (int i = 0; i < g.width; i++) {
                int X = gx + i + (s->italic ? (base - (gy + j)) / 4 : 0), Y = gy + j; unsigned a = g.coverage[j * g.width + i];   /* no italic face: slanted a quarter, as Skia fakes it */
                if (X < 0 || Y < 0 || X >= tg->w || Y >= tg->h || !a) continue;
                unsigned *d = &tg->px[(long)Y * tg->pitch + X], dv = *d;
                unsigned r = ((color >> 16 & 255) * a + (dv >> 16 & 255) * (255 - a)) / 255, gg = ((color >> 8 & 255) * a + (dv >> 8 & 255) * (255 - a)) / 255, b = ((color & 255) * a + (dv & 255) * (255 - a)) / 255;
                *d = r << 16 | gg << 8 | b;
            }
            ttf_free_glyph(&g);
        }
        pen += ttf_advance_units(face[w], cp); prev = cp;
    }
}
static void p_image(void *u, int k, int x, int y, int w, int h, const struct paint_target *t) {
    (void)u; const char *src; unsigned sn;
    if (!dom_attr(D, k, "src", &src, &sn) || sn > 900 || w <= 0 || h <= 0) return;
    char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)sn, src);
    FILE *f = fopen(path, "rb"); if (!f) return;
    static unsigned char buf[8 << 20]; unsigned n = (unsigned)fread(buf, 1, sizeof buf, f); fclose(f);
    unsigned char *pxs; unsigned iw, ih, ch;
    if (png_decode(buf, n, &pxs, &iw, &ih, &ch) != 0) return;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int X = x + i, Y = y + j; if (X < 0 || Y < 0 || X >= t->w || Y >= t->h) continue;
        const unsigned char *p = pxs + ((unsigned)(j * (int)ih / h) * iw + (unsigned)(i * (int)iw / w)) * ch;
        t->px[(long)Y * t->pitch + X] = ch >= 3 ? (unsigned)p[0] << 16 | p[1] << 8 | p[2] : (unsigned)p[0] * 0x010101u;
    }
    free(pxs);
}
static int p_checked(void *u, int k) { (void)u; return dom_attr(D, k, "checked", 0, 0); }
static void js(const char *s, unsigned n) { putchar('"'); for (unsigned i = 0; i < n; i++) { unsigned char c = (unsigned char)s[i]; if (c == '"' || c == '\\') printf("\\%c", c); else if (c < 32) printf("\\u%04x", c); else putchar(c); } putchar('"'); }
#define PX(v) ((double)(v) / CSS_FX)
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: jtlayout page.html [width]\n"); return 2; }
    int vw = argc > 2 ? atoi(argv[2]) : 800;
    for (int i = 0; i < 6; i++) { face[i] = ttf_load_face((ttf_face_t)i); upem[i] = ttf_units_per_em(face[i]); ttf_vmetrics_units(face[i], &asc[i], &desc[i], &gap[i]); if (!face[i] || !upem[i]) { fprintf(stderr, "no face %d\n", i); return 1; } }
    snprintf(dir, sizeof dir, "%s", argv[1]); char *sl = strrchr(dir, '/'); if (sl) *sl = 0; else strcpy(dir, ".");
    unsigned n; char *html = slurp(argv[1], &n); if (!html) { perror(argv[1]); return 1; }
    static struct dom d; unsigned asz = 32u << 20; void *arena = malloc(asz);
    dom_parse(&d, html, n, arena, asz); D = &d;
    const char *sh[DOM_SHEETS]; unsigned shl[DOM_SHEETS];
    for (unsigned i = 0; i < d.nsheet; i++) {
        sh[i] = d.sheet[i]; shl[i] = d.sheet_len[i];
        if (d.sheet_link[i]) { char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)d.sheet_len[i], d.sheet[i]); unsigned m; char *c = slurp(path, &m); sh[i] = c; shl[i] = c ? m : 0; }
    }
    unsigned max = 65536; struct css_style *st = malloc(max * sizeof *st); unsigned ssz = 16u << 20; void *scratch = malloc(ssz);
    css_cascade(&d, sh, shl, d.nsheet, st, max, (unsigned)vw, 600, scratch, ssz);
    struct lay o; o.cap = 1u << 20; o.it = malloc(o.cap * sizeof *o.it);
    struct lay_font lf = { 0, f_width, f_metrics, f_image };
    layout(&d, st, vw, &lf, &o);
    if (argc > 4 && !strcmp(argv[3], "--ppm")) {   /* the whole page, painted */
        int h = (int)((o.height + CSS_FX - 1) / CSS_FX); if (h < 600) h = 600; if (h > 8000) h = 8000;
        unsigned *pix = malloc((size_t)vw * (size_t)h * 4); for (long i = 0; i < (long)vw * h; i++) pix[i] = 0xFFFFFF;
        struct paint_target t = { pix, vw, h, vw, 0, 0 };
        struct paint_cb cb = { 0, p_text, p_image, p_checked };
        paint(&o, &t, &cb);
        FILE *f = fopen(argv[4], "wb"); fprintf(f, "P6\n%d %d\n255\n", vw, h);
        for (long i = 0; i < (long)vw * h; i++) { unsigned c = pix[i]; fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f); }
        fclose(f);
    }
    /* ordinals: the nth element with its tag, the nth text node with something in it */
    unsigned *ord = calloc(d.count, sizeof *ord), *tord = calloc(d.count, sizeof *tord), tn = 0;
    { struct { char t[DOM_TAG]; unsigned c; } seen[256]; unsigned ns = 0;
      for (unsigned k = 0; k < d.count; k++) {
          if (d.n[k].type == DOM_TEXT) { int any = 0; for (unsigned i = 0; i < d.n[k].tlen; i++) if (!strchr(" \n\t\r\f", d.n[k].text[i])) { any = 1; break; } if (any) tord[k] = ++tn; continue; }
          unsigned j = 0; while (j < ns && strcmp(seen[j].t, d.n[k].tag)) j++;
          if (j == ns && ns < 256) { strcpy(seen[ns].t, d.n[k].tag); seen[ns++].c = 0; }
          if (j < 256) ord[k] = seen[j].c++;
      } }
    printf("{\"height\":%.3f,\"boxes\":[", PX(o.height));
    int first = 1;
    for (unsigned i = 0; i < o.count; i++) {
        struct lay_item *it = &o.it[i]; if (it->kind != LAY_BOX) continue;
        printf("%s{\"tag\":\"%s\",\"ord\":%u,\"x\":%.3f,\"y\":%.3f,\"w\":%.3f,\"h\":%.3f}", first ? "" : ",", d.n[it->node].tag, ord[it->node], PX(it->x), PX(it->y), PX(it->w), PX(it->h));
        first = 0;
    }
    printf("],\"lines\":[");
    first = 1;
    for (unsigned i = 0; i < o.count; ) {   /* words of one text node on one baseline make one line */
        struct lay_item *it = &o.it[i];
        if (it->kind != LAY_TEXT || d.n[it->node].type != DOM_TEXT) { i++; continue; }
        int x0 = it->x - it->lead, x1 = it->x + it->w + it->trail, b = it->base, node = it->node; unsigned j = i + 1;
        while (j < o.count && o.it[j].kind == LAY_TEXT && o.it[j].node == node && o.it[j].base == b) { x1 = o.it[j].x + o.it[j].w + o.it[j].trail; j++; }
        int a, de, g; f_metrics(0, it->st, &a, &de, &g);
        printf("%s{\"t\":%u,\"x\":%.3f,\"y\":%.3f,\"w\":%.3f,\"h\":%.3f,\"text\":", first ? "" : ",", tord[node], PX(x0), PX(b - a), PX(x1 - x0), PX(a + de));
        js(it->text, it->n); putchar('}');
        first = 0; i = j;
    }
    printf("],\"dropped\":%u}\n", o.dropped);
    return 0;
}
