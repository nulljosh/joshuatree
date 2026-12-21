/* web.c (26.0.0): Blackcomb's pages drawn by the browser engine. browser.c hands over each page's HTML (web_load); the
   window asks for it painted into its well (web_draw), laid out again only when the width or the loaded images change,
   and asks which link is under a click (web_link_at). The tree, styles and items live in static arrays, so a page never
   takes from the heap the fetch shares. A page the engine cannot hold (too big, or a tree cut short) is refused and the
   window keeps its text view. The tree keeps its own copy of every string, so the page's buffer can go with its fetch. The engine and its text are the host check's own: drivers/dom.c, css.c, layout.c,
   paint.c and webtext.c, held to Chrome by tools/checks/browser-ref-check.py; tools/checks/arm64-web-check.py holds this
   file to the same shots in QEMU. Integer only. */
#include "../../drivers/dom.h"
#include "../../drivers/css.h"
#include "../../drivers/layout.h"
#include "../../drivers/paint.h"
#include "../../drivers/webtext.h"
#include "web.h"

void uart_puts(const char *s);
void uart_putc(char c);
void uart_dec(unsigned v);
int text_raster(void *u, ttf_font_t *f, unsigned cp, int size64, int shift64, struct webtext_glyph *g);   /* text.c */
int browser_image_of(const char *src, unsigned n);   /* browser.c: the page's image k for an <img src>, or -1 */
const unsigned *browser_image(unsigned k, unsigned *w, unsigned *h); int browser_image_size(unsigned k, unsigned *w, unsigned *h);
unsigned browser_images_loaded(void);

/* About 3.3 MiB in all, from the heap once at boot (web_init, before any heap_mark can rewind it), not static: the swap
   pool sits after the app arenas, whose start follows the kernel's end, and on QEMU's 256 MiB virt it had 6 MiB to spare.
   13 MiB of static arrays here pushed it past the end of RAM (Code's check faulted at 0x50000000). No room at boot: the
   window keeps its text view. */
static int roomy;                 /* web_init: the heap is the board's 48 MiB. 2026-12-19: a long Wikipedia article is 1.7 MB, 13,000 elements and 29,000
                                     items; it did not fit, and Blackcomb showed its text with no styles (Joshua). 17 MiB then, 3.3 otherwise */
#define WEB_ARENA (roomy ? 6u << 20 : 1280u << 10)   /* the tree, its text and its <style> blocks */
#define WEB_STYLES (roomy ? 20480u : 4096u)           /* computed styles, one per element; past that an element takes its parent's */
#define WEB_SCRATCH (roomy ? 1536u << 10 : 768u << 10)  /* the parsed rules, and a quarter of it for custom properties */
#define WEB_ITEMS (roomy ? 49152u : 12288u)           /* boxes, words, rules and images, in paint order */
#define WEB_CSS (512u << 10)      /* 26.5.0: the page's <link rel=stylesheet> sheets, fetched as it loads */
void *kmalloc(unsigned int n);
unsigned long heap_mark(void); void heap_release(unsigned long m); unsigned long heap_total(void);
int browser_resolve(const char *href, unsigned n, char *out, unsigned *num); int browser_get(const char *url, char **body, unsigned *n);   /* browser.c */
static unsigned char *arena, *scratch;
static char *css_pool;
static const char *lsheet[DOM_SHEETS]; static unsigned lsheet_len[DOM_SHEETS], lsheet_sum[DOM_SHEETS], nlinked;
static struct css_style *st;
static struct lay_item *items;
void web_init(void) {   /* text.c's text_init, at boot */
    if (arena) return;
    roomy = heap_total() >= 48ul << 20;   /* 30.7.3: the heap's size, not what was free: a nettask holding the top of the heap at boot
                                             (heap_set_limit) left under 40 MiB free now and then, and the long article fell back to text */
    arena = kmalloc(WEB_ARENA); scratch = kmalloc(WEB_SCRATCH);
    st = kmalloc(WEB_STYLES * sizeof *st); items = kmalloc(WEB_ITEMS * sizeof *items);
    if (!arena || !scratch || !st || !items) { arena = 0; uart_puts("web: no room for the engine, Blackcomb shows text\n"); }
    css_pool = kmalloc(WEB_CSS);   /* none: pages draw without their linked sheets */
}
static struct dom d;
/* 26.7.0: what was typed into a field on a page with no scripts to run it (web_set_text), drawn in its place */
#define OV_MAX 32   /* 26.9.0: was 8; a select's choice takes one too */
static struct { int node; unsigned at, n; } ov[OV_MAX];
static unsigned nov, ov_used;
#define OV_TEXT 256   /* 26.9.0: a field's text kept at most (the address bar gives 200), so all OV_MAX always fit */
static char ov_text[OV_MAX * OV_TEXT];
/* 26.8.0: boxes and radios ticked on the drawn page (node, on), and each select's chosen option (node, its index) */
#define CK_MAX 256   /* 26.9.0: was 32, which a survey's radio groups filled by the seventh click */
static struct { int node; int on; } ck[CK_MAX];
static unsigned nck;
static struct lay o;
static int ready, laid_w = -1, told, told_scroll, go_taken;   /* told: the links of this layout are on the log; go_taken: web_go read this load (26.6.0) */
static unsigned laid_imgs, laid_vh;
static int told_page;   /* 26.23.0: tell_page has spoken since the page came */

