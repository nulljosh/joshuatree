/* A chat model on the Pi, no network (29.0.0). The forward pass of a Llama-shaped model (Qwen2.5's: grouped query attention,
   rotary positions, a SwiGLU middle, biases on q, k and v), its byte-pair tokenizer and the ChatML turn it was trained on.

   The weights are whole numbers of 8 bits, in groups of 64 with one float each to scale them, as in llama2.c's runq.c: a
   quarter of the size of floats, and the size is what counts, since every token reads every weight and the Pi's memory gives
   about 4 GB a second. Vectors are put in the same form just before a matrix reads them, so the long loop is whole numbers
   too. The rows of a matrix are shared between the cores (smp_for); between two matrices the desktop gets its turn (llm_rest).

   The file is tools/llm/jtlm.py's: a 256-byte header, the tokens, then the weights in the order forward() reads them. It
   stays where it was loaded. What else is needed (the tokens' hash table, the keys and values of every position, a few
   vectors) goes right after it, not on the kernel's heap.

   The answer is the likeliest token every time, after one rule: what has been said already counts for less (REPEAT), or a
   small model says it again for ever. So the same question gets the same answer, which the checks compare.
   ponytail: one token at a time, the question's too. Several at once would read a question about three times faster.
   The only other file here that uses floating point is text.c; the interface (llm.h) is whole numbers. */
#include "llm.h"

typedef signed char i8; typedef unsigned char u8; typedef unsigned u32; typedef unsigned long u64;
typedef float f4 __attribute__((vector_size(16), aligned(4)));
#define GROUP 64
#define REPEAT 1.1f
#define MADE_MAX 160                    /* tokens in an answer */
enum { F_BIAS = 1, F_OWN_HEAD = 2 };

static struct {
    int dim, hidden, layers, heads, kv, hd, vocab, ntok, seq, flags;
    double ln_theta; float eps; int end, start, text_end;
} c;
static struct layer { const float *n1, *n2, *qb, *kb, *vb; const i8 *q, *k, *v, *o, *gate, *up, *down; } *L;
static const i8 *emb, *head; static const float *n_last;
static const u32 *tok_at; static const u8 *tok_b; static u32 *hash; static u32 hash_mask;
static float *x, *a, *h1, *h2, *q, *att, *logits, *kc, *vc, *rc, *rs, *xs; static i8 *xq; static u8 *said;
static int *past, npast, *work; static int ready;      /* the tokens the keys and values hold: the next question reuses what it shares with them */
static char name[64];

const char *llm_name(void) { return ready ? name : ""; }

