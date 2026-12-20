/* 26.26.0: the WebP decoder (webp.h). Three parts: VP8's key frame (a boolean decoder, predicted blocks, an inverse DCT,
   the loop filter, then YUV to RGB with the chroma smoothed as browsers do), VP8L (prefix codes, a colour cache, four
   transforms undone in turn) and the file around them. Written from the two specifications; held byte for byte to
   libwebp's output by tools/checks/webp-host-check.py. Every read is bounds checked: past the end both decoders see zeros. */
#include "webp.h"
#include "webp_tables.h"
#include "kheap.h"
#include "libc.h"
typedef unsigned char u8;
typedef unsigned long long u64;
static int clip8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int iabs(int v) { return v < 0 ? -v : v; }
static void zero(void *p, unsigned long n) { u8 *b = p; while (n--) *b++ = 0; }

/* ---- VP8: the boolean decoder ---- */
struct bd { const u8 *p, *e; u64 v; int bits; unsigned range; };
static void bd_open(struct bd *b, const u8 *p, const u8 *e) { b->p = p; b->e = e; b->v = 0; b->bits = 0; b->range = 255; }
static int rb(struct bd *b, int prob) {
    if (b->bits < 8) while (b->bits <= 48) { b->v = b->v << 8 | (b->p < b->e ? *b->p++ : 0); b->bits += 8; }
    unsigned split = 1 + ((b->range - 1) * (unsigned)prob >> 8); u64 at = (u64)split << (b->bits - 8); int r = b->v >= at;
    if (r) { b->v -= at; b->range -= split; } else b->range = split;
    while (b->range < 128) { b->range <<= 1; b->bits--; }
    return r;
}
static int lit(struct bd *b, int n) { int v = 0; while (n--) v = v << 1 | rb(b, 128); return v; }
static int slit(struct bd *b, int n) { int v = lit(b, n); return rb(b, 128) ? -v : v; }   /* a size, then its sign */
static int opt(struct bd *b, int n) { return rb(b, 128) ? slit(b, n) : 0; }

/* ---- VP8: coefficients ---- */
static const u8 ZIG[16] = { 0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15 }, BAND[17] = { 0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0 };
static int big(struct bd *b, const u8 *p) {   /* a coefficient of 2 or more */
    static const u8 C3[] = { 173, 148, 140, 0 }, C4[] = { 176, 155, 140, 135, 0 }, C5[] = { 180, 157, 141, 134, 130, 0 },
                    C6[] = { 254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129, 0 }; static const u8 *const C[4] = { C3, C4, C5, C6 };
    if (!rb(b, p[3])) return !rb(b, p[4]) ? 2 : 3 + rb(b, p[5]);
    if (!rb(b, p[6])) { if (!rb(b, p[7])) return 5 + rb(b, 159); int v = 7 + 2 * rb(b, 165); return v + rb(b, 145); }
    int hi = rb(b, p[8]), cat = 2 * hi + rb(b, p[9 + hi]), v = 0; for (const u8 *t = C[cat]; *t; t++) v += v + rb(b, *t);
    return v + 3 + (8 << cat);
}
static int coefs(struct bd *b, const u8 *pr, int ctx, const int dq[2], int n, short *o) {   /* pr: one type's [band][context][11]; how far they go */
    const u8 *p = pr + BAND[n] * 33 + ctx * 11;
    for (; n < 16; n++) {
        if (!rb(b, p[0])) return n;
        while (!rb(b, p[1])) { p = pr + BAND[++n] * 33; if (n == 16) return 16; }
        const u8 *next = pr + BAND[n + 1] * 33; int v;
        if (!rb(b, p[2])) { v = 1; p = next + 11; } else { v = big(b, p); p = next + 22; }
        o[ZIG[n]] = (short)((rb(b, 128) ? -v : v) * dq[n > 0]);
    }
    return 16;
}
static void walsh(const short *in, short *o) {   /* the 16 DCs of a macroblock's luma, one into each block */
    int t[16];
    for (int i = 0; i < 4; i++) { int a0 = in[i] + in[12 + i], a1 = in[4 + i] + in[8 + i], a2 = in[4 + i] - in[8 + i], a3 = in[i] - in[12 + i]; t[i] = a0 + a1; t[8 + i] = a0 - a1; t[4 + i] = a3 + a2; t[12 + i] = a3 - a2; }
    for (int i = 0; i < 4; i++, o += 64) { int dc = t[i * 4] + 3, a0 = dc + t[3 + i * 4], a1 = t[1 + i * 4] + t[2 + i * 4], a2 = t[1 + i * 4] - t[2 + i * 4], a3 = dc - t[3 + i * 4];
        o[0] = (short)((a0 + a1) >> 3); o[16] = (short)((a3 + a2) >> 3); o[32] = (short)((a0 - a1) >> 3); o[48] = (short)((a3 - a2) >> 3); }
}
static int M1(int a) { return (int)((long long)a * 20091 >> 16) + a; }   /* 64 bits: a damaged file's numbers go past 32 */
static int M2(int a) { return (int)((long long)a * 35468 >> 16); }
static void idct(const short *in, u8 *d, int st) {   /* added to the prediction */
    int t[16], *q = t; int any = 0; for (int i = 0; i < 16; i++) any |= in[i];
    if (!any) return;
    for (int i = 0; i < 4; i++, q += 4, in++) { int a = in[0] + in[8], b = in[0] - in[8], c = M2(in[4]) - M1(in[12]), e = M1(in[4]) + M2(in[12]); q[0] = a + e; q[1] = b + c; q[2] = b - c; q[3] = a - e; }
    for (int i = 0; i < 4; i++, d += st) { q = t + i; int dc = q[0] + 4, a = dc + q[8], b = dc - q[8], c = M2(q[4]) - M1(q[12]), e = M1(q[4]) + M2(q[12]);
        d[0] = (u8)clip8(d[0] + ((a + e) >> 3)); d[1] = (u8)clip8(d[1] + ((b + c) >> 3)); d[2] = (u8)clip8(d[2] + ((b - c) >> 3)); d[3] = (u8)clip8(d[3] + ((a - e) >> 3)); }
}

