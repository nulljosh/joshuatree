/* user/libc (22.1.0): the C library for ports, first Lua. String, ctype, conversions, exit, time, locale and signal
   over Joshua Tree's syscalls (user/jtsys.h). Allocation is malloc.c, FILE and printf stdio.c, float text fmt.c.
   One thread, the C locale, UTC. */
#include <stddef.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <sys/time.h>
#include <fenv.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include "../jtsys.h"

int errno;

/* ---- string ---- */
void *memcpy(void *d, const void *s, size_t n) { unsigned char *a = d; const unsigned char *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
void *memset(void *d, int c, size_t n) { unsigned char *a = d; while (n--) *a++ = (unsigned char)c; return d; }
int memcmp(const void *x, const void *y, size_t n) {
    const unsigned char *a = x, *b = y;
    for (; n; n--, a++, b++) if (*a != *b) return *a - *b;
    return 0;
}
void *memchr(const void *s, int c, size_t n) { const unsigned char *p = s; for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p; return 0; }
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) return 0; }
    return 0;
}
int strcoll(const char *a, const char *b) { return strcmp(a, b); }
size_t strxfrm(char *d, const char *s, size_t n) { size_t l = strlen(s); if (l < n) memcpy(d, s, l + 1); return l; }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
char *strncpy(char *d, const char *s, size_t n) { char *r = d; for (; n && *s; n--) *d++ = *s++; while (n--) *d++ = 0; return r; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strncat(char *d, const char *s, size_t n) { char *e = d + strlen(d); while (n-- && *s) *e++ = *s++; *e = 0; return d; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strrchr(const char *s, int c) { const char *r = 0; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *strstr(const char *h, const char *n) {
    size_t l = strlen(n);
    if (!l) return (char *)h;
    for (; *h; h++) if (*h == *n && !strncmp(h, n, l)) return (char *)h;
    return 0;
}
size_t strspn(const char *s, const char *set) { size_t n = 0; while (s[n] && strchr(set, s[n])) n++; return n; }
size_t strcspn(const char *s, const char *set) { size_t n = 0; while (s[n] && !strchr(set, s[n])) n++; return n; }
char *strpbrk(const char *s, const char *set) { s += strcspn(s, set); return *s ? (char *)s : 0; }
char *strdup(const char *s) { size_t l = strlen(s) + 1; char *d = malloc(l); if (d) memcpy(d, s, l); return d; }
char *strerror(int e) {
    switch (e) {
    case 0: return "No error";
    case EPERM: return "Operation not permitted";
    case ENOENT: return "No such file or directory";
    case EIO: return "I/O error";
    case EBADF: return "Bad file descriptor";
    case ENOMEM: return "Out of memory";
    case EACCES: return "Permission denied";
    case EEXIST: return "File exists";
    case ENOTDIR: return "Not a directory";
    case EISDIR: return "Is a directory";
    case EINVAL: return "Invalid argument";
    case EMFILE: return "Too many open files";
    case ENOSPC: return "No space left on device";
    case ESPIPE: return "Illegal seek";
    case EDOM: return "Domain error";
    case ERANGE: return "Result not representable";
    case ENOSYS: return "Function not implemented";
    case EILSEQ: return "Illegal byte sequence";
    default: return "Unknown error";
    }
}

/* ---- ctype, ASCII ---- */
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }
int isalpha(int c) { return isupper(c) || islower(c); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isblank(int c) { return c == ' ' || c == '\t'; }
int isxdigit(int c) { return isdigit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f'); }
int iscntrl(int c) { return (c >= 0 && c < 32) || c == 127; }
int isprint(int c) { return c >= 32 && c < 127; }
int isgraph(int c) { return c > 32 && c < 127; }
int ispunct(int c) { return isgraph(c) && !isalnum(c); }
int toupper(int c) { return islower(c) ? c - 32 : c; }
int tolower(int c) { return isupper(c) ? c + 32 : c; }

/* ---- integers from text ---- */
static unsigned long long to_ull(const char *s, char **end, int base, int *neg, int *over) {
    const char *p = s;
    while (isspace((unsigned char)*p)) p++;
    *neg = 0; *over = 0;
    if (*p == '+' || *p == '-') *neg = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] | 32) == 'x' && isxdigit((unsigned char)p[2])) { p += 2; base = 16; }
    else if (base == 0) base = *p == '0' ? 8 : 10;
    unsigned long long v = 0; const char *digits = p;
    for (;; p++) {
        int c = (unsigned char)*p, d = isdigit(c) ? c - '0' : isalpha(c) ? (c | 32) - 'a' + 10 : 99;
        if (d >= base) break;
        if (v > (~0ULL - (unsigned)d) / (unsigned)base) *over = 1;
        v = v * (unsigned)base + (unsigned)d;
    }
    if (end) *end = (char *)(p == digits ? s : p);
    return v;
}
long long strtoll(const char *s, char **end, int base) {
    int neg, over; unsigned long long v = to_ull(s, end, base, &neg, &over);
    if (over || v > (neg ? (unsigned long long)LLONG_MAX + 1 : (unsigned long long)LLONG_MAX)) { errno = ERANGE; return neg ? LLONG_MIN : LLONG_MAX; }
    return neg ? (long long)(0 - v) : (long long)v;
}
unsigned long long strtoull(const char *s, char **end, int base) {
    int neg, over; unsigned long long v = to_ull(s, end, base, &neg, &over);
    if (over) { errno = ERANGE; return ~0ULL; }
    return neg ? 0 - v : v;
}
long strtol(const char *s, char **end, int base) { return (long)strtoll(s, end, base); }
unsigned long strtoul(const char *s, char **end, int base) { return (unsigned long)strtoull(s, end, base); }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }
double atof(const char *s) { return strtod(s, 0); }
float strtof(const char *s, char **end) { return (float)strtod(s, end); }
int abs(int v) { return v < 0 ? -v : v; }
long labs(long v) { return v < 0 ? -v : v; }
long long llabs(long long v) { return v < 0 ? -v : v; }
div_t div(int a, int b) { div_t r = { a / b, a % b }; return r; }
ldiv_t ldiv(long a, long b) { ldiv_t r = { a / b, a % b }; return r; }
static unsigned long rnd = 1;
int rand(void) { rnd = rnd * 6364136223846793005UL + 1442695040888963407UL; return (int)(rnd >> 33); }
void srand(unsigned seed) { rnd = seed; }
static void swap_bytes(char *a, char *b, size_t n) { while (n--) { char t = *a; *a++ = *b; *b++ = t; } }
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *)) {   /* insertion sort: ports call it on small arrays */
    char *b = base;
    for (size_t i = 1; i < n; i++)
        for (size_t j = i; j > 0 && cmp(b + (j - 1) * size, b + j * size) > 0; j--) swap_bytes(b + (j - 1) * size, b + j * size, size);
}
void *bsearch(const void *key, const void *base, size_t n, size_t size, int (*cmp)(const void *, const void *)) {
    const char *b = base;
    while (n) { size_t h = n / 2; int c = cmp(key, b + h * size); if (!c) return (void *)(b + h * size); if (c > 0) { b += (h + 1) * size; n -= h + 1; } else n = h; }
    return 0;
}