/* 26.23.0: a <canvas> a running page draws on (appwin.c, page_picture): jsdom_prelude.js marks it data-jt-canvas="K" */
const unsigned *page_picture(int k, int *w, int *h); int page_live(void); void page_tell(const char *s, unsigned n);
static int num_attr(int k, const char *name, int none) {
    const char *v; unsigned vn; int n = 0;
    if (d.n[k].type != DOM_ELEM || !dom_attr(&d, k, name, &v, &vn) || !vn || v[0] < '0' || v[0] > '9') return none;
    for (unsigned i = 0; i < vn && i < 6 && v[i] >= '0' && v[i] <= '9'; i++) n = n * 10 + (v[i] - '0');
    return n;
}
static int img_size(void *u, int k, int *w, int *h) {   /* the size the page's copy of the image was kept at */
    if (num_attr(k, "data-jt-canvas", 0)) { *w = num_attr(k, "width", 300) * CSS_FX; *h = num_attr(k, "height", 150) * CSS_FX; return 1; }
    (void)u; const char *src; unsigned sn, iw, ih;
    *w = *h = 0;
    if (!dom_attr(&d, k, "src", &src, &sn)) return 0;
    int i = browser_image_of(src, sn);
    if (i < 0 || !browser_image_size((unsigned)i, &iw, &ih)) return 0;
    *w = (int)iw * CSS_FX; *h = (int)ih * CSS_FX;
    return 1;
}
static const struct lay_font font = { 0, webtext_width, webtext_metrics, img_size };

/* 26.5.0: the page's linked sheets, each resolved against the page and fetched with browser.c's own fetch (its cookies,
   https), into css_pool in order. One that does not come back 200, or does not fit what is left, is left out, as Chrome
   leaves out a sheet that fails. A page loaded again with the same sheets (a click its scripts took, 26.4.0) keeps the
   ones it has: each is known by a sum of its resolved address. */
static unsigned url_sum(const char *u) { unsigned s = 2166136261u; while (*u) s = (s ^ (unsigned char)*u++) * 16777619u; return s; }
static void fetch_sheets(void) {
    static char url[1024];   /* URL_MAX */
    unsigned sum[DOM_SHEETS], nl = 0, same = 1;
    for (unsigned i = 0; i < d.nsheet; i++) {
        if (!d.sheet_link[i]) continue;
        unsigned num; url[0] = 0;
        sum[nl] = browser_resolve(d.sheet[i], d.sheet_len[i], url, &num) && url[0] ? url_sum(url) : 0;
        if (nl >= nlinked || sum[nl] != lsheet_sum[nl]) same = 0;
        nl++;
    }
    if (same && nl == nlinked) return;
    unsigned used = 0; nl = 0;
    for (unsigned i = 0; i < d.nsheet; i++) {
        if (!d.sheet_link[i]) continue;
        unsigned k = nl++, num; char *body; unsigned bn = 0; int st = -1;
        lsheet[k] = 0; lsheet_len[k] = 0; lsheet_sum[k] = sum[k];
        unsigned long mark = heap_mark();
        if (css_pool && sum[k] && browser_resolve(d.sheet[i], d.sheet_len[i], url, &num) && url[0]) st = browser_get(url, &body, &bn);
        if (st == 200 && bn <= WEB_CSS - used) {
            for (unsigned j = 0; j < bn; j++) css_pool[used + j] = body[j];
            lsheet[k] = css_pool + used; lsheet_len[k] = bn; used += bn;
            uart_puts("web: sheet "); uart_dec(k + 1); uart_puts(" fetched, "); uart_dec(bn); uart_puts(" bytes\n");
        } else { uart_puts("web: sheet "); uart_dec(k + 1); uart_puts(" did not load\n"); lsheet_sum[k] = 0; }
        heap_release(mark);
    }
    nlinked = nl;
}
int web_load(const char *h, unsigned n) {
    ready = 0; laid_w = -1;
    if (!n || !arena || !webtext_init()) return 0;
    if (!dom_parse(&d, h, n, arena, WEB_ARENA) || d.truncated) { uart_puts("web: page too big for the engine\n"); return 0; }
    fetch_sheets();
    ready = 1; go_taken = 0; nov = 0; ov_used = 0; nck = 0; told_page = 0;
    return 1;
}
void web_clear(void) { ready = 0; laid_w = -1; }
int web_ready(void) { return ready; }