/* ---- VP8: prediction ---- */
#define A2(a, b) (((a) + (b) + 1) >> 1)
#define A3(a, b, c) (((a) + 2 * (b) + (c) + 2) >> 2)
enum { DC, TM, VE, HE, RD, VR, LD, VL, HD, HU };
static void pred4(u8 *d, int st, int mode, const u8 *e) {   /* e: the 13 pixels round the block, from the bottom left up and then right */
    const u8 *T = e + 5; int I = e[3], J = e[2], K = e[1], L = e[0], X = e[4], A = T[0], B = T[1], C = T[2], D = T[3], E = T[4], F = T[5], G = T[6], H = T[7];
#define P(x, y) d[(y) * st + (x)]
#define S(x, y, v) P(x, y) = (u8)(v)
    switch (mode) {
    case DC: { int s = (A + B + C + D + I + J + K + L + 4) >> 3; for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) S(x, y, s); break; }
    case TM: for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) S(x, y, clip8(e[3 - y] + T[x] - X)); break;
    case VE: for (int x = 0; x < 4; x++) { int v = A3(T[x - 1], T[x], T[x + 1]); for (int y = 0; y < 4; y++) S(x, y, v); } break;
    case HE: for (int y = 0; y < 4; y++) { int v = A3(e[4 - y], e[3 - y], y < 3 ? e[2 - y] : L); for (int x = 0; x < 4; x++) S(x, y, v); } break;
    case LD: for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { int i = x + y; S(x, y, A3(T[i], T[i + 1], i < 6 ? T[i + 2] : H)); } break;
    case RD: for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { int i = 4 + x - y; S(x, y, A3(e[i - 1], e[i], e[i + 1])); } break;
    case VR:
        P(0, 0) = P(1, 2) = (u8)A2(X, A); P(1, 0) = P(2, 2) = (u8)A2(A, B); P(2, 0) = P(3, 2) = (u8)A2(B, C); S(3, 0, A2(C, D));
        S(0, 3, A3(K, J, I)); S(0, 2, A3(J, I, X)); P(0, 1) = P(1, 3) = (u8)A3(I, X, A); P(1, 1) = P(2, 3) = (u8)A3(X, A, B); P(2, 1) = P(3, 3) = (u8)A3(A, B, C); S(3, 1, A3(B, C, D)); break;
    case VL:
        S(0, 0, A2(A, B)); P(1, 0) = P(0, 2) = (u8)A2(B, C); P(2, 0) = P(1, 2) = (u8)A2(C, D); P(3, 0) = P(2, 2) = (u8)A2(D, E);
        S(0, 1, A3(A, B, C)); P(1, 1) = P(0, 3) = (u8)A3(B, C, D); P(2, 1) = P(1, 3) = (u8)A3(C, D, E); P(3, 1) = P(2, 3) = (u8)A3(D, E, F); S(3, 2, A3(E, F, G)); S(3, 3, A3(F, G, H)); break;
    case HU:
        S(0, 0, A2(I, J)); P(2, 0) = P(0, 1) = (u8)A2(J, K); P(2, 1) = P(0, 2) = (u8)A2(K, L); S(1, 0, A3(I, J, K)); P(3, 0) = P(1, 1) = (u8)A3(J, K, L); P(3, 1) = P(1, 2) = (u8)A3(K, L, L);
        P(3, 2) = P(2, 2) = P(0, 3) = P(1, 3) = P(2, 3) = P(3, 3) = (u8)L; break;
    default:
        P(0, 0) = P(2, 1) = (u8)A2(I, X); P(0, 1) = P(2, 2) = (u8)A2(J, I); P(0, 2) = P(2, 3) = (u8)A2(K, J); S(0, 3, A2(L, K));
        S(3, 0, A3(A, B, C)); S(2, 0, A3(X, A, B)); P(1, 0) = P(3, 1) = (u8)A3(I, X, A); P(1, 1) = P(3, 2) = (u8)A3(J, I, X); P(1, 2) = P(3, 3) = (u8)A3(K, J, I); S(1, 3, A3(L, K, J));
    }
}
static void pred(u8 *d, int st, int n, int mode, int mx, int my) {   /* a whole block of n by n: 16 for luma, 8 for chroma */
    const u8 *top = d - st; int sh = n == 16 ? 4 : 3, X = !my ? 127 : !mx ? 129 : top[-1];
    if (mode == DC) {
        int s = 0, v = 128; if (my) for (int i = 0; i < n; i++) s += top[i];
        if (mx) for (int i = 0; i < n; i++) s += d[i * st - 1];
        if (mx && my) v = (s + n) >> (sh + 1); else if (mx || my) v = (s + n / 2) >> sh;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) d[y * st + x] = (u8)v;
        return;
    }
    for (int y = 0; y < n; y++) { int l = mx ? d[y * st - 1] : 129; for (int x = 0; x < n; x++) { int t = my ? top[x] : 127; d[y * st + x] = (u8)(mode == TM ? clip8(l + t - X) : mode == VE ? t : l); } }
}

