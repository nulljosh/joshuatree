/* Smooth text for the ARM build: the same DejaVu faces and the same rasterizer (drivers/ttf.c) the i386 desktop uses,
   blended onto the framebuffer. This file is built with the floating point unit allowed; main.c is not, so everything
   crossing the boundary is an integer (sizes in tenths of a pixel). Each glyph is rasterized into the heap, drawn, then
   the heap is rolled back: the bump heap never frees, and a log of a few hundred characters would eat it. */
#include "../../drivers/ttf.h"
#include "../../drivers/webtext.h"   /* 26.0.0: text_raster, the engine's glyphs from the cache */
#include "../../lib/text_ink.h"   /* the coverage curve i386 and libjt use, so the Pi's text is as dense and sharp as theirs */
unsigned long heap_mark(void);
void heap_release(unsigned long mark);
void uart_puts(const char *s);

static ttf_font_t *face[3];   /* 0 mono, 1 sans bold, 2 sans */
#include "world_font.h"           /* 9.2.0: the faces past Latin-1, for lang.c's words (tools/gen/gen_world_font.py) */
#define WORLD_N (int)(sizeof world_faces / sizeof world_faces[0])
static ttf_font_t *world[WORLD_N];

/* 9.2.0: one character of UTF-8. A byte that does not start a whole sequence is taken as Latin-1, as every string was before. */
static unsigned utf8_next(const char **sp) {
    const unsigned char *s = (const unsigned char *)*sp;
    unsigned c = s[0], n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
    for (unsigned i = 1; i <= n; i++) if ((s[i] & 0xC0) != 0x80) n = 0;
    if (!n) { *sp += 1; return c; }
    unsigned cp = c & (0x3F >> n);
    for (unsigned i = 1; i <= n; i++) cp = cp << 6 | (s[i] & 0x3F);
    *sp += n + 1;
    return cp;
}
static ttf_font_t *face_for(int which, unsigned cp) {   /* the face asked for, else the first world face with the glyph */
    if (cp < 0x100 || ttf_has(face[which], cp)) return face[which];
    for (int i = 0; i < WORLD_N; i++) if (ttf_has(world[i], cp)) return world[i];
    return face[which];
}

/* 21, a smooth desktop: a glyph cache. Every character used to be rasterized from its outline each time it was drawn, in the
   desktop and in every app's JT_SYS_TEXT2: a key typed in Keyrate redrew a page of letters and spent most of its 19 ms here.
   A glyph is kept by face, character and size (its coverage in one pool taken at boot); when the pool or the table fills,
   the whole cache starts again, which costs one redraw's rasterizing. */
void *kmalloc(unsigned int n);
#define GC_SLOTS 1024u
#define GC_POOL (512u << 10)
struct gcache { const ttf_font_t *f; unsigned cp; int px10, w, h, xoff, yoff, adv; unsigned off; int used; };
static struct gcache *gc;   /* from the heap with the pool, not bss: the x86-64 image shares this file and must end under 4 MiB */
static unsigned char *gc_pool;
static unsigned gc_next, gc_n;
static const struct gcache *glyph_key(ttf_font_t *f, unsigned cp, int px10, float size, int shift64);
static const struct gcache *glyph_get(ttf_font_t *f, unsigned cp, int px10) { return glyph_key(f, cp, px10, (float)px10 / 10.0f, 0); }
/* 26.0.0: px10 is the cache's key. Text at a size in 1/64 px and a quarter-pixel shift (web.c's pages) keys on a negative
   number, so it never meets a px10 one. */