static void relayout(int w, unsigned vh) {
    const char *sh[DOM_SHEETS]; unsigned shl[DOM_SHEETS], ns = 0;
    for (unsigned i = 0, k = 0; i < d.nsheet; i++) {   /* in the page's order: a <style> block, or the linked sheet fetch_sheets kept */
        if (!d.sheet_link[i]) { sh[ns] = d.sheet[i]; shl[ns++] = d.sheet_len[i]; }
        else if (k < nlinked && lsheet[k++]) { sh[ns] = lsheet[k - 1]; shl[ns++] = lsheet_len[k - 1]; }
    }
    if (!css_cascade(&d, sh, shl, ns, st, WEB_STYLES, (unsigned)w, vh, scratch, WEB_SCRATCH)) { ready = 0; uart_puts("web: styles did not fit\n"); return; }
    o.it = items; o.cap = WEB_ITEMS; o.count = 0;
    layout(&d, st, w, &font, &o);
    for (unsigned i = 0; i < o.count; i++) if (o.it[i].kind == LAY_FIELD)   /* 26.7.0: typed text in place of the value */
        for (unsigned j = 0; j < nov; j++) if (ov[j].node == o.it[i].node) { o.it[i].text = ov_text + ov[j].at; o.it[i].n = ov[j].n; o.it[i].lead = 0; }
    laid_w = w; laid_imgs = browser_images_loaded(); laid_vh = vh; told = 0;
    uart_puts("web: laid out at "); uart_dec((unsigned)w); uart_puts(" px, "); uart_dec(o.count); uart_puts(" items, "); uart_dec((unsigned)(o.height / CSS_FX)); uart_puts(" px tall\n");
}