/* ---- VP8: the loop filter ---- */
static int c127(int v) { return v < -128 ? -128 : v > 127 ? 127 : v; }
static int c15(int v) { return v < -16 ? -16 : v > 15 ? 15 : v; }
static void edge(u8 *p, int s, int along, int n, int lim, int in, int hev, int kind) {   /* s: the step across it. kind 0 simple, 1 inside a macroblock, 2 between two */
    for (lim = 2 * lim + 1; n--; p += along) {
        int p3, p2, p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s], q2, q3;
        if (4 * iabs(p0 - q0) + iabs(p1 - q1) > lim) continue;
        int sharp = 1;
        if (kind) {
            p3 = p[-4 * s]; p2 = p[-3 * s]; q2 = p[2 * s]; q3 = p[3 * s];
            if (iabs(p3 - p2) > in || iabs(p2 - p1) > in || iabs(p1 - p0) > in || iabs(q3 - q2) > in || iabs(q2 - q1) > in || iabs(q1 - q0) > in) continue;
            sharp = iabs(p1 - p0) > hev || iabs(q1 - q0) > hev;
        }
        if (sharp) { int a = 3 * (q0 - p0) + c127(p1 - q1), a1 = c15((a + 4) >> 3), a2 = c15((a + 3) >> 3); p[-s] = (u8)clip8(p0 + a2); p[0] = (u8)clip8(q0 - a1); }
        else if (kind == 1) { int a = 3 * (q0 - p0), a1 = c15((a + 4) >> 3), a2 = c15((a + 3) >> 3), a3 = (a1 + 1) >> 1; p[-2 * s] = (u8)clip8(p1 + a3); p[-s] = (u8)clip8(p0 + a2); p[0] = (u8)clip8(q0 - a1); p[s] = (u8)clip8(q1 - a3); }
        else { int a = c127(3 * (q0 - p0) + c127(p1 - q1)), a1 = (27 * a + 63) >> 7, a2 = (18 * a + 63) >> 7, a3 = (9 * a + 63) >> 7;
            p[-3 * s] = (u8)clip8(p[-3 * s] + a3); p[-2 * s] = (u8)clip8(p1 + a2); p[-s] = (u8)clip8(p0 + a1); p[0] = (u8)clip8(q0 - a1); p[s] = (u8)clip8(q1 - a2); p[2 * s] = (u8)clip8(p[2 * s] - a3); }
    }
}

