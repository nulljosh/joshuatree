/* The Pi has no battery clock. Bootstrap certificate checks at the build time, then accept time only from
   a verified HTTPS server. Never move behind the build or an already accepted clock. A stale image may need
   rebuilding when the time server's certificate was issued after the build. No plain HTTP fallback.
   shortcut: build time cannot detect certificates expired since the build; replace with persistent or signed fresh time. */
#include "../../drivers/net.h"
#include "../../drivers/http.h"
#include "tls.h"
#include "nettask.h"
#ifndef BUILD_UTC
#error BUILD_UTC must be supplied by the Makefile
#endif
unsigned ticks(void);
void kputs(const char *s); void net_dhcp_forget(void);   /* drivers/net.c */
#ifdef SHOT_UTC
static unsigned long clock_utc0 = SHOT_UTC;   /* 14.2.1: tools/gen/readme-shots.py's build only: the clock starts set, so the README shot's menu bar reads 9:41 AM, not --:-- */
#else
static unsigned long clock_utc0;
#endif
static unsigned clock_tick0;
unsigned long net_clock_floor(void) { return BUILD_UTC; }
unsigned long net_clock_utc(void) {
    if (!clock_utc0) return 0;
    unsigned seconds = (unsigned)(ticks() - clock_tick0) / 100;
    clock_utc0 += seconds;
    clock_tick0 += seconds * 100;   /* carry whole seconds forward so the 32-bit tick wrap cannot roll time back */
    return clock_utc0;
}
static unsigned number(const char *p, unsigned n) {
    unsigned v = 0;
    for (unsigned i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') return 99999;
        v = v * 10 + (unsigned)(p[i] - '0');
    }
    return v;
}
static int date_parse(const char *d, unsigned n, unsigned min_year, char sep, unsigned long *out) {
    /* IMF-fixdate only, exactly "Fri, 09 Oct 2026 12:34:56 GMT" (sep '-' also takes the cookie spelling
       "Fri, 09-Oct-2026 12:34:56 GMT"). Bound every read before parsing. */
    if (n != 29 || d[3] != ',' || d[4] != ' ' || (d[7] != ' ' && d[7] != sep) || (d[11] != ' ' && d[11] != sep) || d[16] != ' '
        || d[19] != ':' || d[22] != ':' || d[25] != ' ' || d[26] != 'G' || d[27] != 'M' || d[28] != 'T') return 0;
    static const char *const weekdays[] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    unsigned weekday = 0;
    for (unsigned i = 0; i < 7; i++)
        if (d[0] == weekdays[i][0] && d[1] == weekdays[i][1] && d[2] == weekdays[i][2]) weekday = 1;
    if (!weekday) return 0;
    static const char *const months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    unsigned mon = 0;
    for (unsigned i = 0; i < 12; i++)
        if (d[8] == months[i][0] && d[9] == months[i][1] && d[10] == months[i][2]) mon = i + 1;
    unsigned day = number(d + 5, 2), year = number(d + 12, 4), h = number(d + 17, 2), m = number(d + 20, 2), s = number(d + 23, 2);
    if (!mon || year < min_year || year > 9999 || h > 23 || m > 59 || s > 59) return 0;
    static const unsigned mdays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (!day || day > mdays[mon - 1] + (mon == 2 && leap)) return 0;
    long y = (long)year - (mon <= 2), era = y / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (mon > 2 ? mon - 3 : mon + 9) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    *out = (unsigned long)(era * 146097 + (long)doe - 719468) * 86400UL + h * 3600UL + m * 60UL + s;
    return 1;
}
static unsigned long date_utc(const char *d, unsigned n) { unsigned long t; return date_parse(d, n, 2024, ' ', &t) ? t : 0; }
/* 6.30.0: a cookie's Expires date is behind us. Before the network has set the clock the build time stands in, so
   the usual "Thu, 01 Jan 1970 00:00:00 GMT" still deletes. ponytail: IMF-fixdate and its dashed form only; an
   RFC 850 or asctime date is read as not past and the cookie is kept, as before. */