static void p_text(void *u, const struct css_style *s, const char *t, unsigned n, int x, int base, unsigned color, const struct paint_target *tg) {
    (void)u; webtext_draw(s, t, n, x, base, color, tg, text_raster, 0);
}
static void p_canvas(int c, int x, int y, int w, int h, const struct paint_target *t) {   /* 0xAARRGGBB, the colour already times alpha, over what is there */
    int pw, ph; const unsigned *px = page_picture(c, &pw, &ph);
    if (!px) return;
    int a = x < 0 ? -x : 0, b = x + w > t->w ? t->w - x : w, same = pw == w && ph == h;
    for (int j = y < 0 ? -y : 0; j < h && y + j < t->h; j++) {
        const unsigned *s = px + (same ? j : (long)j * ph / h) * pw;   /* long: a page may ask for a canvas a million pixels tall */ unsigned *o_ = t->px + (long)(y + j) * t->pitch + x;
        for (int i = a; i < b; i++) {
            unsigned v = s[same ? i : (long)i * pw / w], al = v >> 24;
            if (al == 255) { o_[i] = v & 0xFFFFFF; continue; }
            if (!v) continue;
            unsigned g = o_[i], k = 255 - al, rb = (g & 0xFF00FF) * k + 0x800080, gg = (g >> 8 & 0xFF) * k + 0x80;
            rb = (rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF; gg = (gg + (gg >> 8)) >> 8 & 0xFF;
            o_[i] = ((v & 0xFFFFFF) + (rb | gg << 8)) & 0xFFFFFF;
        }
    }
}
static void p_image(void *u, int k, int x, int y, int w, int h, const struct paint_target *t) {
    int c = num_attr(k, "data-jt-canvas", 0);
    if (c) { p_canvas(c, x, y, w, h, t); return; }
    (void)u; const char *src; unsigned sn, iw, ih;
    if (!dom_attr(&d, k, "src", &src, &sn) || w <= 0 || h <= 0) return;
    int i = browser_image_of(src, sn);
    const unsigned *px = i >= 0 ? browser_image((unsigned)i, &iw, &ih) : 0;
    if (!px) return;
    paint_fit(t, css_of(&d, st, k), px, 0, (int)iw, (int)ih, x, y, w, h);   /* 26.23.0: only what shows, and in long: a tall enough <img> read past its pixels */
}
static int p_checked(void *u, int k) { (void)u; for (unsigned i = 0; i < nck; i++) if (ck[i].node == k) return ck[i].on; return dom_attr(&d, k, "checked", 0, 0); }   /* 26.8.0: as clicked */
static int link_of(int k) {   /* the <a href> k is in, or -1 */
    for (; k >= 0; k = d.n[k].parent) if (d.n[k].type == DOM_ELEM && d.n[k].tag[0] == 'a' && !d.n[k].tag[1] && dom_attr(&d, k, "href", 0, 0)) return k;
    return -1;
}
/* Once a layout, and at each new scroll for what has just come into view: "browser: shows link N at X,Y HREF" (screen pixels, the middle of its first word on screen), N counting
   the page's links from 1 in order, as the text view logged them for the checks. 26.9.0: with where it goes (its first
   200 bytes as written, up to any ? or #), and "browser: shows field TAG at X,Y NAME" for each form control drawn, so a check can find
   the link or the search box a real site drew without knowing its layout. */
static void uart_attr(int k, const char *name) {   /* up to a ? or #: a query can carry a token, and the log keeps no secrets */
    const char *v; unsigned vn;
    if (!dom_attr(&d, k, name, &v, &vn)) return;
    for (unsigned i = 0; i < vn && i < 200 && v[i] != '?' && v[i] != '#'; i++) uart_putc(v[i] < ' ' ? ' ' : v[i]);
}
static int control_of(int k) {   /* the input, select, textarea or button k is in, within three levels, or -1 */
    static const char *const C[] = { "input", "select", "textarea", "button" };
    for (int up = 0; k >= 0 && up < 4; k = d.n[k].parent, up++) {
        if (d.n[k].type != DOM_ELEM) continue;
        for (unsigned c = 0; c < 4; c++) { const char *a = C[c], *b = d.n[k].tag; unsigned i = 0; while (a[i] && a[i] == b[i]) i++; if (!a[i] && !b[i]) return k; }
    }
    return -1;
}
static int seen_lo, seen_hi;   /* the page rows (buffer px) already told since this layout: a scroll tells only what came into view */
static void tell_links(int x, int y, int w, int h, int scroll, int zoom2) {
    if (!told) seen_lo = seen_hi = 0;
    told = 1; told_scroll = scroll;
    int last = -1; unsigned n = 0;
    for (unsigned i = 0; i < o.count; i++) {
        const struct lay_item *it = &o.it[i];
        if (it->kind != LAY_TEXT) continue;
        int a = link_of(it->node);
        if (a < 0 || a == last) continue;
        last = a; n++;
        int cx = (it->x + it->w / 2) * zoom2 / 2 / CSS_FX, cy = (it->y + it->h / 2) * zoom2 / 2 / CSS_FX - scroll;
        if (cx < 0 || cx >= w || cy < 0 || cy >= h || (cy + scroll >= seen_lo && cy + scroll < seen_hi)) continue;
        uart_puts("browser: shows link "); uart_dec(n); uart_puts(" at "); uart_dec((unsigned)(x + cx)); uart_puts(","); uart_dec((unsigned)(y + cy));
        uart_putc(' '); uart_attr(a, "href"); uart_puts("\n");
    }
    /* each control at the middle of all it draws (26.9.0: its first piece was an empty icon in Wikipedia's search button) */
    static struct { int node, x0, y0, x1, y1; } cb[64]; unsigned ncb = 0;
    for (unsigned i = 0; i < o.count; i++) {
        const struct lay_item *it = &o.it[i];
        int c = control_of(it->node);
        if (c < 0 || it->w <= 0 || it->h <= 0) continue;
        unsigned j = 0; while (j < ncb && cb[j].node != c) j++;
        if (j == ncb) { if (ncb == 64) continue; ncb++; cb[j].node = c; cb[j].x0 = it->x; cb[j].y0 = it->y; cb[j].x1 = it->x + it->w; cb[j].y1 = it->y + it->h; continue; }
        if (it->x < cb[j].x0) cb[j].x0 = it->x;
        if (it->y < cb[j].y0) cb[j].y0 = it->y;
        if (it->x + it->w > cb[j].x1) cb[j].x1 = it->x + it->w;
        if (it->y + it->h > cb[j].y1) cb[j].y1 = it->y + it->h;
    }
    for (unsigned j = 0; j < ncb; j++) {
        int c = cb[j].node;
        int cx = (cb[j].x0 + cb[j].x1) / 2 * zoom2 / 2 / CSS_FX, cy = (cb[j].y0 + cb[j].y1) / 2 * zoom2 / 2 / CSS_FX - scroll;
        if (cx < 0 || cx >= w || cy < 0 || cy >= h || (cy + scroll >= seen_lo && cy + scroll < seen_hi)) continue;
        uart_puts("browser: shows field "); uart_puts(d.n[c].tag); uart_puts(" at "); uart_dec((unsigned)(x + cx)); uart_puts(","); uart_dec((unsigned)(y + cy));
        uart_putc(' '); uart_attr(c, !dom_attr(&d, c, "name", 0, 0) && dom_attr(&d, c, "title", 0, 0) ? "title" : "name"); uart_puts("\n");   /* 26.25.0: a button with no name goes by its tooltip */
    }
    if (scroll + h > seen_lo && scroll < seen_hi) { if (scroll < seen_lo) seen_lo = scroll; if (scroll + h > seen_hi) seen_hi = scroll + h; }   /* 26.9.0: overlapping, grown */
    else { seen_lo = scroll; seen_hi = scroll + h; }
}

/* 26.23.0: what a running page has to know of where it is, when it changed: the view's size and how far it is scrolled ("V"),
   and for each canvas its place on the page in CSS px and its size on the screen ("C", which it draws at). */
static int where_at(int v, int zoom2) { v *= zoom2; return v >= 0 ? (v + CSS_FX) / (2 * CSS_FX) : -((-v + CSS_FX) / (2 * CSS_FX)); }   /* as paint.c's px */
static void tell_ints(char op, const int *v, unsigned n) {
    char l[96]; unsigned z = 0; l[z++] = op;
    for (unsigned i = 0; i < n; i++) {
        char dg[10]; unsigned e = 0, q = (unsigned)(v[i] < 0 ? -v[i] : v[i]);
        l[z++] = ' '; if (v[i] < 0) l[z++] = '-';
        do dg[e++] = (char)('0' + q % 10); while (q /= 10); while (e) l[z++] = dg[--e];
    }
    page_tell(l, z);
}
static void tell_page(int w, int h, int scroll, int zoom2) {
    static int view[3], cv[8][7]; static unsigned ncv;
    if (!page_live()) return;
    if (!told_page) { told_page = 1; view[0] = -1; ncv = 0; }
    int v[3] = { w * 2 / zoom2, h * 2 / zoom2, scroll * 2 / zoom2 };
    if (v[0] != view[0] || v[1] != view[1] || v[2] != view[2]) { for (int i = 0; i < 3; i++) view[i] = v[i]; tell_ints('V', v, 3); }
    for (unsigned i = 0, c = 0; i < o.count && c < 8; i++) {
        const struct lay_item *it = &o.it[i]; int k;
        if (it->kind != LAY_IMAGE || !(k = num_attr(it->node, "data-jt-canvas", 0))) continue;
        int p[7] = { k, it->x / CSS_FX, it->y / CSS_FX, it->w / CSS_FX, it->h / CSS_FX, where_at(it->x + it->w, zoom2) - where_at(it->x, zoom2), where_at(it->y + it->h, zoom2) - where_at(it->y, zoom2) }, same = c < ncv;
        for (int j = 0; j < 7 && same; j++) same = p[j] == cv[c][j];
        if (!same) { for (int j = 0; j < 7; j++) cv[c][j] = p[j]; tell_ints('C', p, 7); }
        if (++c > ncv) ncv = c;
    }
}
static const struct paint_cb cb_all = { 0, p_text, p_image, p_checked };
/* A running page's pictures have changed: only their part of the page is drawn again, with whatever lies over or under them.
   r gets the rectangle drawn (buffer pixels), 0 when none of it is in view. */
int web_frame(unsigned *fb, unsigned pitch, int x, int y, int w, int h, int scroll, int zoom2, int *r) {
    int any = 0;
    if (!ready || laid_w != w * 2 / zoom2) return 0;
    for (unsigned i = 0; i < o.count; i++) {
        const struct lay_item *it = &o.it[i];
        if (it->kind != LAY_IMAGE || !num_attr(it->node, "data-jt-canvas", 0)) continue;
        int x0 = where_at(it->x, zoom2), y0 = where_at(it->y, zoom2) - scroll, x1 = where_at(it->x + it->w, zoom2), y1 = where_at(it->y + it->h, zoom2) - scroll;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > w) x1 = w;
        if (y1 > h) y1 = h;
        if (x0 >= x1 || y0 >= y1) continue;
        struct paint_target t = { fb + (long)(y + y0) * pitch + x + x0, x1 - x0, y1 - y0, (int)pitch, x0, scroll + y0, zoom2 };
        paint_rect(&t, 0, 0, t.w, t.h, 0xFFFFFFFFu);
        paint(&o, &t, &cb_all);
        if (!any || x + x0 < r[0]) r[0] = x + x0;
        if (!any || y + y0 < r[1]) r[1] = y + y0;
        if (!any || x + x1 > r[2]) r[2] = x + x1;
        if (!any || y + y1 > r[3]) r[3] = y + y1;
        any = 1;
    }
    return any;
}
/* The page into fb's rectangle x, y, w, h (buffer pixels), scrolled down by scroll buffer pixels, zoom2 half buffer pixels per CSS
   px. Returns the page's height in buffer pixels, or -1 when there is no page for the engine. */