/* ---- the process ---- */
static void (*at_exit[8])(void); static int n_exit;
int atexit(void (*fn)(void)) { if (n_exit == 8) return -1; at_exit[n_exit++] = fn; return 0; }
void __jt_stdio_flush_all(void);   /* stdio.c */
_Noreturn void _Exit(int code) { jt_exit(code); for (;;) {} }
_Noreturn void exit(int code) {
    while (n_exit) at_exit[--n_exit]();
    __jt_stdio_flush_all();
    _Exit(code);
}
_Noreturn void abort(void) { __jt_stdio_flush_all(); _Exit(134); }
void __jt_assert_fail(const char *expr, const char *file, int line) { fprintf(stderr, "assertion failed: %s (%s:%d)\n", expr, file, line); abort(); }
char *getenv(const char *name) {   /* no environment, but a program may count on PATH and HOME being there (22.2.0) */
    if (!strcmp(name, "PATH") || !strcmp(name, "HOME")) return "/";
    return 0;
}
int system(const char *cmd) { return cmd ? -1 : 0; }   /* no shell for a port: system(NULL) says so */
sighandler_t signal(int sig, sighandler_t fn) { (void)sig; (void)fn; return SIG_DFL; }
int raise(int sig) { if (sig == SIGABRT) abort(); return 0; }
int isatty(int fd) { return fd <= 2; }

/* ---- locale: C only ---- */
static struct lconv c_lconv = { ".", "", "" };
struct lconv *localeconv(void) { return &c_lconv; }
char *setlocale(int category, const char *locale) {
    (void)category;
    if (!locale || !*locale || !strcmp(locale, "C") || !strcmp(locale, "POSIX")) return "C";
    return 0;
}

