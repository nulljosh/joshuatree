/* webgl.c (27, WebGL in Blackcomb): what a graphics chip would do, in C. user/glsl.c turns a page's shaders into
   operations on 32 corners or pixels at once; this file feeds them. A draw goes:
     corners   each corner's attributes are read out of the page's buffers, 32 at a time, and the vertex shader run;
     clipping  a triangle that crosses the near or far plane, or lies far off the side, is cut;
     filling   each triangle is walked in 2 x 2 blocks (a texture's blur needs a pixel's neighbours), four samples a
               pixel on the canvas so edges are smooth, and depth is tested before the shader when nothing in it can
               change the answer; eight blocks, from however many triangles, go through the fragment shader together;
     writing   colours are blended and stored in the order they were drawn.
   The state (viewport, blending, which texture is where) is one block of numbers the JavaScript side owns and this side
   copies at each draw, so setting it costs the page no call. Everything in it is a page's, so every number is checked
   before it is used as an index or a size. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stddef.h>
#include "webgl.h"
#include "glsl.h"
#include "webgl_prelude.h"

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef long long i64;
typedef float v4 __attribute__((ext_vector_type(4)));
typedef u8 b4 __attribute__((ext_vector_type(4)));
#define N GLSL_N
#define MAXDIM 4096
#define MAXVAR 64                     /* floats passed from corner to pixel */
#define MAX_BYTES (256u << 20)        /* all a page's pictures and buffers together */

enum { I_VP = 0, I_SC = 4, I_SCON = 8, I_ZON, I_ZW, I_ZF, I_BON, I_BS, I_BD, I_BSA, I_BDA, I_BE, I_BEA, I_CM, I_CULL, I_CF, I_FF, I_ST, I_SF = 24, I_SB = 31, I_PO = 38, I_A2C, I_CS, I_PROG, I_COL = 42, I_CF_ = 46, I_DEP = 50, I_DEPF, I_FBO, I_CANVAS, I_TEX = 64, I_ATT = 160, I_N = 288 };
enum { F_BC = 0, F_CC = 4, F_CD = 8, F_DR = 9, F_PO = 11, F_LW = 13, F_AV = 16, F_N = 80 };
static int I[I_N]; static float F[F_N];

struct img { int w, h, d, kind; void *p; u8 *st; };           /* kind: 1 RGBA bytes, 2 RGBA floats, 3 depth floats (st: stencil beside it) */
struct tex { int live, srgb; struct img im[6][14]; int min, mag, ws, wt, wr, cmp; };
struct buf { int live; u32 n; u8 *p; };
struct stage { struct glsl_prog *p; void *mem; glane *r; int dirty; size_t one; u8 unit[64]; };      /* r: a register file for each core, `one` lanes apart */
struct lu { char name[96]; struct gty t; int comps, vi, fi; };    /* one uniform, as linked: its place in each shader, -1 for none */
struct at { char name[96]; struct gty t; int loc, in; };
struct prog { int live; struct stage v, f; struct lu *u; int nu; struct at *a; int na; int nvar; u16 vo[MAXVAR], fi[MAXVAR]; u8 flat[MAXVAR]; };
struct canvas { int live, w, h, S, drew, solid; u32 *c; float *z; u8 *s; };      /* drew: something was drawn or cleared since it was last shown */
static struct tex *T; static int nT; static struct buf *B; static int nB; static struct prog *P; static int nP; static struct canvas *C; static int nC;
static struct shader { int live, frag; struct glsl_prog *p; char *src; } *H; static int nH;
static u32 used;

/* ---------------------------------------------------------------- every core ----
   A draw's corners are shared out 32 at a time. Its pixels are shared out by rows, 16 at a time: every core walks every
   triangle and fills only its own rows, so each pixel is still drawn in the page's order and no two cores touch one. */
#define CORES 4
#ifdef JT_QJS
#include "jtsys.h"
#include "libjt/thread.h"
static jt_mutex mu = JT_MUTEX_INIT; static jt_cond go = JT_COND_INIT, ready = JT_COND_INIT; static struct jt_thread th[CORES]; static char *stacks;
#define LOCK() jt_mutex_lock(&mu)
#define UNLOCK() jt_mutex_unlock(&mu)
#define WAIT(c) jt_cond_wait(&(c), &mu)
#define WAKE(c) jt_cond_broadcast(&(c))
#else
#include <pthread.h>
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t go = PTHREAD_COND_INITIALIZER, ready = PTHREAD_COND_INITIALIZER; static pthread_t th[CORES];
#define LOCK() pthread_mutex_lock(&mu)
#define UNLOCK() pthread_mutex_unlock(&mu)
#define WAIT(c) pthread_cond_wait(&(c), &mu)
#define WAKE(c) pthread_cond_broadcast(&(c))
#endif
static int cores, turn, left, quit; static void (*job)(int);
static void core(int id) {
    for (int seen = 0;;) { LOCK(); while (turn == seen && !quit) WAIT(go); seen = turn; UNLOCK(); if (quit) return; job(id); LOCK(); if (!--left) WAKE(ready); UNLOCK(); }
}
#ifdef JT_QJS
static void core_main(void *a) { core((int)(long)a); }
static int start(int i) { return jt_thread_start(&th[i], core_main, (void *)(long)i, stacks + (i - 1) * 65536, 65536) >= 0; }
static int room(void) { stacks = malloc((CORES - 1) * 65536); return stacks != 0; }
static void noroom(void) { free(stacks); stacks = 0; }
static void join_(int i) { jt_thread_join(&th[i]); }
#else
static void *core_main(void *a) { core((int)(long)a); return 0; }
static int start(int i) { return !pthread_create(&th[i], 0, core_main, (void *)(long)i); }
static void join_(int i) { pthread_join(th[i], 0); }
static int room(void) { return 1; }
static void noroom(void) { }
#endif
static void all(void (*f)(int)) {                             /* f(0), f(1) ... on every core at once; back when all are done */
    if (!cores) { turn = quit = 0; cores = 1; if (room()) while (cores < CORES && start(cores)) cores++; }
    if (cores == 1) { f(0); return; }
    LOCK(); job = f; left = cores - 1; turn++; WAKE(go); UNLOCK(); f(0); LOCK(); while (left) WAIT(ready); UNLOCK();
}
static void cores_done(void) { if (cores > 1) { LOCK(); quit = 1; WAKE(go); UNLOCK(); for (int i = 1; i < cores; i++) join_(i); noroom(); } cores = 0; }
static float srgb_[256];

static void *get(size_t n) { if (n > MAX_BYTES || used + n > MAX_BYTES) return 0; void *p = calloc(1, n + 16); if (p) used += (u32)n; return p; }
static void drop(void *p, size_t n) { if (p) { free(p); used -= (u32)n; } }
static int slot(void **a, int *n, size_t z) {                 /* a new one, from 1: 0 is "none" in GL */
    int i = 1; char *p = *a; for (; i < *n; i++) if (!*(int *)(p + (size_t)i * z)) break;
    if (i >= *n) { if (*n > 60000) return 0; int k = *n ? *n * 2 : 32; p = realloc(p, (size_t)k * z); if (!p) return 0; memset(p + (size_t)*n * z, 0, (size_t)(k - *n) * z); *a = p; *n = k; }
    memset(p + (size_t)i * z, 0, z); *(int *)(p + (size_t)i * z) = 1; return i;
}
#define NEW(a, n) slot((void **)&(a), &(n), sizeof *(a))
#define HAS(a, n, i) ((i) > 0 && (i) < (n) && (a)[i].live)
static size_t img_n(const struct img *m) { return (size_t)m->w * (size_t)m->h * (size_t)m->d * (m->kind == 2 ? 16 : 4); }
static void img_free(struct img *m) { if (m->p) drop(m->p, img_n(m)); if (m->st) drop(m->st, (size_t)m->w * (size_t)m->h); memset(m, 0, sizeof *m); }
static int img_new(struct img *m, int w, int h, int d, int kind) { img_free(m); if (w < 1 || h < 1 || d < 1 || w > MAXDIM || h > MAXDIM || d > 2048) return 0; m->w = w; m->h = h; m->d = d; m->kind = kind; m->p = get(img_n(m)); if (!m->p) { memset(m, 0, sizeof *m); return 0; } return 1; }

