/* vice3d: the 3D engine under Vancouver Vice (user/vice.c), one header, floats, no GPU.
 *
 * A scene is a list of flat convex shapes. Each is turned into view space, cut to the view, and kept as a plane: one over
 * depth, texture place and light, all straight lines across the screen once divided by depth. The game's own thread only
 * writes down what to draw; the cores share out the sums, each noting its shapes in the bands of 8 rows they touch. Then every core takes the next band nobody has (so no two touch a pixel, and a band stays in the cache)
 * and fills it, 16 pixels between divisions, four at a time, nearest shape wins by a depth buffer.
 * Textures have mipmaps and are smoothed when close. The ground looks its light up in a map of the sun's shadows worked out
 * once, when the city is built. The sky is a picture of the whole horizon, recoloured as the day goes.
 *
 * Space: x east, y up, z south, in the game's world units (9.1 to a metre). Headings are vice.c's: 64 steps of 256. */
#ifndef VICE3D_H
#define VICE3D_H
typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8;

/* the art: tools/gen/gen-vice-art.py */
#ifdef __APPLE__
__asm__(".const_data\n.globl _vice_art\n.p2align 4\n_vice_art:\n.incbin \"vice_art.bin\"\n.byte 0\n.text\n");
#else
__asm__(".section .rodata.vice_art,\"a\"\n.globl vice_art\n.balign 16\nvice_art:\n.incbin \"vice_art.bin\"\n.byte 0\n.text\n");
#endif
extern const u8 vice_art[] __attribute__((visibility("hidden")));
struct art { const u8 *p; int a, b, c; };
static u32 rd32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static struct art art(const char *name) {
    struct art r = {0, 0, 0, 0}; int n = (int)rd32(vice_art + 4);
    for (int i = 0; i < n; i++) {
        const u8 *e = vice_art + 8 + 24 * i; int k = 0;
        while (k < 8 && (char)e[k] == name[k] && name[k]) k++;
        if (k == 8 || (!name[k] && !e[k])) { r.p = vice_art + rd32(e + 8); r.a = (int)rd32(e + 12); r.b = (int)rd32(e + 16); r.c = (int)rd32(e + 20); return r; }
    }
    return r;
}

/* memory: taken once, never given back */
#ifdef JT_SYS_BRK
void *calloc(unsigned long n, unsigned long size);   /* libjt's. The JPEG reader takes its memory there too, and only one of them can move the heap's top (30.17.0) */
static unsigned long grab_at JT_DATA = 0, grab_end JT_DATA = 0;
static void *grab(unsigned long n) {   /* a megabyte at a time: the kernel writes a serial line for each ask, and the art alone makes a thousand */
    n = (n + 63) & ~63UL;
    if (grab_end - grab_at < n) {
        unsigned long size = n > 0x40000 ? n : 0x100000; unsigned long p = (unsigned long)calloc(1, size + 63);
        if (!p && size > n) p = (unsigned long)calloc(1, (size = n) + 63);
        if (!p) return 0;
        p = (p + 63) & ~63UL; if (size == n) return (void *)p;   /* a big one is its own; the pool goes on where it was */
        grab_at = p; grab_end = p + size;
    }
    unsigned long p = grab_at; grab_at += n; return (void *)p;
}
#else
static void *grab(unsigned long n) { return calloc(1, n); }
#endif

/* every core (as user/webgl.c does it): all(f) runs f(0), f(1) ... at once and comes back when all are done. Before they fill the picture they work out its shapes. */
static void fill_job(int id); static void shape_job(int id);
#if defined(JT_SYS_BRK) && defined(__aarch64__)
#include "libjt/thread.h"
#define CORES 4
static jt_mutex mu JT_DATA = JT_MUTEX_INIT; static jt_cond go_ JT_DATA = JT_COND_INIT, all_done JT_DATA = JT_COND_INIT;
static struct jt_thread th[CORES] JT_DATA = {{0, 0, 0}}; static int cores JT_DATA = 1, turn_ JT_DATA = 0, left_ JT_DATA = 0; static void (*job_)(int) JT_DATA = 0; static volatile int band_ JT_DATA = 0;
static void core_main(void *a) {
    int id = (int)(long)a;
    for (int seen = 0;;) {
        jt_mutex_lock(&mu); while (turn_ == seen) jt_cond_wait(&go_, &mu); seen = turn_; jt_mutex_unlock(&mu);
        job_(id);
        jt_mutex_lock(&mu); if (!--left_) jt_cond_signal(&all_done); jt_mutex_unlock(&mu);
    }
}
static void threads(void) {
#if defined(VICE_TIMES) && VICE_TIMES > 1   /* one core, to count instructions with QEMU's -icount */
    return;
#endif
    u8 *st = grab((CORES - 1) * 32768); if (!st) return;
    while (cores < CORES && jt_thread_start(&th[cores], core_main, (void *)(long)cores, st + (cores - 1) * 32768, 32768) >= 0) cores++;
}
static int band_next(void) { return jt_fetch_add(&band_, 1); }   /* the next piece of the job that no core has taken */
static void breathe(void) { jt_sched_yield(); }   /* a long job says it is alive: the kernel stops an app that makes no call for three seconds */
#ifdef VICE_TIMES   /* make uapp_vice.bin VICEFLAGS=-DVICE_TIMES: what the cores' jobs took, counter ticks; vice.c prints them */
static unsigned long job_at[16], job_end[16]; static int job_n;
static unsigned long ctr(void) { unsigned long c; __asm__ volatile ("isb\n mrs %0, cntvct_el0" : "=r"(c)); return c; }
#endif
static void run_(void (*f)(int)) {
    band_ = 0; if (cores == 1) { f(0); return; }
    jt_mutex_lock(&mu); job_ = f; left_ = cores - 1; turn_++; jt_cond_broadcast(&go_); jt_mutex_unlock(&mu);
    f(0);
    jt_mutex_lock(&mu); while (left_) jt_cond_wait(&all_done, &mu); jt_mutex_unlock(&mu);
}
#else
static int cores = 1;
static int band_ JT_DATA = 0;
#define CORES 1
static void threads(void) { }
static int band_next(void) { return band_++; }
static void breathe(void) { }
static void run_(void (*f)(int)) { band_ = 0; f(0); }
#endif
static void run(void (*f)(int)) {
#ifdef VICE_TIMES
    int i = job_n++ & 15; job_at[i] = ctr(); run_(f); job_end[i] = ctr(); return;
#endif
    run_(f);
}
static void all(void (*f)(int)) { if (f == fill_job) run(shape_job); run(f); }