struct mb { u8 limit, in, hev, inner, l[9], up[9]; };   /* its filter; which of its edge blocks had anything in them: 4 luma, 2 and 2 chroma, the DCs */
static int vp8(const u8 *d, unsigned n, unsigned by, u8 **px, unsigned *pw, unsigned *ph) {
    if (n < 10 || d[0] & 1 || d[3] != 0x9d || d[4] != 1 || d[5] != 0x2a) return -2;
    unsigned w = (d[6] | (unsigned)d[7] << 8) & 0x3fff, h = (d[8] | (unsigned)d[9] << 8) & 0x3fff, first = (d[0] | (unsigned)d[1] << 8 | (unsigned)d[2] << 16) >> 5;
    if (!w || !h || w * h > WEBP_MOST || first > n - 10) return -2;
    const u8 *end = d + n, *p = d + 10 + first; struct bd b, part[8]; bd_open(&b, d + 10, p);
    u8 coef[1056], segp[3] = { 255, 255, 255 }; signed char sq[4] = { 0 }, sf[4] = { 0 }; int rd[4] = { 0 }, md[4] = { 0 };
    for (int i = 0; i < 1056; i++) coef[i] = VP8_COEF[i];
    lit(&b, 2);   /* colour space, clamping: both are the same to a decoder that clamps */
    int seg = lit(&b, 1), map = 0, absolute = 0;
    if (seg) {
        map = lit(&b, 1);
        if (lit(&b, 1)) { absolute = lit(&b, 1); for (int i = 0; i < 4; i++) sq[i] = (signed char)opt(&b, 7); for (int i = 0; i < 4; i++) sf[i] = (signed char)opt(&b, 6); }
        if (map) for (int i = 0; i < 3; i++) segp[i] = (u8)(lit(&b, 1) ? lit(&b, 8) : 255);
    }
    int simple = lit(&b, 1), level = lit(&b, 6), sharp = lit(&b, 3), delta = lit(&b, 1);
    if (delta && lit(&b, 1)) { for (int i = 0; i < 4; i++) if (lit(&b, 1)) rd[i] = slit(&b, 6); for (int i = 0; i < 4; i++) if (lit(&b, 1)) md[i] = slit(&b, 6); }
    int parts = 1 << lit(&b, 2);
    if ((unsigned)(end - p) < 3u * (unsigned)(parts - 1)) return -3;
    const u8 *sz = p; p += 3 * (parts - 1);
    for (int i = 0; i < parts; i++) { unsigned left = (unsigned)(end - p), len = i < parts - 1 ? (unsigned)sz[3 * i] | (unsigned)sz[3 * i + 1] << 8 | (unsigned)sz[3 * i + 2] << 16 : left; if (len > left) len = left; bd_open(&part[i], p, p + len); p += len; }
    int q = lit(&b, 7), qd[5]; for (int i = 0; i < 5; i++) qd[i] = opt(&b, 4);
    int dq[4][3][2];   /* [segment][luma, DCs, chroma][DC, AC] */
#define QI(v, most) ((v) < 0 ? 0 : (v) > (most) ? (most) : (v))
    for (int i = 0; i < 4; i++) { int k = seg ? absolute ? sq[i] : q + sq[i] : q;
        dq[i][0][0] = VP8_DC[QI(k + qd[0], 127)]; dq[i][0][1] = VP8_AC[QI(k, 127)]; dq[i][1][0] = VP8_DC[QI(k + qd[1], 127)] * 2; dq[i][1][1] = VP8_AC[QI(k + qd[2], 127)] * 101581 >> 16; if (dq[i][1][1] < 8) dq[i][1][1] = 8;
        dq[i][2][0] = VP8_DC[QI(k + qd[3], 117)]; dq[i][2][1] = VP8_AC[QI(k + qd[4], 127)]; }
    lit(&b, 1);
    for (int i = 0; i < 1056; i++) if (rb(&b, VP8_UPD[i])) coef[i] = (u8)lit(&b, 8);
    int skips = lit(&b, 1), skipp = skips ? lit(&b, 8) : 0;

    unsigned mw = (w + 15) / 16, mh = (h + 15) / 16; int ys = (int)mw * 16 + 8, cs = (int)mw * 8 + 8;
    unsigned long ysz = (unsigned long)ys * (mh * 16 + 1), csz = (unsigned long)cs * (mh * 8 + 1), all = ysz + 2 * csz + (unsigned long)mw * mh * sizeof(struct mb) + mw * 4 + 8;
    u8 *mem = kmalloc((unsigned)all); if (!mem) return -1;
    zero(mem, all);
    u8 *Y = mem + ys + 4, *C[2] = { mem + ysz + cs + 4, mem + ysz + csz + cs + 4 }; struct mb *mbs = (struct mb *)(mem + ysz + 2 * csz); u8 *tm = (u8 *)(mbs + mw * mh);   /* struct mb is bytes only, so any place will do */
    for (unsigned my = 0; my < mh; my++) {
        u8 lm[4] = { 0 }; struct bd *tb = &part[my & (unsigned)(parts - 1)];
        for (unsigned mx = 0; mx < mw; mx++) {
            struct mb *m = &mbs[my * mw + mx]; int s = map ? rb(&b, segp[0]) ? 2 + rb(&b, segp[2]) : rb(&b, segp[1]) : 0;
            int skip = skips ? rb(&b, skipp) : 0, i4 = !rb(&b, 145), ym = 0; u8 modes[16], *t = tm + mx * 4;
            if (!i4) { ym = rb(&b, 156) ? rb(&b, 128) ? TM : HE : rb(&b, 163) ? VE : DC; for (int i = 0; i < 4; i++) t[i] = lm[i] = (u8)ym; }
            else for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
                static const signed char TREE[18] = { -DC, 1, -TM, 2, -VE, 3, 4, 6, -HE, 5, -RD, -VR, -LD, 7, -VL, 8, -HD, -HU };
                const u8 *pr = VP8_BMODE + (t[x] * 10 + lm[y]) * 9; int i = TREE[rb(&b, pr[0])]; while (i > 0) i = TREE[2 * i + rb(&b, pr[i])];
                modes[y * 4 + x] = t[x] = lm[y] = (u8)-i;
            }
            int uvm = !rb(&b, 142) ? DC : !rb(&b, 114) ? VE : rb(&b, 183) ? TM : HE;
            /* what is in it */
            short co[384]; zero(co, sizeof co); int any = 0; u8 L[9], T[9];
            for (int i = 0; i < 9; i++) { L[i] = mx ? m[-1].l[i] : 0; T[i] = my ? m[-(int)mw].up[i] : 0; }
            if (skip) { for (int i = 0; i < 8; i++) L[i] = T[i] = 0; if (!i4) L[8] = T[8] = 0; }
            else {
                int from = 0, type = 3;
                if (!i4) { short dc[16]; zero(dc, sizeof dc); int k = coefs(tb, coef + 264, L[8] + T[8], dq[s][1], 0, dc); L[8] = T[8] = k > 0; walsh(dc, co); from = 1; type = 0; }
                for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { short *o = co + (y * 4 + x) * 16; int k = coefs(tb, coef + type * 264, L[y] + T[x], dq[s][0], from, o); L[y] = T[x] = k > from; any |= k > 1 || o[0]; }
                for (int c = 0; c < 2; c++) for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) { short *o = co + 256 + (c * 4 + y * 2 + x) * 16; u8 *l = &L[4 + c * 2 + y], *u = &T[4 + c * 2 + x]; int k = coefs(tb, coef + 2 * 264, *l + *u, dq[s][2], 0, o); *l = *u = k > 0; any |= k > 1 || o[0]; }
            }
            for (int i = 0; i < 9; i++) { m->l[i] = L[i]; m->up[i] = T[i]; }
            /* the pixels */
            u8 *y0 = Y + (my * (unsigned)ys + mx) * 16;
            if (!i4) { pred(y0, ys, 16, ym, (int)mx, (int)my); for (int i = 0; i < 16; i++) idct(co + i * 16, y0 + (i >> 2) * 4 * ys + (i & 3) * 4, ys); }
            else {
                u8 tr[4]; for (int i = 0; i < 4; i++) tr[i] = !my ? 127 : mx + 1 < mw ? y0[16 + i - ys] : y0[15 - ys];   /* above and to the right: the same four for every row of it */
                for (int i = 0; i < 16; i++) {
                    int bx = i & 3, by = i >> 2; u8 *q4 = y0 + by * 4 * ys + bx * 4, e[13];
                    for (int j = 0; j < 4; j++) { e[3 - j] = mx || bx ? q4[j * ys - 1] : 129; e[5 + j] = my || by ? q4[j - ys] : 127; e[9 + j] = bx == 3 ? tr[j] : my || by ? q4[4 + j - ys] : 127; }
                    e[4] = !my && !by ? 127 : !mx && !bx ? 129 : q4[-ys - 1];
                    pred4(q4, ys, modes[i], e); idct(co + i * 16, q4, ys);
                }
            }
            for (int c = 0; c < 2; c++) { u8 *c0 = C[c] + (my * (unsigned)cs + mx) * 8; pred(c0, cs, 8, uvm, (int)mx, (int)my); for (int i = 0; i < 4; i++) idct(co + 256 + (c * 4 + i) * 16, c0 + (i >> 1) * 4 * cs + (i & 1) * 4, cs); }
            /* how hard it is filtered */
            int lv = seg ? absolute ? sf[s] : level + sf[s] : level; if (delta) lv += rd[0] + (i4 ? md[0] : 0);
            lv = lv < 0 ? 0 : lv > 63 ? 63 : lv;
            if (lv && level) { int il = lv; if (sharp) { il >>= sharp > 4 ? 2 : 1; if (il > 9 - sharp) il = 9 - sharp; } if (il < 1) il = 1; m->in = (u8)il; m->limit = (u8)(2 * lv + il); m->hev = lv >= 40 ? 2 : lv >= 15; m->inner = (u8)(i4 || any); }
        }
    }
    for (unsigned my = 0; my < mh; my++) for (unsigned mx = 0; mx < mw; mx++) {   /* prediction used the pixels as they were, so this is after all of it */
        struct mb *m = &mbs[my * mw + mx]; if (!m->limit) continue;
        u8 *y0 = Y + (my * (unsigned)ys + mx) * 16; int k = simple ? 0 : 1, lim = m->limit;
        if (mx) edge(y0, 1, ys, 16, lim + 4, m->in, m->hev, k * 2);
        for (int i = 4; i < 16 && m->inner; i += 4) edge(y0 + i, 1, ys, 16, lim, m->in, m->hev, k);
        if (!simple) for (int c = 0; c < 2; c++) { u8 *c0 = C[c] + (my * (unsigned)cs + mx) * 8; if (mx) edge(c0, 1, cs, 8, lim + 4, m->in, m->hev, 2); if (m->inner) edge(c0 + 4, 1, cs, 8, lim, m->in, m->hev, 1); }
        if (my) edge(y0, ys, 1, 16, lim + 4, m->in, m->hev, k * 2);
        for (int i = 4; i < 16 && m->inner; i += 4) edge(y0 + i * ys, ys, 1, 16, lim, m->in, m->hev, k);
        if (!simple) for (int c = 0; c < 2; c++) { u8 *c0 = C[c] + (my * (unsigned)cs + mx) * 8; if (my) edge(c0, cs, 1, 8, lim + 4, m->in, m->hev, 2); if (m->inner) edge(c0 + 4 * cs, cs, 1, 8, lim, m->in, m->hev, 1); }
    }
    unsigned ow = w / by, oh = h / by, all4 = by * by; u8 *o = ow && oh ? kmalloc(ow * oh * 4) : 0; if (!o) { kfree(mem); return -1; }
    *px = o; *pw = ow; *ph = oh;
    int cw = (int)(w + 1) / 2, ch = (int)(h + 1) / 2;
    for (unsigned oy = 0; oy < oh; oy++) for (unsigned ox = 0; ox < ow; ox++, o += 4) {
      unsigned sum[3] = { 0 };
      for (int y = (int)(oy * by); y < (int)(oy * by + by); y++) for (int x = (int)(ox * by); x < (int)(ox * by + by); x++) {   /* chroma at 9, 3, 3 and 1 sixteenths of the four nearest */
        int cx = x >> 1, cy = y >> 1, nx = cx + (x & 1 ? 1 : -1), ny = cy + (y & 1 ? 1 : -1), uv[2]; if (nx < 0) nx = 0; if (nx >= cw) nx = cw - 1; if (ny < 0) ny = 0; if (ny >= ch) ny = ch - 1;
        for (int c = 0; c < 2; c++) { const u8 *r = C[c] + cy * cs, *r2 = C[c] + ny * cs; uv[c] = (9 * r[cx] + 3 * r[nx] + 3 * r2[cx] + r2[nx] + 8) >> 4; }
        int l = Y[y * ys + x] * 19077 >> 8, R = l + (uv[1] * 26149 >> 8) - 14234, G = l - (uv[0] * 6419 >> 8) - (uv[1] * 13320 >> 8) + 8708, B = l + (uv[0] * 33050 >> 8) - 17685;
        sum[0] += (unsigned)clip8(R >> 6); sum[1] += (unsigned)clip8(G >> 6); sum[2] += (unsigned)clip8(B >> 6);
      }
      for (int c = 0; c < 3; c++) o[c] = (u8)(sum[c] / all4);
      o[3] = 255;
    }
    kfree(mem); return 0;
}