static const struct gcache *glyph_key(ttf_font_t *f, unsigned cp, int px10, float size, int shift64) {
    if (!gc || !gc_pool) return 0;   /* the heap had no room at boot: every glyph is rasterized, as before 21 */
    unsigned hsh = ((unsigned)(unsigned long)f * 2654435761u) ^ (cp * 40503u) ^ ((unsigned)px10 * 9973u), i = hsh & (GC_SLOTS - 1), vic = GC_SLOTS;
    for (unsigned k = 0; k < 8; k++, i = (i + 1) & (GC_SLOTS - 1)) {
        if (!gc[i].used) { vic = i; break; }
        if (gc[i].f == f && gc[i].cp == cp && gc[i].px10 == px10) return &gc[i];
    }
    unsigned long m = heap_mark();
    ttf_glyph_t g;
    if (ttf_glyph_at(f, cp, size, shift64, &g) != 0) { heap_release(m); return 0; }
    unsigned n = (unsigned)(g.width * g.height);
    if (n > GC_POOL / 8) { heap_release(m); return 0; }   /* a huge glyph is drawn the old way, not kept */
    if (gc_n >= GC_SLOTS * 3 / 4 || gc_next + n > GC_POOL) {   /* full: start again */
        for (unsigned k = 0; k < GC_SLOTS; k++) gc[k].used = 0;
        gc_next = gc_n = 0; vic = hsh & (GC_SLOTS - 1);
    }
    if (vic == GC_SLOTS) vic = hsh & (GC_SLOTS - 1);   /* eight in a row taken: this one goes (its pool bytes wait for the next start) */
    else gc_n++;
    struct gcache *e = &gc[vic];
    for (unsigned k = 0; k < n; k++) gc_pool[gc_next + k] = g.coverage[k];
    e->f = f; e->cp = cp; e->px10 = px10; e->w = g.width; e->h = g.height; e->xoff = g.xoff; e->yoff = g.yoff; e->adv = g.advance;
    e->off = gc_next; e->used = 1;
    gc_next += (n + 7) & ~7u;
    heap_release(m);
    return e;
}

int text_init(void) {
    if (!gc_pool) { gc_pool = kmalloc(GC_POOL); gc = kmalloc(GC_SLOTS * sizeof *gc); if (gc) for (unsigned k = 0; k < GC_SLOTS; k++) gc[k].used = 0; }   /* at boot, before any heap_mark could rewind over them */
    face[0] = ttf_load_face(TTF_FACE_MONO);
    face[1] = ttf_load_face(TTF_FACE_SANS_BOLD);
    face[2] = ttf_load_face(TTF_FACE_SANS);
    for (int i = 0; i < WORLD_N; i++) world[i] = ttf_load(world_faces[i]);
    { extern void lang_selftest(void) __attribute__((weak)); if (lang_selftest) lang_selftest(); }
    { extern int webtext_init(void) __attribute__((weak)); if (webtext_init) webtext_init(); }
    { extern void web_init(void) __attribute__((weak)); if (web_init) web_init(); }   /* 26.0.0: the engine's 3.3 MiB, from the heap at boot */   /* 26.0.0: the engine's six faces, at boot like these: loaded under a page's heap mark they were freed with it */   /* lang.c, where it is linked */
    int ok = (face[0] != 0) + (face[1] != 0) + (face[2] != 0);   /* 4.27.0: the i386 boot's "fonts N of N ok" line, for the Pi's three faces */
    char line[] = "fonts 0 of 3 ok\n"; line[6] = (char)('0' + ok);
    uart_puts(line);
    return ok == 3;
}

/* Draws one string with its baseline at `baseline`, returns the pen x after it. `fg` is already in the framebuffer's
   byte order; each of its three colour lanes is blended on its own, so the order does not matter here. */