int web_draw(unsigned *fb, unsigned pitch, int x, int y, int w, int h, int scroll, int zoom2) {
    if (!ready || w <= 0 || h <= 0) return -1;
    if (zoom2 < 1) zoom2 = 2;
    int cw = w * 2 / zoom2; unsigned vh = (unsigned)(h * 2 / zoom2);
    if (cw != laid_w || browser_images_loaded() != laid_imgs || vh != laid_vh) relayout(cw, vh);
    if (!ready) return -1;
    struct paint_target t = { fb + (long)y * pitch + x, w, h, (int)pitch, 0, scroll, zoom2 };
    paint_rect(&t, 0, 0, w, h, 0xFFFFFFFFu);   /* the canvas: white unless the page paints its own */
    tell_page(w, h, scroll, zoom2);   /* 26.23.0 */
    paint(&o, &t, &cb_all);
    if (!told || scroll != told_scroll) tell_links(x, y, w, h, scroll, zoom2);   /* 26.9.0: again after a scroll, so a check finds a link further down */
    return (int)((long)o.height * zoom2 / 2 / CSS_FX);
}
unsigned web_title(const char **t) { *t = d.title; return ready ? d.title_len : 0; }

/* The href of the link under page point px, py (CSS px from the page's top left), or 0. */
/* 26.4.0: when the page's scripts listen for clicks (user/jsdom.c marks its root data-jt-click and numbers every element
   data-jt-n), the number of the element under a click: the innermost element there, as Chrome's click target is. -1
   when they do not listen, or nothing numbered is there. web_prevented: the last click's default was prevented. */