/* ---------------------------------------------------------------- textures ---- */
static inline float ab(float x) { return __builtin_fabsf(x); }
static inline int flo(float x) { int i = (int)x; return i - ((float)i > x); }
static inline int wrap(int i, int n, int m) {
    if (m == 0x2901) { if (!(n & (n - 1))) return i & (n - 1); i %= n; return i < 0 ? i + n : i; }
    if (m == 0x8370) { int k = 2 * n; i %= k; if (i < 0) i += k; return i < n ? i : k - 1 - i; }
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}
static inline v4 texel(const struct img *m, int srgb, int x, int y, int z) {
    size_t o = ((size_t)z * (size_t)m->h + (size_t)y) * (size_t)m->w + (size_t)x;
    if (m->kind == 1) { const u8 *p = (u8 *)m->p + o * 4; if (srgb) return (v4){ srgb_[p[0]], srgb_[p[1]], srgb_[p[2]], (float)p[3] * (1 / 255.f) }; return __builtin_convertvector(*(const b4 *)p, v4) * (1 / 255.f); }
    if (m->kind == 2) return *(const v4 *)((float *)m->p + o * 4);
    float d = ((float *)m->p)[o]; return (v4){ d, d, d, 1 };
}
static v4 level(const struct tex *t, const struct img *m, float s, float r, float q, int linear, int cube) {
    int ws = cube ? 0x812F : t->ws, wt = cube ? 0x812F : t->wt, z = m->d > 1 ? wrap(flo(q * (float)m->d), m->d, t->wr) : 0;
    s = s > -1e6f && s < 1e6f ? s : 0; r = r > -1e6f && r < 1e6f ? r : 0;
    if (!linear) return texel(m, t->srgb, wrap(flo(s * (float)m->w), m->w, ws), wrap(flo(r * (float)m->h), m->h, wt), z);
    float x = s * (float)m->w - .5f, y = r * (float)m->h - .5f; int xi = flo(x), yi = flo(y); float fx = x - (float)xi, fy = y - (float)yi;
    int x0 = wrap(xi, m->w, ws), x1 = wrap(xi + 1, m->w, ws), y0 = wrap(yi, m->h, wt), y1 = wrap(yi + 1, m->h, wt);
    v4 a = texel(m, t->srgb, x0, y0, z), b = texel(m, t->srgb, x1, y0, z), c = texel(m, t->srgb, x0, y1, z), d = texel(m, t->srgb, x1, y1, z);
    a += (b - a) * fx; c += (d - c) * fx; return a + (c - a) * fy;
}
static int face(float x, float y, float z, int want, float *s, float *t) {   /* a direction's cube face and place on it; want >= 0 keeps that face */
    float ax = ab(x), ay = ab(y), az = ab(z); int f = want >= 0 ? want : ax >= ay && ax >= az ? (x < 0) : ay >= az ? 2 + (y < 0) : 4 + (z < 0);
    float m = f < 2 ? ax : f < 4 ? ay : az, u = f == 0 ? -z : f == 1 ? z : f == 5 ? -x : x, v = f == 2 ? z : f == 3 ? -z : -y; m = m > 1e-20f ? .5f / m : 0;
    *s = u * m + .5f; *t = v * m + .5f; return f;
}
static int nlevels(const struct tex *t) { int n = 0; while (n < 14 && t->im[0][n].p) n++; return n; }
static void sample(void *u, const struct glsl_tex *g, const glane *s, const glane *t_, const glane *r, const glane *lod, glane *out[4]) {
    const struct stage *st = u; int k = g->kind, unit = st->unit[g->slot & 63], set = k == GT_SCUBE ? 1 : k == GT_S3D || k == GT_S2DA ? 2 : 0, h = I[I_TEX + set * 32 + (unit & 31)];
    const struct tex *t = HAS(T, nT, h) ? &T[h] : 0; int nl = t ? nlevels(t) : 0, cube = k == GT_SCUBE;
    if (cube) for (int f = 1; f < 6 && nl; f++) if (!t->im[f][0].p) nl = 0;
    if (!nl) { for (int i = 0; i < 4; i++) for (int l = 0; l < N; l++) out[i]->f[l] = i == 3; return; }
    const struct img *b = &t->im[0][0];
    if (g->mode == 4) { for (int l = 0; l < N; l++) { int q = lod->i[l]; q = q < 0 ? 0 : q >= nl ? nl - 1 : q; out[0]->i[l] = t->im[0][q].w; out[1]->i[l] = t->im[0][q].h; out[2]->i[l] = t->im[0][q].d; out[3]->i[l] = 0; } return; }
    if (g->mode == 3) { for (int l = 0; l < N; l++) { int q = lod->i[l]; q = q < 0 ? 0 : q >= nl ? nl - 1 : q; const struct img *m = &t->im[0][q]; v4 c = texel(m, t->srgb, wrap(s->i[l], m->w, 0), wrap(t_->i[l], m->h, 0), m->d > 1 ? wrap(r->i[l], m->d, 0) : 0); for (int i = 0; i < 4; i++) out[i]->f[l] = c[i]; } return; }
    int mips = t->min >= 0x2700 && nl > 1, between = t->min >= 0x2702, lin = t->min == 0x2601 || t->min == 0x2701 || t->min == 0x2703, mag = t->mag == 0x2601;
    float w = (float)b->w, hh = (float)b->h;
    for (int q = 0; q < N; q += 4) {
        float S[4], R[4], L[4] = { 0, 0, 0, 0 }; int fc[4] = { 0, 0, 0, 0 };
        if (g->mode != 2 && (mips || lin != mag)) {
            float a[4], c[4]; int f0 = -1;
            for (int i = 0; i < 4; i++) if (cube) f0 = face(s->f[q + i], t_->f[q + i], r->f[q + i], f0, &a[i], &c[i]); else { a[i] = s->f[q + i]; c[i] = t_->f[q + i]; }
            float x = (a[1] - a[0]) * w, y = (c[1] - c[0]) * hh, X = (a[2] - a[0]) * w, Y = (c[2] - c[0]) * hh, m = x * x + y * y, M = X * X + Y * Y; m = m > M ? m : M;
            float l = m > 1e-12f ? .5f * log2f(m) : -20; for (int i = 0; i < 4; i++) L[i] = l;
        }
        if (g->mode) for (int i = 0; i < 4; i++) L[i] += lod->f[q + i];
        for (int i = 0; i < 4; i++) {
            if (cube) fc[i] = face(s->f[q + i], t_->f[q + i], r->f[q + i], -1, &S[i], &R[i]); else { S[i] = s->f[q + i]; R[i] = t_->f[q + i]; }
            v4 c; float l = L[i]; float z = r->f[q + i];
            if (!(l > 0)) c = level(t, &t->im[fc[i]][0], S[i], R[i], z, mag, cube);
            else if (!mips) c = level(t, &t->im[fc[i]][0], S[i], R[i], z, lin, cube);
            else {
                l = l > (float)(nl - 1) ? (float)(nl - 1) : l; int a = between ? (int)l : (int)(l + .5f); const struct img *m = &t->im[fc[i]][a]; if (!m->p) m = &t->im[fc[i]][0];
                c = level(t, m, S[i], R[i], z, lin, cube); float fr = l - (float)a;
                if (between && fr > 0.004f && a + 1 < nl && t->im[fc[i]][a + 1].p) c += (level(t, &t->im[fc[i]][a + 1], S[i], R[i], z, lin, cube) - c) * fr;
            }
            out[0]->f[q + i] = c.x; out[1]->f[q + i] = c.y; out[2]->f[q + i] = c.z; out[3]->f[q + i] = c.w;
        }
    }
}
static void mipmap(struct tex *t) {
    for (int f = 0; f < 6; f++) for (int l = 0; l < 13 && t->im[f][l].p; l++) {
        struct img *a = &t->im[f][l], *b = &t->im[f][l + 1]; if ((a->w == 1 && a->h == 1) || a->kind == 3) break;
        int w = a->w > 1 ? a->w / 2 : 1, h = a->h > 1 ? a->h / 2 : 1; if ((b->w != w || b->h != h || b->kind != a->kind || b->d != a->d || !b->p) && !img_new(b, w, h, a->d, a->kind)) return;
        for (int z = 0; z < a->d; z++) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int x0 = x * a->w / w, x1 = x0 + (a->w > 1), y0 = y * a->h / h, y1 = y0 + (a->h > 1); size_t o = ((size_t)z * (size_t)h + (size_t)y) * (size_t)w + (size_t)x;
            if (a->kind == 2) ((v4 *)b->p)[o] = (texel(a, 0, x0, y0, z) + texel(a, 0, x1, y0, z) + texel(a, 0, x0, y1, z) + texel(a, 0, x1, y1, z)) * .25f;
            else { const u8 *p = (u8 *)a->p + (size_t)z * (size_t)a->h * (size_t)a->w * 4; u8 *d = (u8 *)b->p + o * 4; for (int i = 0; i < 4; i++) d[i] = (u8)((p[(y0 * a->w + x0) * 4 + i] + p[(y0 * a->w + x1) * 4 + i] + p[(y1 * a->w + x0) * 4 + i] + p[(y1 * a->w + x1) * 4 + i] + 2) >> 2); }
        }
    }
}
static float half(u16 h) { u32 s = (u32)(h & 0x8000) << 16, e = (h >> 10) & 31, m = h & 1023; union { u32 u; float f; } x; if (e == 31) x.u = s | 0x7F800000u | m << 13; else if (e) x.u = s | (e + 112) << 23 | m << 13; else { x.f = (float)m * 5.9604645e-8f; x.u |= s; } return x.f; }
/* One picture from a page: w x h (x d) of fmt/type at p, n bytes long, written at x, y of m. Every format becomes RGBA. */
static int upload(struct img *m, int x, int y, int z, int w, int h, int d, int fmt, int type, const u8 *p, u32 n, int align, int flip, int premul) {
    if (x < 0 || y < 0 || z < 0 || w < 0 || h < 0 || d < 0 || w > m->w - x || h > m->h - y || d > m->d - z) return 0;   /* not x + w: a page picks both, and the sum wraps */
    int ch = fmt == 0x1906 || fmt == 0x1909 || fmt == 0x1902 || fmt == 0x1903 || fmt == 0x8D94 ? 1 : fmt == 0x190A || fmt == 0x8227 || fmt == 0x84F9 ? 2 : fmt == 0x1907 || fmt == 0x8C40 ? 3 : 4;
    int packed = type == 0x8033 || type == 0x8034 || type == 0x8363 ? 2 : type == 0x84FA ? 4 : 0, sz = type == 0x1406 || type == 0x1405 || type == 0x1404 ? 4 : type == 0x8D61 || type == 0x140B || type == 0x1403 || type == 0x1402 ? 2 : 1;
    size_t px = (size_t)(packed ? packed : ch * sz), row = (px * (size_t)w + (size_t)align - 1) / (size_t)align * (size_t)align;
    if (w && h && d && (row * (size_t)h * (size_t)d - (row - px * (size_t)w)) > n) return 0;
    for (int k = 0; k < d; k++) for (int j = 0; j < h; j++) {
        const u8 *s = p + ((size_t)k * (size_t)h + (size_t)(flip ? h - 1 - j : j)) * row; size_t o = ((size_t)(z + k) * (size_t)m->h + (size_t)(y + j)) * (size_t)m->w + (size_t)x;
        if (m->kind == 1 && type == 0x1401 && ch == 4 && !premul) { memcpy((u8 *)m->p + o * 4, s, (size_t)w * 4); continue; }
        for (int i = 0; i < w; i++, s += px, o++) {
            float v[4] = { 0, 0, 0, 1 }, c[4];
            if (type == 0x8033) { u16 q; memcpy(&q, s, 2); c[0] = (float)(q >> 12) / 15; c[1] = (float)(q >> 8 & 15) / 15; c[2] = (float)(q >> 4 & 15) / 15; c[3] = (float)(q & 15) / 15; }
            else if (type == 0x8034) { u16 q; memcpy(&q, s, 2); c[0] = (float)(q >> 11) / 31; c[1] = (float)(q >> 6 & 31) / 31; c[2] = (float)(q >> 1 & 31) / 31; c[3] = (float)(q & 1); }
            else if (type == 0x8363) { u16 q; memcpy(&q, s, 2); c[0] = (float)(q >> 11) / 31; c[1] = (float)(q >> 5 & 63) / 63; c[2] = (float)(q & 31) / 31; c[3] = 1; }
            else if (type == 0x84FA) { u32 q; memcpy(&q, s, 4); c[0] = (float)(q >> 8) / 16777215.f; c[1] = c[2] = 0; c[3] = 1; }
            else for (int e = 0; e < ch; e++) { if (type == 0x1406) memcpy(&c[e], s + e * 4, 4); else if (type == 0x8D61 || type == 0x140B) { u16 q; memcpy(&q, s + e * 2, 2); c[e] = half(q); } else if (type == 0x1403) { u16 q; memcpy(&q, s + e * 2, 2); c[e] = (float)q / 65535; } else if (type == 0x1405) { u32 q; memcpy(&q, s + e * 4, 4); c[e] = (float)q / 4294967295.f; } else c[e] = (float)s[e] * (1 / 255.f); }
            if (fmt == 0x1906) { v[3] = c[0]; } else if (fmt == 0x1909 || fmt == 0x190A) { v[0] = v[1] = v[2] = c[0]; v[3] = ch == 2 ? c[1] : 1; } else for (int e = 0; e < (type == 0x8363 ? 3 : ch); e++) v[e] = c[e];
            if (premul) for (int e = 0; e < 3; e++) v[e] *= v[3];
            if (m->kind == 2) memcpy((float *)m->p + o * 4, v, 16); else if (m->kind == 3) ((float *)m->p)[o] = v[0];
            else for (int e = 0; e < 4; e++) ((u8 *)m->p)[o * 4 + (size_t)e] = (u8)((v[e] < 0 ? 0 : v[e] > 1 ? 1 : v[e]) * 255 + .5f);
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- where a draw lands ---- */
struct plane { float a, b, c; };
struct tri { float ox, oy; struct plane w, z, v[MAXVAR]; int front; };
static struct { int w, h, S, nc; u8 *c8[4]; float *cf[4]; float *z; u8 *s; } R;
static int target(void) {
    memset(&R, 0, sizeof R); R.S = 1;
    if (!I[I_FBO]) { int k = I[I_CANVAS]; if (!HAS(C, nC, k)) return 0; C[k].drew = 1; R.w = C[k].w; R.h = C[k].h; R.S = C[k].S; R.c8[0] = (u8 *)C[k].c; R.nc = 1; R.z = C[k].z; R.s = C[k].s; return R.c8[0] != 0; }
    for (int i = 0; i < 4; i++) {
        int h = I[I_COL + i], f = I[I_CF_ + i] & 255, l = I[I_CF_ + i] >> 8 & 15; if (!HAS(T, nT, h) || f > 5 || l > 13 || !T[h].im[f][l].p) continue;
        struct img *m = &T[h].im[f][l]; if (R.w && (m->w != R.w || m->h != R.h)) return 0;
        R.w = m->w; R.h = m->h; if (m->kind == 1) R.c8[i] = m->p; else if (m->kind == 2) R.cf[i] = m->p; R.nc = i + 1;
    }
    int h = I[I_DEP], f = I[I_DEPF] & 255; if (HAS(T, nT, h) && f < 6 && T[h].im[f][0].kind == 3) { struct img *m = &T[h].im[f][0]; if (R.w && (m->w != R.w || m->h != R.h)) return 0; R.w = m->w; R.h = m->h; R.z = m->p; R.s = m->st; }
    return R.w > 0;
}
static int clip4(int *x0, int *y0, int *x1, int *y1) {
    *x0 = *y0 = 0; *x1 = R.w; *y1 = R.h;
    if (I[I_SCON]) { i64 a = I[I_SC], b = I[I_SC + 1], c = a + I[I_SC + 2], d = b + I[I_SC + 3]; if (a > *x0) *x0 = a > R.w ? R.w : (int)a; if (b > *y0) *y0 = b > R.h ? R.h : (int)b; if (c < *x1) *x1 = c < 0 ? 0 : (int)c; if (d < *y1) *y1 = d < 0 ? 0 : (int)d; }
    return *x0 < *x1 && *y0 < *y1;
}
static u32 pack(const float *c) { u32 o = 0; for (int i = 0; i < 4; i++) { float v = c[i]; o |= (u32)((v > 0 ? v > 1 ? 1 : v : 0) * 255 + .5f) << (8 * i); } return o; }
static void clear(int bits) {
    int x0, y0, x1, y1; if (!target() || !clip4(&x0, &y0, &x1, &y1)) return;
    u32 c = pack(&F[F_CC]), m = 0; for (int i = 0; i < 4; i++) if (I[I_CM] >> i & 1) m |= 255u << (8 * i);
    for (int y = y0; y < y1; y++) {
        size_t a = ((size_t)y * (size_t)R.w + (size_t)x0) * (size_t)R.S, n = (size_t)(x1 - x0) * (size_t)R.S;
        if (bits & 0x4000) for (int k = 0; k < R.nc; k++) { if (R.c8[k]) { u32 *p = (u32 *)R.c8[k] + a; if (m == ~0u) for (size_t i = 0; i < n; i++) p[i] = c; else for (size_t i = 0; i < n; i++) p[i] = (p[i] & ~m) | (c & m); } else if (R.cf[k]) for (size_t i = 0; i < n; i++) memcpy(R.cf[k] + (a + i) * 4, &F[F_CC], 16); }
        if ((bits & 0x100) && R.z && I[I_ZW]) { float d = F[F_CD]; for (size_t i = 0; i < n; i++) R.z[a + i] = d; }
        if ((bits & 0x400) && R.s) { u8 w = (u8)I[I_SF + 6]; for (size_t i = 0; i < n; i++) R.s[a + i] = (u8)((R.s[a + i] & ~w) | (I[I_CS] & w)); }
    }
}

/* ---------------------------------------------------------------- pixels ---- */
struct vtx { float p[4], size; float v[MAXVAR + 2]; };
static struct prog *G; static int late;
struct work { int id, nq, it; struct { int x, y; u32 mask; const struct tri *t; } Q[N / 4]; struct tri TR[N / 4 + 2]; glane X, Y, W; struct vtx p[2][12], box[4]; };     /* one core's: the blocks waiting for the shader, and the triangles they came from */
static struct work *K;                /* CORES of them, from a page's first draw to its end */
static const float SX[4] = { .375f, .875f, .125f, .625f }, SY[4] = { .125f, .375f, .625f, .875f };      /* four samples, no two in a row or a column */
static inline int cmp(int f, float a, float b) { switch (f) { case 0x200: return 0; case 0x201: return a < b; case 0x202: return a == b; case 0x203: return a <= b; case 0x204: return a > b; case 0x205: return a != b; case 0x206: return a >= b; } return 1; }
static u8 stop(int op, u8 v, int ref) { switch (op) { case 0: return 0; case 0x1E01: return (u8)ref; case 0x1E02: return v == 255 ? v : (u8)(v + 1); case 0x1E03: return v ? (u8)(v - 1) : v; case 0x150A: return (u8)~v; case 0x8507: return (u8)(v + 1); case 0x8508: return (u8)(v - 1); } return v; }
/* Depth and stencil for one 2 x 2 block; zs is the shader's own depth when it has one. Gives the samples that pass. */
static u32 ztest(const struct tri *t, int x, int y, u32 mask, const float *zs) {
    int S = R.S, zon = I[I_ZON] && R.z, zw = zon && I[I_ZW], son = I[I_ST] && R.s, f = I[I_ZF]; if (!zon && !son) return mask;
    const int *sf = &I[t->front ? I_SF : I_SB]; float z0 = t->z.c + t->z.a * ((float)x - t->ox) + t->z.b * ((float)y - t->oy); u32 out = 0;
    for (int p = 0; p < 4; p++) {
        u32 m = mask >> (p * S) & (S == 4 ? 15u : 1u); if (!m) continue;
        int px = p & 1, py = p >> 1; size_t o = ((size_t)(y + py) * (size_t)R.w + (size_t)(x + px)) * (size_t)S;
        for (int s = 0; s < S; s++) if (m >> s & 1) {
            float z = zs ? zs[p] : z0 + t->z.a * ((float)px + (S == 4 ? SX[s] : .5f)) + t->z.b * ((float)py + (S == 4 ? SY[s] : .5f)); z = z > 0 ? z < 1 ? z : 1 : 0;
            if (son) { u8 v = R.s[o + (size_t)s]; int ok = cmp(sf[0], (float)(sf[1] & sf[2] & 255), (float)(v & sf[2] & 255)), zok = ok && (!zon || cmp(f, z, R.z[o + (size_t)s])); u8 n = stop(sf[ok ? zok ? 5 : 4 : 3], v, sf[1]); R.s[o + (size_t)s] = (u8)((v & ~sf[6]) | (n & sf[6])); if (!zok) continue; }
            else if (f == 0x203 ? !(z <= R.z[o + (size_t)s]) : !cmp(f, z, R.z[o + (size_t)s])) continue;
            if (zw) R.z[o + (size_t)s] = z;
            out |= 1u << (p * S + s);
        }
    }
    return out;
}
static inline v4 factor(int f, v4 s, v4 d) {
    v4 k = { F[0], F[1], F[2], F[3] };
    switch (f) { case 0: return (v4)(0); case 0x300: return s; case 0x301: return 1 - s; case 0x302: return (v4)(s.w); case 0x303: return (v4)(1 - s.w); case 0x304: return (v4)(d.w); case 0x305: return (v4)(1 - d.w); case 0x306: return d; case 0x307: return 1 - d;
    case 0x308: { float q = s.w < 1 - d.w ? s.w : 1 - d.w; return (v4){ q, q, q, 1 }; } case 0x8001: return k; case 0x8002: return 1 - k; case 0x8003: return (v4)(k.w); case 0x8004: return (v4)(1 - k.w); } return (v4)(1);
}
static inline v4 eq(int e, v4 s, v4 d, v4 sf, v4 df) { return e == 0x800A ? s * sf - d * df : e == 0x800B ? d * df - s * sf : e == 0x8007 ? __builtin_elementwise_min(s, d) : e == 0x8008 ? __builtin_elementwise_max(s, d) : s * sf + d * df; }
static inline v4 blend(v4 s, v4 d) {
    v4 o = eq(I[I_BE], s, d, factor(I[I_BS], s, d), factor(I[I_BD], s, d));
    if (I[I_BS] != I[I_BSA] || I[I_BD] != I[I_BDA] || I[I_BE] != I[I_BEA]) o.w = eq(I[I_BEA], s, d, factor(I[I_BSA], s, d), factor(I[I_BDA], s, d)).w;
    return o;
}
static inline v4 un8(u32 c) { union { u32 u; b4 b; } x; x.u = c; return __builtin_convertvector(x.b, v4) * (1 / 255.f); }
static inline u32 to8(v4 c) { c = __builtin_elementwise_min(__builtin_elementwise_max(c, (v4)(0)), (v4)(1)) * 255.f + .5f; union { u32 u; b4 b; } x; x.b = __builtin_convertvector(c, b4); return x.u; }
#define Q k_->Q
static void flush_(struct work *k_) {
    int n = k_->nq; if (!n) return; k_->nq = 0;
    const struct glsl_prog *p = G->f.p; glane *r = G->f.r + (size_t)k_->id * G->f.one; int S = R.S; glane *const X_ = &k_->X, *const Y_ = &k_->Y, *const W_ = &k_->W;
#define X (*X_)
#define Y (*Y_)
#define W (*W_)
    for (int q = 0; q < n; q++) { const struct tri *t = Q[q].t; for (int i = 0; i < 4; i++) { float x = (float)(Q[q].x + (i & 1)) + .5f - t->ox, y = (float)(Q[q].y + (i >> 1)) + .5f - t->oy; X.f[q * 4 + i] = x; Y.f[q * 4 + i] = y; W.f[q * 4 + i] = 1 / (t->w.a * x + t->w.b * y + t->w.c); } }
    for (int l = n * 4; l < N; l++) { X.f[l] = X.f[l - 4]; Y.f[l] = Y.f[l - 4]; W.f[l] = W.f[l - 4]; }
    for (int v = 0; v < G->nvar; v++) { if (G->fi[v] == 65535) continue; float *d = r[G->fi[v]].f; for (int q = 0; q < N / 4; q++) { const struct plane *z = &Q[q < n ? q : n - 1].t->v[v]; v4 x = *(v4 *)(X.f + q * 4), y = *(v4 *)(Y.f + q * 4), w = *(v4 *)(W.f + q * 4); *(v4 *)(d + q * 4) = (z->a * x + z->b * y + z->c) * w; } }
#define PER(reg, e) if ((reg) >= 0) for (int l = 0; l < N; l++) { int q = l / 4 < n ? l / 4 : n - 1; const struct tri *t = Q[q].t; (void)t; (void)q; r[reg].e; }
    PER(p->fragcoord[0], f[l] = X.f[l] + t->ox) PER(p->fragcoord[1], f[l] = Y.f[l] + t->oy) PER(p->fragcoord[2], f[l] = t->z.a * X.f[l] + t->z.b * Y.f[l] + t->z.c) PER(p->fragcoord[3], f[l] = 1 / W.f[l]) PER(p->front, i[l] = t->front ? -1 : 0)
    for (int k = 0; k < 2; k++) PER(p->pcoord[k], f[l] = (t->v[G->nvar + k].a * X.f[l] + t->v[G->nvar + k].b * Y.f[l] + t->v[G->nvar + k].c) * W.f[l])
    glsl_run(p, p->op, p->nop, r, sample, &G->f);
    if (late) for (int q = 0; q < n; q++) {
        u32 m = Q[q].mask; if (p->kills) for (int i = 0; i < 4; i++) if (r[p->kill].u[q * 4 + i]) m &= ~((S == 4 ? 15u : 1u) << (i * S));
        if (I[I_A2C] && S == 4 && p->color[0][3] >= 0) for (int i = 0; i < 4; i++) { static const u8 cov[5] = { 0, 1, 9, 11, 15 }; float a = r[p->color[0][3]].f[q * 4 + i]; int k = (int)(a * 4 + .5f); m &= ~(15u << (i * 4)) | (u32)cov[k < 0 ? 0 : k > 4 ? 4 : k] << (i * 4); }
        Q[q].mask = m ? ztest(Q[q].t, Q[q].x, Q[q].y, m, p->fragz >= 0 ? r[p->fragz].f + q * 4 : 0) : 0;
    }
    int cm = I[I_CM] & 15; u32 wm = 0; for (int i = 0; i < 4; i++) if (cm >> i & 1) wm |= 255u << (8 * i);
    if (cm) for (int k = 0; k < R.nc; k++) {
        if ((!R.c8[k] && !R.cf[k]) || p->color[k][0] < 0) continue;
        const float *c[4]; static const glane zero; for (int i = 0; i < 4; i++) c[i] = p->color[k][i] < 0 ? zero.f : r[p->color[k][i]].f;
        for (int q = 0; q < n; q++) for (int i = 0; i < 4; i++) {
            u32 m = Q[q].mask >> (i * S) & (S == 4 ? 15u : 1u); if (!m) continue;
            int l = q * 4 + i; v4 s = { c[0][l], c[1][l], c[2][l], c[3][l] }; size_t o = ((size_t)(Q[q].y + (i >> 1)) * (size_t)R.w + (size_t)(Q[q].x + (i & 1))) * (size_t)S;
            if (R.cf[k]) { v4 *d = (v4 *)R.cf[k] + o, v = I[I_BON] ? blend(s, *d) : s; for (int e = 0; e < 4; e++) if (cm >> e & 1) ((float *)d)[e] = v[e]; continue; }
            u32 *d = (u32 *)R.c8[k] + o;
            if (!I[I_BON]) { u32 v = to8(s); if (wm == ~0u) { if (m == 15) d[0] = d[1] = d[2] = d[3] = v; else for (int e = 0; e < S; e++) if (m >> e & 1) d[e] = v; } else for (int e = 0; e < S; e++) if (m >> e & 1) d[e] = (d[e] & ~wm) | (v & wm); continue; }
            s = __builtin_elementwise_min(__builtin_elementwise_max(s, (v4)(0)), (v4)(1)); u32 was = d[0], v = to8(blend(s, un8(was)));
            for (int e = 0; e < S; e++) if (m >> e & 1) { u32 b = d[e], z = b == was ? v : to8(blend(s, un8(b))); d[e] = (b & ~wm) | (z & wm); }
        }
    }
}
#undef X
#undef Y
#undef W
static inline void quad(struct work *k_, const struct tri *t, int x, int y, u32 mask) {
    if (!late && !(mask = ztest(t, x, y, mask, 0))) return;
    int n = k_->nq; Q[n].x = x; Q[n].y = y; Q[n].mask = mask; Q[n].t = t; if (++k_->nq == N / 4) flush_(k_);
}

/* ---------------------------------------------------------------- triangles ---- */
static size_t VSZ;                    /* bytes a corner of this draw takes: only the floats its shaders pass */
static int cx0, cy0, cx1, cy1;
static void fill(struct work *k_, const struct vtx *a, const struct vtx *b, const struct vtx *c, int nv, int front) {     /* three corners in front of the eye */
    const struct vtx *V[3] = { a, b, c }; float x[3], y[3], z[3], w[3]; i64 X[3], Y[3]; float vx = (float)I[I_VP], vy = (float)I[I_VP + 1], vw = (float)I[I_VP + 2] * .5f, vh = (float)I[I_VP + 3] * .5f, dn = F[F_DR], df = F[F_DR + 1];
    for (int i = 0; i < 3; i++) { w[i] = 1 / V[i]->p[3]; x[i] = vx + vw + V[i]->p[0] * w[i] * vw; y[i] = vy + vh + V[i]->p[1] * w[i] * vh; z[i] = (V[i]->p[2] * w[i] * .5f + .5f) * (df - dn) + dn; if (!(ab(x[i]) < 60000 && ab(y[i]) < 60000)) return; X[i] = (i64)floorf(x[i] * 256 + .5f); Y[i] = (i64)floorf(y[i] * 256 + .5f); }
    i64 area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]); if (!area) return;
    int ccw = area > 0; if (front < 0) { front = ccw == (I[I_FF] != 0x900); if (I[I_CULL]) { int m = I[I_CF]; if (m == 0x408 || (m == 0x405) == !front) return; } }
    if (!ccw) { i64 s; s = X[1]; X[1] = X[2]; X[2] = s; s = Y[1]; Y[1] = Y[2]; Y[2] = s; area = -area; }
    i64 lx = X[0], hx = X[0], ly = Y[0], hy = Y[0]; for (int i = 1; i < 3; i++) { if (X[i] < lx) lx = X[i]; if (X[i] > hx) hx = X[i]; if (Y[i] < ly) ly = Y[i]; if (Y[i] > hy) hy = Y[i]; }
    int x0 = (int)(lx >> 8), x1 = (int)(hx >> 8) + 1, y0 = (int)(ly >> 8), y1 = (int)(hy >> 8) + 1; if (x0 < cx0) x0 = cx0; if (y0 < cy0) y0 = cy0; if (x1 > cx1) x1 = cx1; if (y1 > cy1) y1 = cy1; if (x0 >= x1 || y0 >= y1) return;
    int nc = cores, me = k_->id; if (nc > 1 && y0 >> 4 == (y1 - 1) >> 4 && (y0 >> 4) % nc != me) return;
    int S = R.S; i64 A[3], B_[3], K[3], off[3][16], lo[3], hi[3];
    for (int i = 0; i < 3; i++) {                                 /* inside an edge is where A x + B y + K >= 0, in 1/256 pixels; a shared edge belongs to one side only */
        int j = (i + 1) % 3; A[i] = Y[i] - Y[j]; B_[i] = X[j] - X[i]; K[i] = -(A[i] * X[i] + B_[i] * Y[i]); if (!(A[i] > 0 || (A[i] == 0 && B_[i] < 0))) K[i]--;
        lo[i] = hi[i] = 0; for (int p = 0; p < 4 * S; p++) { i64 sx = (p / S & 1) * 256 + (S == 4 ? (i64)(SX[p & 3] * 256) : 128), sy = (p / S >> 1) * 256 + (S == 4 ? (i64)(SY[p & 3] * 256) : 128); off[i][p] = A[i] * sx + B_[i] * sy; if (!p || off[i][p] < lo[i]) lo[i] = off[i][p]; if (!p || off[i][p] > hi[i]) hi[i] = off[i][p]; }
    }
    struct tri *t = &k_->TR[k_->it]; float ux = x[1] - x[0], uy = y[1] - y[0], tx = x[2] - x[0], ty = y[2] - y[0], det = ux * ty - tx * uy; if (!(ab(det) > 1e-12f)) return;
    float id = 1 / det; t->ox = x[0]; t->oy = y[0]; t->front = front;
#define PLANE(o, q0, q1, q2) { float e = (q1) - (q0), g = (q2) - (q0); (o).a = (e * ty - g * uy) * id; (o).b = (g * ux - e * tx) * id; (o).c = (q0); }
    PLANE(t->w, w[0], w[1], w[2]) PLANE(t->z, z[0], z[1], z[2])
    if (I[I_PO]) { float m = ab(t->z.a) > ab(t->z.b) ? ab(t->z.a) : ab(t->z.b); t->z.c += F[F_PO] * m + F[F_PO + 1] * 1.2e-7f; }
    for (int v = 0; v < nv; v++) { if (v < G->nvar && G->fi[v] == 65535) continue; float p = V[0]->v[v] * w[0], q = V[1]->v[v] * w[1], r = V[2]->v[v] * w[2]; if (v < G->nvar && G->flat[v]) { t->v[v].a = t->w.a * V[2]->v[v]; t->v[v].b = t->w.b * V[2]->v[v]; t->v[v].c = t->w.c * V[2]->v[v]; } else PLANE(t->v[v], p, q, r) }
    int in_x0 = x0, in_x1 = x1, in_y0 = y0, in_y1 = y1; u32 all = S == 4 ? 0xFFFF : 15; x0 &= ~1; y0 &= ~1;
    for (int py = y0; py < y1; py += 2) {
        if (nc > 1 && (py >> 4) % nc != me) { py |= 14; continue; }      /* another core's rows */
        i64 e[3], left = x0, right = x1 - 1; int out = 0;
        for (int i = 0; i < 3; i++) { i64 k = B_[i] * py * 256 + K[i] + hi[i]; if (A[i] == 0) { if (k < 0) out = 1; } else { double q = -(double)k / ((double)A[i] * 256); if (A[i] > 0) { if (q > (double)right + 2) out = 1; else if (q - 2 > (double)left) left = (i64)(q - 2); } else { if (q < (double)left - 2) out = 1; else if (q + 2 < (double)right) right = (i64)(q + 2); } } }
        if (out || left > right) continue;
        int px = (int)left & ~1; for (int i = 0; i < 3; i++) e[i] = A[i] * px * 256 + B_[i] * py * 256 + K[i];
        for (; px <= right; px += 2, e[0] += A[0] * 512, e[1] += A[1] * 512, e[2] += A[2] * 512) {
            if (e[0] + hi[0] < 0 || e[1] + hi[1] < 0 || e[2] + hi[2] < 0) continue;
            u32 m = all; for (int i = 0; i < 3; i++) if (e[i] + lo[i] < 0) for (int p = 0; p < 4 * S; p++) if (e[i] + off[i][p] < 0) m &= ~(1u << p);
            if (px < in_x0) m &= S == 4 ? 0xF0F0 : 10; if (px + 1 >= in_x1) m &= S == 4 ? 0x0F0F : 5; if (py < in_y0) m &= S == 4 ? 0xFF00 : 12; if (py + 1 >= in_y1) m &= S == 4 ? 0x00FF : 3;
            if (m) quad(k_, t, px, py, m);
        }
    }
    for (int q = 0; q < k_->nq; q++) if (Q[q].t == t) { k_->it = (k_->it + 1) % (N / 4 + 2); break; }   /* still waiting to be drawn: the next triangle takes another place */
}
static float dist(const struct vtx *v, int k) { float w = v->p[3]; switch (k) { case 0: return w - 1e-6f; case 1: return v->p[2] + w; case 2: return w - v->p[2]; case 3: return v->p[0] + w * 8; case 4: return w * 8 - v->p[0]; case 5: return v->p[1] + w * 8; } return w * 8 - v->p[1]; }
static int outside(const struct vtx *v) { int o = 0; for (int k = 0; k < 7; k++) if (!(dist(v, k) >= 0)) o |= 1 << k; return o; }
static void clipped(struct work *k_, const struct vtx *a, const struct vtx *b, const struct vtx *c, int nv, int front) {
    int oa = outside(a), ob = outside(b), oc = outside(c), o = oa | ob | oc; if (!o) { fill(k_, a, b, c, nv, front); return; } if (oa & ob & oc) return;
    struct vtx (*p)[12] = k_->p; int n = 3, s = 0; memcpy(&p[0][0], a, VSZ); memcpy(&p[0][1], b, VSZ); memcpy(&p[0][2], c, VSZ);
    for (int k = 0; k < 7; k++) if (o >> k & 1) {
        int m = 0; struct vtx *f = p[s], *g = p[s ^ 1];
        for (int i = 0; i < n; i++) { struct vtx *u = &f[i], *v = &f[(i + 1) % n]; float du = dist(u, k), dv = dist(v, k); int iu = du >= 0, iv = dv >= 0; if (iu) memcpy(&g[m++], u, VSZ); if (iu != iv) { float t = du / (du - dv); struct vtx *q = &g[m++]; for (int e = 0; e < 4; e++) q->p[e] = u->p[e] + (v->p[e] - u->p[e]) * t; for (int e = 0; e < nv; e++) q->v[e] = u->v[e] + (v->v[e] - u->v[e]) * t; } }
        n = m; s ^= 1; if (n < 3) return;
    }
    for (int i = 1; i + 1 < n; i++) fill(k_, &p[s][0], &p[s][i], &p[s][i + 1], nv, front);
}
static void box(struct work *k_, const struct vtx *a, const struct vtx *b, float dx, float dy, float ex, float ey, int nv) {    /* a point or a line as two triangles: a and b moved by -d and +d, and by -e and +e, in pixels */
    struct vtx *q = k_->box; float W = 2 / (float)(I[I_VP + 2] ? I[I_VP + 2] : 1), H_ = 2 / (float)(I[I_VP + 3] ? I[I_VP + 3] : 1);
    for (int i = 0; i < 4; i++) { const struct vtx *s = i & 1 ? b : a; float sg = i & 2 ? 1 : -1, en = i & 1 ? 1 : -1; memcpy(&q[i], s, VSZ); q[i].p[0] += (dx * sg + ex * en) * W * s->p[3]; q[i].p[1] += (dy * sg + ey * en) * H_ * s->p[3]; q[i].v[nv - 2] = i & 1 ? 1 : 0; q[i].v[nv - 1] = i & 2 ? 0 : 1; }
    clipped(k_, &q[0], &q[1], &q[3], nv, 1); clipped(k_, &q[0], &q[3], &q[2], nv, 1);
}

/* ---------------------------------------------------------------- corners ---- */
static int at_size(int type) { return type == 0x1406 || type == 0x1404 || type == 0x1405 ? 4 : type == 0x1402 || type == 0x1403 || type == 0x140B ? 2 : 1; }
static void prepare(struct stage *s, int id) {                /* a core's copy of the registers, after what only the uniforms decide is worked out */
    if (!s->dirty) return;
    if (id) memcpy(s->r + (size_t)id * s->one, s->r, s->one * sizeof(glane)); else if (s->dirty == 1) { s->dirty = 2; glsl_run(s->p, s->p->pro, s->p->npro, s->r, sample, s); }
}
/* Runs the vertex shader for n corners: ids[0..n) (or first, first + 1, ...) into out. */
static void corners(int me, const u32 *ids, u32 first, u32 n, int inst, char *out) {
    const struct glsl_prog *p = G->v.p; glane *r = G->v.r + (size_t)me * G->v.one;
    for (u32 k = 0; k < n; k += N) {
        if (cores > 1 && (int)((k / N + (u32)inst) % (u32)cores) != me) continue;
        u32 m = n - k < N ? n - k : N, id[N]; for (u32 l = 0; l < N; l++) { u32 q = k + (l < m ? l : m - 1); id[l] = ids ? ids[q] : first + q; }
        for (int a = 0; a < G->na; a++) {
            const struct at *A = &G->a[a]; const struct glsl_io *io = &p->in[A->in];
            for (int col = 0; col < A->t.cols; col++) {
                int loc = A->loc + col, *s = &I[I_ATT + (loc & 15) * 8]; int en = s[0], sz = s[2], ty = s[3], nrm = s[4], es = at_size(ty), div = s[7]; const struct buf *b = HAS(B, nB, s[1]) ? &B[s[1]] : 0; u32 st = s[5] ? (u32)s[5] : (u32)(es * sz), off = (u32)s[6]; if (sz < 1 || sz > 4 || st > 65536) en = 0;
                for (int e = 0; e < A->t.rows; e++) {
                    int reg = io->r[col * A->t.rows + e]; if (reg == 65535) continue;
                    glane *d = &r[reg]; if (!en || !b || e >= sz) { float c = en ? (e == 3) : F[F_AV + (loc & 15) * 4 + e]; for (int l = 0; l < N; l++) d->f[l] = c; continue; }
                    for (int l = 0; l < N; l++) {
                        u32 i = div > 0 ? (u32)inst / (u32)div : id[l]; unsigned long long o = (unsigned long long)off + (unsigned long long)i * st + (u32)(e * es); int in = o + (u32)es <= b->n; const u8 *q = in ? b->p + o : 0; float v = 0;
                        if (in) switch (ty) { case 0x1406: memcpy(&v, q, 4); break; case 0x1401: v = nrm ? (float)q[0] * (1 / 255.f) : q[0]; break; case 0x1400: v = (signed char)q[0]; if (nrm) v = v < -127 ? -1 : v / 127; break; case 0x1403: { u16 x; memcpy(&x, q, 2); v = nrm ? (float)x / 65535 : x; break; } case 0x1402: { short x; memcpy(&x, q, 2); v = x; if (nrm) v = v < -32767 ? -1 : v / 32767; break; } case 0x140B: { u16 x; memcpy(&x, q, 2); v = half(x); break; } case 0x1404: { int x; memcpy(&x, q, 4); v = (float)x; break; } case 0x1405: { u32 x; memcpy(&x, q, 4); v = (float)x; } }
                        if (A->t.base == GT_FLOAT) d->f[l] = v; else d->i[l] = (int)v;
                    }
                }
            }
        }
        if (p->vid >= 0) for (int l = 0; l < N; l++) r[p->vid].u[l] = id[l];
        if (p->iid >= 0) for (int l = 0; l < N; l++) r[p->iid].i[l] = inst;
        glsl_run(p, p->op, p->nop, r, sample, &G->v);
        for (u32 l = 0; l < m; l++) { struct vtx *v = (struct vtx *)(out + (size_t)(k + l) * VSZ); for (int e = 0; e < 4; e++) v->p[e] = r[p->pos[e]].f[l]; v->size = p->psize >= 0 ? r[p->psize].f[l] : 1; for (int e = 0; e < G->nvar; e++) v->v[e] = r[G->vo[e]].f[l]; v->v[G->nvar] = v->v[G->nvar + 1] = 0; }
    }
}
static struct { int mode, whole, i0, i1, indexed; u32 *ids, lo, n, count; char *v; } J;      /* the draw in hand: instances i0 to i1, n corners each */
static void job_uniforms(int me) { prepare(&G->v, me); prepare(&G->f, me); }
static void job_corners(int me) { for (int i = J.i0; i < J.i1; i++) corners(me, J.whole ? 0 : J.ids, J.lo, J.n, i, J.v + (size_t)(i - J.i0) * J.n * VSZ); }
static void job_pixels(int me) {
    struct work *k = &K[me]; k->id = me; k->nq = k->it = 0; int nv = G->nvar + 2, mode = J.mode; u32 count = J.count;
    for (int in = J.i0; in < J.i1; in++) {
        const char *V = J.v + (size_t)(in - J.i0) * J.n * VSZ;
#define AT(i) ((const struct vtx *)(V + (size_t)(J.whole && J.indexed ? J.ids[i] - J.lo : (i)) * VSZ))
        if (mode == 4) for (u32 i = 0; i + 2 < count; i += 3) clipped(k, AT(i), AT(i + 1), AT(i + 2), nv, -1);
        else if (mode == 5) for (u32 i = 0; i + 2 < count; i++) clipped(k, AT(i + (i & 1)), AT(i + 1 - (i & 1)), AT(i + 2), nv, -1);
        else if (mode == 6) for (u32 i = 1; i + 1 < count; i++) clipped(k, AT(0), AT(i), AT(i + 1), nv, -1);
        else if (mode == 0) { for (u32 i = 0; i < count; i++) { const struct vtx *v = AT(i); float s = v->size * .5f; if (v->p[3] > 0 && s > 0) box(k, v, v, 0, s > 512 ? 512 : s, s > 512 ? 512 : s, 0, nv); } }
        else if (mode <= 3) for (u32 i = 0; mode == 2 ? i < count : i + 1 < count; i += mode == 1 ? 2 : 1) {
            struct vtx a, b; memcpy(&a, AT(i), VSZ); memcpy(&b, AT((i + 1) % count), VSZ);
            for (int s = 0; s < 2; s++) { struct vtx *p = s ? &b : &a, *q = s ? &a : &b; float dp = p->p[2] + p->p[3], dq = q->p[2] + q->p[3]; if (dp < 1e-5f && dq > 1e-5f) { float t = (1e-5f - dp) / (dq - dp); for (int e = 0; e < 4; e++) p->p[e] += (q->p[e] - p->p[e]) * t; for (int e = 0; e < nv; e++) p->v[e] += (q->v[e] - p->v[e]) * t; } }
            if (a.p[3] <= 0 || b.p[3] <= 0 || a.p[2] + a.p[3] < 0 || b.p[2] + b.p[3] < 0) continue;
            float dx = (b.p[0] / b.p[3] - a.p[0] / a.p[3]) * (float)I[I_VP + 2], dy = (b.p[1] / b.p[3] - a.p[1] / a.p[3]) * (float)I[I_VP + 3], len = sqrtf(dx * dx + dy * dy), hw = F[F_LW] * .5f; hw = hw > .5f ? hw > 16 ? 16 : hw : .5f; if (!(len > 1e-6f)) continue; dx *= hw / len; dy *= hw / len; box(k, &a, &b, -dy, dx, 0, 0, nv);
        }
    }
    flush_(k);
}
static void draw(int mode, u32 first, u32 count, int itype, int ibuf, int insts) {      /* itype 0: no index */
    if (!HAS(P, nP, I[I_PROG]) || !count || count > 1u << 24 || insts < 1 || insts > 1 << 20 || !target() || !clip4(&cx0, &cy0, &cx1, &cy1)) return;
    if (!K && !(K = calloc(CORES, sizeof *K))) return;
    G = &P[I[I_PROG]]; const struct glsl_prog *f = G->f.p; late = f->kills || f->fragz >= 0 || (I[I_A2C] && R.S == 4); VSZ = offsetof(struct vtx, v) + (size_t)(G->nvar + 2) * 4;
    u32 *ids = 0, lo = first, hi = first + count - 1;
    if (itype) {
        if (!HAS(B, nB, ibuf)) return;
        const struct buf *b = &B[ibuf]; u32 es = itype == 0x1401 ? 1 : itype == 0x1403 ? 2 : 4; if ((unsigned long long)first + (unsigned long long)count * es > b->n) return;
        ids = malloc((size_t)count * 4); if (!ids) return; lo = ~0u; hi = 0;
        for (u32 i = 0; i < count; i++) { const u8 *q = b->p + first + i * es; u32 v; if (es == 1) v = *q; else if (es == 2) { u16 x; memcpy(&x, q, 2); v = x; } else memcpy(&v, q, 4); ids[i] = v; if (v < lo) lo = v; if (v > hi) hi = v; }
    }
    int whole = !itype || hi - lo < count * 2; u32 n = whole ? hi - lo + 1 : count; int batch = n < 32768 ? (int)(32768 / n) : 1; if (batch > insts) batch = insts;
    char *V = malloc((size_t)n * (size_t)batch * VSZ); if (!V) { free(ids); return; }
    J.mode = mode; J.whole = whole; J.indexed = itype != 0; J.ids = ids; J.lo = lo; J.n = n; J.count = count; J.v = V;
    job_uniforms(0); all(job_uniforms); G->v.dirty = G->f.dirty = 0;
    for (int in = 0; in < insts; in += batch) { J.i0 = in; J.i1 = in + batch < insts ? in + batch : insts; all(job_corners); all(job_pixels); }
    free(V); free(ids);
}
#undef Q

/* ---------------------------------------------------------------- programs ---- */
static void stage_free(struct stage *s) { glsl_free(s->p); free(s->mem); memset(s, 0, sizeof *s); }
static int stage_new(struct stage *s, const struct shader *h, char *err, unsigned n) {
    memset(s, 0, sizeof *s); s->p = glsl_compile(h->src, (u32)strlen(h->src), h->frag, err, n); if (!s->p) return 0;
    s->one = (size_t)s->p->nreg + 1; size_t z = s->one * CORES * sizeof(glane); s->mem = malloc(z + 64); if (!s->mem) return 0; s->r = (glane *)(((uintptr_t)s->mem + 63) & ~(uintptr_t)63); memset(s->r, 0, z);
    for (int i = 0; i < s->p->nk; i++) for (int l = 0; l < N; l++) s->r[i].u[l] = s->p->kbits[i];      /* core 0's; the others copy it before each draw that needs to */
    s->dirty = 1; return 1;
}
static void prog_free(struct prog *p) { stage_free(&p->v); stage_free(&p->f); free(p->u); free(p->a); memset(p, 0, sizeof *p); }
static int cmp_lu(struct prog *p, const struct glsl_io *u, int frag, int i) {
    for (int k = 0; k < p->nu; k++) if (!strcmp(p->u[k].name, u->name)) { if (frag) p->u[k].fi = i; else p->u[k].vi = i; return 1; }
    struct lu *q = realloc(p->u, (size_t)(p->nu + 1) * sizeof *q); if (!q) return 0; p->u = q; q += p->nu++; memset(q, 0, sizeof *q); snprintf(q->name, sizeof q->name, "%s", u->name); q->t = u->t; q->comps = u->n; q->vi = frag ? -1 : i; q->fi = frag ? i : -1; return 1;
}
static int link_(struct prog *p, const struct shader *v, const struct shader *f, const char *const *bn, const int *bl, int nb, char *err, unsigned en) {
    if (!stage_new(&p->v, v, err, en) || !stage_new(&p->f, f, err, en)) return 0;
    struct glsl_prog *a = p->v.p, *b = p->f.p;
    for (int i = 0; i < b->nin; i++) {                            /* what the pixels read, the corners must write */
        struct glsl_io *in = &b->in[i]; int k = 0, any = 0; for (int e = 0; e < in->n; e++) any |= in->r[e] != 65535; if (!any) continue;
        while (k < a->nout && strcmp(a->out[k].name, in->name)) k++;
        if (k == a->nout || a->out[k].n != in->n) { snprintf(err, en, "ERROR: the vertex shader does not write varying %s", in->name); return 0; }
        if (p->nvar + in->n > MAXVAR - 2) { snprintf(err, en, "ERROR: too many varyings"); return 0; }
        for (int e = 0; e < in->n; e++) { p->vo[p->nvar] = a->out[k].r[e]; p->flat[p->nvar] = in->t.base != GT_FLOAT; p->fi[p->nvar++] = in->r[e]; }
    }
    for (int i = 0; i < a->nuni; i++) if (a->uni[i].used && !cmp_lu(p, &a->uni[i], 0, i)) return 0;
    for (int i = 0; i < b->nuni; i++) if (b->uni[i].used && !cmp_lu(p, &b->uni[i], 1, i)) return 0;
    p->a = calloc((size_t)a->nin + 1, sizeof *p->a); if (!p->a) return 0; int taken = 0;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < a->nin; i++) {   /* the page's own places first, then the free ones */
        struct glsl_io *in = &a->in[i]; int any = 0, loc = in->loc, cols = in->t.cols; for (int e = 0; e < in->n; e++) any |= in->r[e] != 65535; if (!any) continue;
        for (int k = 0; k < nb; k++) if (!strcmp(bn[k], in->name)) loc = bl[k];
        if ((loc >= 0) != !pass) continue; int m = (1 << cols) - 1;
        if (loc < 0) { loc = 0; while (loc + cols <= 16 && (taken & m << loc)) loc++; }
        if (loc + cols > 16) { snprintf(err, en, "ERROR: too many attributes"); return 0; }
        taken |= m << loc; struct at *q = &p->a[p->na++]; snprintf(q->name, sizeof q->name, "%s", in->name); q->t = in->t; q->loc = loc; q->in = i;
    }
    return 1;
}
static void set_uniform(struct prog *p, int i, int e, const void *d, int n, int ints) {     /* n numbers, from element e of uniform i */
    struct lu *u = &p->u[i]; int one = u->t.rows * u->t.cols;
    for (int s = 0; s < 2; s++) {
        int k = s ? u->fi : u->vi; struct stage *g = s ? &p->f : &p->v; if (k < 0) continue; const struct glsl_io *io = &g->p->uni[k];
        if (io->t.base >= GT_S2D) { for (int q = 0; q < n && e + q < (io->t.arr ? io->t.arr : 1); q++) g->unit[(io->loc + e + q) & 63] = (u8)((ints ? ((const int *)d)[q] : (int)((const float *)d)[q]) & 31); continue; }
        g->dirty = 1;
        for (int q = 0; q < n && e * one + q < io->n; q++) {
            int r = io->r[e * one + q]; if (r == 65535) continue; union { float f; int i; } v; int b = io->t.base;
            if (ints) { v.i = ((const int *)d)[q]; if (b == GT_FLOAT) v.f = (float)v.i; } else { v.f = ((const float *)d)[q]; if (b != GT_FLOAT) v.i = (int)v.f; } if (b == GT_BOOL) v.i = v.i ? -1 : 0;
            for (int l = 0; l < N; l++) g->r[r].i[l] = v.i;
        }
    }
}