/* ---- sums ---- */
static double dexp(double v) {          /* e^v: v = n ln2 + r, a series for e^r, 2^n into the exponent */
    if (v > 700) v = 700;
    if (v < -700) return 0;
    double fn = v * 1.4426950408889634; long n = (long)(fn < 0 ? fn - 0.5 : fn + 0.5);
    double r = v - (double)n * 0.6931471805599453, t = 1, s = 1;
    for (int k = 1; k <= 13; k++) { t *= r / k; s += t; }
    union { u64 u; double d; } w; w.u = (u64)(n + 1023) << 52;
    return s * w.d;
}
static void dsincos(double v, double *sn, double *cs) {
    const double twopi = 6.283185307179586; double k = v / twopi; long n = (long)(k < 0 ? k - 0.5 : k + 0.5);
    double r = v - (double)n * twopi, r2 = r * r, ts = r, tc = 1, s = r, d = 1;
    for (int i = 1; i <= 10; i++) { ts *= -r2 / ((2 * i) * (2 * i + 1)); s += ts; tc *= -r2 / ((2 * i - 1) * (2 * i)); d += tc; }
    *sn = s; *cs = d;
}
static inline float ef(float v) {       /* e^v to about 1 part in 10 million, with no branch, so the compiler does four at once */
    v = v < -87.0f ? -87.0f : v; v = v > 88.0f ? 88.0f : v;
    float fn = v * 1.44269504f; fn += fn < 0 ? -0.5f : 0.5f; int n = (int)fn; fn = (float)n;
    float r = v - fn * 0.693359375f + fn * 2.12194440e-4f;
    float p = 1.9875691500e-4f; p = p * r + 1.3981999507e-3f; p = p * r + 8.3334519073e-3f; p = p * r + 4.1665795894e-2f;
    p = p * r + 1.6666665459e-1f; p = p * r + 5.0000001201e-1f; p = p * r * r + r + 1.0f;
    union { int i; float f; } w; w.i = (n + 127) << 23;
    return p * w.f;
}
static inline float sum4(f4 v) { return v[0] + v[1] + v[2] + v[3]; }
static float dotf(const float *p, const float *r, int n) {
    f4 s = {0}, t = {0}; int i = 0;
    for (; i + 8 <= n; i += 8) { s += *(const f4 *)(p + i) * *(const f4 *)(r + i); t += *(const f4 *)(p + i + 4) * *(const f4 *)(r + i + 4); }
    float v = sum4(s + t); for (; i < n; i++) v += p[i] * r[i];
    return v;
}
static void norm(float *o, const float *v, const float *w) {   /* RMSNorm */
    float s = 1.0f / __builtin_sqrtf(dotf(v, v, c.dim) / (float)c.dim + c.eps);
    for (int i = 0; i < c.dim; i++) o[i] = w[i] * (s * v[i]);
}
#ifdef __aarch64__
#include <arm_neon.h>
static inline int dot64(const i8 *p, const i8 *r) {   /* two products of 127 x 127 fit 16 bits, so they are added in pairs first. The Pi's A72 has no dot product instruction */
    int32x4_t s = vdupq_n_s32(0);
    for (int i = 0; i < GROUP; i += 16) {
        int8x16_t u = vld1q_s8(p + i), v = vld1q_s8(r + i);
        s = vpadalq_s16(s, vmlal_high_s8(vmull_s8(vget_low_s8(u), vget_low_s8(v)), u, v));
    }
    return vaddvq_s32(s);
}
#else
static inline int dot64(const i8 *p, const i8 *r) { int s = 0; for (int i = 0; i < GROUP; i++) s += p[i] * r[i]; return s; }
#endif
#define STRIDE(n) ((u64)(n) + (n) / GROUP * 4)   /* a row: n whole numbers, then a float for every 64 of them */

struct job { const i8 *w; float *o; int n, from, rows, step; };
static void rows_of(void *arg, int part) {
    struct job *j = arg; int r = j->from + part * j->step, end = r + j->step, g = j->n / GROUP;
    if (end > j->from + j->rows) end = j->from + j->rows;
    for (; r < end; r++) {
        const i8 *w = j->w + (u64)r * STRIDE(j->n); const float *ws = (const float *)(const void *)(w + j->n); float s = 0;
        for (int k = 0; k < g; k++) s += ws[k] * xs[k] * (float)dot64(w + k * GROUP, xq + k * GROUP);
        j->o[r] = s;
    }
}
static void pack(const float *v, int n) {   /* v as whole numbers, into xq and xs */
    for (int g = 0; g < n / GROUP; g++) {
        const float *p = v + g * GROUP; float m = 0;
        for (int i = 0; i < GROUP; i++) { float t = __builtin_fabsf(p[i]); m = t > m ? t : m; }
        float s = m / 127.0f, inv = m > 0 ? 127.0f / m : 0; xs[g] = s;
        for (int i = 0; i < GROUP; i++) { float t = p[i] * inv; xq[g * GROUP + i] = (i8)(int)(t < 0 ? t - 0.5f : t + 0.5f); }
    }
}
static void mat(float *o, const i8 *w, int rows, int n) {   /* o = w times what pack() packed */
    int most = (int)((4u << 20) / STRIDE(n)); if (most < 16) most = 16;   /* 4 MiB, a millisecond or two on the Pi, then a rest */
    for (int r = 0; r < rows; r += most) {
        struct job j = { w, o, n, r, rows - r < most ? rows - r : most, 0 };
        j.step = (j.rows + 15) / 16; smp_for(rows_of, &j, (j.rows + j.step - 1) / j.step);
        llm_rest();
    }
}
static void turn(float *v, int pos) {   /* rotary positions, the two halves of a head as pairs (the order Hugging Face keeps weights in) */
#ifndef LLM_BREAK                       /* the check's control build leaves it out, and must then disagree */
    int half = c.hd / 2; const float *co = rc + pos * half, *si = rs + pos * half;
    for (int i = 0; i < half; i++) { float p = v[i], r = v[i + half]; v[i] = p * co[i] - r * si[i]; v[i + half] = p * si[i] + r * co[i]; }
#else
    (void)v; (void)pos;
#endif
}