/* ---- time: UTC, the kernel's clock ---- */
time_t time(time_t *t) {
    unsigned s = 0;
    time_t v = jt_time(&s) < 0 ? -1 : (time_t)s;
    if (t) *t = v;
    return v;
}
static unsigned long long cycles(void) { unsigned long long v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v; }
static unsigned long long freq(void) { unsigned long long v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v; }
static unsigned long long clock0;
clock_t clock(void) {   /* the generic timer's count since the first call, in microseconds */
    unsigned long long now = cycles(), f = freq();
    if (!clock0) clock0 = now;
    if (!f) return -1;
    return (clock_t)((now - clock0) / f * 1000000 + (now - clock0) % f * 1000000 / f);
}
double difftime(time_t a, time_t b) { return (double)(a - b); }
/* 26.1.0, for QuickJS: the seconds from the kernel's clock, the microseconds from the generic timer (they share no
   epoch, so the fraction is the timer's since the second last changed: steady and never going back within a run) */
static time_t tod_s; static unsigned long long tod_c;
int gettimeofday(struct timeval *tv, void *tz) {
    (void)tz;
    time_t s = time(0); unsigned long long now = cycles(), f = freq();
    if (s != tod_s) { tod_s = s; tod_c = now; }
    long us = f ? (long)((now - tod_c) * 1000000ULL / f) : 0;
    if (us > 999999) us = 999999;
    tv->tv_sec = s; tv->tv_usec = us;
    return 0;
}
int fegetround(void) { return FE_TONEAREST; }
int fesetround(int r) { return r == FE_TONEAREST ? 0 : -1; }   /* round to nearest only */
static long long days_from_civil(long long y, unsigned m, unsigned d) {   /* Howard Hinnant's algorithm */
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
time_t mktime(struct tm *tm) {   /* normalises tm like C says, in UTC */
    long long y = tm->tm_year + 1900LL, mon = tm->tm_mon;
    y += mon / 12; mon %= 12; if (mon < 0) { mon += 12; y--; }
    long long days = days_from_civil(y, (unsigned)mon + 1, 1) + tm->tm_mday - 1;
    long long t = days * 86400 + tm->tm_hour * 3600LL + tm->tm_min * 60LL + tm->tm_sec;
    struct tm *n = gmtime(&t);
    if (!n) return -1;
    *tm = *n;
    return t;
}
static struct tm tm_buf;
struct tm *gmtime(const time_t *tp) {
    long long t = *tp, days = t / 86400, rem = t % 86400;
    if (rem < 0) { rem += 86400; days--; }
    tm_buf.tm_hour = (int)(rem / 3600); tm_buf.tm_min = (int)(rem % 3600 / 60); tm_buf.tm_sec = (int)(rem % 60);
    tm_buf.tm_wday = (int)((days % 7 + 11) % 7);   /* 1970-01-01 was a Thursday */
    long long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    if (y - 1900 > INT_MAX || y - 1900 < INT_MIN) { errno = EOVERFLOW; return 0; }
    tm_buf.tm_year = (int)(y - 1900); tm_buf.tm_mon = (int)m - 1; tm_buf.tm_mday = (int)d;
    tm_buf.tm_yday = (int)(days - days_from_civil(y, 1, 1));
    tm_buf.tm_isdst = 0;
    return &tm_buf;
}
struct tm *localtime(const time_t *t) { return gmtime(t); }
static const char *const wday_name[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const mon_name[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
size_t strftime(char *s, size_t n, const char *f, const struct tm *tm) {
    size_t o = 0; char tmp[64];
    for (; *f; f++) {
        const char *put = tmp; tmp[0] = 0;
        if (*f != '%') { tmp[0] = *f; tmp[1] = 0; }
        else {
            f++;
            if (*f == 'E' || *f == 'O') f++;
            int y = tm->tm_year + 1900, h12 = tm->tm_hour % 12 ? tm->tm_hour % 12 : 12;
            switch (*f) {
            case 'a': snprintf(tmp, sizeof tmp, "%.3s", wday_name[(unsigned)tm->tm_wday % 7]); break;
            case 'A': put = wday_name[(unsigned)tm->tm_wday % 7]; break;
            case 'b': case 'h': snprintf(tmp, sizeof tmp, "%.3s", mon_name[(unsigned)tm->tm_mon % 12]); break;
            case 'B': put = mon_name[(unsigned)tm->tm_mon % 12]; break;
            case 'c': snprintf(tmp, sizeof tmp, "%.3s %.3s %2d %02d:%02d:%02d %d", wday_name[(unsigned)tm->tm_wday % 7], mon_name[(unsigned)tm->tm_mon % 12], tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, y); break;
            case 'C': snprintf(tmp, sizeof tmp, "%02d", y / 100); break;
            case 'd': snprintf(tmp, sizeof tmp, "%02d", tm->tm_mday); break;
            case 'D': snprintf(tmp, sizeof tmp, "%02d/%02d/%02d", tm->tm_mon + 1, tm->tm_mday, y % 100); break;
            case 'e': snprintf(tmp, sizeof tmp, "%2d", tm->tm_mday); break;
            case 'F': snprintf(tmp, sizeof tmp, "%d-%02d-%02d", y, tm->tm_mon + 1, tm->tm_mday); break;
            case 'g': snprintf(tmp, sizeof tmp, "%02d", y % 100); break;
            case 'G': snprintf(tmp, sizeof tmp, "%d", y); break;
            case 'H': snprintf(tmp, sizeof tmp, "%02d", tm->tm_hour); break;
            case 'I': snprintf(tmp, sizeof tmp, "%02d", h12); break;
            case 'j': snprintf(tmp, sizeof tmp, "%03d", tm->tm_yday + 1); break;
            case 'm': snprintf(tmp, sizeof tmp, "%02d", tm->tm_mon + 1); break;
            case 'M': snprintf(tmp, sizeof tmp, "%02d", tm->tm_min); break;
            case 'n': put = "\n"; break;
            case 'p': put = tm->tm_hour < 12 ? "AM" : "PM"; break;
            case 'r': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d %s", h12, tm->tm_min, tm->tm_sec, tm->tm_hour < 12 ? "AM" : "PM"); break;
            case 'R': snprintf(tmp, sizeof tmp, "%02d:%02d", tm->tm_hour, tm->tm_min); break;
            case 'S': snprintf(tmp, sizeof tmp, "%02d", tm->tm_sec); break;
            case 't': put = "\t"; break;
            case 'T': case 'X': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec); break;
            case 'u': snprintf(tmp, sizeof tmp, "%d", tm->tm_wday ? tm->tm_wday : 7); break;
            case 'U': snprintf(tmp, sizeof tmp, "%02d", (tm->tm_yday + 7 - tm->tm_wday) / 7); break;
            case 'V': snprintf(tmp, sizeof tmp, "%02d", (tm->tm_yday + 7 - (tm->tm_wday + 6) % 7) / 7 ? (tm->tm_yday + 7 - (tm->tm_wday + 6) % 7) / 7 : 52); break;
            case 'w': snprintf(tmp, sizeof tmp, "%d", tm->tm_wday); break;
            case 'W': snprintf(tmp, sizeof tmp, "%02d", (tm->tm_yday + 7 - (tm->tm_wday + 6) % 7) / 7); break;
            case 'x': snprintf(tmp, sizeof tmp, "%02d/%02d/%02d", tm->tm_mon + 1, tm->tm_mday, y % 100); break;
            case 'y': snprintf(tmp, sizeof tmp, "%02d", y % 100); break;
            case 'Y': snprintf(tmp, sizeof tmp, "%d", y); break;
            case 'z': put = "+0000"; break;
            case 'Z': put = "UTC"; break;
            case '%': put = "%"; break;
            default: return 0;
            }
        }
        for (; *put; put++) { if (o + 1 >= n) return 0; s[o++] = *put; }
    }
    if (o >= n) return 0;
    s[o] = 0;
    return o;
}

/* ---- maths musl leaves to the compiler: under -fno-builtin __builtin_fma becomes a call, so here it is, one instruction ---- */
double fma(double a, double b, double c) { double r; __asm__("fmadd %d0, %d1, %d2, %d3" : "=w"(r) : "w"(a), "w"(b), "w"(c)); return r; }
double copysign(double x, double y) { union { double d; unsigned long long u; } a = { x }, b = { y }; a.u = (a.u & ~(1ULL << 63)) | (b.u & (1ULL << 63)); return a.d; }

/* ---- 26.1.0: the 128-bit divide clang calls for QuickJS's big-number limbs (compiler-rt's __udivti3 and __umodti3) ---- */
static unsigned __int128 udivmod128(unsigned __int128 n, unsigned __int128 d, unsigned __int128 *rem) {
    unsigned __int128 q = 0, r = 0;
    if (!d) { if (rem) *rem = 0; return 0; }   /* C leaves it undefined; never a trap here */
    if (!(n >> 64) && !(d >> 64)) { unsigned long long a = (unsigned long long)n, b = (unsigned long long)d; if (rem) *rem = a % b; return a / b; }
    for (int i = 127; i >= 0; i--) {   /* long division, a bit at a time */
        r = r << 1 | (n >> i & 1);
        if (r >= d) { r -= d; q |= (unsigned __int128)1 << i; }
    }
    if (rem) *rem = r;
    return q;
}
unsigned __int128 __udivti3(unsigned __int128 n, unsigned __int128 d) { return udivmod128(n, d, 0); }
unsigned __int128 __umodti3(unsigned __int128 n, unsigned __int128 d) { unsigned __int128 r; udivmod128(n, d, &r); return r; }