static int root_el(void) { if (!d.n) return -1; for (int c = d.n[0].child; c >= 0; c = d.n[c].next) if (d.n[c].type == DOM_ELEM) return c; return -1; }
static int node_at(int px, int py) {   /* the deepest node drawn under a point, or -1 */
    int X = px * CSS_FX, Y = py * CSS_FX, best = -1, depth = -1;
    for (unsigned i = 0; i < o.count; i++) {   /* a box comes after what is in it, so the deepest node there wins, not the last */
        const struct lay_item *it = &o.it[i];
        if (it->kind != LAY_TEXT && it->kind != LAY_IMAGE && it->kind != LAY_BOX) continue;
        if (X < it->x || X >= it->x + it->w || Y < it->y || Y >= it->y + it->h) continue;
        int dp = 0; for (int k = it->node; k >= 0; k = d.n[k].parent) dp++;
        if (dp >= depth) { depth = dp; best = it->node; }
    }
    return best;
}
static int el_num(int k) {   /* the data-jt-n user/jsdom.c stamped on k, or -1 */
    const char *v; unsigned vn;
    if (k < 0 || d.n[k].type != DOM_ELEM || !dom_attr(&d, k, "data-jt-n", &v, &vn)) return -1;
    int n = 0; for (unsigned j = 0; j < vn && v[j] >= '0' && v[j] <= '9'; j++) n = n * 10 + (v[j] - '0');
    return n;
}
int web_canvas_at(int px, int py) { int k = ready && laid_w >= 0 ? node_at(px, py) : -1; return k >= 0 && num_attr(k, "data-jt-canvas", 0); }   /* 26.23.0: a running page's picture is what is under that point */
int web_wheels(void) { int r = root_el(); return ready && r >= 0 && dom_attr(&d, r, "data-jt-wheel", 0, 0); }   /* and it listens for the wheel */
int web_modal(void) { int r = root_el(); return ready && r >= 0 && dom_attr(&d, r, "data-jt-modal", 0, 0); }   /* 26.25.0: an open dialog stands before the page */
int web_listens(void) { int r = root_el(); return ready && r >= 0 && dom_attr(&d, r, "data-jt-click", 0, 0); }
int web_click_at(int px, int py) {
    int r = root_el();
    if (!ready || laid_w < 0 || r < 0 || !dom_attr(&d, r, "data-jt-click", 0, 0)) return -1;
    int best = node_at(px, py);
    for (int k = best; k >= 0; k = d.n[k].parent) {
        const char *v; unsigned vn;
        if (d.n[k].type == DOM_ELEM && dom_attr(&d, k, "data-jt-n", &v, &vn)) {
            int n = 0; for (unsigned j = 0; j < vn && v[j] >= '0' && v[j] <= '9'; j++) n = n * 10 + (v[j] - '0');
            return n;
        }
    }
    return -1;
}
/* 26.7.0: forms drawn by the engine. web_field_at says what form control is under a click: 1 a text field (an input
   that takes text, or a textarea), 2 a submit button; 0 none. It fills f: the node, its data-jt-n (-1 when the page's
   scripts did not number it), its name and which of the page's controls with that name it is (browser.c's fields are
   found by both), its form's place among the page's forms, and whether it is a password field. */
