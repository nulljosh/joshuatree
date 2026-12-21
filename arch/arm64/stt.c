/* Speech to text on the Pi, no network (28.1.0). Moonshine's shape (Useful Sensors, MIT): three convolutions turn the sound
   itself, with no spectrogram, into about 41 vectors a second; an encoder lets each of them look at all the others; a decoder
   then writes the words a token at a time, looking at what it has written and at the sound.

   Every matrix here is the same sum (mat): a row of weights times a run of numbers, for many places in the sound at once. The
   file (tools/llm/stt.py) keeps the convolutions' weights turned round so that they are that sum too. The weights are 16-bit
   floats on the card and 32-bit ones in memory, opened out once over the file itself: 27 million of them, 108 MB.
   Sound is short and the model small, so there is no need for llm.c's whole numbers. As there, the rows are shared between the
   cores (smp_for), and between two pieces of work the desktop gets its turn (llm_rest). */
#include "stt.h"
#include "llm.h"
#include "fmath.h"

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef unsigned long u64;
#define ALIGN 64
#define AT_ONCE 256                     /* heads' looks in one piece of work */
static struct { int dim, hidden, enc, dec, heads, hd, vocab, ntok, seq, rot; double ln_theta; float eps; int end, start; } c;
static struct half { const float *n1, *q, *k, *v, *o, *n2, *f1, *b1, *f2, *b2, *nx, *xq, *xk, *xv, *xo; } *E, *D;
static const float *c1, *gw, *gb, *c2, *b2, *c3, *b3, *e_last, *emb, *d_last;
static const u32 *tok_at; static const u8 *tok_b;
static float *snd, *s1, *s2, *x, *a, *q, *k, *v, *h, *att, *xk, *xv, *kc, *vc, *logits, *rc, *rs;
static int most1, most2, most3, ready; static char name[64];

const char *stt_name(void) { return ready ? name : ""; }