int http_date_past(const char *d, unsigned n) {
    unsigned long t, now = net_clock_utc();
    if (!date_parse(d, n, 1970, '-', &t)) return 0;
    return t < (now ? now : BUILD_UTC);
}
void net_clock_sync(void) {
#ifdef SHOT_UTC
    return;   /* the shot's clock stays where SHOT_UTC set it */
#endif
    if (!net_get_gateway()) return;
    static const char req[] = "HEAD / HTTP/1.0\r\nHost: www.google.com\r\nConnection: close\r\n\r\n";
    static char rep[4096];
    int got = 0, boot = !clock_utc0;
    tls_time_bootstrap(boot);
    for (int t = 0; t < 3; t++) {   /* the first join is often a second early for TLS: try three times before giving up */
        got = https_fetch("www.google.com", 443, req, sizeof req - 1, rep, sizeof rep);
        if (got > 0 && http_status_of(rep, (unsigned)got) >= 200 && http_status_of(rep, (unsigned)got) < 400) break;
        got = 0; kputs("Internet: trusted time unavailable, trying again\n");
    }
    tls_time_bootstrap(0);
    if (got <= 0) { kputs("Internet: trusted time unavailable\n"); return; }
    int end = http_body_start(rep, (unsigned)got);
    if (end < 0) { kputs("Internet: the reply had no trusted time\n"); return; }
    unsigned long utc = 0;
    for (unsigned i = 0; i + 2 < (unsigned)end;) {
        unsigned j = i;
        while (j + 1 < (unsigned)end && !(rep[j] == '\r' && rep[j + 1] == '\n')) j++;
        if (j + 1 >= (unsigned)end) break;
        if (j - i >= 5 && (rep[i] | 32) == 'd' && (rep[i + 1] | 32) == 'a'
            && (rep[i + 2] | 32) == 't' && (rep[i + 3] | 32) == 'e' && rep[i + 4] == ':') {
            if (utc) { utc = 0; break; }   /* conflicting duplicate headers are not a clock */
            unsigned k = i + 5; while (k < j && (rep[k] == ' ' || rep[k] == '\t')) k++;
            utc = date_utc(rep + k, j - k);
            if (!utc) break;
        }
        i = j + 2;
    }
    unsigned long floor = net_clock_utc(); if (floor < BUILD_UTC) floor = BUILD_UTC;
    if (!utc || utc < floor) { kputs("Internet: trusted time refused\n"); return; }
    if (boot) {   /* the chain was checked without the time: its Date counts only inside every certificate's validity */
        unsigned long nb, na;
        if (!tls_time_window(&nb, &na) || utc < nb || utc > na) { kputs("Internet: trusted time refused, outside the certificate\n"); return; }
    }
    clock_utc0 = utc; clock_tick0 = ticks();
    kputs("Internet: online\n");
}
/* The address and the time were asked for only as Wi-Fi joined. When either went unanswered the Pi stayed at --:-- with no
   weather until a restart, and still said "Wi-Fi joined" (Joshua, on the board, 2026-12-19). So while the clock is unset both
   are asked for again beside the desktop, after 15 s, then 30, 60, up to 4 minutes. The main loop calls this while joined. */
static void clock_again(void) {
    if (!net_get_gateway()) { net_dhcp_forget(); net_init(0x0A00020Fu); }
    net_clock_sync();
}
void net_clock_tick(int joined) {
    static unsigned from, gap = 1500; static int waiting;
    if (!joined || net_clock_utc()) { waiting = 0; gap = 1500; return; }
    if (!waiting) { waiting = 1; from = ticks(); return; }
    if (ticks() - from < gap || nettask_running() || !nettask_behind(clock_again)) return;
    from = ticks(); if (gap < 24000) gap *= 2;
}