/* ---------------------------------------------------------------- the calls the JavaScript side makes ---- */
static int num(JSContext *c, JSValueConst v) { int32_t i = 0; JS_ToInt32(c, &i, v); return i; }
static u8 *bytes(JSContext *c, JSValueConst v, u32 *n) {        /* a typed array's, DataView's or ArrayBuffer's bytes; good until the next call into the page */
    size_t o = 0, l = 0, z = 0; *n = 0; if (!JS_IsObject(v)) return 0;
    JSValue b = JS_GetTypedArrayBuffer(c, v, &o, &l, &z); if (JS_IsException(b)) { JS_FreeValue(c, JS_GetException(c)); u8 *p = JS_GetArrayBuffer(c, &l, v); if (!p) { JS_FreeValue(c, JS_GetException(c)); return 0; } *n = (u32)l; return p; }
    size_t m; u8 *p = JS_GetArrayBuffer(c, &m, b); JS_FreeValue(c, b); if (!p || o + l > m) return 0; *n = (u32)l; return p + o;
}
static void state(JSContext *c, JSValueConst a, JSValueConst b) { u32 n; u8 *p = bytes(c, a, &n); if (p) memcpy(I, p, n < sizeof I ? n : sizeof I); p = bytes(c, b, &n); if (p) memcpy(F, p, n < sizeof F ? n : sizeof F); }
static int kind_of(int ifmt, int type) { if (ifmt == 0x1902 || ifmt == 0x81A5 || ifmt == 0x81A6 || ifmt == 0x8CAC || ifmt == 0x84F9 || ifmt == 0x88F0 || ifmt == 0x8CAD) return 3; if (type == 0x1406 || type == 0x8D61 || type == 0x140B || ifmt == 0x881A || ifmt == 0x8814 || ifmt == 0x8C3A || ifmt == 0x822D || ifmt == 0x822E || ifmt == 0x822F || ifmt == 0x8230 || ifmt == 0x881B) return 2; return 1; }
static JSValue strs(JSContext *c, const char *s) { return JS_NewString(c, s); }
enum { G_CANVAS, G_BUF, G_BUFDATA, G_BUFSUB, G_BUFFREE, G_TEX, G_TEXIMG, G_TEXSUB, G_TEXPAR, G_MIP, G_TEXFREE, G_COPYTEX, G_SHADER, G_SHFREE, G_LINK, G_INFO, G_PFREE, G_UNI, G_CLEAR, G_DRAW, G_READ, G_GETBUF };
static JSValue gl(JSContext *c, JSValueConst this_val, int argc, JSValueConst *v, int what) {
    (void)this_val; int a[16] = {0}; for (int i = 0; i < argc && i < 16; i++) if (JS_IsNumber(v[i]) || JS_IsBool(v[i])) a[i] = num(c, v[i]);
    u32 n; u8 *p; char err[300] = "";
    switch (what) {
    case G_CANVAS: {                                             /* (which or 0, w, h, smooth, no alpha): a canvas's picture, cleared */
        int k = a[0] ? a[0] : NEW(C, nC), w = a[1] < 1 ? 1 : a[1] > MAXDIM ? MAXDIM : a[1], h = a[2] < 1 ? 1 : a[2] > MAXDIM ? MAXDIM : a[2]; if (!HAS(C, nC, k)) return JS_NewInt32(c, 0);
        struct canvas *q = &C[k]; size_t m = (size_t)q->w * (size_t)q->h * (size_t)q->S; drop(q->c, m * 4); drop(q->z, m * 4); drop(q->s, m);
        q->drew = 1; q->w = w; q->h = h; q->S = a[3] ? 4 : 1; q->solid = a[4]; m = (size_t)w * (size_t)h * (size_t)q->S; q->c = get(m * 4); q->z = get(m * 4); q->s = get(m); if (!q->c || !q->z || !q->s) { drop(q->c, m * 4); drop(q->z, m * 4); drop(q->s, m); q->c = 0; q->z = 0; q->s = 0; return JS_ThrowOutOfMemory(c); }
        for (size_t i = 0; i < m; i++) q->z[i] = 1; return JS_NewInt32(c, k);
    }
    case G_BUF: return JS_NewInt32(c, NEW(B, nB));
    case G_BUFDATA: { if (!HAS(B, nB, a[0])) break; struct buf *b = &B[a[0]]; drop(b->p, b->n); b->p = 0; b->n = 0; p = JS_IsNumber(v[1]) ? (n = a[1] > 0 ? (u32)a[1] : 0, (u8 *)0) : bytes(c, v[1], &n); b->p = get(n); if (!b->p) return JS_ThrowOutOfMemory(c); b->n = n; if (p) memcpy(b->p, p, n); break; }
    case G_BUFSUB: { if (!HAS(B, nB, a[0])) break; struct buf *b = &B[a[0]]; p = bytes(c, v[2], &n); if (p && n && a[1] >= 0 && (u32)a[1] <= b->n && n <= b->n - (u32)a[1]) memcpy(b->p + a[1], p, n); break; }
    case G_GETBUF: { if (!HAS(B, nB, a[0])) break; struct buf *b = &B[a[0]]; p = bytes(c, v[2], &n); if (p && n && a[1] >= 0 && (u32)a[1] <= b->n && n <= b->n - (u32)a[1]) memcpy(p, b->p + a[1], n); break; }
    case G_BUFFREE: if (HAS(B, nB, a[0])) { drop(B[a[0]].p, B[a[0]].n); memset(&B[a[0]], 0, sizeof *B); } break;
    case G_TEX: { int k = NEW(T, nT); if (k) { T[k].min = 0x2702; T[k].mag = 0x2601; T[k].ws = T[k].wt = T[k].wr = 0x2901; } return JS_NewInt32(c, k); }
    case G_TEXIMG: case G_TEXSUB: {                              /* image: tex, face, level, inner, w, h, d, fmt, type, data, align, flip, premul; sub: x, y, z in place of inner, at the end */
        if (!HAS(T, nT, a[0]) || a[1] < 0 || a[1] > 5 || a[2] < 0 || a[2] > 13) break;
        struct tex *t = &T[a[0]]; struct img *m = &t->im[a[1]][a[2]]; int al = a[10] == 1 || a[10] == 2 || a[10] == 8 ? a[10] : 4, x = 0, y = 0, z = 0;
        if (what == G_TEXIMG) { if (!a[4] || !a[5]) { img_free(m); break; } int k = kind_of(a[3], a[8]); if (a[2] == 0) t->srgb = a[3] == 0x8C43 || a[3] == 0x8C41 || a[3] == 0x8C42 || a[3] == 0x8C40; if ((m->w != a[4] || m->h != a[5] || m->d != a[6] || m->kind != k || !m->p) && !img_new(m, a[4], a[5], a[6], k)) return JS_ThrowOutOfMemory(c); if (k == 3 && (a[3] == 0x84F9 || a[3] == 0x88F0 || a[3] == 0x8CAD) && !m->st) m->st = get((size_t)m->w * (size_t)m->h); }
        else { x = a[13]; y = a[14]; z = a[15]; if (!m->p) break; }
        p = bytes(c, v[9], &n); if (p) return JS_NewBool(c, upload(m, x, y, z, a[4], a[5], a[6], a[7], a[8], p, n, al, a[11], a[12])); if (what == G_TEXIMG) memset(m->p, 0, img_n(m)); break;
    }
    case G_TEXPAR: if (HAS(T, nT, a[0])) { struct tex *t = &T[a[0]]; switch (a[1]) { case 0x2800: t->mag = a[2]; break; case 0x2801: t->min = a[2]; break; case 0x2802: t->ws = a[2]; break; case 0x2803: t->wt = a[2]; break; case 0x8072: t->wr = a[2]; break; case 0x884C: t->cmp = a[2]; } } break;
    case G_MIP: if (HAS(T, nT, a[0])) mipmap(&T[a[0]]); break;
    case G_TEXFREE: if (HAS(T, nT, a[0])) { for (int f = 0; f < 6; f++) for (int l = 0; l < 14; l++) img_free(&T[a[0]].im[f][l]); memset(&T[a[0]], 0, sizeof *T); } break;
    case G_COPYTEX: {                                            /* (I, F, tex, face, level, x, y, sx, sy, w, h) from the target, into a picture that is there */
        state(c, v[0], v[1]); if (!HAS(T, nT, a[2]) || a[3] < 0 || a[3] > 5 || a[4] < 0 || a[4] > 13 || !target()) break; struct img *m = &T[a[2]].im[a[3]][a[4]]; if (!m->p || m->kind == 3) break;
        i64 i0 = 0, j0 = 0, i1 = a[9], j1 = a[10], dx = a[5], dy = a[6], fx = a[7], fy = a[8];      /* only what is inside both: a page may ask for two thousand million of each */
        if (-dx > i0) i0 = -dx; if (-fx > i0) i0 = -fx; if (-dy > j0) j0 = -dy; if (-fy > j0) j0 = -fy; if (m->w - dx < i1) i1 = m->w - dx; if (R.w - fx < i1) i1 = R.w - fx; if (m->h - dy < j1) j1 = m->h - dy; if (R.h - fy < j1) j1 = R.h - fy;
        for (i64 j = j0; j < j1; j++) for (i64 i = i0; i < i1; i++) { i64 sx = fx + i, sy = fy + j, x = dx + i, y = dy + j; v4 q = (v4)(0); size_t o = (size_t)(sy * R.w + sx) * (size_t)R.S; if (R.c8[0]) { for (int s = 0; s < R.S; s++) q += un8(((u32 *)R.c8[0])[o + (size_t)s]); q *= 1.f / (float)R.S; } else if (R.cf[0]) q = ((v4 *)R.cf[0])[o]; if (m->kind == 2) ((v4 *)m->p)[y * m->w + x] = q; else ((u32 *)m->p)[y * m->w + x] = to8(q); }
        break;
    }
    case G_SHADER: {                                             /* (fragment, source): a number, or the compiler's complaint */
        const char *s = JS_ToCString(c, v[1]); if (!s) return JS_EXCEPTION; struct glsl_prog *q = glsl_compile(s, (u32)strlen(s), a[0], err, sizeof err); if (!q) { JS_FreeCString(c, s); return strs(c, err); } glsl_free(q);
        int k = NEW(H, nH); if (k) { H[k].frag = a[0]; H[k].src = strdup(s); } JS_FreeCString(c, s); return JS_NewInt32(c, k);
    }
    case G_SHFREE: if (HAS(H, nH, a[0])) { free(H[a[0]].src); memset(&H[a[0]], 0, sizeof *H); } break;
    case G_LINK: {                                               /* (vertex, fragment, [name, place, ...]): a number, or why not */
        if (!HAS(H, nH, a[0]) || !HAS(H, nH, a[1]) || !H[a[0]].src || !H[a[1]].src) return strs(c, "ERROR: a shader is missing");
        const char *bn[32]; int bl[32], nb = 0; for (; nb < 32; nb++) { JSValue k = JS_GetPropertyUint32(c, v[2], (u32)nb * 2), q = JS_GetPropertyUint32(c, v[2], (u32)nb * 2 + 1); bn[nb] = JS_IsString(k) ? JS_ToCString(c, k) : 0; bl[nb] = num(c, q); JS_FreeValue(c, k); JS_FreeValue(c, q); if (!bn[nb]) break; }
        int k = NEW(P, nP), good = k && link_(&P[k], &H[a[0]], &H[a[1]], bn, bl, nb, err, sizeof err); for (int i = 0; i < nb; i++) JS_FreeCString(c, bn[i]);
        if (!good) { if (k) prog_free(&P[k]); return strs(c, err[0] ? err : "ERROR: out of memory"); } return JS_NewInt32(c, k);
    }
    case G_INFO: {                                               /* (program): [uniforms, attributes], each name, base, rows, columns, array size, place */
        JSValue o = JS_NewArray(c); if (!HAS(P, nP, a[0])) return o; struct prog *q = &P[a[0]];
        for (int s = 0; s < 2; s++) { JSValue l = JS_NewArray(c); u32 m = 0; for (int i = 0; i < (s ? q->na : q->nu); i++) { struct gty t = s ? q->a[i].t : q->u[i].t; JS_SetPropertyUint32(c, l, m++, strs(c, s ? q->a[i].name : q->u[i].name)); int z[5] = { t.base, t.rows, t.cols, t.arr, s ? q->a[i].loc : i }; for (int e = 0; e < 5; e++) JS_SetPropertyUint32(c, l, m++, JS_NewInt32(c, z[e])); } JS_SetPropertyUint32(c, o, (u32)s, l); }
        return o;
    }
    case G_PFREE: if (HAS(P, nP, a[0])) prog_free(&P[a[0]]); break;
    case G_UNI: if (HAS(P, nP, a[0]) && a[1] >= 0 && a[1] < P[a[0]].nu && a[2] >= 0 && a[2] < 4096) { p = bytes(c, v[3], &n); if (p) set_uniform(&P[a[0]], a[1], a[2], p, (int)(n / 4) < a[5] ? (int)(n / 4) : a[5], a[4]); } break;
    case G_CLEAR: state(c, v[0], v[1]); clear(a[2]); break;
    case G_DRAW: state(c, v[0], v[1]); if (a[3] >= 0 && a[4] > 0) draw(a[2], (u32)a[3], (u32)a[4], a[5], a[6], a[7]); break;
    case G_READ: {                                               /* (I, F, x, y, w, h, floats, into) */
        state(c, v[0], v[1]); p = bytes(c, v[7], &n); if (!p || a[4] < 1 || a[5] < 1 || a[4] > MAXDIM || a[5] > MAXDIM || !target() || (size_t)a[4] * (size_t)a[5] * (a[6] ? 16 : 4) > n) break;
        for (int j = 0; j < a[5]; j++) for (int i = 0; i < a[4]; i++) { i64 x = (i64)a[2] + i, y = (i64)a[3] + j; v4 q = (v4)(0); if (x >= 0 && y >= 0 && x < R.w && y < R.h) { size_t o = (size_t)(y * R.w + x) * (size_t)R.S; if (R.c8[0]) { for (int s = 0; s < R.S; s++) q += un8(((u32 *)R.c8[0])[o + (size_t)s]); q *= 1.f / (float)R.S; } else if (R.cf[0]) q = ((v4 *)R.cf[0])[o]; } size_t k = (size_t)j * (size_t)a[4] + (size_t)i; if (a[6]) memcpy(p + k * 16, &q, 16); else { u32 z = to8(q); memcpy(p + k * 4, &z, 4); } }
        break;
    }
    }
    return JS_UNDEFINED;
}
static JSValue gl_js(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {   /* the JavaScript side, read on the first ask */
    (void)argc; JSValue f = JS_Eval(c, WEBGL_PRELUDE, sizeof WEBGL_PRELUDE - 1, "webgl_prelude.js", JS_EVAL_TYPE_GLOBAL); if (JS_IsException(f)) return f;
    JSValueConst a[2] = { this_val, argv[0] }; JSValue r = JS_Call(c, f, JS_UNDEFINED, 2, a); JS_FreeValue(c, f); return r;
}
static const JSCFunctionListEntry GL_FUNCS[] = {
#define D(n, k) JS_CFUNC_MAGIC_DEF(n, 16, gl, k)
    D("canvas", G_CANVAS), D("buf", G_BUF), D("bufdata", G_BUFDATA), D("bufsub", G_BUFSUB), D("getbuf", G_GETBUF), D("buffree", G_BUFFREE), D("tex", G_TEX), D("teximg", G_TEXIMG), D("texsub", G_TEXSUB), D("texpar", G_TEXPAR), D("mip", G_MIP), D("texfree", G_TEXFREE), D("copytex", G_COPYTEX),
    D("shader", G_SHADER), D("shfree", G_SHFREE), D("link", G_LINK), D("info", G_INFO), D("pfree", G_PFREE), D("uni", G_UNI), D("clear", G_CLEAR), D("draw", G_DRAW), D("read", G_READ), JS_CFUNC_DEF("js", 1, gl_js),
};
void webgl_init(JSContext *ctx, JSValueConst global) {
    for (int i = 0; i < 256; i++) { float x = (float)i / 255; srgb_[i] = x <= .04045f ? x / 12.92f : powf((x + .055f) / 1.055f, 2.4f); }
    JSValue o = JS_NewObject(ctx); JS_SetPropertyFunctionList(ctx, o, GL_FUNCS, sizeof GL_FUNCS / sizeof *GL_FUNCS); JS_SetPropertyStr(ctx, global, "__gl", o);
}
int webgl_picture(int k, int *w, int *h, u8 **out) {
    if (!HAS(C, nC, k) || !C[k].c) return 0; struct canvas *q = &C[k]; u8 *p = malloc((size_t)q->w * (size_t)q->h * 4); if (!p) return 0; *w = q->w; *h = q->h; *out = p;
    for (int y = 0; y < q->h; y++) { const u8 *s = (u8 *)(q->c + (size_t)(q->h - 1 - y) * (size_t)q->w * (size_t)q->S); for (int x = 0; x < q->w; x++, p += 4, s += 4 * q->S) if (q->S == 1) memcpy(p, s, 4); else for (int i = 0; i < 4; i++) p[i] = (u8)((s[i] + s[4 + i] + s[8 + i] + s[12 + i] + 2) >> 2); }
    return 1;
}
/* A live page's picture (26.23.0), straight to the pixels the browser shows: w x h of them, which is the canvas's size on the
   screen, so it is stretched smoothly here, on every core, and not by the kernel. 0xAARRGGBB, the colour already times alpha. */
static struct { const struct canvas *q; u32 *px; int w, h, pitch; v4 *m; } V;      /* m: two rows for each core (the Pi's malloc is for one core at a time) */
static void line(const struct canvas *q, int y, v4 *out) {      /* a row of the picture, its samples averaged */
    const b4 *s = (const b4 *)(q->c + (size_t)(q->h - 1 - y) * (size_t)q->w * (size_t)q->S);
    if (q->S == 1) for (int x = 0; x < q->w; x++) out[x] = __builtin_convertvector(s[x], v4);
    else for (int x = 0; x < q->w; x++, s += 4) out[x] = (__builtin_convertvector(s[0], v4) + __builtin_convertvector(s[1], v4) + __builtin_convertvector(s[2], v4) + __builtin_convertvector(s[3], v4)) * .25f;
}
static inline u32 argb(v4 c, u32 solid) { b4 b = __builtin_convertvector(c + .5f, b4); return solid | (u32)b[3] << 24 | (u32)b[0] << 16 | (u32)b[1] << 8 | b[2]; }
static void job_show(int me) {
    const struct canvas *q = V.q; int at[2] = { -1, -1 }, same = V.w == q->w && V.h == q->h; v4 *r[2] = { V.m + (size_t)me * 2 * (size_t)(q->w + 1), 0 }; r[1] = r[0] + q->w + 1;
    u32 solid = q->solid ? 0xFF000000u : 0; float kx = (float)q->w / (float)V.w, ky = (float)q->h / (float)V.h;
    for (int y = 0; y < V.h; y++) {
        if (cores > 1 && (y >> 4) % cores != me) continue;
        u32 *d = V.px + (size_t)y * (size_t)V.pitch;
        if (same) { line(q, y, r[0]); for (int x = 0; x < V.w; x++) d[x] = argb(r[0][x], solid); continue; }
        float fy = ((float)y + .5f) * ky - .5f; if (fy < 0) fy = 0; int y0 = (int)fy; if (y0 > q->h - 1) y0 = q->h - 1; int y1 = y0 + 1 < q->h ? y0 + 1 : y0; fy -= (float)y0;
        for (int i = 0; i < 2; i++) { int want = i ? y1 : y0, s = want & 1; if (at[s] != want) { line(q, want, r[s]); r[s][q->w] = r[s][q->w - 1]; at[s] = want; } }
        const v4 *a = r[y0 & 1], *b = r[y1 & 1];
        for (int x = 0; x < V.w; x++) { float fx = ((float)x + .5f) * kx - .5f; if (fx < 0) fx = 0; int i = (int)fx; fx -= (float)i; v4 t = a[i] + (a[i + 1] - a[i]) * fx, u = b[i] + (b[i + 1] - b[i]) * fx; d[x] = argb(t + (u - t) * fy, solid); }
    }
}
int webgl_drew(int k) { if (!HAS(C, nC, k) || !C[k].c) return 0; int d = C[k].drew; C[k].drew = 0; return d; }
void webgl_show(int k, unsigned *px, int w, int h, int pitch) { if (!HAS(C, nC, k) || !C[k].c || w < 1 || h < 1) return; void *m = malloc((size_t)(C[k].w + 1) * 2 * CORES * sizeof(v4) + 16); if (!m) return; V.m = (v4 *)(((uintptr_t)m + 15) & ~(uintptr_t)15); V.q = &C[k]; V.px = px; V.w = w; V.h = h; V.pitch = pitch; all(job_show); free(m); }
void webgl_done(void) {
    cores_done(); free(K); K = 0;
    for (int i = 1; i < nT; i++) if (T[i].live) for (int f = 0; f < 6; f++) for (int l = 0; l < 14; l++) img_free(&T[i].im[f][l]);
    for (int i = 1; i < nB; i++) free(B[i].p);
    for (int i = 1; i < nP; i++) if (P[i].live) prog_free(&P[i]);
    for (int i = 1; i < nH; i++) free(H[i].src);
    for (int i = 1; i < nC; i++) { free(C[i].c); free(C[i].z); free(C[i].s); }
    free(T); free(B); free(P); free(H); free(C); T = 0; B = 0; P = 0; H = 0; C = 0; nT = nB = nP = nH = nC = 0; used = 0;
}