/* ---- the sums ---- */
struct job { float *o; const float *w, *b, *in; int all, rows, n, step, count, from; };   /* all: how many numbers are written for each place */
static void dot4(float *o, const float *w, const float *p, int n) {   /* four rows of weights against one run of numbers, which is then read once */
    f4 s0 = {0}, s1_ = {0}, s2_ = {0}, s3 = {0}, t0 = {0}, t1 = {0}, t2 = {0}, t3 = {0}; int i = 0;
    const float *w1 = w + n, *w2 = w1 + n, *w3 = w2 + n;
#define F(m) (*(const f4 *)(m))
    for (; i + 8 <= n; i += 8) {
        f4 u = F(p + i), y = F(p + i + 4);
        s0 += F(w + i) * u; s1_ += F(w1 + i) * u; s2_ += F(w2 + i) * u; s3 += F(w3 + i) * u;
        t0 += F(w + i + 4) * y; t1 += F(w1 + i + 4) * y; t2 += F(w2 + i + 4) * y; t3 += F(w3 + i + 4) * y;
    }
#undef F
    float r0 = sum4(s0 + t0), r1 = sum4(s1_ + t1), r2 = sum4(s2_ + t2), r3 = sum4(s3 + t3);
    for (; i < n; i++) { r0 += w[i] * p[i]; r1 += w1[i] * p[i]; r2 += w2[i] * p[i]; r3 += w3[i] * p[i]; }
    o[0] = r0; o[1] = r1; o[2] = r2; o[3] = r3;
}
static void rows_of(void *arg, int part) {
    struct job *j = arg; int r = j->from + part * 16, end = r + 16; if (end > j->from + j->rows) end = j->from + j->rows;
    for (; r < end; r += 4)
        for (int t = 0; t < j->count; t++) {
            const float *p = j->in + (u64)t * j->step; float *o = j->o + (u64)t * j->all + r;
            if (r + 4 <= end) dot4(o, j->w + (u64)r * j->n, p, j->n);
            else for (int i = 0; r + i < end; i++) o[i] = dotf(j->w + (u64)(r + i) * j->n, p, j->n);
            if (j->b) for (int i = 0; i < 4 && r + i < end; i++) o[i] += j->b[r + i];
        }
}
/* o[t] = w times the n numbers at in + t * step, plus b, for count places t. Cut up so that no piece keeps the desktop waiting */
static void mat(float *o, const float *w, const float *b, int rows, int n, const float *in, int step, int count) {
    int some = (int)((4u << 20) / ((u64)rows * n)), few = rows; if (some < 1) { some = 1; few = (1 << 20) / n & ~15; if (few < 16) few = 16; }
    for (int t = 0; t < count; t += some) for (int r = 0; r < rows; r += few) {
        struct job j = { o + (u64)t * rows, w, b, in + (u64)t * step, rows, rows - r < few ? rows - r : few, n, step, count - t < some ? count - t : some, r };
        smp_for(rows_of, &j, (j.rows + 15) / 16); llm_rest();
    }
}
static void norm(float *o, const float *p, const float *w, int count) {   /* LayerNorm, with no bias */
    for (int t = 0; t < count; t++, o += c.dim, p += c.dim) {
        float m = 0, s = 0; for (int i = 0; i < c.dim; i++) m += p[i];
        m /= (float)c.dim; for (int i = 0; i < c.dim; i++) s += (p[i] - m) * (p[i] - m);
        s = 1.0f / __builtin_sqrtf(s / (float)c.dim + c.eps);
        for (int i = 0; i < c.dim; i++) o[i] = (p[i] - m) * s * w[i];
    }
}
static void gelu(float *p, int n) {     /* v times how much of a bell curve lies below v. The long polynomial is erfc's, to 1 part in 10 million */
    for (int i = 0; i < n; i++) {
        float y = p[i], z = __builtin_fabsf(y) * 0.70710678f, t = 1.0f / (1.0f + 0.5f * z);
        float e = 0.5f * t * ef(-z * z - 1.26551223f + t * (1.00002368f + t * (0.37409196f + t * (0.09678418f + t * (-0.18628806f + t * (0.27886807f
            + t * (-1.13520398f + t * (1.48851587f + t * (-0.82215223f + t * 0.17087277f)))))))));
        p[i] = y * (y < 0 ? e : 1.0f - e);
    }
}
static void turn(float *p, int pos) {   /* rotary positions: neighbours as pairs, and the last few of each head left as they are */
#ifndef STT_BREAK                       /* the check's control build leaves it out, and must then disagree */
    int half = c.rot / 2; const float *co = rc + pos * half, *si = rs + pos * half;
    for (int g = 0; g < c.heads; g++, p += c.hd)
        for (int i = 0; i < half; i++) { float y = p[2 * i], z = p[2 * i + 1]; p[2 * i] = y * co[i] - z * si[i]; p[2 * i + 1] = z * co[i] + y * si[i]; }
#else
    (void)p; (void)pos;
#endif
}
struct look { float *o; const float *q, *k, *v; int keys, from; };
static void look_of(void *arg, int part) {   /* one head of one place: how much each key is worth to it, then that much of each value */
    struct look *j = arg; int g = (j->from + part) % c.heads, t = (j->from + part) / c.heads, off = g * c.hd;
    const float *qq = j->q + (u64)t * c.dim + off; float *o = j->o + (u64)t * c.dim + off, *w = att + (u64)part * most3;
    float scale = 1.0f / __builtin_sqrtf((float)c.hd), m = -1e30f, sum = 0;
    for (int i = 0; i < j->keys; i++) { w[i] = dotf(qq, j->k + (u64)i * c.dim + off, c.hd) * scale; if (w[i] > m) m = w[i]; }
    for (int i = 0; i < j->keys; i++) w[i] = ef(w[i] - m);
    for (int i = 0; i < j->keys; i++) sum += w[i];
    for (int i = 0; i < c.hd; i++) o[i] = 0;
    for (int i = 0; i < j->keys; i++) { float y = w[i] / sum; const float *p = j->v + (u64)i * c.dim + off; for (int n = 0; n < c.hd; n++) o[n] += y * p[n]; }
}
static void attend(float *o, const float *qs, int count, const float *ks, const float *vs, int keys) {
    for (int i = 0; i < count * c.heads; i += AT_ONCE) {
        struct look j = { o, qs, ks, vs, keys, i }; int n = count * c.heads - i;
        smp_for(look_of, &j, n < AT_ONCE ? n : AT_ONCE); llm_rest();
    }
}
static void add(float *o, const float *p, int n) { for (int i = 0; i < n; i++) o[i] += p[i]; }