static void forward(int token, int pos, int want) {   /* want: the logits are needed (not for the question's own tokens) */
    int kvd = c.kv * c.hd, qd = c.heads * c.hd, each = c.heads / c.kv;
    { const i8 *e = emb + (u64)token * STRIDE(c.dim); const float *es = (const float *)(const void *)(e + c.dim); for (int i = 0; i < c.dim; i++) x[i] = (float)e[i] * es[i / GROUP]; }
    for (int l = 0; l < c.layers; l++) {
        struct layer *y = L + l; float *ks = kc + (u64)l * c.seq * kvd, *vs = vc + (u64)l * c.seq * kvd, *k = ks + (u64)pos * kvd, *v = vs + (u64)pos * kvd;
        norm(a, x, y->n1); pack(a, c.dim);
        mat(q, y->q, qd, c.dim); mat(k, y->k, kvd, c.dim); mat(v, y->v, kvd, c.dim);
        if (y->qb) { for (int i = 0; i < qd; i++) q[i] += y->qb[i]; for (int i = 0; i < kvd; i++) { k[i] += y->kb[i]; v[i] += y->vb[i]; } }
        for (int h = 0; h < c.heads; h++) turn(q + h * c.hd, pos);
        for (int h = 0; h < c.kv; h++) turn(k + h * c.hd, pos);
        float scale = 1.0f / __builtin_sqrtf((float)c.hd);
        for (int h = 0; h < c.heads; h++) {
            int off = h / each * c.hd; float m = -1e30f, sum = 0, *o = a + h * c.hd;   /* a is dim long and qd is dim: llm_open insists */
            for (int t = 0; t <= pos; t++) { att[t] = dotf(q + h * c.hd, ks + (u64)t * kvd + off, c.hd) * scale; if (att[t] > m) m = att[t]; }
            for (int t = 0; t <= pos; t++) { att[t] = ef(att[t] - m); sum += att[t]; }
            for (int i = 0; i < c.hd; i++) o[i] = 0;
            for (int t = 0; t <= pos; t++) { float w = att[t] / sum; const float *p = vs + (u64)t * kvd + off; for (int i = 0; i < c.hd; i++) o[i] += w * p[i]; }
        }
        pack(a, qd); mat(h1, y->o, c.dim, qd);
        for (int i = 0; i < c.dim; i++) x[i] += h1[i];
        norm(a, x, y->n2); pack(a, c.dim);
        mat(h1, y->gate, c.hidden, c.dim); mat(h2, y->up, c.hidden, c.dim);
        for (int i = 0; i < c.hidden; i++) h1[i] = h1[i] / (1.0f + ef(-h1[i])) * h2[i];
        pack(h1, c.hidden); mat(a, y->down, c.dim, c.hidden);
        for (int i = 0; i < c.dim; i++) x[i] += a[i];
    }
    if (!want) return;
    norm(x, x, n_last); pack(x, c.dim); mat(logits, head, c.vocab, c.dim);
}

/* ---- the tokenizer: text is cut into words by the rule the model was trained with, and each word's bytes are joined in pairs,
   the pair whose joined token has the lowest number first, until no pair is a token. ---- */