/* sums */
static float fsq(float x) { return __builtin_sqrtf(x); }
static float fab(float x) { return __builtin_fabsf(x); }
#ifdef __aarch64__
static int flo(float x) { return (int)__builtin_floorf(x); }   /* one instruction there */
#else
static int flo(float x) { int i = (int)x; return i - ((float)i > x); }
#endif
static float fmn(float a, float b) { return a < b ? a : b; }
static float fmx(float a, float b) { return a > b ? a : b; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float mixf(float a, float b, float t) { return a + (b - a) * t; }
static float fsn(float a) {   /* the sine of a heading, smooth between the table's 64 steps */
    a *= 1.f / 256; int i = flo(a); float f = a - (float)i; int s = SIN[i & 63], t = SIN[(i + 1) & 63];
    return ((float)s + (float)(t - s) * f) * (1.f / 4096);
}
static float fcs(float a) { return fsn(a + 4096.f); }
static float fat(float y, float x) {   /* the heading of (x, y): atan2 in heading units, good to a hundredth of a step */
    float ax = fab(x), ay = fab(y), m = fmx(ax, ay); if (m < 1e-9f) return 0;
    float t = fmn(ax, ay) / m, s = t * t, r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * t + t;
    r *= 16384.f / 6.2831853f; if (ay > ax) r = 4096 - r; if (x < 0) r = 8192 - r; return y < 0 ? -r : r;
}
static u32 h32(u32 x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
static float h01(int a, int b, int c) { return (float)(h32((u32)a * 73856093u ^ (u32)b * 19349663u ^ (u32)c * 83492791u) >> 8) * (1.f / 16777216); }
static float vnoise(float x, float y, int s, int wrap_) {   /* smooth noise; wrap_ repeats it every so many cells */
    int ix = flo(x), iy = flo(y); float fx = x - (float)ix, fy = y - (float)iy; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    int jx = ix + 1, jy = iy + 1; if (wrap_) { ix &= wrap_ - 1; iy &= wrap_ - 1; jx &= wrap_ - 1; jy &= wrap_ - 1; }
    return mixf(mixf(h01(ix, iy, s), h01(jx, iy, s), fx), mixf(h01(ix, jy, s), h01(jx, jy, s), fx), fy);
}
static float fbm(float x, float y, int s, int oct, int wrap_) {
    float v = 0, a = .5f; for (int i = 0; i < oct; i++) { v += a * vnoise(x, y, s + i, wrap_); x *= 2; y *= 2; wrap_ *= 2; a *= .5f; } return v;
}
static u32 rgb(float r, float g, float b) { return (u32)clampf(r, 0, 255) << 16 | (u32)clampf(g, 0, 255) << 8 | (u32)clampf(b, 0, 255); }
static u32 mul_c(u32 c, float k) { return rgb((float)(c >> 16 & 255) * k, (float)(c >> 8 & 255) * k, (float)(c & 255) * k) | (c & 0xff000000u); }
static u32 mix_c(u32 a, u32 b, float t) { return rgb(mixf((float)(a >> 16 & 255), (float)(b >> 16 & 255), t), mixf((float)(a >> 8 & 255), (float)(b >> 8 & 255), t), mixf((float)(a & 255), (float)(b & 255), t)); }

/* four at a time (the compiler's own vectors: NEON on the Pi, SSE on a Mac) */
typedef float f4 __attribute__((vector_size(16))); typedef u32 u4 __attribute__((vector_size(16))); typedef int i4 __attribute__((vector_size(16)));
typedef float f4u __attribute__((vector_size(16), aligned(4))); typedef u32 u4u __attribute__((vector_size(16), aligned(4))); typedef unsigned long long u2 __attribute__((vector_size(16)));
static inline f4 fx4(float a) { return (f4){a, a, a, a}; }
static inline u4 ux4(u32 a) { return (u4){a, a, a, a}; }
static inline f4 fl4(const float *p) { return *(const f4u *)p; }
static inline u4 ul4(const u32 *p) { return *(const u4u *)p; }
static inline int any4(u4 m) { u2 q = (u2)m; return (q[0] | q[1]) != 0; }
static inline u4 pick4(u4 m, u4 a, u4 b) { return (a & m) | (b & ~m); }
static inline u4 lerp4(u4 a, u4 b, u4 f) {   /* lerp32, four at once */
    u4 k = ux4(0xff00ff), g = ux4(16) - f; return (((a & k) * g + (b & k) * f) >> 4 & k) | (((a >> 8 & k) * g + (b >> 8 & k) * f) >> 4 & k) << 8;
}

/* ---- textures: 32-bit, a power of two each way, halved down to one pixel. The top byte is how much it glows at night. ---- */
struct tex { u32 *m[10]; int lw, lh, n; float world; };   /* world: units a whole tile covers, for the ground */
static struct tex *tex_new(int lw, int lh) {
    struct tex *t = grab(sizeof *t); if (!t) return 0;
    t->lw = lw; t->lh = lh; t->n = 0; t->world = 64;
    for (int i = 0; i < 10 && (i <= lw || i <= lh); i++) {
        int w = lw - i > 0 ? lw - i : 0, h = lh - i > 0 ? lh - i : 0; t->m[i] = grab(4ul << (w + h)); if (!t->m[i]) return 0; t->n = i + 1;
        for (int k = 0; k < 1 << (w + h); k++) t->m[i][k] = 0;
    }
    return t;
}
static void tex_mips(struct tex *t) {
    for (int i = 1; i < t->n; i++) {
        int w0 = t->lw - i + 1 > 0 ? t->lw - i + 1 : 0, w = t->lw - i > 0 ? t->lw - i : 0, h0 = t->lh - i + 1 > 0 ? t->lh - i + 1 : 0, h = t->lh - i > 0 ? t->lh - i : 0;
        const u32 *s = t->m[i - 1]; u32 *d = t->m[i];
        for (int y = 0; y < 1 << h; y++) for (int x = 0; x < 1 << w; x++) {
            int x0 = w0 > w ? 2 * x : x, x1 = w0 > w ? x0 + 1 : x0, y0 = h0 > h ? 2 * y : y, y1 = h0 > h ? y0 + 1 : y0; u32 c[4] = {s[(y0 << w0) + x0], s[(y0 << w0) + x1], s[(y1 << w0) + x0], s[(y1 << w0) + x1]}, o = 0;
            for (int b = 0; b < 32; b += 8) o |= (((c[0] >> b & 255) + (c[1] >> b & 255) + (c[2] >> b & 255) + (c[3] >> b & 255) + 2) >> 2) << b;
            d[(y << w) + x] = o;
        }
    }
}
static void tpx(struct tex *t, int x, int y, u32 c) { t->m[0][((y & ((1 << t->lh) - 1)) << t->lw) + (x & ((1 << t->lw) - 1))] = c; }
static u32 tget(struct tex *t, int x, int y) { return t->m[0][((y & ((1 << t->lh) - 1)) << t->lw) + (x & ((1 << t->lw) - 1))]; }
static void trect(struct tex *t, int x0, int y0, int x1, int y1, u32 c) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) tpx(t, x, y, c); }
static struct { u32 c; struct tex *t; } flats[96] JT_DATA = {{0, 0}}; static int nflat JT_DATA = 0; static u8 flat_at[256] JT_DATA = {0};
static struct tex *flat(u32 c) {   /* a plain colour with a little grain */
    u8 *h = &flat_at[(c * 0x9E3779B1u) >> 24]; if (*h < nflat && flats[*h].c == c) return flats[*h].t;   /* asked for thousands of times a frame */
    for (int i = 0; i < nflat; i++) if (flats[i].c == c) { *h = (u8)i; return flats[i].t; }
    if (nflat == 96) return flats[0].t;
    struct tex *t = tex_new(4, 4); if (!t) return flats[0].t;
    for (int i = 0; i < 256; i++) t->m[0][i] = mul_c(c, .96f + .08f * h01(i, (int)c, 3));
    tex_mips(t); *h = (u8)nflat; flats[nflat].c = c; flats[nflat++].t = t; return t;
}

/* Anton, the game's title face */
static struct art anton_ JT_DATA = {0, 0, 0, 0};
static int glyph(char ch, int *x, int *w) {
    for (int i = 0; i < anton_.a; i++) if ((char)anton_.p[i * 8] == ch) { *x = anton_.p[i * 8 + 4] | anton_.p[i * 8 + 5] << 8; *w = anton_.p[i * 8 + 6] | anton_.p[i * 8 + 7] << 8; return 1; }
    return 0;
}
static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int big_width(const char *s, int h) { int n = 0, x, w; for (; *s; s++) n += glyph(up(*s), &x, &w) ? w * h / 48 : h / 4; return n; }
static int big_cov(int gx, float u, float v) {   /* the face's coverage at u, v of a cell, smoothed */
    const u8 *im = anton_.p + anton_.a * 8; int W = anton_.b, x = flo(u), y = flo(v), fx = (int)((u - (float)x) * 16), fy = (int)((v - (float)y) * 16);
    if (y < 0 || y > 46) return 0;
    x += gx; if (x < 0 || x > W - 2) return 0;
    return ((im[y * W + x] * (16 - fx) + im[y * W + x + 1] * fx) * (16 - fy) + (im[(y + 1) * W + x] * (16 - fx) + im[(y + 1) * W + x + 1] * fx) * fy) >> 8;
}
static void tex_text(struct tex *t, const char *s, int x, int y, int h, u32 c) {
    float k = 48.f / (float)h;
    for (; *s; s++) {
        int gx, gw; if (!glyph(up(*s), &gx, &gw)) { x += h / 4; continue; }
        int w = gw * h / 48;
        for (int j = 0; j < h; j++) for (int i = 0; i <= w; i++) { int a = big_cov(gx, ((float)i + .5f) * k - .5f, ((float)j + .5f) * k - .5f); if (a) { u32 o = tget(t, x + i, y + j); tpx(t, x + i, y + j, mix_c(o, c, (float)a / 255) | ((c >> 24 > o >> 24 ? c >> 24 : o >> 24) << 24)); } }
        x += w;
    }
}