/* ---- VP8L ---- */
struct blk { struct blk *next; };
struct br { const u8 *p, *e; u64 v; int bits; struct blk *mem; int bad; };   /* the bits, lowest first; everything it took from the heap, given back at once */
struct code { unsigned short count[16]; unsigned short *sym; int only; };   /* only: the one symbol of a code with one, which takes no bits; else -1 */
static void *take(struct br *b, unsigned long n) {
    if (n > 64ul << 20) { b->bad = 1; return 0; }
    struct blk *k = kmalloc((unsigned)(n + 16)); if (!k) { b->bad = 1; return 0; }
    k->next = b->mem; b->mem = k; return (u8 *)k + 16;
}
static void give(struct br *b) { while (b->mem) { struct blk *k = b->mem; b->mem = k->next; kfree(k); } }
static void fill(struct br *b) { while (b->bits <= 48) { if (b->p < b->e) b->v |= (u64)*b->p++ << b->bits; else if (b->p++ > b->e + 16) { b->bad = 1; b->p = b->e + 17; } b->bits += 8; } }
static unsigned bitsn(struct br *b, int n) { if (b->bits < n) fill(b); unsigned v = (unsigned)(b->v & ((1ull << n) - 1)); b->v >>= n; b->bits -= n; return v; }
static int sym(struct br *b, const struct code *c) {
    if (c->only >= 0) return c->only;
    if (b->bits < 16) fill(b);
    int code = 0, first = 0, at = 0;
    for (int l = 1; l < 16; l++) { code |= (int)(b->v & 1); b->v >>= 1; b->bits--; int n = c->count[l]; if (code - n < first) return c->sym[at + code - first]; at += n; first = (first + n) << 1; code <<= 1; }
    b->bad = 1; return 0;
}
static int build(struct br *b, struct code *c, const u8 *len, int n) {
    int used = 0, last = 0; for (int i = 0; i < 16; i++) c->count[i] = 0;
    for (int i = 0; i < n; i++) if (len[i]) { c->count[len[i]]++; used++; last = i; }
    c->only = used == 1 ? last : -1; c->sym = 0; if (!used) c->only = 0;
    if (used < 2) return 1;
    int left = 1; for (int l = 1; l < 16; l++) { left = left * 2 - c->count[l]; if (left < 0) return 0; }
    if (left) return 0;
    if (!(c->sym = take(b, (unsigned)used * 2))) return 0;
    int at[16] = { 0 }; for (int l = 1; l < 15; l++) at[l + 1] = at[l] + c->count[l];
    for (int i = 0; i < n; i++) if (len[i]) c->sym[at[len[i]]++] = (unsigned short)i;
    return 1;
}
static int read_code(struct br *b, struct code *c, int n, u8 *len) {
    for (int i = 0; i < n; i++) len[i] = 0;
    if (bitsn(b, 1)) {   /* one or two symbols, said outright */
        int two = (int)bitsn(b, 1), wide = (int)bitsn(b, 1), a = (int)bitsn(b, wide ? 8 : 1); if (a < n) len[a] = 1; else return 0;
        if (two) { a = (int)bitsn(b, 8); if (a < n) len[a] = 1; else return 0; }
        return build(b, c, len, n);
    }
    static const u8 ORDER[19] = { 17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 }; u8 cl[19] = { 0 }; struct code k;
    for (int i = 0, m = (int)bitsn(b, 4) + 4; i < m; i++) cl[ORDER[i]] = (u8)bitsn(b, 3);
    if (!build(b, &k, cl, 19)) return 0;
    int most = n; if (bitsn(b, 1)) { int nb = 2 + 2 * (int)bitsn(b, 3); most = 2 + (int)bitsn(b, nb); if (most > n) return 0; }
    u8 prev = 8;
    for (int i = 0; i < n && most-- > 0 && !b->bad; ) {
        int s = sym(b, &k); if (s < 16) { len[i++] = (u8)s; if (s) prev = (u8)s; continue; }
        int rep = s == 16 ? 3 + (int)bitsn(b, 2) : s == 17 ? 3 + (int)bitsn(b, 3) : 11 + (int)bitsn(b, 7); if (i + rep > n) return 0;
        while (rep--) len[i++] = s == 16 ? prev : 0;
    }
    return !b->bad && build(b, c, len, n);
}
static unsigned span(struct br *b, int s) { if (s < 4) return (unsigned)s + 1; int x = (s - 2) >> 1; return ((2u + (s & 1)) << x) + bitsn(b, x) + 1; }
#define SUB(v, bits) (((v) + (1u << (bits)) - 1) >> (bits))
static unsigned *pixels(struct br *b, unsigned w, unsigned h, int top) {   /* a coded image: the picture itself (top) or one of those that steer it */
    int cb = bitsn(b, 1) ? (int)bitsn(b, 4) : 0; if (cb > 11) return 0;
    unsigned *meta = 0, groups = 1, mw = 0; int mb = 0;
    if (top && bitsn(b, 1)) { mb = (int)bitsn(b, 3) + 2; mw = SUB(w, mb); unsigned mh = SUB(h, mb); if (!(meta = pixels(b, mw, mh, 0))) return 0; for (unsigned i = 0; i < mw * mh; i++) { meta[i] = meta[i] >> 8 & 0xffff; if (meta[i] >= groups) groups = meta[i] + 1; } }
    int green = 280 + (cb ? 1 << cb : 0); struct code *g = take(b, (unsigned long)groups * 5 * sizeof *g); u8 *len = take(b, 2400); unsigned *cache = cb ? take(b, 4ul << cb) : 0, *o = take(b, (unsigned long)w * h * 4);
    if (!g || !len || (cb && !cache) || !o) return 0;
    if (cb) zero(cache, 4ul << cb);
    for (unsigned i = 0; i < groups; i++) for (int j = 0; j < 5; j++) if (!read_code(b, &g[i * 5 + (unsigned)j], j == 0 ? green : j == 4 ? 40 : 256, len)) return 0;
    unsigned n = w * h, i = 0, x = 0, y = 0;
#define KEEP(v) do { if (cb) cache[(0x1e35a7bdu * (v)) >> (32 - cb)] = (v); } while (0)
    while (i < n && !b->bad) {
        const struct code *c = meta ? g + meta[(y >> mb) * mw + (x >> mb)] * 5 : g; int s = sym(b, c);
        if (s >= 256 && s < 280) {
            unsigned run = span(b, s - 256), dist = span(b, sym(b, c + 4)); if (b->bad) break;
            if (dist > 120) dist -= 120; else { int k = VP8L_NEAR[dist - 1], at = (k >> 4) * (int)w + 8 - (k & 15); dist = at < 1 ? 1 : (unsigned)at; }
            if (dist > i || run > n - i) return 0;
            for (; run--; i++) { o[i] = o[i - dist]; KEEP(o[i]); if (++x == w) { x = 0; y++; } }
            continue;
        }
        unsigned v; if (s < 256) { unsigned r = (unsigned)sym(b, c + 1), bl = (unsigned)sym(b, c + 2); v = (unsigned)sym(b, c + 3) << 24 | r << 16 | (unsigned)s << 8 | bl; } else v = cache[s - 280];
        KEEP(v); o[i++] = v; if (++x == w) { x = 0; y++; }
    }
    return b->bad ? 0 : o;
}
static unsigned addp(unsigned a, unsigned b) { return (((a & 0xff00ff00u) + (b & 0xff00ff00u)) & 0xff00ff00u) | (((a & 0xff00ffu) + (b & 0xff00ffu)) & 0xff00ffu); }
static unsigned avg(unsigned a, unsigned b) { return (((a ^ b) & 0xfefefefeu) >> 1) + (a & b); }
static int ch(unsigned v, int s) { return (int)(v >> s & 255); }
static unsigned guess(int mode, unsigned L, unsigned T, unsigned TR, unsigned TL) {
    unsigned v = 0;
    switch (mode) {
    case 1: return L; case 2: return T; case 3: return TR; case 4: return TL; case 5: return avg(avg(L, TR), T); case 6: return avg(L, TL); case 7: return avg(L, T); case 8: return avg(TL, T); case 9: return avg(T, TR);
    case 10: return avg(avg(L, TL), avg(T, TR));
    case 11: { int a = 0, b = 0; for (int s = 0; s < 32; s += 8) { a += iabs(ch(T, s) - ch(TL, s)); b += iabs(ch(L, s) - ch(TL, s)); } return a < b ? L : T; }
    case 12: for (int s = 0; s < 32; s += 8) v |= (unsigned)clip8(ch(L, s) + ch(T, s) - ch(TL, s)) << s; return v;
    case 13: { unsigned m = avg(L, T); for (int s = 0; s < 32; s += 8) v |= (unsigned)clip8(ch(m, s) + (ch(m, s) - ch(TL, s)) / 2) << s; return v; }
    default: return 0xff000000u;
    }
}
static unsigned *vp8l(struct br *b, unsigned w, unsigned h) {   /* a stream after its header: transforms, the picture, the transforms undone */
    struct { int type, bits; unsigned *d, w, n; } t[4]; int nt = 0, seen = 0;
    while (bitsn(b, 1)) {
        int type = (int)bitsn(b, 2); if (seen >> type & 1) return 0;
        seen |= 1 << type; t[nt].type = type; t[nt].bits = 0; t[nt].d = 0; t[nt].w = w; t[nt].n = 0;
        if (type < 2) { int k = t[nt].bits = (int)bitsn(b, 3) + 2; if (!(t[nt].d = pixels(b, SUB(w, k), SUB(h, k), 0))) return 0; }
        else if (type == 3) { unsigned n = t[nt].n = bitsn(b, 8) + 1; int k = t[nt].bits = n <= 2 ? 3 : n <= 4 ? 2 : n <= 16 ? 1 : 0; unsigned *q = pixels(b, n, 1, 0); if (!q) return 0; for (unsigned i = 1; i < n; i++) q[i] = addp(q[i], q[i - 1]); t[nt].d = q; w = SUB(w, k); }
        nt++;
    }
    unsigned *o = pixels(b, w, h, 1); if (!o) return 0;
    while (nt--) {
        int k = t[nt].bits; unsigned *d = t[nt].d, tw = t[nt].w, sw = SUB(tw, k);
        if (t[nt].type == 3) {
            unsigned *n = k ? take(b, (unsigned long)tw * h * 4) : o, pw = SUB(tw, k); if (!n) return 0;
            for (unsigned y = h; y-- > 0; ) for (unsigned x = tw; x-- > 0; ) { unsigned g = o[y * pw + (x >> k)] >> 8 & 255, i = g >> ((x & ((1u << k) - 1)) * (8u >> k)) & ((1u << (8 >> k)) - 1); n[y * tw + x] = i < t[nt].n ? d[i] : 0; }
            o = n; continue;
        }
        for (unsigned y = 0, i = 0; y < h; y++) for (unsigned x = 0; x < tw; x++, i++) {
            unsigned v = o[i];
            if (t[nt].type == 0) o[i] = addp(v, !y ? x ? o[i - 1] : 0xff000000u : !x ? o[i - tw] : guess((int)(d[(y >> k) * sw + (x >> k)] >> 8 & 15), o[i - 1], o[i - tw], o[i - tw + 1], o[i - tw - 1]));
            else if (t[nt].type == 1) { unsigned c = d[(y >> k) * sw + (x >> k)]; int g = (signed char)(v >> 8), r = ch(v, 16), bl = ch(v, 0);
                r = (r + ((signed char)c * g >> 5)) & 255; bl = (bl + ((signed char)(c >> 8) * g >> 5) + ((signed char)(c >> 16) * (signed char)r >> 5)) & 255; o[i] = (v & 0xff00ff00u) | (unsigned)r << 16 | (unsigned)bl; }
            else { unsigned g = v >> 8 & 255; o[i] = (v & 0xff00ff00u) | (((v & 0xff00ffu) + (g << 16 | g)) & 0xff00ffu); }
        }
    }
    return o;
}
static void alpha(const u8 *d, unsigned n, u8 *px, unsigned w, unsigned h) {   /* a lossy picture's alpha plane: coded on its own; one that is damaged leaves it solid */
    if (n < 2) return;
    int how = d[0] & 3, f = d[0] >> 2 & 3; struct br b = { d + 1, d + n, 0, 0, 0, 0 }; unsigned *a = 0;
    if (how == 1 ? !(a = vp8l(&b, w, h)) : how || n - 1 < w * h) { give(&b); return; }
    for (unsigned y = 0, i = 0; y < h; y++) for (unsigned x = 0; x < w; x++, i++) {
        int v = a ? (int)(a[i] >> 8 & 255) : d[1 + i], l = x ? px[i * 4 - 1] : 0, t = y ? px[(i - w) * 4 + 3] : 0, p = 0;
        if (f == 1 || (f && !y)) p = x ? l : t; else if (f == 2 || (f && !x)) p = t; else if (f) p = clip8(l + t - px[(i - w) * 4 - 1]);
        px[i * 4 + 3] = (u8)(v + p);
    }
    give(&b);
}