static u32 hash_of(const u8 *s, int n) { u32 h = 2166136261u; for (int i = 0; i < n; i++) h = (h ^ s[i]) * 16777619u; return h ^ h >> 15; }
static int find(const u8 *s, int n) {
    for (u32 i = hash_of(s, n) & hash_mask; hash[i]; i = (i + 1) & hash_mask) {
        u32 t = hash[i] - 1; if ((int)(tok_at[t + 1] - tok_at[t]) != n) continue;
        int k = 0; while (k < n && tok_b[tok_at[t] + k] == s[k]) k++;
        if (k == n) return (int)t;
    }
    return -1;
}
enum { SPACE, LINE, LETTER, DIGIT, OTHER };
/* one character at s: what it is, and its length. Beyond ASCII everything is a letter but the general punctuation (curly quotes, dashes, the ellipsis) */
static int kind(const u8 *s, int left, int *len) {
    u8 ch = *s; *len = 1;
    if (ch < 0x80) return ch == '\n' || ch == '\r' ? LINE : ch == ' ' || (ch >= 9 && ch <= 12) ? SPACE : (ch | 32) >= 'a' && (ch | 32) <= 'z' ? LETTER : ch >= '0' && ch <= '9' ? DIGIT : OTHER;
    while (*len < left && *len < 4 && (s[*len] & 0xC0) == 0x80) ++*len;
    return ch == 0xE2 && left > 1 && (s[1] == 0x80 || s[1] == 0x81) ? OTHER : LETTER;
}
static int word(const u8 *s, int n) {   /* how many bytes the next word is */
    int l, k = kind(s, n, &l), i = 0, m, t;
    if (*s == '\'' && n > 1) {
        u8 p = s[1] | 32, r = n > 2 ? s[2] | 32 : 0;
        if ((p == 'r' && r == 'e') || (p == 'v' && r == 'e') || (p == 'l' && r == 'l')) return 3;
        if (p == 's' || p == 't' || p == 'm' || p == 'd') return 2;
    }
    i = k == LETTER ? 0 : l;            /* letters, with one sign or space before them */
    if ((k == LETTER || k == SPACE || k == OTHER) && i < n && kind(s + i, n - i, &m) == LETTER) {
        while (i < n && kind(s + i, n - i, &m) == LETTER) i += m;
        return i;
    }
    if (k == DIGIT) return 1;           /* one digit at a time */
    i = *s == ' ' ? 1 : 0;              /* signs, with a space before them and line ends after */
    if (i < n && kind(s + i, n - i, &m) == OTHER) {
        while (i < n && kind(s + i, n - i, &m) == OTHER) i += m;
        while (i < n && (s[i] == '\n' || s[i] == '\r')) i++;
        return i;
    }
    for (i = t = 0; i < n && (k = kind(s + i, n - i, &m)) <= LINE; i += m) if (k == LINE) t = i + 1;
    if (t) return t;                    /* blanks up to the last line end */
    return i < n && i > 1 ? i - 1 : i;  /* blanks, but the last one goes with the next word */
}
int llm_tokens(const char *str, unsigned n, int *tok, int max) {   /* how many, or -1 past max */
    const u8 *s = (const u8 *)str; int made = 0;
    for (unsigned at = 0; at < n; ) {
        int w = word(s + at, (int)(n - at)), len[256], k = 0; if (w > 256) w = 256;
        if (made + w > max) return -1;
        int *id = tok + made;
        for (int i = 0; i < w; i++) { id[i] = find(s + at + i, 1); len[i] = 1; }
        for (k = w; k > 1; ) {
            int best = -1, bi = 0, pos = 0;
            for (int i = 0; i + 1 < k; pos += len[i++]) { int t = find(s + at + pos, len[i] + len[i + 1]); if (t >= 0 && (best < 0 || t < best)) { best = t; bi = i; } }
            if (best < 0) break;
            id[bi] = best; len[bi] += len[bi + 1]; k--;
            for (int i = bi + 1; i < k; i++) { id[i] = id[i + 1]; len[i] = len[i + 1]; }
        }
        made += k; at += (unsigned)w;
    }
    return made;
}