/* ---- the view ---- */
enum { M_TEX, M_GROUND, M_SHADOW, M_GLOW, M_BEAM, M_SMOKE, M_SEA };
struct vtx { float x, y, z, u, v, l; };
struct posed { float x, y, z, sx, sy, w, l; int out; };   /* a model's corner; out: the sides of the view it is beyond */
#define PMAX 11
struct poly {
    float w0, wx, wy, u0, ux, uy, v0, vx, vy, l0, lx, ly, rx, ry; const struct tex *t; u32 col; short y0, y1; u8 n, mode;
    struct edge { float x, d; short a, b; } e[PMAX];   /* x at row a, d more each row, up to row b */
};
#define MAXPOLY 30000
#define MAXREF  262144
#define MAXBAND 512
struct ref { int poly, next, ord; };   /* a band's shapes, in the order they were asked for */
struct lane { struct poly *p; struct ref *r; struct posed *v; int np, nr, a[MAXBAND], b[MAXBAND]; };   /* what one core worked out */
static struct lane *lanes JT_DATA = 0; static struct poly *polys JT_DATA = 0; static struct posed *pv JT_DATA = 0;   /* polys, pv: core 0's, the view's to ask for */
/* what the game asked for this frame: kind, then its numbers */
enum { C_PUT, C_PUT3, C_MODEL, C_PERSON };
struct cmd { const void *p; u32 col; u8 kind, n, mode, cull; };   /* 16 bytes, its floats after it */
#define CMDS (6ul << 20)
static u8 *cmds JT_DATA = 0; static unsigned *cmd_at JT_DATA = 0, cmd_end JT_DATA = 0; static int npoly JT_DATA = 0, solid_n JT_DATA = 0;   /* npoly: how many were asked for; from solid_n on they go over the sky */
static float *ask(int kind, const void *p, int n, int mode, u32 col, int cull, unsigned bytes) {   /* 0 when there is no room */
    if (!npoly) cmd_end = 0;
    if (!cmds) return 0;
    if (npoly >= MAXPOLY || cmd_end + sizeof(struct cmd) + bytes > CMDS) return 0;
    struct cmd *c = (struct cmd *)(void *)(cmds + cmd_end); c->p = p; c->col = col; c->kind = (u8)kind; c->n = (u8)n; c->mode = (u8)mode; c->cull = (u8)cull; cmd_at[npoly++] = cmd_end; cmd_end += (unsigned)sizeof *c + ((bytes + 7) & ~7u); return (float *)(void *)(c + 1);
}
static u32 *fb JT_DATA = 0; static float *zb JT_DATA = 0; static int rw JT_DATA = 0, rh JT_DATA = 0;   /* the picture being drawn */
static float camp[3] JT_DATA = {0, 0, 0}, crt[3] JT_DATA = {0, 0, 0}, cup[3] JT_DATA = {0, 0, 0}, cfw[3] JT_DATA = {0, 0, 0}, foc JT_DATA = 1, kx JT_DATA = 1, ky JT_DATA = 1;
#define NEAR 1.5f
/* the light */
static float amb JT_DATA = .55f, sun JT_DATA = .5f, lamps_on JT_DATA = 0; static int nightk JT_DATA = 0, wet JT_DATA = 0; static u32 fogc JT_DATA = 0; static float fogk JT_DATA = 6e-8f;
#define LMW 1040
#define LMH 1170
static u8 *lsun JT_DATA = 0, *llamp JT_DATA = 0;   /* the ground's light, a cell every 4 units: what share of the sun, and the street lamps */

static void set_cam(float x, float y, float z, float yaw, float pitch, float fov_k) {   /* fov_k: half the height over the distance to the picture */
    float c = fcs(yaw), s = fsn(yaw), k = fcs(pitch), t = fsn(pitch);
    camp[0] = x; camp[1] = y; camp[2] = z; cfw[0] = c * k; cfw[1] = t; cfw[2] = s * k; crt[0] = -s; crt[1] = 0; crt[2] = c; cup[0] = -c * t; cup[1] = k; cup[2] = -s * t;
    foc = (float)rh * .5f / fov_k; ky = fov_k * 1.01f; kx = fov_k * (float)rw / (float)rh * 1.01f;
}
static void to_view(const float p[3], struct vtx *v) {
    float x = p[0] - camp[0], y = p[1] - camp[1], z = p[2] - camp[2];
    v->x = x * crt[0] + z * crt[2]; v->y = x * cup[0] + y * cup[1] + z * cup[2]; v->z = x * cfw[0] + y * cfw[1] + z * cfw[2];
}
static int seen(float x, float y, float z, float r) {   /* a ball in the view at all */
    float p[3] = {x, y, z}; struct vtx v; to_view(p, &v);
    return v.z > -r && fab(v.x) < v.z * kx + r * (1 + kx) && fab(v.y) < v.z * ky + r * (1 + ky);
}
static int cut(const struct vtx *a, int n, struct vtx *o, int side) {   /* what is left of a shape inside one side of the view */
    int m = 0; float da = 0;
    for (int i = 0; i <= n; i++) {
        const struct vtx *q = &a[i % n], *p = &a[(i + n - 1) % n];
        float d = side == 0 ? q->z - NEAR : side == 1 ? q->z * kx - q->x : side == 2 ? q->z * kx + q->x : side == 3 ? q->z * ky - q->y : q->z * ky + q->y;
        if (i && (d >= 0) != (da >= 0) && m < PMAX) {
            float t = da / (da - d); struct vtx *r = &o[m++];
            r->x = mixf(p->x, q->x, t); r->y = mixf(p->y, q->y, t); r->z = mixf(p->z, q->z, t); r->u = mixf(p->u, q->u, t); r->v = mixf(p->v, q->v, t); r->l = mixf(p->l, q->l, t);
        }
        if (i < n && d >= 0 && m < PMAX) o[m++] = *q;
        da = d;
    }
    return m;
}
static int rows(float v) { int i = flo(v + .5f); return i; }   /* the first pixel centre at or past v */
static void plane(struct lane *L, int ord, const struct vtx *v, const float *sx, const float *sy, const float *w, int n, const struct tex *t, int mode, u32 col, int cull) {   /* a shape on the screen, all of it in view, kept for the cores */
    float lo = sy[0], hi = sy[0], le = sx[0], ri = sx[0]; for (int i = 1; i < n; i++) { lo = fmn(lo, sy[i]); hi = fmx(hi, sy[i]); le = fmn(le, sx[i]); ri = fmx(ri, sx[i]); }
    int y0 = rows(lo), y1 = rows(hi); if (y0 < 0) y0 = 0; if (y1 > rh) y1 = rh;
    if (y0 >= y1 || rows(le) >= rows(ri)) return;   /* between the pixels: most of what is far away */
    int bi = 1; float ba = 0;
    for (int i = 1; i + 1 < n; i++) { float ar = (sx[i] - sx[0]) * (sy[i + 1] - sy[0]) - (sx[i + 1] - sx[0]) * (sy[i] - sy[0]); if (fab(ar) > fab(ba)) { ba = ar; bi = i; } }
    if (cull && ba >= 0) return;
    if (fab(ba) < 1e-4f) return;
    if (L->np >= MAXPOLY || L->nr + MAXBAND > MAXREF) return;
    for (int b = y0 >> 3; b <= (y1 - 1) >> 3 && b < MAXBAND; b++) { struct ref *r = &L->r[L->nr]; r->poly = L->np; r->next = -1; r->ord = ord; if (L->a[b] < 0) L->a[b] = L->nr; else L->r[L->b[b]].next = L->nr; L->b[b] = L->nr++; }
    struct poly *p = &L->p[L->np++]; p->y0 = (short)y0; p->y1 = (short)y1; p->mode = (u8)mode; p->col = col; p->t = t; p->rx = sx[0]; p->ry = sy[0];
    float x1 = sx[bi] - sx[0], Y1 = sy[bi] - sy[0], x2 = sx[bi + 1] - sx[0], Y2 = sy[bi + 1] - sy[0], k = 1 / ba;
#define PLANE(q0, qx, qy, e) { float c0 = (e(0)), d1 = (e(bi)) - c0, d2_ = (e(bi + 1)) - c0; p->q0 = c0; p->qx = (d1 * Y2 - d2_ * Y1) * k; p->qy = (d2_ * x1 - d1 * x2) * k; }
#define EW(i) w[i]
#define EU(i) v[i].u * w[i]
#define EV(i) v[i].v * w[i]
#define EL(i) v[i].l * w[i]
    PLANE(w0, wx, wy, EW) PLANE(u0, ux, uy, EU) PLANE(v0, vx, vy, EV) PLANE(l0, lx, ly, EL)
    struct edge *e = p->e;
    for (int i = 0; i < n; i++) {
        int j = i + 1 < n ? i + 1 : 0, a0 = i, b0 = j; if (sy[i] > sy[j]) { a0 = j; b0 = i; }
        int ya = rows(sy[a0]), yb = rows(sy[b0]); if (ya < 0) ya = 0; if (yb > rh) yb = rh;
        if (ya >= yb) continue;
        float ds = (sx[b0] - sx[a0]) / (sy[b0] - sy[a0]); e->a = (short)ya; e->b = (short)yb; e->d = ds; e->x = sx[a0] + ((float)ya + .5f - sy[a0]) * ds; e++;
    }
    p->n = (u8)(e - p->e);
}
static void put_(struct lane *L, int ord, const struct vtx *v, int n, const struct tex *t, int mode, u32 col, int cull) {
    struct vtx a[PMAX + 1], b[PMAX + 1]; int any = 0, every = 31;
    for (int i = 0; i < n; i++) {
        int o = (v[i].z < NEAR) | (v[i].x > v[i].z * kx) << 1 | (v[i].x < -v[i].z * kx) << 2 | (v[i].y > v[i].z * ky) << 3 | (v[i].y < -v[i].z * ky) << 4;
        any |= o; every &= o;
    }
    if (every) return;
    if (any) {
        for (int i = 0; i < n; i++) a[i] = v[i];
        for (int s = 0; s < 5; s++) if (any >> s & 1) { n = cut(a, n, b, s); if (n < 3) return; for (int i = 0; i < n; i++) a[i] = b[i]; }
        v = a;
    }
    float sx[PMAX], sy[PMAX], w[PMAX];
    for (int i = 0; i < n; i++) { w[i] = 1 / v[i].z; sx[i] = (float)rw * .5f + foc * v[i].x * w[i]; sy[i] = (float)rh * .5f - foc * v[i].y * w[i]; }
    plane(L, ord, v, sx, sy, w, n, t, mode, col, cull);
}
static void put(const struct vtx *v, int n, const struct tex *t, int mode, u32 col, int cull) {   /* a shape in view space; cull 1 drops it seen from behind */
    float *f = ask(C_PUT, t, n, mode, col, cull, (unsigned)n * 24), *q = f + n * 6; if (!f) return; for (const float *s = &v->x; f < q; f += 2, s += 2) { f[0] = s[0]; f[1] = s[1]; }
}
static void put3(const float p[][3], const float uv[][2], const float *l, int n, const struct tex *t, int mode, u32 col) {   /* the same in the world */
    float *f = ask(C_PUT3, t, n, mode, col, 0, (unsigned)n * 24); if (!f) return;
    for (int i = 0; i < n; i++, f += 6) { f[0] = p[i][0]; f[1] = p[i][1]; f[2] = p[i][2]; f[3] = uv[i][0]; f[4] = uv[i][1]; f[5] = l ? l[i] : 1; }
}

