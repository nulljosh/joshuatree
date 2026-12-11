/* user/libc float text (22.1.0), exact both ways, since Lua prints numbers with "%.14g" and reads them back with strtod
   and its tests check the last digit.
   Out: a double is m * 2^e; its exact decimal digits come from a big integer in base 10^9 (m * 2^e, or m * 5^-e over a
   power of ten), then are rounded half to even at the digit asked for.
   In: the digits and the exponent make a ratio of two big integers in base 2^32; long division gives 54 bits and a
   sticky remainder, rounded half to even into a double, subnormals and overflow included. Few digits and a small
   exponent take the exact fast path instead (Clinger's). */
#include <stddef.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>

typedef union { double d; uint64_t u; } dbits;

/* ---- double to decimal digits ---- */
#define DW 100   /* base 10^9 words: 5^1074 * 2^53 is under 10^768 */
static int big10_mul(uint32_t *w, int n, uint32_t k) {   /* w (n words, low first) *= k, k <= 10^9 */
    uint64_t c = 0;
    for (int i = 0; i < n; i++) { uint64_t v = (uint64_t)w[i] * k + c; w[i] = (uint32_t)(v % 1000000000u); c = v / 1000000000u; }
    while (c) { w[n++] = (uint32_t)(c % 1000000000u); c /= 1000000000u; }
    return n;
}
/* All significant digits of v (finite, > 0) into d, no trailing zeros; *e10 so that v = 0.d1d2... * 10^e10. */
int __jt_dtoa(double v, char *d, int *e10) {
    dbits b = { v };
    int ex = (int)(b.u >> 52 & 0x7FF);
    uint64_t m = b.u & ((1ULL << 52) - 1);
    if (ex) m |= 1ULL << 52; else ex = 1;
    int e2 = ex - 1075;
    while (!(m & 1)) { m >>= 1; e2++; }
    uint32_t w[DW]; int n = 0;
    while (m) { w[n++] = (uint32_t)(m % 1000000000u); m /= 1000000000u; }
    int shift10 = 0;
    if (e2 > 0) { for (int k = e2; k > 0; k -= 29) n = big10_mul(w, n, 1u << (k < 29 ? k : 29)); }
    else if (e2 < 0) {
        for (int k = -e2; k > 0; k -= 13) { uint32_t p = 1; for (int j = 0; j < (k < 13 ? k : 13); j++) p *= 5; n = big10_mul(w, n, p); }
        shift10 = e2;   /* the integer is v * 10^-e2 */
    }
    int len = 0;
    for (int i = n - 1; i >= 0; i--) {
        char t[9]; uint32_t x = w[i];
        for (int j = 8; j >= 0; j--) { t[j] = (char)('0' + x % 10); x /= 10; }
        int j = 0;
        if (i == n - 1) while (j < 8 && t[j] == '0') j++;
        for (; j < 9; j++) d[len++] = t[j];
    }
    *e10 = len + shift10;
    while (len > 1 && d[len - 1] == '0') len--;
    d[len] = 0;
    return len;
}
/* Round the digit string d (n digits) to keep digits, half to even on the exact value; returns 1 when it carried into a
   new leading digit (d becomes "1"). The string is cut to keep (or fewer, trailing zeros dropped). keep may be 0. */
int __jt_round(char *d, int *n, int keep) {
    if (keep >= *n) return 0;
    if (keep < 0) { d[0] = 0; *n = 0; return 0; }
    int up;
    if (d[keep] > '5') up = 1;
    else if (d[keep] < '5') up = 0;
    else { int more = 0; for (int i = keep + 1; i < *n; i++) if (d[i] != '0') more = 1; up = more || (keep > 0 ? (d[keep - 1] - '0') & 1 : 0); }
    *n = keep; d[keep] = 0;
    if (!up) { while (*n > 0 && d[*n - 1] == '0') d[--*n] = 0; return 0; }
    int i = keep - 1;
    while (i >= 0 && d[i] == '9') d[i--] = 0;
    if (i < 0) { d[0] = '1'; d[1] = 0; *n = 1; return 1; }
    d[i]++; *n = i + 1; d[*n] = 0;
    return 0;
}