/* ---- the file ---- */
static int bad(void) { ready = 0; return -3; }
int llm_open(unsigned char *f, unsigned long size, unsigned long room) {
    const u32 *w = (const u32 *)(const void *)f; ready = 0; npast = 0;
    if (size < 256 || w[0] != 0x4D4C544Au || w[1] != 1 || w[21] != size) return bad();
    int *d = &c.dim; for (int i = 0; i < 10; i++) { if (w[2 + i] > 1u << 20) return bad(); d[i] = (int)w[2 + i]; }
    union { u32 u[2]; double v; } th; th.u[0] = w[12]; th.u[1] = w[13]; c.ln_theta = th.v;
    union { u32 u; float v; } ep; ep.u = w[14]; c.eps = ep.v; c.end = (int)w[15]; c.start = (int)w[16]; c.text_end = (int)w[17];
    if (!c.dim || c.dim % GROUP || !c.hidden || c.hidden % GROUP || !c.layers || c.layers > 256 || !c.kv || !c.hd || c.hd % 2 || !c.heads || c.heads % c.kv ||
        c.heads > 256 || c.hd > 1024 || c.heads * c.hd != c.dim || c.ntok > c.vocab || c.ntok < 256 || c.seq < 64 || c.seq > 8192 || w[15] >= (u32)c.vocab || w[16] >= (u32)c.vocab || w[17] >= (u32)c.vocab) return bad();
    u64 ta = w[18], tb = w[19], we = w[20];
    if (ta < 256 || ta & 3 || we & 3 || ta + ((u64)c.ntok + 1) * 4 > tb || tb > we || we > size) return bad();
    tok_at = (const u32 *)(const void *)(f + ta); tok_b = f + tb;
    for (int i = 0; i < c.ntok; i++) if (tok_at[i] > tok_at[i + 1]) return bad();
    if (tok_at[0] || tb + tok_at[c.ntok] > we) return bad();
    int k = 0; for (; k < 63 && f[128 + k] >= 32 && f[128 + k] < 127; k++) name[k] = (char)f[128 + k];
    name[k] = 0;

    u8 *m = f + ((size + 63) & ~63UL), *top = f + room; int kvd = c.kv * c.hd, half = c.hd / 2;
#define GET(p, n) do { u64 b_ = ((u64)(n) * sizeof *(p) + 63) & ~63UL; if (m > top || b_ > (u64)(top - m)) { ready = 0; return -2; } (p) = (void *)m; m += b_; } while (0)
    for (hash_mask = 1024; hash_mask < (u32)c.ntok * 2; hash_mask *= 2) { }
    GET(hash, hash_mask); for (u32 i = 0; i < hash_mask; i++) hash[i] = 0;
    hash_mask--;
    GET(L, c.layers); GET(x, c.dim); GET(a, c.dim); GET(q, c.dim); GET(h1, c.hidden > c.dim ? c.hidden : c.dim); GET(h2, c.hidden); GET(att, c.seq); GET(logits, c.vocab);
    GET(xq, c.hidden > c.dim ? c.hidden : c.dim); GET(xs, (c.hidden > c.dim ? c.hidden : c.dim) / GROUP); GET(said, c.vocab); GET(past, c.seq); GET(work, c.seq);
    GET(rc, c.seq * half); GET(rs, c.seq * half); GET(kc, (u64)c.layers * c.seq * kvd); GET(vc, (u64)c.layers * c.seq * kvd);

    const u8 *p = f + we, *end = f + size; int ok = 1;
#define TAKE(to, bytes) do { u64 b_ = (bytes); if (!ok || b_ > (u64)(end - p)) ok = 0; else { (to) = (const void *)p; p += b_; } } while (0)
    TAKE(emb, c.vocab * STRIDE(c.dim)); TAKE(n_last, (u64)c.dim * 4);
    for (int l = 0; l < c.layers; l++) {
        struct layer *y = L + l; *y = (struct layer){ 0 };
        TAKE(y->n1, (u64)c.dim * 4);
        TAKE(y->q, c.dim * STRIDE(c.dim)); if (c.flags & F_BIAS) TAKE(y->qb, (u64)c.dim * 4);
        TAKE(y->k, kvd * STRIDE(c.dim)); if (c.flags & F_BIAS) TAKE(y->kb, (u64)kvd * 4);
        TAKE(y->v, kvd * STRIDE(c.dim)); if (c.flags & F_BIAS) TAKE(y->vb, (u64)kvd * 4);
        TAKE(y->o, c.dim * STRIDE(c.dim)); TAKE(y->n2, (u64)c.dim * 4);
        TAKE(y->gate, c.hidden * STRIDE(c.dim)); TAKE(y->up, c.hidden * STRIDE(c.dim)); TAKE(y->down, c.dim * STRIDE(c.hidden));
    }
    head = emb; if (c.flags & F_OWN_HEAD) TAKE(head, c.vocab * STRIDE(c.dim));
    if (!ok || p != end) return bad();

    for (int t = 0; t < c.ntok; t++) {
        int n = (int)(tok_at[t + 1] - tok_at[t]); if (!n) continue;   /* a token with no bytes is a sign of its own (<|im_start|>): no text makes it */
        u32 i = hash_of(tok_b + tok_at[t], n) & hash_mask; while (hash[i]) i = (i + 1) & hash_mask;
        hash[i] = (u32)t + 1;
    }
    for (int i = 0; i < 256; i++) { u8 b = (u8)i; if (find(&b, 1) < 0) return bad(); }   /* so any text at all has tokens */
    for (int i = 0; i < half; i++) {
        double f0 = dexp(-c.ln_theta * i / half), sn, cs;
        for (int t = 0; t < c.seq; t++) { dsincos(t * f0, &sn, &cs); rs[t * half + i] = (float)sn; rc[t * half + i] = (float)cs; }
    }
    ready = 1;
    return 0;
}
void llm_forget(void) {
    if (!ready) return;
    for (int i = 0; i < npast; i++) ((volatile int *)past)[i] = 0;
    u64 n = (u64)c.layers * c.seq * c.kv * c.hd; for (u64 i = 0; i < n; i++) kc[i] = vc[i] = 0;
    npast = 0;
}