static float map_at(const u8 *m, float x, float z) {   /* a light map at a world place, smoothed */
    x = x * .25f - .5f; z = z * .25f - .5f; if (x < 0 || z < 0 || x > LMW - 2 || z > LMH - 2) return m == lsun ? 1 : 0;
    int ix = (int)x, iz = (int)z; float fx = x - (float)ix, fz = z - (float)iz; const u8 *p = m + iz * LMW + ix;
    return mixf(mixf(p[0], p[1], fx), mixf(p[LMW], p[LMW + 1], fx), fz) * (1.f / 255);
}
static float ground_light(float x, float z) { float s = map_at(lsun, x, z); return fmn(1, amb * (.72f + .28f * s) + sun * s + (lamps_on > 0 ? lamps_on * map_at(llamp, x, z) : 0)); }

static inline u32 lit(u32 t, int a, u32 frb, u32 fg) { return ((((t & 0xff00ff) * (u32)a + frb) >> 8) & 0xff00ff) | ((((t & 0xff00) * (u32)a + fg) >> 8) & 0xff00); }
static inline u32 lerp32(u32 a, u32 b, u32 f) {   /* four bytes at once, f of 16 */
    u32 lo = ((a & 0xff00ff) * (16 - f) + (b & 0xff00ff) * f) >> 4 & 0xff00ff, hi = ((a >> 8 & 0xff00ff) * (16 - f) + (b >> 8 & 0xff00ff) * f) >> 4 & 0xff00ff; return lo | hi << 8;
}
static inline u32 addsat(u32 c, u32 r, u32 g, u32 b) {
    r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255; return (c & 0xff000000u) | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}
static inline int behind(const float *z, float w, float wx, int n) {   /* none of n pixels would show: something nearer is on all of them */
    int i = 0;
    if (n >= 4) {
        f4 q = fx4(w) + (f4){0, 1, 2, 3} * fx4(wx), d = fx4(wx * 4); u4 m = ux4(0); for (; i + 4 <= n; i += 4, q += d) m |= (u4)(q > fl4(z + i));
        if (any4(m)) return 0;
    }
    for (; i < n; i++) if (w + wx * (float)i > z[i]) return 0;
    return 1;
}
static void haze(const struct poly *p, u32 *c, const float *zr, int x0, int x1, float dx, float dy, float w) {   /* a light, a beam or smoke, laid over what is there */
    float uw = p->u0 + p->ux * dx + p->uy * dy, vw = p->v0 + p->vx * dx + p->vy * dy, lw = p->l0 + p->lx * dx + p->ly * dy, z = 1 / w, u = uw * z, v = vw * z, l = lw * z; u32 r = p->col >> 16 & 255, g = p->col >> 8 & 255, b = p->col & 255;
    for (int x = x0; x < x1;) {
        int n = x1 - x < 16 ? x1 - x : 16; float fn = (float)n, k = 1 / fn, w2 = w + p->wx * fn; uw += p->ux * fn; vw += p->vx * fn; lw += p->lx * fn;
        float z2 = 1 / w2, u2 = uw * z2, v2 = vw * z2, l2 = lw * z2, du = (u2 - u) * k, dv = (v2 - v) * k, uu = u, vv = v, ww = w;
        for (int i = 0; i < n; i++, uu += du, vv += dv, ww += p->wx) if (ww > zr[x + i]) {
            float f = p->mode == M_BEAM ? 1 - vv : 1 - uu * uu - vv * vv; if (f <= 0) continue;
            f = p->mode == M_SMOKE ? f * l : f * f * l; u32 q = (u32)(int)(f * 256); if (q > 256) q = 256;
            if (p->mode == M_SMOKE) { u32 o = c[x + i]; c[x + i] = (((o & 0xff00ff) * (256 - q) + (p->col & 0xff00ff) * q) >> 8 & 0xff00ff) | (((o & 0xff00) * (256 - q) + (p->col & 0xff00) * q) >> 8 & 0xff00); }
            else c[x + i] = addsat(c[x + i], r * q >> 8, g * q >> 8, b * q >> 8);
        }
        w = w2; z = z2; u = u2; v = v2; l = l2; x += n;
    }
}
static int held_in(float v, float m) { return v > -m ? v < m ? (int)v : (int)m : (int)-m; }   /* to whole numbers, held to -m..m: a sliver at the lens can ask for anything, or for no number at all */
static void span(const struct poly *p, int y, int x0, int x1) {
    float dx = (float)x0 + .5f - p->rx, dy = (float)y + .5f - p->ry, w = p->w0 + p->wx * dx + p->wy * dy; u32 *c = fb + y * rw; float *zr = zb + y * rw;
    if (p->mode == M_SHADOW) { u32 k = p->col; for (int x = x0; x < x1; x++) if (c[x] >> 24 == 1) c[x] = (((c[x] & 0xff00ff) * k >> 8) & 0xff00ff) | (((c[x] & 0xff00) * k >> 8) & 0xff00) | 2u << 24; return; }
    if (p->mode == M_GLOW || p->mode == M_BEAM || p->mode == M_SMOKE) { haze(p, c, zr, x0, x1, dx, dy, w); return; }
    const struct tex *t = p->t; int ground = p->mode == M_GROUND, know = 0; u32 mark = ground ? 1u << 24 : 0;
    float uw = p->u0 + p->ux * dx + p->uy * dy, vw = p->v0 + p->vx * dx + p->vy * dy, lw = p->l0 + p->lx * dx + p->ly * dy, z = 0, u = 0, v = 0, s0 = 0;
    for (int x = x0; x < x1;) {
        int n = x1 - x < 16 ? x1 - x : 16; float fn = (float)n, w2 = w + p->wx * fn;
        if (behind(zr + x, w, p->wx, n)) { know = 0; w = w2; uw += p->ux * fn; vw += p->vx * fn; lw += p->lx * fn; x += n; continue; }   /* most of them: no division, no light */
        if (!know) { z = 1 / w; u = uw * z; v = vw * z; s0 = ground ? ground_light(u * t->world, v * t->world) : lw * z; }
        uw += p->ux * fn; vw += p->vx * fn; lw += p->lx * fn;
        float k = n == 16 ? 1.f / 16 : 1 / fn, z2 = 1 / w2, u2 = uw * z2, v2 = vw * z2, s1 = ground ? ground_light(u2 * t->world, v2 * t->world) : lw * z2;
        /* how much of the texture a pixel covers, across and down, picks the mipmap */
        float W = (float)(1 << t->lw), H = (float)(1 << t->lh), zm = (z + z2) * .5f, um = (u + u2) * .5f, vm = (v + v2) * .5f;
        float ax = fab(p->ux - um * p->wx) * zm * W + fab(p->vx - vm * p->wx) * zm * H, ay = fab(p->uy - um * p->wy) * zm * W + fab(p->vy - vm * p->wy) * zm * H;
        float d = ax > ay ? ax * .7f + ay * .3f : ay * .7f + ax * .3f; int m = 0; while (d > 1.4f && m < t->n - 1) { d *= .5f; m++; }
        int wl = t->lw - m > 0 ? t->lw - m : 0, hl = t->lh - m > 0 ? t->lh - m : 0; const u32 *T = t->m[m]; int um_ = (1 << wl) - 1, vm_ = (1 << hl) - 1;
        float fu = (float)flo(um), fv = (float)flo(vm), su = 65536.f * (float)(1 << wl), sv = 65536.f * (float)(1 << hl);
        int U = held_in((u - fu) * su, 5e8f), V = held_in((v - fv) * sv, 5e8f), dU = held_in((u2 - u) * k * su, 6e7f), dV = held_in((v2 - v) * k * sv, 6e7f);
        float zz = zm * zm * fogk, fg_ = zz / (1 + zz); u32 f = (u32)(int)(fg_ * 256), frb = (fogc & 0xff00ff) * f, fgg = (fogc & 0xff00) * f;
        if (mark && wet) { u32 s = (u32)wet; frb += (fogc & 0xff00ff) * s; fgg += (fogc & 0xff00) * s; f += s; if (f > 256) f = 256; }
        int af = (int)(256 - f), A = (int)(s0 * (float)af * 256), dA = (int)((s1 - s0) * k * (float)af * 256), near_ = m == 0 && d < .8f;
        if (near_) { U -= 32768; V -= 32768; }   /* close: four texels, smoothed */
        if (n == 16) {   /* the texels first, then four pixels at a time */
            u32 q0[16] __attribute__((aligned(16))), q1[16] __attribute__((aligned(16))), q2[16] __attribute__((aligned(16))), q3[16] __attribute__((aligned(16)));
            if (near_) for (int i = 0, a = U, b = V; i < 16; i++, a += dU, b += dV) {
                int a0 = a >> 16 & um_, a1 = (a0 + 1) & um_; const u32 *r0 = T + ((b >> 16 & vm_) << wl), *r1 = T + (((b >> 16) + 1 & vm_) << wl); q0[i] = r0[a0]; q1[i] = r0[a1]; q2[i] = r1[a0]; q3[i] = r1[a1];
            } else for (int i = 0, a = U, b = V; i < 16; i++, a += dU, b += dV) q0[i] = T[((b >> 16 & vm_) << wl) + (a >> 16 & um_)];
            const u4 step = {0, 1, 2, 3}, k1 = ux4(0xff00ff), k2 = ux4(0xff00), FR = ux4(frb), FG = ux4(fgg), M = ux4(mark), AF = ux4((u32)af), NK = ux4((u32)nightk); f4 ww = fx4(w) + (f4){0, 1, 2, 3} * fx4(p->wx), dw = fx4(p->wx * 4);
            u4 a = ux4((u32)A) + step * ux4((u32)dA), da = ux4((u32)dA * 4), Uf = ux4((u32)U) + step * ux4((u32)dU), dUf = ux4((u32)dU * 4), Vf = ux4((u32)V) + step * ux4((u32)dV), dVf = ux4((u32)dV * 4);
            for (int i = 0; i < 16; i += 4, ww += dw, a += da, Uf += dUf, Vf += dVf) {
                f4 zo = fl4(zr + x + i); u4 in = (u4)(ww > zo), q = ul4(q0 + i), b = (u4)((i4)a >> 8);
                if (near_) { u4 fx = Uf >> 12 & ux4(15), fy = Vf >> 12 & ux4(15); q = lerp4(lerp4(q, ul4(q1 + i), fx), lerp4(ul4(q2 + i), ul4(q3 + i), fx), fy); }
                if (nightk) { u4 e = (q >> 24) * NK >> 8; e = pick4((u4)((i4)e > (i4)AF), AF, e); b = pick4((u4)((i4)e > (i4)b), e, b); }   /* windows and signs are lit of themselves */
                q = (((q & k1) * b + FR) >> 8 & k1) | (((q & k2) * b + FG) >> 8 & k2) | M;
                *(f4u *)(zr + x + i) = (f4)pick4(in, (u4)ww, (u4)zo); *(u4u *)(c + x + i) = pick4(in, q, ul4(c + x + i));
            }
        } else {
            float ww = w;
            for (int i = 0; i < n; i++, ww += p->wx, U += dU, V += dV, A += dA) if (ww > zr[x + i]) {
                u32 q; int a = A >> 8, e;
                if (near_) { int a0 = U >> 16 & um_, a1 = (a0 + 1) & um_, b0 = (V >> 16 & vm_) << wl, b1 = ((V >> 16) + 1 & vm_) << wl; u32 fx = (u32)U >> 12 & 15, fy = (u32)V >> 12 & 15; q = lerp32(lerp32(T[b0 + a0], T[b0 + a1], fx), lerp32(T[b1 + a0], T[b1 + a1], fx), fy); }
                else q = T[((V >> 16 & vm_) << wl) + (U >> 16 & um_)];
                e = (int)(q >> 24) * nightk >> 8; if (e > a) a = e > af ? af : e;
                zr[x + i] = ww; c[x + i] = lit(q, a, frb, fgg) | mark;
            }
        }
        s0 = s1; know = 1; w = w2; z = z2; u = u2; v = v2; x += n;
    }
}