/* ---- the file ---- */
static unsigned le(const u8 *p, int n) { unsigned v = 0; while (n--) v = v << 8 | p[n]; return v; }
struct file { const u8 *img, *al; unsigned n, an; int lossless; };
static int find(const u8 *d, unsigned n, struct file *f) {
    f->img = f->al = 0; f->an = 0;
    if (n < 20 || le(d, 4) != 0x46464952u || le(d + 8, 4) != 0x50424557u) return 0;   /* RIFF, WEBP */
    for (unsigned i = 12; i + 8 <= n; ) {
        unsigned id = le(d + i, 4), len = le(d + i + 4, 4), left = n - i - 8; i += 8;
        if (id == 0x464d4e41u) { i += 16; continue; }   /* ANMF: an animation's first frame stands for it */
        if (len > left) len = left;
        if (id == 0x48504c41u) { f->al = d + i; f->an = len; }
        if (id == 0x20385056u || id == 0x4c385056u) { f->img = d + i; f->n = len; f->lossless = id == 0x4c385056u; return 1; }
        if (len >= left) return 0;
        i += len + (len & 1);
    }
    return 0;
}
int webp_size(const unsigned char *d, unsigned n, unsigned *w, unsigned *h) {
    struct file f; if (!find(d, n, &f)) return 0;
    if (f.lossless) { if (f.n < 5 || f.img[0] != 0x2f) return 0; unsigned v = le(f.img + 1, 4); if (v >> 29) return 0; *w = (v & 0x3fff) + 1; *h = (v >> 14 & 0x3fff) + 1; }
    else { if (f.n < 10) return 0; *w = le(f.img + 6, 2) & 0x3fff; *h = le(f.img + 8, 2) & 0x3fff; }
    return *w && *h && *w * *h <= WEBP_MOST;
}
int webp_decode(const unsigned char *d, unsigned n, unsigned char **px, unsigned *w, unsigned *h) { return webp_decode_by(d, n, 1, px, w, h); }
int webp_decode_by(const unsigned char *d, unsigned n, unsigned by, unsigned char **px, unsigned *w, unsigned *h) {
    struct file f; *px = 0; if (!webp_size(d, n, w, h) || !find(d, n, &f)) return -2;
    if (!f.lossless) { int r = vp8(f.img, f.n, f.al || !by ? 1 : by, px, w, h); if (!r && f.al) alpha(f.al, f.an, *px, *w, *h); return r; }
    struct br b = { f.img + 5, f.img + f.n, 0, 0, 0, 0 }; unsigned *o = vp8l(&b, *w, *h), m = *w * *h; u8 *q = o ? kmalloc(m * 4) : 0; int solid = !(f.img[4] >> 4 & 1);
    for (unsigned i = 0; q && i < m; i++) { q[i * 4] = (u8)(o[i] >> 16); q[i * 4 + 1] = (u8)(o[i] >> 8); q[i * 4 + 2] = (u8)o[i]; q[i * 4 + 3] = solid ? 255 : (u8)(o[i] >> 24); }
    give(&b); *px = q; return q ? 0 : o ? -1 : -3;
}