#ifdef LLM_HOST
static u64 clock_ms(void) { extern unsigned long host_ms(void); return host_ms(); }
#else
static u64 clock_ms(void) { u64 f, t; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(t)); return t / (f / 1000); }
#endif

/* One question in ChatML, answered. The keys and values of the part it shares with the last one (always her system text) are kept. */
int llm_chat(const char *sys, const char *qs, unsigned qn, char *out, unsigned cap, struct llm_stat *st) {
    st->prompt = st->made = st->ms = st->tps10 = 0;
    if (!ready) return -1;
    int *t = work, n = 0, max = c.seq - MADE_MAX / 2, r; unsigned sl = 0, o = 0; while (sys[sl]) sl++;
    if (max < 32) return -4;
#define SIGN(id) do { if (n >= max) return -4; t[n++] = (id); } while (0)
#define TEXT(s, l) do { if ((r = llm_tokens(s, l, t + n, max - n)) < 0) return -4; n += r; } while (0)
    SIGN(c.start); TEXT("system\n", 7); TEXT(sys, sl); SIGN(c.end); TEXT("\n", 1);
    SIGN(c.start); TEXT("user\n", 5); TEXT(qs, qn); SIGN(c.end); TEXT("\n", 1);
    SIGN(c.start); TEXT("assistant\n", 10);
    int pos = 0; while (pos < npast && pos < n - 1 && past[pos] == t[pos]) pos++;
    u64 t0 = clock_ms(), t1 = t0;
    for (int i = 0; i < c.vocab; i++) said[i] = 0;
    for (int i = 0; i < n; i++) said[t[i]] = 1;
    npast = pos;                        /* from here on the old ones are written over */
    st->prompt = (unsigned)(n - pos);
    for (int tk = t[pos]; ; ) {
        forward(tk, pos, pos >= n - 1); past[pos++] = tk; npast = pos;
        if (pos < n) { tk = t[pos]; if (llm_stop()) break; continue; }
        if (pos == n) t1 = clock_ms();
        int best = 0; float bv = -1e30f;
        for (int i = 0; i < c.vocab; i++) { float v = logits[i]; if (said[i]) v = v > 0 ? v / REPEAT : v * REPEAT; if (v > bv) { bv = v; best = i; } }
        if (best == c.end || best == c.text_end || pos >= c.seq || st->made >= MADE_MAX || llm_stop()) break;
        tk = best; said[tk] = 1; st->made++;
        if (tk < c.ntok) for (u32 i = tok_at[tk]; i < tok_at[tk + 1] && o < cap; i++) out[o++] = (char)tok_b[i];
    }
    u64 t2 = clock_ms(); st->ms = (unsigned)(t2 - t0);
    st->tps10 = t2 > t1 ? (unsigned)((u64)st->made * 10000 / (t2 - t1)) : 0;
    return (int)o;
}