/* the sky: a strip a whole turn round and from a little under the horizon to high up, in two parts: what it is (cloud, how lit, mountain) and today's colours */
#define SKW 1024
#define SKH 224
#define SKLO (-3.f)    /* degrees at the bottom row */
#define SKHI 67.f
static u8 *sk1 JT_DATA = 0, *sk2 JT_DATA = 0; static u32 *skc JT_DATA = 0;
static void sky_build(void) {
    for (int y = 0; y < SKH; y++) {
        if (y % 8 == 0) breathe();
        float el = SKHI - (SKHI - SKLO) * ((float)y + .5f) / SKH, e = el * (16384.f / 360), up_ = fsn(e), ca = fcs(e);
        for (int x = 0; x < SKW; x++) {
            float az = (float)x * (16384.f / SKW), dx = fcs(az), dz = fsn(az); int i = y * SKW + x; sk1[i] = 0; sk2[i] = 128;
            float north = fmx(0, -dz), ph = (float)x * (64.f / SKW);   /* the North Shore stands to the north, low hills everywhere else */
            float far_ = .9f + 1.2f * vnoise(ph * .5f, 3, 41, 32), ridge = far_ + fsq(north) * (2.2f + 8.5f * fbm(ph * .25f, 7, 51, 5, 16) * fmn(1, north * 1.6f));
            if (el < ridge) {
                float rock = fbm(ph * 4, el * 1.1f, 61, 4, 256), snow = el > 5.6f + 2.4f * rock ? 1.f : 0; float shade = .35f + .5f * rock + .10f * (el / ridge);
                sk1[i] = snow > 0 ? 255 : 254; sk2[i] = (u8)(clampf(shade, 0, 1) * 255); continue;
            }
            float cov = (ridge - el) / ((SKHI - SKLO) / SKH) + 1; if (cov > 0) { sk1[i] = (u8)(241 + (int)(clampf(cov, 0, 1) * 12)); sk2[i] = 140; continue; }   /* the ridge line, smoothed */
            if (up_ > .004f) {
                float cx = dx * ca / (up_ + .14f) * 1.5f + 40, cz = dz * ca / (up_ + .14f) * 1.5f + 40, n = fbm(cx, cz, 71, 5, 0), n2 = fbm(cx - .22f, cz + .25f, 71, 4, 0);
                float d = clampf((n - .50f) / .17f, 0, 1); d = d * d * (3 - 2 * d) * clampf(up_ / .13f, 0, 1); sk1[i] = (u8)(d * 240); sk2[i] = (u8)(clampf(.62f + (n - n2) * 3.2f, 0, 1) * 255);
            }
        }
    }
}
static struct { u32 top, hor, cl, cs, hill, snow, sunc; float stars, sunaz, sunel; } skp JT_DATA = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static void sky_job(int id) {   /* today's colours, rows shared out among the cores */
    u32 top = skp.top, hor = skp.hor, cl = skp.cl, cs_ = skp.cs, hill = skp.hill, snow = skp.snow, sunc = skp.sunc; float stars = skp.stars, sunaz = skp.sunaz, sunel = skp.sunel; (void)id;
    for (int b; (b = band_next()) < SKH / 8;) for (int y = b * 8; y < b * 8 + 8; y++) {
        float el = SKHI - (SKHI - SKLO) * ((float)y + .5f) / SKH, g = fsq(clampf(el / 52, 0, 1)); g = .25f * g + .75f * clampf(el / 46, 0, 1); u32 base = mix_c(hor, top, clampf(g * 1.15f, 0, 1));
        float haze = clampf(1 - el / 7, 0, 1);
        for (int x = 0; x < SKW; x++) {
            int i = y * SKW + x; u32 c = base; float s = (float)sk2[i] / 255;
            if (sk1[i] > 240 && sk1[i] < 254) { c = mix_c(c, mix_c(mul_c(hill, .55f + .7f * s), hor, .30f + .45f * haze), (float)(sk1[i] - 241) / 12); }
            else if (sk1[i] >= 254) { c = sk1[i] == 255 ? mul_c(snow, .7f + .3f * s) : mul_c(hill, .55f + .7f * s); c = mix_c(c, hor, .30f + .45f * haze); }
            else {
                float da = fab((float)x * (360.f / SKW) - sunaz); if (da > 180) da = 360 - da;
                float r2 = da * da + (el - sunel) * (el - sunel), gl = r2 < 7 ? 1 : 22.f / (r2 + 24);
                if (stars > 0 && !sk1[i] && h01(x, y, 5) > .9972f) c = mix_c(c, 0xE8ECFF, stars * (.4f + .6f * h01(x, y, 6)));
                c = mix_c(c, sunc, clampf(gl, 0, 1) * .9f);
                if (sk1[i]) c = mix_c(c, mix_c(cs_, cl, s), (float)sk1[i] / 240 * .95f);
            }
            skc[i] = c;
        }
    }
}
static void sky_paint(u32 top, u32 hor, u32 cl, u32 cs_, u32 hill, u32 snow, float stars, float sunaz, float sunel, u32 sunc) {
    skp.top = top; skp.hor = hor; skp.cl = cl; skp.cs = cs_; skp.hill = hill; skp.snow = snow; skp.sunc = sunc; skp.stars = stars; skp.sunaz = sunaz; skp.sunel = sunel; all(sky_job);
}
static void sky_row(int y) {
    u32 *c = fb + y * rw; const float *z = zb + y * rw; float sy = ((float)rh * .5f - (float)y - .5f) / foc;
#define AZEL(X, A, E) { float q = ((X) - (float)rw * .5f) / foc, a = cfw[0] + crt[0] * q + cup[0] * sy, b = cfw[1] + cup[1] * sy, d = cfw[2] + crt[2] * q + cup[2] * sy; \
        A = fat(d, a) * (SKW / 16384.f); E = (SKHI - fat(b, fsq(a * a + d * d)) * (360 / 16384.f)) * (SKH / (SKHI - SKLO)); }
    float a0 = 0, e0 = 0; int know = 0;
    for (int x = 0; x < rw; x += 16) {
        int n = rw - x < 16 ? rw - x : 16, any = 0, all16 = 1;
        if (n == 16) { u4 p = ux4(0), q = ux4(0xffffffffu); for (int i = 0; i < 16; i += 4) { u4 e = (u4)(fl4(z + x + i) == fx4(0)); p |= e; q &= e; } any = any4(p); all16 = !any4(~q); } else for (int i = 0; i < n; i++) any |= z[x + i] == 0;
        if (!any) { know = 0; continue; }
        float a1, e1; if (!know) AZEL((float)x + .5f, a0, e0) AZEL((float)(x + 16) + .5f, a1, e1) know = 1;
        {
            float d = a1 - a0; if (d > SKW / 2) d -= SKW; if (d < -SKW / 2) d += SKW;
            int A = (int)((a0 - .5f + SKW) * 65536.f / 16) , dA = (int)(d * 65536.f / 256), E = (int)((e0 - .5f) * 65536), dE = (int)((e1 - e0) * 4096);
            if (n == 16 && all16) {   /* open sky: the four neighbours of each, then four pixels at a time */
                u32 q0[16] __attribute__((aligned(16))), q1[16] __attribute__((aligned(16))), q2[16] __attribute__((aligned(16))), q3[16] __attribute__((aligned(16))), fx[16] __attribute__((aligned(16))), fy[16] __attribute__((aligned(16)));
                for (int i = 0; i < 16; i++, A += dA, E += dE) {
                    int X = A >> 12 & (SKW - 1), Y = E >> 16, X1 = (X + 1) & (SKW - 1); fx[i] = (u32)A >> 8 & 15; fy[i] = (u32)E >> 12 & 15; if (Y < 0) { Y = 0; fy[i] = 0; } if (Y > SKH - 2) { Y = SKH - 2; fy[i] = 15; }
                    const u32 *r = skc + Y * SKW; q0[i] = r[X]; q1[i] = r[X1]; q2[i] = r[SKW + X]; q3[i] = r[SKW + X1];
                }
                for (int i = 0; i < 16; i += 4) *(u4u *)(c + x + i) = lerp4(lerp4(ul4(q0 + i), ul4(q1 + i), ul4(fx + i)), lerp4(ul4(q2 + i), ul4(q3 + i), ul4(fx + i)), ul4(fy + i));
            } else for (int i = 0; i < n; i++, A += dA, E += dE) if (z[x + i] == 0) {
                int X = A >> 12 & (SKW - 1), Y = E >> 16, X1 = (X + 1) & (SKW - 1); u32 fx = (u32)A >> 8 & 15, fy = (u32)E >> 12 & 15;
                if (Y < 0) { Y = 0; fy = 0; } if (Y > SKH - 2) { Y = SKH - 2; fy = 15; }
                const u32 *r = skc + Y * SKW; c[x + i] = lerp32(lerp32(r[X], r[X1], fx), lerp32(r[SKW + X], r[SKW + X1], fx), fy);
            }
        }
        a0 = a1; e0 = e1;
    }
}