static int tag_is(int k, const char *t) { const char *g = d.n[k].tag; unsigned i = 0; for (; t[i]; i++) if (g[i] != t[i]) return 0; return !g[i]; }
static int type_is(int k, const char *t) {   /* the type attribute, case aside; "" matches a missing one */
    const char *v; unsigned vn; if (!dom_attr(&d, k, "type", &v, &vn)) return !t[0];
    unsigned i = 0; for (; t[i] && i < vn; i++) if ((v[i] | 32) != t[i]) return 0;
    return !t[i] && i == vn;
}
static int text_field(int k) {
    if (tag_is(k, "textarea")) return 1;
    if (!tag_is(k, "input")) return 0;
    static const char *const T[] = { "", "text", "search", "email", "url", "tel", "number", "password", 0 };
    for (unsigned i = 0; T[i]; i++) if (type_is(k, T[i])) return 1;
    return 0;
}
static int submit_button(int k) { return (tag_is(k, "button") && (type_is(k, "") || type_is(k, "submit"))) || (tag_is(k, "input") && (type_is(k, "submit") || type_is(k, "image"))); }
static int same_attr(int a, int b, const char *name) {
    const char *u, *v; unsigned un, vn;
    if (!dom_attr(&d, a, name, &u, &un) || !dom_attr(&d, b, name, &v, &vn) || un != vn) return 0;
    for (unsigned i = 0; i < un; i++) if (u[i] != v[i]) return 0;
    return 1;
}
static int form_of(int k);
int web_field_at(int px, int py, struct web_field *f) {
    if (!ready || laid_w < 0) return 0;
    int k = node_at(px, py), kind = 0;
    for (; k >= 0; k = d.n[k].parent) if (d.n[k].type == DOM_ELEM && (text_field(k) || submit_button(k))) { kind = text_field(k) ? 1 : 2; break; }
    if (!kind) {   /* 26.8.0: 3, a checkbox, radio or select */
        k = node_at(px, py);
        for (; k >= 0; k = d.n[k].parent) if (d.n[k].type == DOM_ELEM && (tag_is(k, "select") || (tag_is(k, "input") && (type_is(k, "checkbox") || type_is(k, "radio"))))) { kind = 3; break; }
        if (!kind) return 0;
    }
    f->node = k; f->el = el_num(k); f->secret = tag_is(k, "input") && type_is(k, "password");
    const char *v; unsigned vn = 0; f->name[0] = 0;
    if (dom_attr(&d, k, "name", &v, &vn)) { if (vn > sizeof f->name - 1) vn = sizeof f->name - 1; for (unsigned i = 0; i < vn; i++) f->name[i] = v[i]; f->name[vn] = 0; }
    f->nth = 0; f->form = -1;
    int fk = k; while (fk >= 0 && !(d.n[fk].type == DOM_ELEM && tag_is(fk, "form"))) fk = d.n[fk].parent;
    for (int j = 0; j < k; j++) {   /* nodes are numbered in document order */
        if (d.n[j].type != DOM_ELEM) continue;
        if (vn && (tag_is(j, "input") || tag_is(j, "select") || tag_is(j, "textarea")) && same_attr(j, k, "name") && form_of(j) == fk) f->nth++;   /* 26.9.0: in its own form */
    }
    if (fk >= 0) { f->form = 0; for (int j = 0; j < fk; j++) if (d.n[j].type == DOM_ELEM && tag_is(j, "form")) f->form++; }
    return kind;
}
/* What was typed into a field on a page with no scripts to run it: drawn in place of the field's own value until the
   next page (a page whose scripts listen gets it as an event instead, and draws what they leave). */
void web_set_text(int node, const char *t, unsigned n) {
    if (n > OV_TEXT) n = OV_TEXT;
    unsigned i = 0; while (i < nov && ov[i].node != node) i++;
    if (i < nov) {   /* 26.9.0: its old text goes, and the texts after it close up; before, every retype took more and the
                        field stopped changing once 2 KiB had been typed in all */
        unsigned at = ov[i].at, gone = ov[i].n;
        for (unsigned j = at; j + gone < ov_used; j++) ov_text[j] = ov_text[j + gone];
        ov_used -= gone;
        for (unsigned j = 0; j < nov; j++) if (ov[j].at > at) ov[j].at -= gone;
        ov[i].n = 0; ov[i].at = ov_used;
    }
    if (i == OV_MAX || ov_used + n > sizeof ov_text) { if (i < nov) laid_w = -1; return; }
    if (i == nov) nov++;
    for (unsigned j = 0; j < n; j++) ov_text[ov_used + j] = t[j];
    ov[i].node = node; ov[i].at = ov_used; ov[i].n = n; ov_used += n;
    laid_w = -1;   /* the next draw lays it out again with it */
}
/* 26.8.0: a click on a checkbox, radio or select of the drawn page, as Chrome does it: a box flips, a radio is picked
   and the others of its name in its form let go, a select moves to its next option (as browser.c's text view does,
   which has no list to drop down). Kept until the next page; drawn at once. */
static int ck_get(int k) { for (unsigned i = 0; i < nck; i++) if (ck[i].node == k) return ck[i].on; return -1; }
static void ck_set(int k, int on) {
    unsigned i = 0; while (i < nck && ck[i].node != k) i++;
    if (i == CK_MAX) return;
    if (i == nck) nck++;
    ck[i].node = k; ck[i].on = on;
}
static int form_of(int k) { while (k >= 0 && !(d.n[k].type == DOM_ELEM && tag_is(k, "form"))) k = d.n[k].parent; return k; }
/* For a select, its next option's value (its text when it has none) into out, as a script hears it chosen: the length,
   or -1 when k is not a select. */