/* ---- the sound ---- */
static int listen(const short *pcm, int n) {   /* how many vectors the encoder made of it, in x: 0 too short to hold a word, -6 stopped */
    int d = c.dim, t1 = n < 127 ? 0 : (n - 127) / 64 + 1, t2 = t1 < 7 ? 0 : (t1 - 7) / 3 + 1, t3 = t2 < 3 ? 0 : (t2 - 3) / 2 + 1;
    if (t3 < 4) return 0;
    for (int i = 0; i < n; i++) snd[i] = (float)pcm[i] / 32768.0f;
    mat(s1, c1, 0, d, 127, snd, 64, t1);
    double m = 0, s = 0; u64 all = (u64)t1 * d;      /* one group: the mean and spread of every number there is */
    for (u64 i = 0; i < all; i++) { float p = s1[i]; p = p < -20 ? -20 : p; s1[i] = p = 1.0f - 2.0f / (1.0f + ef(2.0f * p)); m += p; }
    llm_rest(); m /= (double)all;
    for (u64 i = 0; i < all; i++) { double p = s1[i] - m; s += p * p; }
    float mf = (float)m, sf = 1.0f / __builtin_sqrtf((float)(s / (double)all) + 1e-5f); llm_rest();
    for (int t = 0; t < t1; t++) for (int i = 0; i < d; i++) s1[t * d + i] = (s1[t * d + i] - mf) * sf * gw[i] + gb[i];
    mat(s2, c2, b2, 2 * d, 7 * d, s1, 3 * d, t2); gelu(s2, t2 * 2 * d); llm_rest();
    mat(x, c3, b3, d, 3 * 2 * d, s2, 2 * 2 * d, t3); gelu(x, t3 * d);
    for (int l = 0; l < c.enc; l++) {
        struct half *y = E + l; if (llm_stop()) return -6;
        norm(a, x, y->n1, t3);
        mat(q, y->q, 0, d, d, a, d, t3); mat(k, y->k, 0, d, d, a, d, t3); mat(v, y->v, 0, d, d, a, d, t3);
        for (int t = 0; t < t3; t++) { turn(q + t * d, t); turn(k + t * d, t); }
        attend(a, q, t3, k, v, t3);
        mat(q, y->o, 0, d, d, a, d, t3); add(x, q, t3 * d);
        norm(a, x, y->n2, t3); mat(h, y->f1, y->b1, c.hidden, d, a, d, t3); llm_rest(); gelu(h, t3 * c.hidden); llm_rest();
        mat(a, y->f2, y->b2, d, c.hidden, h, c.hidden, t3); add(x, a, t3 * d);
    }
    norm(x, x, e_last, t3);
    for (int l = 0; l < c.dec; l++) {   /* what the decoder asks the sound is worked out once */
        mat(xk + (u64)l * most3 * d, D[l].xk, 0, d, d, x, d, t3); mat(xv + (u64)l * most3 * d, D[l].xv, 0, d, d, x, d, t3);
    }
    return t3;
}