static void fill_job(int id) {   /* bands until none is left: cleared, every shape that touches it, then the sky where nothing was drawn. Shapes past `solid_n` (shadows, lights) go after the sky. */
    (void)id;
    for (int b; (b = band_next()) < (rh + 7) >> 3 && b < MAXBAND;) {
        int r0 = b * 8, r1 = r0 + 8 < rh ? r0 + 8 : rh, sky = 0, at_[CORES]; for (float *z = zb + r0 * rw, *e = zb + r1 * rw; z < e; z++) *z = 0;
        for (int k = 0; k < cores; k++) at_[k] = lanes[k].a[b];
        for (;;) {
            int k = -1, o_ = 0x7fffffff; for (int i = 0; i < cores; i++) if (at_[i] >= 0 && lanes[i].r[at_[i]].ord < o_) { k = i; o_ = lanes[i].r[at_[i]].ord; }   /* each core's are in order: the earliest of theirs is next */
            if (!sky && (k < 0 || o_ >= solid_n)) { for (int y = r0; y < r1; y++) sky_row(y); sky = 1; }
            if (k < 0) break;
            const struct ref *r = &lanes[k].r[at_[k]]; at_[k] = r->next;
            const struct poly *p = &lanes[k].p[r->poly]; int ya = p->y0 > r0 ? p->y0 : r0, yb = p->y1 < r1 ? p->y1 : r1;
            for (int y = ya; y < yb; y++) {
                float a = 1e9f, o = -1e9f;
                for (const struct edge *e = p->e, *n = e + p->n; e < n; e++) if (y >= e->a && y < e->b) { float x = e->x + e->d * (float)(y - e->a); a = fmn(a, x); o = fmx(o, x); }
                if (o <= a) continue;
                int xa = a < 0 ? 0 : rows(a), xb = o > (float)rw ? rw : rows(o); if (xa < xb) span(p, y, xa, xb);
            }
        }
    }
}

/* the finished picture: edges softened where depth jumps, the day's colour laid over, and doubled when it was drawn at half size */
static u8 grade[3][256] JT_DATA = {{0}}; static u32 *out_px JT_DATA = 0; static int out_w JT_DATA = 0, out_h JT_DATA = 0;
static u32 *row_[4] JT_DATA = {0, 0, 0, 0};
static u32 soft(int x, int y) {
    const u32 *c = fb + y * rw + x; if (x < 1 || y < 1 || x >= rw - 1 || y >= rh - 1) return *c;
    const float *z = zb + y * rw + x; float a = z[0], k = a * .06f + 1e-5f;
    if (fab(z[-1] - a) < k && fab(z[1] - a) < k && fab(z[-rw] - a) < k && fab(z[rw] - a) < k) return *c;
    u32 lo = (c[0] & 0xff00ff) * 4 + (c[-1] & 0xff00ff) + (c[1] & 0xff00ff) + (c[-rw] & 0xff00ff) + (c[rw] & 0xff00ff), g = (c[0] >> 8 & 255) * 4 + (c[-1] >> 8 & 255) + (c[1] >> 8 & 255) + (c[-rw] >> 8 & 255) + (c[rw] >> 8 & 255);
    return (lo >> 3 & 0xff00ff) | (g >> 3 & 255) << 8;
}
static void soft_row(int y, u32 *o, const u32 g[3][256]) {   /* a row of it, softened and in the day's colour */
    int x = 0;
#define GRADED(c) (g[0][(c) >> 16 & 255] | g[1][(c) >> 8 & 255] | g[2][(c) & 255])
    if (y > 0 && y < rh - 1) {
        const u32 *c = fb + y * rw; const float *z = zb + y * rw; const u4 k1 = ux4(0xff00ff), k2 = ux4(0xff00); u32 q = soft(0, y); o[x++] = GRADED(q);
        for (; x + 4 < rw; x += 4) {
            f4 a = fl4(z + x), k = a * fx4(.06f) + fx4(1e-5f), m = -k, p = fl4(z + x - 1) - a, r = fl4(z + x + 1) - a, s = fl4(z + x - rw) - a, t = fl4(z + x + rw) - a; u4 v = ul4(c + x);
            u4 flat_ = (u4)(p < k) & (u4)(p > m) & (u4)(r < k) & (u4)(r > m) & (u4)(s < k) & (u4)(s > m) & (u4)(t < k) & (u4)(t > m);
            if (any4(~flat_)) {
                u4 l = ul4(c + x - 1), e = ul4(c + x + 1), n = ul4(c + x - rw), d = ul4(c + x + rw);
                u4 rb = ((v & k1) * ux4(4) + (l & k1) + (e & k1) + (n & k1) + (d & k1)) >> 3 & k1, gg = ((v & k2) * ux4(4) + (l & k2) + (e & k2) + (n & k2) + (d & k2)) >> 3 & k2; v = pick4(flat_, v, rb | gg);
            }
            u2 w = (u2)v; u32 a0 = (u32)w[0], a1 = (u32)(w[0] >> 32), a2 = (u32)w[1], a3 = (u32)(w[1] >> 32);
            o[x] = GRADED(a0); o[x + 1] = GRADED(a1); o[x + 2] = GRADED(a2); o[x + 3] = GRADED(a3);
        }
    }
    for (; x < rw; x++) { u32 q = soft(x, y); o[x] = GRADED(q); }
}
static void show_job(int id) {
    u32 g[3][256]; for (int i = 0; i < 256; i++) { g[0][i] = (u32)grade[0][i] << 16; g[1][i] = (u32)grade[1][i] << 8; g[2][i] = grade[2][i]; }
    for (int b; (b = band_next()) < (rh + 7) >> 3;) {
        int r0 = b * 8, r1 = r0 + 8 < rh ? r0 + 8 : rh;
        if (rw == out_w) { for (int y = r0; y < r1; y++) soft_row(y, out_px + y * out_w, (const u32 (*)[256])g); continue; }
        u32 *A = row_[id], *B = A + rw + 1; soft_row(r0, A, (const u32 (*)[256])g); A[rw] = A[rw - 1];   /* half size: each pixel and the averages with its neighbours */
        for (int y = r0; y < r1; y++) {
            soft_row(y + 1 < rh ? y + 1 : y, B, (const u32 (*)[256])g); B[rw] = B[rw - 1];
            u32 *p = out_px + 2 * y * out_w, *q = p + (2 * y + 1 < out_h ? out_w : 0); int x = 0;
#define AV(a, b) ((((a) ^ (b)) >> 1 & 0x7f7f7f) + ((a) & (b)))
#define AV4(a, b) ((((a) ^ (b)) >> 1 & k) + ((a) & (b)))
            const u4 k = ux4(0x7f7f7f);
            for (; x + 4 <= rw && 2 * x + 7 < out_w; x += 4) {
                u4 a = ul4(A + x), c = ul4(B + x), h = AV4(a, ul4(A + x + 1)), d = AV4(a, c), e = AV4(c, ul4(B + x + 1)); e = AV4(h, e);
                *(u4u *)(p + 2 * x) = __builtin_shufflevector(a, h, 0, 4, 1, 5); *(u4u *)(p + 2 * x + 4) = __builtin_shufflevector(a, h, 2, 6, 3, 7);
                *(u4u *)(q + 2 * x) = __builtin_shufflevector(d, e, 0, 4, 1, 5); *(u4u *)(q + 2 * x + 4) = __builtin_shufflevector(d, e, 2, 6, 3, 7);
            }
            for (; x < rw && 2 * x + 1 < out_w; x++) { u32 a = A[x], h = AV(a, A[x + 1]), d = AV(a, B[x]); p[2 * x] = a; p[2 * x + 1] = h; q[2 * x] = d; q[2 * x + 1] = AV(h, AV(B[x], B[x + 1])); }
            if (out_w & 1) p[out_w - 1] = q[out_w - 1] = A[rw - 1];
            u32 *s = A; A = B; B = s;
        }
        if (r1 == rh && out_h & 1) { u32 *p = out_px + (out_h - 1) * out_w; for (int x = 0; x < out_w; x++) p[x] = (p - out_w)[x]; }
    }
}