/* ---- decimal text to double ---- */
#define BW 170   /* base 2^32 words: 5440 bits */
typedef struct { uint32_t w[BW]; int n; } big;
static void bset(big *a, uint32_t v) { a->n = v ? 1 : 0; a->w[0] = v; }
static void bmul(big *a, uint32_t k, uint32_t add) {
    uint64_t c = add;
    for (int i = 0; i < a->n; i++) { uint64_t v = (uint64_t)a->w[i] * k + c; a->w[i] = (uint32_t)v; c = v >> 32; }
    if (c && a->n < BW) a->w[a->n++] = (uint32_t)c;
}
static int bbits(const big *a) { if (!a->n) return 0; return (a->n - 1) * 32 + (32 - __builtin_clz(a->w[a->n - 1])); }
static void bshl(big *a, int s) {
    if (!a->n || !s) return;
    int ws = s / 32, bs = s % 32;
    int nn = a->n + ws + 1; if (nn > BW) nn = BW;
    for (int i = nn - 1; i >= 0; i--) {
        int j = i - ws;
        uint32_t hi = j >= 0 && j < a->n ? a->w[j] : 0, lo = j - 1 >= 0 && j - 1 < a->n ? a->w[j - 1] : 0;
        a->w[i] = bs ? (hi << bs) | (lo >> (32 - bs)) : hi;
    }
    a->n = nn;
    while (a->n && !a->w[a->n - 1]) a->n--;
}
static int bcmp_(const big *a, const big *b) {
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--) if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    return 0;
}
static void bsub(big *a, const big *b) {   /* a -= b, a >= b */
    int64_t c = 0;
    for (int i = 0; i < a->n; i++) { int64_t v = (int64_t)a->w[i] - (i < b->n ? b->w[i] : 0) + c; a->w[i] = (uint32_t)v; c = v < 0 ? -1 : 0; }
    while (a->n && !a->w[a->n - 1]) a->n--;
}
static void bpow10(big *a, int k) { while (k > 0) { int s = k < 9 ? k : 9; uint32_t p = 1; for (int i = 0; i < s; i++) p *= 10; bmul(a, p, 0); k -= s; } }
/* The double nearest A / B * 2^b2, half to even. */
static double ratio(big *A, big *B, int b2, int neg) {
    int la = bbits(A), lb = bbits(B), sa = 0, sb = 0;
    if (la >= lb) sb = la - lb; else sa = lb - la;
    bshl(A, sa); bshl(B, sb);
    if (bcmp_(A, B) < 0) { bshl(A, 1); sa++; }
    uint64_t q = 0;
    for (int i = 0; i < 54; i++) { q <<= 1; if (bcmp_(A, B) >= 0) { bsub(A, B); q |= 1; } bshl(A, 1); }
    int sticky = A->n != 0;
    long qe = (long)sb - sa - 53 + b2;   /* q's last bit is worth 2^qe */
    long u = qe + 1 < -1074 ? -1074 : qe + 1;
    long drop = u - qe;
    uint64_t mant, rem, half;
    if (drop >= 64) { mant = 0; rem = q; half = ~0ULL; }
    else { mant = q >> drop; rem = q & ((1ULL << drop) - 1); half = 1ULL << (drop - 1); }
    if (rem > half || (rem == half && (sticky || (mant & 1)))) mant++;
    if (mant == 1ULL << 53) { mant >>= 1; u++; }
    dbits r;
    if (!mant) { errno = ERANGE; r.u = 0; }
    else if (u > 971) { errno = ERANGE; r.u = 0x7FFULL << 52; }
    else { r.u = ((uint64_t)(u + 1074) << 52) + mant; if (mant < 1ULL << 52) errno = ERANGE; }
    if (neg) r.u |= 1ULL << 63;
    return r.d;
}
static int ieq(const char *s, const char *w) { while (*w) if (tolower((unsigned char)*s++) != *w++) return 0; return 1; }
double strtod(const char *s, char **end) {
    const char *p = s;
    while (isspace((unsigned char)*p)) p++;
    int neg = 0;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    dbits r;
    if (ieq(p, "inf")) { p += ieq(p, "infinity") ? 8 : 3; r.u = 0x7FFULL << 52 | (uint64_t)neg << 63; if (end) *end = (char *)p; return r.d; }
    if (ieq(p, "nan")) { p += 3; r.u = 0x7FF8ULL << 48; if (end) *end = (char *)p; return r.d; }
    static big A, B;   /* 1.4 KB each: off the stack */
    if (p[0] == '0' && (p[1] | 32) == 'x' && (isxdigit((unsigned char)p[2]) || (p[2] == '.' && isxdigit((unsigned char)p[3])))) {
        p += 2;
        uint64_t hm = 0; int hd = 0, b2 = 0, sticky = 0, dot = 0;
        for (;; p++) {
            if (*p == '.' && !dot) { dot = 1; continue; }
            if (!isxdigit((unsigned char)*p)) break;
            int v = isdigit((unsigned char)*p) ? *p - '0' : (*p | 32) - 'a' + 10;
            if (!hd && !v) { if (dot) b2 -= 4; continue; }   /* leading zeros */
            if (hd < 15) { hm = hm * 16 + (uint64_t)v; hd++; if (dot) b2 -= 4; }   /* 60 bits kept */
            else { if (v) sticky = 1; if (!dot) b2 += 4; }
        }
        A.n = 0; if (hm) { A.w[0] = (uint32_t)hm; A.w[1] = (uint32_t)(hm >> 32); A.n = A.w[1] ? 2 : 1; }
        if ((*p | 32) == 'p') {
            const char *q = p + 1; int en = 0, ev = 0;
            if (*q == '+' || *q == '-') en = *q++ == '-';
            if (isdigit((unsigned char)*q)) { while (isdigit((unsigned char)*q)) { if (ev < 100000) ev = ev * 10 + (*q - '0'); q++; } b2 += en ? -ev : ev; p = q; }
        }
        if (end) *end = (char *)p;
        if (!A.n) { r.u = (uint64_t)neg << 63; return r.d; }
        if (sticky) { bmul(&A, 2, 1); b2--; }
        bset(&B, 1);
        return ratio(&A, &B, b2, neg);
    }
    /* decimal: up to 800 significant digits, the rest only as a sticky digit */
    int nd = 0, e10 = 0, dot = 0, sticky = 0, seen = 0;
    uint64_t small = 0;
    bset(&A, 0); A.n = 0;
    uint32_t chunk = 0; int cn = 0;
    for (;; p++) {
        if (*p == '.' && !dot) { dot = 1; continue; }
        if (!isdigit((unsigned char)*p)) break;
        seen = 1;
        int v = *p - '0';
        if (!nd && !v) { if (dot) e10--; continue; }   /* leading zeros */
        if (nd < 800) {
            chunk = chunk * 10 + (uint32_t)v; cn++; nd++;
            if (nd <= 19) small = small * 10 + (uint64_t)v;
            if (cn == 9) { if (A.n) bmul(&A, 1000000000u, chunk); else bset(&A, chunk); chunk = 0; cn = 0; }
            if (dot) e10--;
        } else { if (v) sticky = 1; if (!dot) e10++; }
    }
    if (!seen) { if (end) *end = (char *)s; return 0; }
    if (cn) { uint32_t pw = 1; for (int i = 0; i < cn; i++) pw *= 10; if (A.n) bmul(&A, pw, chunk); else bset(&A, chunk); }
    if ((*p | 32) == 'e') {
        const char *q = p + 1; int en = 0, ev = 0;
        if (*q == '+' || *q == '-') en = *q++ == '-';
        if (isdigit((unsigned char)*q)) { while (isdigit((unsigned char)*q)) { if (ev < 100000) ev = ev * 10 + (*q - '0'); q++; } e10 += en ? -ev : ev; p = q; }
    }
    if (end) *end = (char *)p;
    if (!nd) { r.u = (uint64_t)neg << 63; return r.d; }
    if (nd + e10 > 310) { errno = ERANGE; r.u = 0x7FFULL << 52 | (uint64_t)neg << 63; return r.d; }
    if (nd + e10 < -330) { errno = ERANGE; r.u = (uint64_t)neg << 63; return r.d; }
    if (nd <= 15 && !sticky && e10 >= -22 && e10 <= 22) {   /* exact: the digits and the power of ten are both exact doubles */
        static const double p10[] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
        double v = (double)small;
        v = e10 < 0 ? v / p10[-e10] : v * p10[e10];
        return neg ? -v : v;
    }
    if (sticky) { bmul(&A, 10, 1); e10--; }
    bset(&B, 1);
    if (e10 > 0) bpow10(&A, e10); else bpow10(&B, -e10);
    return ratio(&A, &B, 0, neg);
}