int web_next_value(int k, char *out, unsigned cap) {
    if (!ready || k < 0 || (unsigned)k >= d.count || !tag_is(k, "select")) return -1;
    int cur = ck_get(k), n = 0, pick = -1;
    for (int c = d.n[k].child; c >= 0; c = d.n[c].next) if (d.n[c].type == DOM_ELEM && tag_is(c, "option")) { if (dom_attr(&d, c, "selected", 0, 0)) pick = n; n++; }
    if (!n) return -1;
    if (cur < 0) cur = pick < 0 ? 0 : pick;
    int next = (cur + 1) % n, i = 0;
    for (int c = d.n[k].child; c >= 0; c = d.n[c].next) if (d.n[c].type == DOM_ELEM && tag_is(c, "option") && i++ == next) {
        const char *v; unsigned vn;
        if (!dom_attr(&d, c, "value", &v, &vn)) { int t = d.n[c].child; v = t >= 0 && d.n[t].type == DOM_TEXT ? d.n[t].text : ""; vn = t >= 0 && d.n[t].type == DOM_TEXT ? d.n[t].tlen : 0; }
        if (vn >= cap) vn = cap - 1;
        for (unsigned j = 0; j < vn; j++) out[j] = v[j];
        out[vn] = 0;
        return (int)vn;
    }
    return -1;
}
void web_toggle(int k) {
    if (!ready || k < 0 || (unsigned)k >= d.count) return;
    if (tag_is(k, "select")) {
        int cur = ck_get(k), n = 0, pick = -1;
        for (int c = d.n[k].child; c >= 0; c = d.n[c].next) if (d.n[c].type == DOM_ELEM && tag_is(c, "option")) { if (cur < 0 && dom_attr(&d, c, "selected", 0, 0)) pick = n; n++; }
        if (!n) return;
        if (cur < 0) cur = pick < 0 ? 0 : pick;
        int next = (cur + 1) % n, i = 0;
        for (int c = d.n[k].child; c >= 0; c = d.n[c].next) if (d.n[c].type == DOM_ELEM && tag_is(c, "option") && i++ == next) {
            int t = d.n[c].child; web_set_text(k, t >= 0 && d.n[t].type == DOM_TEXT ? d.n[t].text : "", t >= 0 && d.n[t].type == DOM_TEXT ? d.n[t].tlen : 0);
        }
        ck_set(k, next);
    } else if (type_is(k, "radio")) {
        int f = form_of(k);
        ck_set(k, 1);   /* 26.9.0: first, and only the others that were on are let go, so a page of many groups keeps room */
        for (unsigned j = 0; j < d.count; j++) if (d.n[j].type == DOM_ELEM && (int)j != k && tag_is((int)j, "input") && type_is((int)j, "radio") && p_checked(0, (int)j) && form_of((int)j) == f && same_attr((int)j, k, "name")) ck_set((int)j, 0);
    } else {
        int on = ck_get(k); if (on < 0) on = dom_attr(&d, k, "checked", 0, 0);
        ck_set(k, !on);
    }
    laid_w = -1;
}
int web_prevented(void) { int r = ready ? root_el() : -1; return r >= 0 && dom_attr(&d, r, "data-jt-prevented", 0, 0); }
/* 26.6.0: where the page's scripts sent it (data-jt-go on the root, an http or https address jsdom.c resolved), into
   out; 0 when they did not. Read once a load, so a redraw of the same page does not go again. */
int web_go(char *out, unsigned cap) {
    int r = ready ? root_el() : -1; const char *v; unsigned vn;   /* 26.24.0: an empty page leaves no tree to ask; the first page of a session being one crashed the kernel */
    if (go_taken || r < 0 || !dom_attr(&d, r, "data-jt-go", &v, &vn) || !vn || vn >= cap) return 0;
    if (!(vn > 7 && v[0] == 'h' && v[1] == 't' && v[2] == 't' && v[3] == 'p')) return 0;
    unsigned o = 0;
    for (unsigned i = 0; i < vn; i++) {   /* the attribute's text, with dom.c's &amp; left as it came */
        if (v[i] == '&' && i + 4 < vn && v[i + 1] == 'a' && v[i + 2] == 'm' && v[i + 3] == 'p' && v[i + 4] == ';') { out[o++] = '&'; i += 4; }
        else out[o++] = v[i];
    }
    out[o] = 0;
    go_taken = 1;
    return 1;
}
const char *web_link_at(int px, int py, unsigned *n) {
    if (!ready || laid_w < 0) return 0;
    int X = px * CSS_FX, Y = py * CSS_FX;
    for (unsigned i = o.count; i-- > 0; ) {
        const struct lay_item *it = &o.it[i];
        if (it->kind != LAY_TEXT && it->kind != LAY_IMAGE && it->kind != LAY_BOX) continue;
        if (X < it->x || X >= it->x + it->w || Y < it->y || Y >= it->y + it->h) continue;
        int a = link_of(it->node); const char *v;
        if (a >= 0 && dom_attr(&d, a, "href", &v, n)) return v;
        if (it->kind != LAY_BOX) return 0;   /* a word or a picture that is no link: nothing under it is either */
    }
    return 0;
}