/* ---- the words ---- */
static int next(int token, int pos, int t3) {
    int d = c.dim; for (int i = 0; i < d; i++) x[i] = emb[(u64)token * d + i];
    for (int l = 0; l < c.dec; l++) {
        struct half *y = D + l; float *ks = kc + (u64)l * c.seq * d, *vs = vc + (u64)l * c.seq * d;
        norm(a, x, y->n1, 1);
        mat(q, y->q, 0, d, d, a, d, 1); mat(ks + pos * d, y->k, 0, d, d, a, d, 1); mat(vs + pos * d, y->v, 0, d, d, a, d, 1);
        turn(q, pos); turn(ks + pos * d, pos); attend(a, q, 1, ks, vs, pos + 1);
        mat(q, y->o, 0, d, d, a, d, 1); add(x, q, d);
        norm(a, x, y->nx, 1); mat(q, y->xq, 0, d, d, a, d, 1);
        attend(a, q, 1, xk + (u64)l * most3 * d, xv + (u64)l * most3 * d, t3);
        mat(q, y->xo, 0, d, d, a, d, 1); add(x, q, d);
        norm(a, x, y->n2, 1); mat(h, y->f1, y->b1, 2 * c.hidden, d, a, d, 1);
        float *g = h + c.hidden; for (int i = 0; i < c.hidden; i++) h[i] *= g[i] / (1.0f + ef(-g[i]));
        mat(a, y->f2, y->b2, d, c.hidden, h, c.hidden, 1); add(x, a, d);
    }
    norm(x, x, d_last, 1); mat(logits, emb, 0, c.vocab, d, x, d, 1);
    int best = 0; for (int i = 1; i < c.vocab; i++) if (logits[i] > logits[best]) best = i;
    return best;
}
#ifdef LLM_HOST
unsigned long host_ms(void);
#define NOW() host_ms()
int stt_made[512];                      /* the tokens, for the check against the model's own code */
#else
static u64 NOW(void) { u64 t, f; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(t)); __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return t * 1000 / f; }
#endif
int stt_hear(const short *pcm, unsigned n, char *out, unsigned cap, struct stt_stat *st) {
    if (!ready || !cap) return -1;
    if (n > STT_MAX) n = STT_MAX;
    u64 t0 = NOW(); int t3 = listen(pcm, (int)n); u64 t1 = NOW(); unsigned len = 0, made = 0; out[0] = 0;
    if (t3 < 0) return t3;
    if (t3) {
        int most = (int)(n / 16000.0f * 6.5f) + 4, tok = c.start; if (most > c.seq - 1) most = c.seq - 1;   /* nobody speaks faster: a noise it takes for speech has an end */
        while ((int)made < most) {
            if (llm_stop()) return -6;
            tok = next(tok, (int)made, t3); if (tok == c.end) break;
#ifdef LLM_HOST
            stt_made[made] = tok; stt_made[made + 1] = -1;
#endif
            made++; if (tok >= c.ntok) continue;
            for (u32 i = tok_at[tok]; i < tok_at[tok + 1] && len + 1 < cap; i++) { if (!len && tok_b[i] == ' ') continue; out[len++] = (char)tok_b[i]; }
        }
    }
    while (len && out[len - 1] == ' ') len--;
    out[len] = 0;
    if (st) { st->frames = (unsigned)t3; st->made = made; st->ms_in = (unsigned)(t1 - t0); st->ms_out = (unsigned)(NOW() - t1); }
    return (int)len;
}

