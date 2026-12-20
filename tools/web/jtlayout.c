/* tools/web/jtlayout.c (25.2.0): the browser engine on the host. Parses an HTML file (and the stylesheets it links,
   from beside it), cascades, lays it out at a viewport width with the Pi's own fonts (drivers/ttf.c and its embedded
   faces), and prints every box and every line of text as JSON, in CSS px. tools/checks/browser-ref-check.py compares
   that with what Chrome lays out for the same page and fonts.
   Usage: jtlayout [--js=URL [--clicks=FILE]] page.html [width [--ppm out.ppm]]
   26.2.0: --js=URL first runs the page's scripts (user/jsdom.c, as the Pi's qjs --page does) and lays out what they
   leave; only in a build with -DJT_JS and QuickJS linked (tools/checks/qjs_host.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
/* a file to read, or 0: on Linux a folder opens too, and tells its size as LONG_MAX */
static FILE *file_at(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISREG(st.st_mode) ? fopen(path, "rb") : 0; }
#include "dom.h"
#include "css.h"
#include "layout.h"
#include "ttf.h"
#ifdef JT_JS
#include "../../user/jsdom.h"
static void js_say(const char *l) { fprintf(stderr, "%s\n", l); }
static char *slurp(const char *path, unsigned *n);
static char dir[1024];
static char *js_load(void *u, int k, const char *src, unsigned *n) {   /* 26.3.0: a <script src> from beside the page */
    (void)u; (void)k;
    if (strstr(src, "://") || src[0] == '/') return 0;
    char path[2048]; snprintf(path, sizeof path, "%s/%s", dir, src);
    return slurp(path, n);
}
static const char *js_at;
static char *js_get(void *u, const char *url, unsigned *n, int *status) {   /* 26.25.0: modules and fetch, from beside the page too, as jsdom-host.c's */
    (void)u; const char *sl = strrchr(js_at, '/'); size_t k = sl ? (size_t)(sl - js_at) + 1 : 0;
    if (!k || strncmp(url, js_at, k)) return 0;
    char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)strcspn(url + k, "?#"), url + k);
    char *b = slurp(path, n); *status = b ? 200 : 404;
    if (!b) { b = calloc(1, 1); *n = 0; }
    return b;
}
#endif
#include "paint.h"
#include "png.h"
#include "webp.h"