int text_draw(int which, const char *s, int x, int baseline, int px10, unsigned fg, unsigned *fb, unsigned pitch, int w, int h) {
    ttf_font_t *f = face[which];
    if (!f) return x;
    float px = (float)px10 / 10.0f;
    while (*s) {
        unsigned cp = utf8_next(&s);
        ttf_font_t *ff = face_for(which, cp);
        const struct gcache *e = glyph_get(ff, cp, px10);
        if (e) {   /* 21: from the cache */
            const unsigned char *cov = gc_pool + e->off;
            for (int j = 0; j < e->h; j++) {
                int yy = baseline + e->yoff + j;
                if (yy < 0 || yy >= h) continue;
                for (int i = 0; i < e->w; i++) {
                    int xx = x + e->xoff + i;
                    unsigned a = cov[j * e->w + i];
                    if (!a || xx < 0 || xx >= w) continue;
                    unsigned d = fb[yy * pitch + xx], o = 0;
                    a = (unsigned)text_ink((int)a, fg, d);
                    for (int sh = 0; sh < 24; sh += 8) {
                        int dl = (int)(d >> sh & 0xFF), fl = (int)(fg >> sh & 0xFF);
                        o |= (unsigned)(dl + (fl - dl) * (int)a / 255) << sh;
                    }
                    fb[yy * pitch + xx] = o;
                }
            }
            x += e->adv;
            continue;
        }
        unsigned long m = heap_mark();
        ttf_glyph_t g;
        if (ttf_glyph(ff, cp, px, &g) == 0) {
            for (int j = 0; j < g.height; j++) {
                int yy = baseline + g.yoff + j;
                if (yy < 0 || yy >= h) continue;
                for (int i = 0; i < g.width; i++) {
                    int xx = x + g.xoff + i;
                    unsigned a = g.coverage[j * g.width + i];
                    if (!a || xx < 0 || xx >= w) continue;
                    unsigned d = fb[yy * pitch + xx], o = 0;
                    a = (unsigned)text_ink((int)a, fg, d);
                    for (int sh = 0; sh < 24; sh += 8) {
                        int dl = (int)(d >> sh & 0xFF), fl = (int)(fg >> sh & 0xFF);
                        o |= (unsigned)(dl + (fl - dl) * (int)a / 255) << sh;
                    }
                    fb[yy * pitch + xx] = o;
                }
            }
            x += g.advance;
        }
        heap_release(m);
    }
    return x;
}

/* 26.0.0: webtext.c's rasterizer on the Pi: the glyph from the cache, its shift rounded to a quarter pixel */
int text_raster(void *u, ttf_font_t *f, unsigned cp, int size64, int shift64, struct webtext_glyph *g) {
    (void)u;
    int q = (shift64 + 8) >> 4;   /* 0..4 quarters */
    const struct gcache *e = glyph_key(f, cp, -1 - (size64 * 5 + q), (float)size64 / 64.0f, q * 16);
    if (!e || !e->w || !e->h) return 0;
    g->cov = gc_pool + e->off; g->w = e->w; g->h = e->h; g->xoff = e->xoff; g->yoff = e->yoff;
    return 1;
}
int text_chars(const char *s) { int n = 0; while (*s) { utf8_next(&s); n++; } return n; }   /* 9.2.0: characters, not bytes */
int text_covers(const char *s) {   /* 9.2.0: every character of s has a glyph in Tree Sans or a world face */
    while (*s) { unsigned cp = utf8_next(&s); if (cp >= 0x100 && !ttf_has(face_for(2, cp), cp)) return 0; }
    return 1;
}

int text_width(int which, const char *s, int px10) {   /* pen advance of a whole string, for centring */
    ttf_font_t *f = face[which];
    int w = 0;
    if (f) while (*s) { unsigned cp = utf8_next(&s); w += ttf_advance(face_for(which, cp), cp, (float)px10 / 10.0f); }
    return w;
}

/* Rasterizes 'M' in the console face and checks the result looks like an M: a sane box and advance for the size, ink
   in nearly every column and a fair share of the box covered. Answers the measurements too, for the boot log. */
int text_selftest(int px10, int *w, int *h, int *adv) {
    *w = *h = *adv = 0;
    if (!face[0]) return 0;
    float px = (float)px10 / 10.0f;
    unsigned long m = heap_mark();
    ttf_glyph_t g;
    int ok = 0;
    if (ttf_glyph(face[0], 'M', px, &g) == 0) {
        *w = g.width; *h = g.height; *adv = g.advance;
        int ink = 0, cols = 0;
        for (int i = 0; i < g.width; i++) {
            int any = 0;
            for (int j = 0; j < g.height; j++) if (g.coverage[j * g.width + i] > 64) { ink++; any = 1; }
            cols += any;
        }
        ok = g.width >= px * 0.35f && g.width <= px && g.height >= px * 0.5f && g.height <= px
          && g.advance >= px * 0.45f && g.advance <= px * 0.75f && cols >= g.width - 2 && ink * 5 >= g.width * g.height;
    }
    heap_release(m);
    return ok;
}