/* ---- models ---- */
struct model { const u8 *v; const u16 *ix; int nv, nt, stride; struct tex *t; };
int jpeg_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);   /* libjt's */
void free(void *p);
static struct tex *art_tex(const char *name, u32 paint, int police) {   /* a JPEG opened; paint: the bodywork's, where the mask after it says */
    struct art a = art(name); int lw = 0, lh = 0; while (1 << lw < a.a) lw++; while (1 << lh < a.b) lh++;
    struct tex *t = tex_new(lw, lh); u8 *px = 0; u32 pw = 0, ph = 0, ch = 0; if (!t || !a.p) return 0;
    const u8 *mask = a.p + 4 + rd32(a.p); if (jpeg_decode(a.p + 4, rd32(a.p), &px, &pw, &ph, &ch) || ch != 3 || (int)pw != a.a || (int)ph != a.b) return 0;
    for (int i = 0; i < a.a * a.b; i++) {
        const u8 *c = px + 3 * i; u32 q = (u32)c[0] << 16 | (u32)c[1] << 8 | c[2];
        if (a.c && mask[i >> 3] >> (i & 7) & 1) { int y = i / a.a; u32 b = police && y < 2 * a.b / 4 && y % (a.b / 4) > a.b * 13 / 100 ? 0x16306E : paint; q = mul_c(b, fmn(1.6f, (float)c[1] / 256 * 2.35f)); }
        t->m[0][i] = q;
    }
    free(px);
    if (police) for (int s = 0; s < 2; s++) tex_text(t, "POLICE", a.a * 42 / 100, s * a.b / 4 + a.b * 11 / 100, a.b / 16, 0xF4F6FA);
    tex_mips(t); return t;
}
static struct model model(const char *name, struct tex *t) { struct art a = art(name); struct model m = {a.p, (const u16 *)(const void *)(a.p + a.a * (a.c ? 22 : 14)), a.a, a.b, a.c ? 22 : 14, t}; return m; }
static const short *vs16(const u8 *v) { return (const short *)(const void *)v; }
static void model_put(struct lane *L, int ord, const struct model *m, int shade_) {   /* L->v holds the corners in view space with light; shade_ draws them flat on the ground instead */
    const u16 *ix = m->ix; struct posed *pv = L->v;
    for (int i = 0; i < m->nv; i++) {
        struct posed *p = &pv[i]; p->out = (p->z < NEAR) | (p->x > p->z * kx) << 1 | (p->x < -p->z * kx) << 2 | (p->y > p->z * ky) << 3 | (p->y < -p->z * ky) << 4;
        if (p->z >= NEAR) { p->w = 1 / p->z; p->sx = (float)rw * .5f + foc * p->x * p->w; p->sy = (float)rh * .5f - foc * p->y * p->w; }
    }
    for (int i = 0; i < m->nt; i++, ix += 3) {
        const struct posed *q[3] = {&pv[ix[0]], &pv[ix[1]], &pv[ix[2]]}; int some = q[0]->out | q[1]->out | q[2]->out;
        if (q[0]->out & q[1]->out & q[2]->out) continue;
        float sx[3], sy[3], w[3]; for (int k = 0; k < 3; k++) { sx[k] = q[k]->sx; sy[k] = q[k]->sy; w[k] = q[k]->w; }
        if (!(some & 1)) {
            if (!shade_ && (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]) >= 0) continue;   /* seen from behind */
            if (rows(fmn(fmn(sy[0], sy[1]), sy[2])) >= rows(fmx(fmx(sy[0], sy[1]), sy[2])) || rows(fmn(fmn(sx[0], sx[1]), sx[2])) >= rows(fmx(fmx(sx[0], sx[1]), sx[2]))) continue;   /* between the pixels */
        }
        struct vtx v[3];
        for (int k = 0; k < 3; k++) { const u16 *uv = (const u16 *)(const void *)(m->v + ix[k] * m->stride + 6); v[k].x = q[k]->x; v[k].y = q[k]->y; v[k].z = q[k]->z; v[k].u = (float)uv[0] * (1.f / 65536); v[k].v = (float)uv[1] * (1.f / 65536); v[k].l = q[k]->l; }
        if (some) put_(L, ord, v, 3, m->t, shade_ ? M_SHADOW : M_TEX, (u32)shade_, !shade_);
        else plane(L, ord, v, sx, sy, w, 3, m->t, shade_ ? M_SHADOW : M_TEX, (u32)shade_, !shade_);
    }
}
#define SUNX (-.36f)
#define SUNY .84f
#define SUNZ .405f
/* a stiff model: scale, place, heading; flip: its nose points down -x (the cars) */
static void draw_model(const struct model *m, float x, float y, float z, float a, float s, float sy_, float shine, int shadow) {
    float *f = ask(C_MODEL, m, 0, 0, (u32)shadow, 0, 32); if (f) { f[0] = x; f[1] = y; f[2] = z; f[3] = a; f[4] = s; f[5] = sy_; f[6] = shine; }
}
static void model_do(struct lane *L, int ord, const struct model *m, float x, float y, float z, float a, float s, float sy_, float shine, int shadow) {
    struct posed *pv = L->v;
    float c = fcs(a), n = fsn(a), base = ground_light(x, z), sh = map_at(lsun, x, z); if (shadow && sh < .3f) return;
    for (int i = 0; i < m->nv; i++) {
        const short *p = vs16(m->v + i * m->stride); const signed char *nn = (const signed char *)(m->v + i * m->stride + 10); float X = (float)p[0] * s * (1.f / 8192), Y = (float)p[1] * s * sy_ * (1.f / 8192), Z = (float)p[2] * s * (1.f / 8192), q[3];
        q[0] = x - c * X + n * Z; q[1] = y + Y; q[2] = z - n * X - c * Z;
        if (shadow) { q[0] -= (q[1]) * SUNX / SUNY; q[2] -= (q[1]) * SUNZ / SUNY; q[1] = y > 1 ? 1.6f : .1f; to_view(q, (struct vtx *)(void *)&pv[i]); continue; }
        float nx = (float)nn[0] * (1.f / 127), ny = (float)nn[1] * (1.f / 127), nz = (float)nn[2] * (1.f / 127), wx = -c * nx + n * nz, wz = -n * nx - c * nz, d = wx * SUNX + ny * SUNY + wz * SUNZ;
        struct vtx t; to_view(q, &t); pv[i].x = t.x; pv[i].y = t.y; pv[i].z = t.z;
        float l = amb * (.78f + .22f * ny) + (d > 0 ? sun * sh * d * 1.15f : 0) + (base - amb - sun * sh > 0 ? (base - amb - sun * sh) * .6f : 0);
        if (shine > 0 && d > 0) { float h = d; h *= h; h *= h; l += h * h * shine * sh * sun; }
        pv[i].l = clampf(l, .04f, 1);
    }
    model_put(L, ord, m, shadow);
}
/* a person: a pose between two of a clip's, then every corner moved by its four joints */
static const float *clip_a JT_DATA = 0, *clip_b JT_DATA = 0; static float clip_f JT_DATA = 0;
static const float *clip_open(const struct art *a) {   /* a clip is kept as 16-bit steps between its poses, low bytes then high, in 1024ths; opened the first time it is asked for */
    static struct { const u8 *p; const float *f; } done[32] JT_DATA = {{0, 0}}; int n = a->a * 288, k = 0;
    while (k < 32 && done[k].p && done[k].p != a->p) k++;
    if (k == 32) return 0;
    if (!done[k].p) {
        float *f = grab(sizeof *f * (unsigned long)n); if (!f) return 0;
        for (int i = 0; i < 288; i++) for (int j = 0, v = 0; j < a->a; j++) { int at = i * a->a + j; v += (short)(a->p[at] | a->p[n + at] << 8); f[j * 288 + i] = (float)v * (1.f / 1024); }
        done[k].f = f; done[k].p = a->p;
    }
    return done[k].f;
}
static void pose(const char *clip, float t) {   /* t counts poses; the next draw_person stands so */
    struct art a = art(clip); const float *f = a.p ? clip_open(&a) : 0; if (!f) return;
    int i = flo(t); clip_f = t - (float)i; i %= a.a; if (i < 0) i += a.a; clip_a = f + i * 288; clip_b = f + (i + 1) % a.a * 288;
}
static void draw_person(const struct model *m, float x, float y, float z, float a, float s, float tip, int shadow) {   /* tip: how far down they have fallen, 0 to 1 */
    float *f = clip_a ? ask(C_PERSON, m, 0, 0, (u32)shadow, 0, 48) : 0; if (f) { f[0] = x; f[1] = y; f[2] = z; f[3] = a; f[4] = s; f[5] = tip; f[6] = clip_f; *(const float **)(void *)(f + 8) = clip_a; *(const float **)(void *)(f + 10) = clip_b; }
}
static void person_do(struct lane *L, int ord, const struct model *m, float x, float y, float z, float a, float s, float tip, float t, const float *ca, const float *cb, int shadow) {
    struct posed *pv = L->v; float jm[24][12]; for (int j = 0; j < 24; j++) for (int k = 0; k < 12; k++, ca++, cb++) jm[j][k] = *ca + (*cb - *ca) * t;
    float c = fcs(a), n = fsn(a), sh = map_at(lsun, x, z), lamp = lamps_on > 0 ? lamps_on * map_at(llamp, x, z) * .8f : 0, tc = fcs(tip * 4096), ts = fsn(tip * 4096); if (shadow && sh < .3f) return;
    for (int i = 0; i < m->nv; i++) {
        const u8 *b = m->v + i * m->stride; const short *p = vs16(b); const signed char *nn = (const signed char *)(b + 10); const u8 *J = b + 14, *W = b + 18; float X = (float)p[0] * (1.f / 8192), Y = (float)p[1] * (1.f / 8192), Z = (float)p[2] * (1.f / 8192), o[3] = {0, 0, 0}, r[3] = {0, 0, 0}, q[3];
        for (int k = 0; k < 4 && W[k]; k++) { const float *M = jm[J[k]]; float w = (float)W[k] * (1.f / 255);
            for (int e = 0; e < 3; e++, M += 4) { o[e] += w * (M[0] * X + M[1] * Y + M[2] * Z + M[3]); r[e] += w * (M[0] * (float)nn[0] + M[1] * (float)nn[1] + M[2] * (float)nn[2]) * (1.f / 127); } }
        if (tip > 0) { float oy = o[1] * tc - o[2] * ts, oz = o[1] * -ts + o[2] * tc; o[1] = fmx(oy, .02f); o[2] = oz; }
        o[0] *= s; o[1] *= s; o[2] *= s;
        q[0] = x + n * o[0] + c * o[2]; q[1] = y + o[1]; q[2] = z - c * o[0] + n * o[2];
        if (shadow) { q[0] -= o[1] * SUNX / SUNY; q[2] -= o[1] * SUNZ / SUNY; q[1] = y + .1f; to_view(q, (struct vtx *)(void *)&pv[i]); continue; }
        float wx = n * r[0] + c * r[2], wz = -c * r[0] + n * r[2], d = wx * SUNX + r[1] * SUNY + wz * SUNZ; struct vtx t; to_view(q, &t); pv[i].x = t.x; pv[i].y = t.y; pv[i].z = t.z;
        pv[i].l = clampf(amb * (.82f + .18f * r[1]) + (d > 0 ? sun * sh * d * 1.25f : 0) + lamp, .05f, 1);
    }
    model_put(L, ord, m, shadow);
}
static void shape_job(int id) {   /* what was asked for, 16 at a time until none is left, turned into shapes on the screen */
    struct lane *L = &lanes[id]; L->np = L->nr = 0; for (int i = 0; i < MAXBAND; i++) L->a[i] = -1;
    for (int b; (b = band_next() * 16) < npoly;) for (int i = b; i < b + 16 && i < npoly; i++) {
        const struct cmd *c = (const struct cmd *)(const void *)(cmds + cmd_at[i]); const float *f = (const float *)(const void *)(c + 1);
        if (c->kind == C_PUT) put_(L, i, (const struct vtx *)(const void *)f, c->n, c->p, c->mode, c->col, c->cull);
        else if (c->kind == C_PUT3) { struct vtx v[8]; for (int k = 0; k < c->n; k++, f += 6) { to_view(f, &v[k]); v[k].u = f[3]; v[k].v = f[4]; v[k].l = f[5]; } put_(L, i, v, c->n, c->p, c->mode, c->col, 0); }
        else if (c->kind == C_MODEL) model_do(L, i, c->p, f[0], f[1], f[2], f[3], f[4], f[5], f[6], (int)c->col);
        else person_do(L, i, c->p, f[0], f[1], f[2], f[3], f[4], f[5], f[6], *(const float *const *)(const void *)(f + 8), *(const float *const *)(const void *)(f + 10), (int)c->col);
    }
}
static void cores_start(void) {   /* after polys and pv: every core's own room (pages it never touches cost nothing), then the cores */
    lanes = grab(sizeof *lanes * CORES); cmds = grab(CMDS); cmd_at = grab(4 * MAXPOLY); if (!lanes || !cmds || !cmd_at) return;
    for (int i = 0; i < CORES; i++) { struct lane *l = &lanes[i]; l->p = i ? grab(sizeof *polys * MAXPOLY) : polys; l->v = i ? grab(sizeof *pv * 2400) : pv; l->r = grab(sizeof *l->r * MAXREF); if (!l->p || !l->v || !l->r) { cmds = 0; return; } }
    threads();
}
/* a light facing the eye: r units round at a world place */
static void glow(float x, float y, float z, float r, u32 c, float k, int mode) {
    float p[3] = {x, y, z}; struct vtx o, v[4]; to_view(p, &o); if (o.z < NEAR + 1) return;
    for (int i = 0; i < 4; i++) { v[i] = o; v[i].u = i == 1 || i == 2 ? 1 : -1; v[i].v = i > 1 ? 1 : -1; v[i].x += v[i].u * r; v[i].y += v[i].v * r; v[i].z -= fmn(r * .5f, o.z * .3f); v[i].l = k; }
    put(v, 4, 0, mode, c, 0);
}
static void pool(float x, float z, float r, float y, u32 c, float k) {   /* a light lying on the ground */
    float p[4][3] = {{x - r, y, z - r}, {x + r, y, z - r}, {x + r, y, z + r}, {x - r, y, z + r}}, uv[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}, l[4] = {k, k, k, k}; put3(p, uv, l, 4, 0, M_GLOW, c);
}
static void blob1(float x, float z, float a, float L, float W, float y, u32 k) {   /* the dark under a car: its outline with the corners cut */
    static const float E[8] = {-.72f, .72f, 1, 1, .72f, -.72f, -1, -1}, F[8] = {-1, -1, -.55f, .55f, 1, 1, .55f, -.55f}; float c = fcs(a), n = fsn(a); struct vtx v[8];
    for (int i = 0; i < 8; i++) { float e = E[i] * L, f = F[i] * W, p[3] = {x + c * e - n * f, y, z + n * e + c * f}; to_view(p, &v[i]); v[i].u = v[i].v = v[i].l = 0; }
    put(v, 8, 0, M_SHADOW, k, 0);
}
static void blob(float x, float z, float a, float L, float W, float y, u32 k) { blob1(x, z, a, L - 2, W - 2, y, k); blob1(x, z, a, L, W, y, (k * 2 + 256) / 3); blob1(x, z, a, L + 2, W + 2, y, (k + 512) / 3); }   /* from the dark middle out: a place is darkened once, so the edge fades */
#endif