#include "webtext.h"
static char dir[1024];
static const struct dom *D;
static int f_image(void *u, int k, int *w, int *h) {   /* a PNG's size from its IHDR */
    (void)u; const char *src; unsigned sn; *w = *h = 0;
    if (!dom_attr(D, k, "src", &src, &sn) || sn > 900) return 0;
    for (unsigned i = 0; i < sn; i++) if (src[i] == '?') sn = i;
    char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)sn, src);
    FILE *f = file_at(path); if (!f) return 0;
    unsigned char b[24]; size_t got = fread(b, 1, 24, f); fclose(f);
    if (got < 24 || memcmp(b + 1, "PNG", 3)) return 0;
    *w = (int)((unsigned)b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19]) * CSS_FX; *h = (int)((unsigned)b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23]) * CSS_FX;
    return 1;
}
static char *slurp(const char *path, unsigned *n) {
    FILE *f = file_at(path); if (!f) return 0;
    fseek(f, 0, SEEK_END); long z = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)z + 1); *n = (unsigned)fread(b, 1, (size_t)z, f); fclose(f); b[*n] = 0; return b;
}
/* --ppm: the page painted, through webtext.c with stb_truetype's glyphs uncached */
static unsigned char *last;
static int raster(void *u, ttf_font_t *f, unsigned cp, int size64, int shift64, struct webtext_glyph *g) {
    (void)u; ttf_glyph_t t; free(last); last = 0;
    if (ttf_glyph_at(f, cp, (float)size64 / CSS_FX, shift64, &t) != 0) return 0;
    last = t.coverage; g->cov = t.coverage; g->w = t.width; g->h = t.height; g->xoff = t.xoff; g->yoff = t.yoff;
    return g->cov != 0;
}
static void p_text(void *u, const struct css_style *s, const char *t, unsigned n, int x, int base, unsigned color, const struct paint_target *tg) {
    (void)u; webtext_draw(s, t, n, x, base, color, tg, raster, 0);
}
static const struct css_style *STYLES;
static void p_image(void *u, int k, int x, int y, int w, int h, const struct paint_target *t) {
    (void)u; const char *src; unsigned sn;
    if (!dom_attr(D, k, "src", &src, &sn) || sn > 900 || w <= 0 || h <= 0) return;
    for (unsigned i = 0; i < sn; i++) if (src[i] == '?') sn = i;
    char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)sn, src);
    FILE *f = fopen(path, "rb"); if (!f) return;
    static unsigned char buf[8 << 20]; unsigned n = (unsigned)fread(buf, 1, sizeof buf, f); fclose(f);
    unsigned char *pxs; unsigned iw, ih, ch;
    if (webp_size(buf, n, &iw, &ih)) { ch = 4; if (webp_decode(buf, n, &pxs, &iw, &ih) != 0) return; }
    else if (png_decode(buf, n, &pxs, &iw, &ih, &ch) != 0) return;
    paint_fit(t, css_of(D, STYLES, k), pxs, (int)ch, (int)iw, (int)ih, x, y, w, h);
    free(pxs);
}
static int p_checked(void *u, int k) { (void)u; return dom_attr(D, k, "checked", 0, 0); }
static void js(const char *s, unsigned n) { putchar('"'); for (unsigned i = 0; i < n; i++) { unsigned char c = (unsigned char)s[i]; if (c == '"' || c == '\\') printf("\\%c", c); else if (c < 32) printf("\\u%04x", c); else putchar(c); } putchar('"'); }
#define PX(v) ((double)(v) / CSS_FX)
int main(int argc, char **argv) {
    const char *js_url = 0;
    if (argc > 1 && !strncmp(argv[1], "--js=", 5)) { js_url = argv[1] + 5; argv++; argc--; }
    const char *clicks_file = 0;   /* 26.4.0: --clicks=FILE, one selector a line, clicked in order after the page loads */
    if (argc > 1 && !strncmp(argv[1], "--clicks=", 9)) { clicks_file = argv[1] + 9; argv++; argc--; }
    if (argc < 2) { fprintf(stderr, "usage: jtlayout [--js=URL] page.html [width]\n"); return 2; }
    int vw = argc > 2 ? atoi(argv[2]) : 800;
    if (!webtext_init()) { fprintf(stderr, "a face did not load\n"); return 1; }
    snprintf(dir, sizeof dir, "%s", argv[1]); char *sl = strrchr(dir, '/'); if (sl) *sl = 0; else strcpy(dir, ".");
    unsigned n; char *html = slurp(argv[1], &n); if (!html) { perror(argv[1]); return 1; }
    if (js_url) {
#ifdef JT_JS
        unsigned cn; char *clicks = clicks_file ? slurp(clicks_file, &cn) : 0;
        js_at = js_url; jsdom_net(js_get, 0);
        unsigned jn; char *j = jsdom_run(html, n, js_url, clicks, &jn, js_say, js_load, 0);
        if (j) { html = j; n = jn; } else fprintf(stderr, "jtlayout: the scripts did not run, the page lays out as it came\n");
#else
        fprintf(stderr, "jtlayout: built without -DJT_JS, so --js is not here\n"); return 2;
#endif
    }
    static struct dom d; unsigned asz = 32u << 20; void *arena = malloc(asz);
    dom_parse(&d, html, n, arena, asz); D = &d;
    const char *sh[DOM_SHEETS]; unsigned shl[DOM_SHEETS];
    for (unsigned i = 0; i < d.nsheet; i++) {
        sh[i] = d.sheet[i]; shl[i] = d.sheet_len[i];
        if (d.sheet_link[i]) { char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)d.sheet_len[i], d.sheet[i]); unsigned m; char *c = slurp(path, &m); sh[i] = c; shl[i] = c ? m : 0; }
    }
    unsigned max = 65536; struct css_style *st = malloc(max * sizeof *st); STYLES = st; unsigned ssz = 16u << 20; void *scratch = malloc(ssz);
    css_cascade(&d, sh, shl, d.nsheet, st, max, (unsigned)vw, 600, scratch, ssz);
    struct lay o; o.cap = 1u << 20; o.it = malloc(o.cap * sizeof *o.it);
    struct lay_font lf = { 0, webtext_width, webtext_metrics, f_image };
    layout(&d, st, vw, &lf, &o);
    if (argc > 4 && !strcmp(argv[3], "--ppm")) {   /* the whole page, painted */
        int h = (int)((o.height + CSS_FX - 1) / CSS_FX); if (h < 600) h = 600; if (h > 8000) h = 8000;
        unsigned *pix = malloc((size_t)vw * (size_t)h * 4); for (long i = 0; i < (long)vw * h; i++) pix[i] = 0xFFFFFF;
        struct paint_target t = { pix, vw, h, vw, 0, 0, 2 };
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
          if (d.n[k].type == DOM_TEXT && d.n[k].parent >= 0 && (!strcmp(d.n[d.n[k].parent].tag, "style") || !strcmp(d.n[d.n[k].parent].tag, "script"))) continue;   /* 26.2.0: their raw text, uncounted as record-refs.py leaves it out */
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
        int a, de, g; webtext_metrics(0, it->st, &a, &de, &g);
        printf("%s{\"t\":%u,\"x\":%.3f,\"y\":%.3f,\"w\":%.3f,\"h\":%.3f,\"text\":", first ? "" : ",", tord[node], PX(x0), PX(b - a), PX(x1 - x0), PX(a + de));
        js(it->text, it->n); putchar('}');
        first = 0; i = j;
    }
    printf("],\"dropped\":%u}\n", o.dropped);
    return 0;
}