/* ---- the file: 256 bytes of header, the tokens, the weights in the order they are taken below ---- */
static unsigned char *at; static u64 left;
static void *keep(u64 bytes) { u8 *p = at; bytes = (bytes + ALIGN - 1) & ~(u64)(ALIGN - 1); if (bytes > left) { left = 0; return 0; } at += bytes; left -= bytes; return p; }
static const float *weights; static u64 wn;
static const float *take(u64 n) { const float *p = weights + wn; wn += n; return p; }
static void take_half(struct half *y, int decoder) {
    u64 d = (u64)c.dim, f = (u64)c.hidden, sq = d * d;
    y->n1 = take(d); y->q = take(sq); y->k = take(sq); y->v = take(sq); y->o = take(sq);
    if (decoder) { y->nx = take(d); y->xq = take(sq); y->xk = take(sq); y->xv = take(sq); y->xo = take(sq); }
    y->n2 = take(d); y->f1 = take(f * d * (decoder ? 2 : 1)); y->b1 = take(f * (decoder ? 2 : 1)); y->f2 = take(d * f); y->b2 = take(d);
}
int stt_open(unsigned char *mem, unsigned long room, unsigned long size) {
    const u8 *file = mem + room - size; const u32 *hd = (const u32 *)(const void *)file; ready = 0;
    if (size < 256 || size > room || ((u64)mem & (ALIGN - 1)) || ((u64)file & 7) || hd[0] != 0x5453544A || hd[1] != 1 || hd[21] != size) return -3;
    c.dim = (int)hd[2]; c.hidden = (int)hd[3]; c.enc = (int)hd[4]; c.dec = (int)hd[5]; c.heads = (int)hd[6]; c.hd = (int)hd[7]; c.vocab = (int)hd[8];
    c.ntok = (int)hd[9]; c.seq = (int)hd[10]; c.rot = (int)hd[11]; __builtin_memcpy(&c.ln_theta, hd + 12, 8); __builtin_memcpy(&c.eps, hd + 14, 4);
    c.end = (int)hd[15]; c.start = (int)hd[16];
    u32 ta = hd[18], tb = hd[19], we = hd[20];
    if (c.dim < 16 || c.dim > 1024 || c.dim % 16 || c.hidden < 16 || c.hidden > 8192 || c.hidden % 16 || c.enc < 1 || c.enc > 32 || c.dec < 1 || c.dec > 32
        || c.heads < 1 || c.heads > 64 || c.hd < 2 || c.heads * c.hd != c.dim || c.rot < 2 || c.rot > c.hd || c.rot % 2 || c.vocab < 4 || c.vocab > 1 << 20
        || c.ntok < 1 || c.ntok > c.vocab || c.seq < 8 || c.seq > 500 || c.start < 0 || c.start >= c.vocab
        || ta != 256 || tb != ta + 4 * ((u32)c.ntok + 1) || tb > size || we > size || we < tb || we % 2) return -3;
    { const u32 *t = (const u32 *)(const void *)(file + ta); if (t[0]) return -3; for (int i = 0; i < c.ntok; i++) if (t[i + 1] < t[i]) return -3; if (t[c.ntok] > we - tb) return -3; }
    for (int i = 0; i < 63; i++) name[i] = (char)file[128 + i];
    u64 d = (u64)c.dim, n;
    most1 = (STT_MAX - 127) / 64 + 1; most2 = (most1 - 7) / 3 + 1; most3 = (most2 - 3) / 2 + 1;
    at = mem; left = room;
    E = keep((u64)c.enc * sizeof *E); D = keep((u64)c.dec * sizeof *D); u8 *kept = keep(we - 256);
    if (!E || !D || !kept || at > file) return -2;     /* the small things go in front of the file, the floats over it */
    weights = (const float *)(const void *)at; wn = 0;
    c1 = take(d * 127); gw = take(d); gb = take(d); c2 = take(2 * d * 7 * d); b2 = take(2 * d); c3 = take(d * 3 * 2 * d); b3 = take(d);
    for (int l = 0; l < c.enc; l++) take_half(E + l, 0);
    e_last = take(d); emb = take((u64)c.vocab * d);
    for (int l = 0; l < c.dec; l++) take_half(D + l, 1);
    d_last = take(d); n = wn;
    if (((we + n * 2 + 511) & ~511ul) != size) return -3;
    float *to = keep(n * 4); if (!to) return -2;       /* so the floats end no later than the file does, and never overtake what is still to be read */
    for (u32 i = 0; i < we - 256; i++) kept[i] = file[256 + i];
    tok_at = (const u32 *)(const void *)kept; tok_b = kept + (tb - ta);
    for (u64 i = 0; i < n; i += 2048) {
        u16 some[2048]; u32 m = n - i < 2048 ? (u32)(n - i) : 2048; __builtin_memcpy(some, file + we + i * 2, m * 2);
        for (u32 j = 0; j < m; j++) {   /* a 16-bit float, stretched: its exponent counts from 15, a 32-bit one's from 127 */
            union { u32 u; float f; } w; w.u = (u32)(some[j] & 0x7FFF) << 13; w.f *= 5.192296858534828e33f; w.u |= (u32)(some[j] & 0x8000) << 16; to[i + j] = w.f;
        }
        if (!(i & 0xFFFFF)) llm_rest();
    }
    u64 w3 = (u64)most3; int places = most3 > c.seq ? most3 : c.seq, half = c.rot / 2;
    snd = keep((u64)STT_MAX * 4); s1 = keep((u64)most1 * d * 4); s2 = keep((u64)most2 * 2 * d * 4);
    x = keep(w3 * d * 4); a = keep(w3 * d * 4); q = keep(w3 * d * 4); k = keep(w3 * d * 4); v = keep(w3 * d * 4);
    h = keep((w3 > 2 ? w3 : 2) * (u64)c.hidden * 4); att = keep((u64)AT_ONCE * w3 * 4);
    xk = keep((u64)c.dec * w3 * d * 4); xv = keep((u64)c.dec * w3 * d * 4); kc = keep((u64)c.dec * (u64)c.seq * d * 4); vc = keep((u64)c.dec * (u64)c.seq * d * 4);
    logits = keep((u64)c.vocab * 4); rc = keep((u64)places * half * 4); rs = keep((u64)places * half * 4);
    if (!snd || !s1 || !s2 || !x || !a || !q || !k || !v || !h || !att || !xk || !xv || !kc || !vc || !logits || !rc || !rs) return -2;
    for (int p = 0; p < places; p++) for (int i = 0; i < half; i++) {
        double sn, cs; dsincos(p * dexp(-c.ln_theta * (2 * i) / c.rot), &sn, &cs); rc[p * half + i] = (float)cs; rs[p * half + i] = (float)sn;
    }
    ready = 1; return 0;
}
