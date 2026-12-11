/* user/libc printf (22.1.0): one engine behind every printf, writing to a FILE (through stdio.c's __jt_fput) or a
   string. Floats are exact: fmt.c gives every digit of the double and rounds half to even where the format cuts, so
   "%.14g" prints what glibc would. tools/checks/libc-float-host-check.py builds this file on the host and diffs it. */
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
int __jt_fput(FILE *f, const unsigned char *p, size_t n);
typedef struct { FILE *f; char *s; size_t cap, len; int err; } sink;
static void out(sink *k, const char *p, size_t n) {
    if (k->f) { if (__jt_fput(k->f, (const unsigned char *)p, n)) k->err = 1; }
    else for (size_t i = 0; i < n; i++) if (k->len + i + 1 < k->cap) k->s[k->len + i] = p[i];
    k->len += n;
}
static void pad(sink *k, char c, int n) { char b[32]; memset(b, c, sizeof b); while (n > 0) { int m = n < 32 ? n : 32; out(k, b, (size_t)m); n -= m; } }
#define FL_LEFT 1
#define FL_PLUS 2
#define FL_SPACE 4
#define FL_ALT 8
#define FL_ZERO 16
/* sign/prefix, then the body, padded to width */
static void emit(sink *k, const char *pre, const char *body, size_t blen, int width, int flags) {
    size_t pl = strlen(pre);
    int padn = width - (int)(pl + blen);
    if (padn > 0 && !(flags & (FL_LEFT | FL_ZERO))) pad(k, ' ', padn);
    out(k, pre, pl);
    if (padn > 0 && (flags & FL_ZERO) && !(flags & FL_LEFT)) pad(k, '0', padn);
    out(k, body, blen);
    if (padn > 0 && (flags & FL_LEFT)) pad(k, ' ', padn);
}
int __jt_dtoa(double v, char *d, int *e10);
int __jt_round(char *d, int *n, int keep);
static int put_exp(char *o, int x, int upper) {
    int i = 0; o[i++] = upper ? 'E' : 'e'; o[i++] = x < 0 ? '-' : '+';
    if (x < 0) x = -x;
    char t[8]; int n = 0; do { t[n++] = (char)('0' + x % 10); x /= 10; } while (x);
    if (n < 2) t[n++] = '0';
    while (n) o[i++] = t[--n];
    return i;
}
static void fmt_float(sink *k, double v, int flags, int width, int prec, char conv) {
    static char d[800], body[1400];
    int upper = conv == 'E' || conv == 'G' || conv == 'F' || conv == 'A';
    char lc = (char)(conv | 32);
    union { double d; uint64_t u; } bits = { v };
    int neg = (int)(bits.u >> 63);
    const char *pre = neg ? "-" : flags & FL_PLUS ? "+" : flags & FL_SPACE ? " " : "";
    if (neg) v = -v;
    if (v != v || v - v != 0) {   /* nan or inf: no zero padding */
        const char *t = v != v ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        emit(k, pre, t, 3, width, flags & ~FL_ZERO); return;
    }
    if (prec > 1000) prec = 1000;
    size_t b = 0;
    if (lc == 'a') {
        uint64_t m = bits.u & ((1ULL << 52) - 1); int ex = (int)(bits.u >> 52 & 0x7FF), lead = 1;
        if (!ex) { if (!m) { lead = 0; ex = 0; } else { ex = -1022; while (!(m & (1ULL << 52))) { m <<= 1; ex--; } m &= (1ULL << 52) - 1; } }
        else ex -= 1023;
        if (prec >= 0 && prec < 13) {   /* round the 13 hex digits to prec, half to even */
            int drop = (13 - prec) * 4; uint64_t full = (uint64_t)lead << 52 | m, half = 1ULL << (drop - 1), rem = full & ((1ULL << drop) - 1);
            full >>= drop;
            if (rem > half || (rem == half && (full & 1))) full++;
            full <<= drop;
            if (full >> 53) { full >>= 1; ex++; }
            lead = (int)(full >> 52); m = full & ((1ULL << 52) - 1);
        }
        char hd[13]; int nd = 13;
        for (int i = 0; i < 13; i++) hd[i] = "0123456789abcdef"[(m >> (48 - 4 * i)) & 15];
        if (prec < 0) while (nd > 0 && hd[nd - 1] == '0') nd--; else nd = prec;
        body[b++] = (char)('0' + lead);
        if (nd || (flags & FL_ALT)) body[b++] = '.';
        for (int i = 0; i < nd; i++) body[b++] = i < 13 ? hd[i] : '0';
        body[b++] = upper ? 'P' : 'p'; body[b++] = ex < 0 ? '-' : '+';
        int ax = ex < 0 ? -ex : ex; char t[6]; int n = 0; do { t[n++] = (char)('0' + ax % 10); ax /= 10; } while (ax);
        while (n) body[b++] = t[--n];
        if (upper) for (size_t i = 0; i < b; i++) if (body[i] >= 'a' && body[i] <= 'f') body[i] -= 32;
        char p2[4]; size_t pl = 0; for (const char *q = pre; *q; q++) p2[pl++] = *q; p2[pl++] = '0'; p2[pl++] = upper ? 'X' : 'x'; p2[pl] = 0;
        emit(k, p2, body, b, width, flags); return;
    }
    if (prec < 0) prec = 6;
    int n, e10;
    if (v == 0) { d[0] = '0'; d[1] = 0; n = 1; e10 = 1; }
    else n = __jt_dtoa(v, d, &e10);
    int as_e = lc == 'e', strip = 0;
    if (lc == 'g') {
        int P = prec ? prec : 1;
        if (v != 0 && __jt_round(d, &n, P)) e10++;
        int X = v == 0 ? 0 : e10 - 1;
        if (P > X && X >= -4) { prec = P - 1 - X; as_e = 0; } else { prec = P - 1; as_e = 1; }
        strip = !(flags & FL_ALT);
    }
    if (as_e) {
        if (v != 0 && __jt_round(d, &n, prec + 1)) e10++;
        body[b++] = n ? d[0] : '0';
        if (prec || (flags & FL_ALT)) body[b++] = '.';
        for (int i = 1; i <= prec; i++) body[b++] = i < n ? d[i] : '0';
        if (strip && prec) { while (body[b - 1] == '0') b--; if (body[b - 1] == '.') b--; }
        b += (size_t)put_exp(body + b, v == 0 ? 0 : e10 - 1, upper);
    } else {
        if (v != 0) { int keep = e10 + prec; if (keep < 0) { n = 0; } else if (__jt_round(d, &n, keep)) e10++; }
        if (v != 0 && n == 0) e10 = 0;
        if (e10 > 0) for (int i = 0; i < e10; i++) body[b++] = i < n ? d[i] : '0';
        else body[b++] = '0';
        if (prec || (flags & FL_ALT)) body[b++] = '.';
        for (int i = 0; i < prec; i++) { int pos = e10 + i; body[b++] = pos >= 0 && pos < n ? d[pos] : '0'; }
        if (strip && prec) { while (body[b - 1] == '0') b--; if (body[b - 1] == '.') b--; }
    }
    emit(k, pre, body, b, width, flags);
}
static int vformat(sink *k, const char *fmt, va_list ap) {
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { const char *q = p; while (*q && *q != '%') q++; out(k, p, (size_t)(q - p)); p = q - 1; continue; }
        p++;
        int flags = 0, width = 0, prec = -1;
        for (;; p++) {
            if (*p == '-') flags |= FL_LEFT; else if (*p == '+') flags |= FL_PLUS; else if (*p == ' ') flags |= FL_SPACE;
            else if (*p == '#') flags |= FL_ALT; else if (*p == '0') flags |= FL_ZERO; else break;
        }
        if (*p == '*') { width = va_arg(ap, int); if (width < 0) { flags |= FL_LEFT; width = -width; } p++; }
        else while (*p >= '0' && *p <= '9') width = width * 10 + (*p++ - '0');
        if (*p == '.') { p++; prec = 0; if (*p == '*') { prec = va_arg(ap, int); p++; } else while (*p >= '0' && *p <= '9') prec = prec * 10 + (*p++ - '0'); }
        int len = 0;   /* 1 h, 2 hh, 3 l, 4 ll / j / z / t, 5 L */
        if (*p == 'h') { len = 1; p++; if (*p == 'h') { len = 2; p++; } }
        else if (*p == 'l') { len = 3; p++; if (*p == 'l') { len = 4; p++; } }
        else if (*p == 'j' || *p == 'z' || *p == 't') { len = 4; p++; }
        else if (*p == 'L') { len = 5; p++; }
        char c = *p;
        if (!c) break;
        if (c == '%') { out(k, "%", 1); continue; }
        if (c == 'c') { char ch = (char)va_arg(ap, int); emit(k, "", &ch, 1, width, flags & ~FL_ZERO); continue; }
        if (c == 's') {
            const char *s = va_arg(ap, const char *); if (!s) s = "(null)";
            size_t l = 0; while ((prec < 0 || (int)l < prec) && s[l]) l++;
            emit(k, "", s, l, width, flags & ~FL_ZERO); continue;
        }
        if (c == 'n') { int *np = va_arg(ap, int *); if (np) *np = (int)k->len; continue; }
        if (c == 'f' || c == 'F' || c == 'e' || c == 'E' || c == 'g' || c == 'G' || c == 'a' || c == 'A') {
            double v = va_arg(ap, double);   /* no long double: it would need soft-float helpers here */
            fmt_float(k, v, flags, width, prec, c); continue;
        }
        if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X' || c == 'o' || c == 'p') {
            unsigned long long u; int neg = 0;
            if (c == 'p') { u = (unsigned long long)(uintptr_t)va_arg(ap, void *); flags |= FL_ALT; c = 'x'; }
            else if (c == 'd' || c == 'i') {
                long long s = len >= 3 ? (len == 3 ? va_arg(ap, long) : va_arg(ap, long long)) : va_arg(ap, int);
                if (len == 1) s = (short)s; else if (len == 2) s = (signed char)s;
                neg = s < 0; u = neg ? 0 - (unsigned long long)s : (unsigned long long)s;
            } else {
                u = len >= 3 ? (len == 3 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned long long)) : va_arg(ap, unsigned);
                if (len == 1) u = (unsigned short)u; else if (len == 2) u = (unsigned char)u;
            }
            char t[32]; int n = 0, base = c == 'o' ? 8 : (c == 'x' || c == 'X') ? 16 : 10;
            const char *dig = c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            while (u) { t[n++] = dig[u % (unsigned)base]; u /= (unsigned)base; }
            char body[64]; int b = 0;
            int zeros = prec > n ? prec - n : 0;
            if (prec < 0 && !n) zeros = 1;
            if (c == 'o' && (flags & FL_ALT) && !zeros && (!n || t[n - 1] != '0')) zeros = 1;
            if (zeros > 40) zeros = 40;
            while (zeros--) body[b++] = '0';
            while (n) body[b++] = t[--n];
            char pre[4] = { 0 }; int pl = 0;
            if (c == 'd' || c == 'i') { if (neg) pre[pl++] = '-'; else if (flags & FL_PLUS) pre[pl++] = '+'; else if (flags & FL_SPACE) pre[pl++] = ' '; }
            if ((c == 'x' || c == 'X') && (flags & FL_ALT) && b && !(b == 1 && body[0] == '0')) { pre[pl++] = '0'; pre[pl++] = c; }
            emit(k, pre, body, (size_t)b, width, prec >= 0 ? flags & ~FL_ZERO : flags);
            continue;
        }
        out(k, "%", 1); out(k, &c, 1);   /* unknown: as written */
    }
    return k->err ? -1 : (k->len > INT_MAX ? INT_MAX : (int)k->len);
}
int vsnprintf(char *s, size_t n, const char *fmt, va_list ap) {
    sink k = { 0, s, n, 0, 0 };
    int r = vformat(&k, fmt, ap);
    if (n) s[k.len < n ? k.len : n - 1] = 0;
    return r;
}
int vsprintf(char *s, const char *fmt, va_list ap) { return vsnprintf(s, (size_t)INT_MAX, fmt, ap); }
int vfprintf(FILE *f, const char *fmt, va_list ap) { sink k = { f, 0, 0, 0, 0 }; return vformat(&k, fmt, ap); }
int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }
int snprintf(char *s, size_t n, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vsnprintf(s, n, fmt, ap); va_end(ap); return r; }
int sprintf(char *s, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vsprintf(s, fmt, ap); va_end(ap); return r; }
int fprintf(FILE *f, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vfprintf(f, fmt, ap); va_end(ap); return r; }
int printf(const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vfprintf(stdout, fmt, ap); va_end(ap); return r; }
