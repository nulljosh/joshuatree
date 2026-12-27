/* feeds.c, 7.6.0: live data for the Pi's Stocks and Weather, held in RAM.
 *
 * The i386 kernel fetches quotes into STOCKS.TXT; the Pi's Stocks (user/stocks_pi.c) read that file off the card and,
 * with none, drew a made-up sample. Now opening Stocks fetches the site Worker's /api/stocks (Yahoo quotes, one line per
 * symbol: "price prev time n p0 .. pn-1", cents) and keeps them here in the file's own format; ufile.c's readfile
 * answers STOCKS.TXT from this copy, so nothing is written to the card. No network, or a bad reply: nothing is kept, and
 * the app says it has no prices. Weather (7.6.0) is the same: /api/weather already answers in WEATHER.TXT's lines, kept
 * as they came once they look whole. FEEDS_TEST_PORT (the feedsfix build) points both at a check's own server.
 */
#include "nettask.h"
int browser_get(const char *url, char **body, unsigned *n);   /* browser.c */
unsigned net_get_gateway(void);                                /* net.c */
extern unsigned int net_dns_wait_ticks, net_connect_wait_ticks;   /* net.c */
unsigned long heap_mark(void);
void heap_release(unsigned long m);
void kputs(const char *s);
unsigned long cnt_now(void); unsigned long cnt_hz(void);   /* main.c: the arch timer, which never stops counting */
/* 15.7.1: each fetch blocks the whole Pi for its TLS handshake (6 to 7 s on the board, `sched` 808 ms on board night), so a
   reading still fresh is kept instead of fetched again on every open. ponytail: a cache, not async TLS; the first open
   still waits. The upgrade is fetching from the main loop once TLS can yield. */
#define WEATHER_FRESH_S 600   /* the Worker's forecast moves slower than this */
#define STOCKS_FRESH_S 60
static int fresh(unsigned long at, unsigned secs) { return at && (cnt_now() - at) / cnt_hz() < secs; }

#ifdef FEEDS_TEST_PORT   /* the feedsfix build: arm64-stocks-check.py and arm64-weather-check.py serve fixtures on the host */
#define STR_(x) #x
#define STR(x) STR_(x)
#define FEEDS_HOST "http://10.0.2.2:" STR(FEEDS_TEST_PORT)
#else
#define FEEDS_HOST "https://joshuatree.jaybulb.com"
#endif
#define STOCKS_URL FEEDS_HOST "/api/stocks?range=0"
#define WEATHER_URL FEEDS_HOST "/api/weather"   /* the Worker answers with the caller's own place (request.cf) and Stormy's forecast */
#define ROWS 8
#define PTS 32   /* stocks_pi.c's PTS: the points are cut to this by even sampling, as kernel/stocks.c does */

static char stocks_txt[4096], stocks_new[4096], stocks_syms[160];
static unsigned stocks_len;
static unsigned long stocks_at;
/* The open waits on this: short DNS and connect waits, as the Browser's own page view (browser.c show) uses, not the
   20 to 50 s WAN defaults, so a Wi-Fi with no internet costs a few seconds, not the desktop for a minute. */
static int get(const char *url, char **body, unsigned *n) {
    unsigned d = net_dns_wait_ticks, c = net_connect_wait_ticks;
    net_dns_wait_ticks = 300; net_connect_wait_ticks = 400;
    int st = browser_get(url, body, n);
    net_dns_wait_ticks = d; net_connect_wait_ticks = c;
    return st;
}

/* 30.57.0: "/gh/all|pr|issue/NAME" is Trippy's board: one search for what is open under a GitHub name, straight from GitHub on
   the Pi's own connection (no token: public repos, ten asks a minute). An app gives only the kind and the name, letters, digits
   and dashes; the host and the rest of the address are fixed here. url holds it, 0 when the path is none of the three. */
#ifdef FEEDS_TEST_PORT
#define GH_HOST FEEDS_HOST
#else
#define GH_HOST "https://api.github.com"
#endif
static int github_url(const char *path, char *url, unsigned cap) {
    static const char *const kind[3][2] = {{"/gh/all/", ""}, {"/gh/pr/", "+is:pr"}, {"/gh/issue/", "+is:issue"}};
    for (int k = 0; k < 3; k++) {
        const char *p = path, *w = kind[k][0]; while (*w && *p == *w) p++, w++;
        if (*w) continue;
        unsigned n = 0; while ((p[n] >= 'a' && p[n] <= 'z') || (p[n] >= 'A' && p[n] <= 'Z') || (p[n] >= '0' && p[n] <= '9') || p[n] == '-') n++;
        if (!n || n > 39 || p[n]) return 0;
        const char *part[5] = {GH_HOST "/search/issues?q=user:", p, "+state:open", kind[k][1], "&sort=updated&per_page=12"};
        unsigned o = 0; for (int i = 0; i < 5; i++) for (const char *c = part[i]; *c && o + 1 < cap; c++) url[o++] = *c;
        url[o] = 0; return 1;
    }
    return 0;
}
/* 30.41.0: an app's own GET (app_net.h, which has checked the path): the bytes put in out, or -errno as the PC answers. */
int feeds_get(const char *path, char *out, unsigned cap) {
    char url[sizeof FEEDS_HOST + 160]; unsigned k = 0;
    if (path[0] == '/' && path[1] == 'g' && path[2] == 'h' && path[3] == '/') {
        if (!github_url(path, url, sizeof url)) return -22;
    } else {
        for (const char *p = FEEDS_HOST; *p; p++) url[k++] = *p;
        while (*path && k < sizeof url - 1) url[k++] = *path++;
        url[k] = 0;
    }
    unsigned long mark = heap_mark();
    char *body = 0; unsigned n = 0;
    int st = get(url, &body, &n);
    if (n > cap) n = cap;
    if (st == 200 && body) for (unsigned i = 0; i < n; i++) out[i] = body[i];
    heap_release(mark);
    return st == 200 ? (int)n : st >= 100 && st <= 599 ? -st : -5;
}

static char *put(char *o, const char *end, unsigned v) {
    char t[12]; int n = 0;
    do t[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 11);
    while (n && o < end) *o++ = t[--n];
    return o;
}
/* One wire line into "i stale price prev time dprice dprev m p..": 0 when it is not a whole, sane quote. */
static int row(const char **pp, char **oo, const char *end, unsigned i) {
    unsigned v[4 + 64], c = 0;
    const char *p = *pp;
    while (c < 4 + 64) {
        unsigned x = 0, d = 0;
        while (*p >= '0' && *p <= '9' && d < 10) { x = x * 10 + (unsigned)(*p++ - '0'); d++; }
        if (!d) break;
        v[c++] = x;
        if (*p == ' ') p++; else break;
    }
    while (*p && *p != '\n') p++;
    if (*p) p++;
    *pp = p;
    unsigned n = c >= 4 ? v[3] : 0;
    if (c < 5 || n < 2 || n > 64 || c != 4 + n || !v[0] || !v[1]) return 0;
    unsigned m = n > PTS ? PTS : n;
    char *o = *oo;
    o = put(o, end, i); *o++ = ' '; *o++ = '0';
    for (unsigned k = 0; k < 3; k++) { *o++ = ' '; o = put(o, end, v[k]); }   /* price prev time */
    *o++ = ' '; o = put(o, end, v[0]); *o++ = ' '; o = put(o, end, v[1]);    /* the day's quote is this quote: range 0 */
    *o++ = ' '; o = put(o, end, m);
    for (unsigned j = 0; j < m; j++) { *o++ = ' '; o = put(o, end, v[4 + (m > 1 ? j * (n - 1) / (m - 1) : 0)]); }
    *o++ = '\n';
    *oo = o;
    return 1;
}
/* 7.7.0: Stocks' own watchlist (JT_SYS_FEED, ufile.c has checked it), or the Worker's default eight with none. 1 when
   a good reply was kept. */
int feeds_stocks_for(const char *syms) {   /* a good reply replaces the kept quotes; a failed one leaves the last good ones */
    if (!net_get_gateway()) { kputs("stocks: no network, no prices\n"); return 0; }
    unsigned same = 1, j = 0;
    for (const char *p = syms ? syms : ""; *p; p++, j++) if (j >= sizeof stocks_syms - 1 || stocks_syms[j] != *p) same = 0;
    if (same && stocks_syms[j]) same = 0;
    if (same && stocks_len && fresh(stocks_at, STOCKS_FRESH_S)) { kputs("stocks: prices still fresh, kept\n"); return 1; }
    static char url[160];
    unsigned u = 0;
    for (const char *p = STOCKS_URL; *p && u < sizeof url - 1; p++) url[u++] = *p;
    if (syms && *syms) { for (const char *p = "&symbols="; *p && u < sizeof url - 1; p++) url[u++] = *p; for (const char *p = syms; *p && u < sizeof url - 1; p++) url[u++] = *p; }
    url[u] = 0;
    unsigned long mark = heap_mark();
    char *body = 0; unsigned n = 0;
    int st = get(url, &body, &n), kept = 0;
    if (st == 200 && body && n) {
        char *o = stocks_new, *end = stocks_new + sizeof stocks_new;   /* a row is at most about 420 bytes: eight fit */
        const char *p = body;
        unsigned good = 0;
        *o++ = 'r'; *o++ = ' '; *o++ = '0'; *o++ = ' '; *o++ = '0'; *o++ = '\n';
        for (unsigned i = 0; i < ROWS && *p && end - o > 480; i++) good += (unsigned)row(&p, &o, end, i);
        if (good) {
            stocks_len = (unsigned)(o - stocks_new); for (unsigned k = 0; k < stocks_len; k++) stocks_txt[k] = stocks_new[k]; kept = 1;
            unsigned k = 0; for (const char *q = syms ? syms : ""; *q && k < sizeof stocks_syms - 1; q++) stocks_syms[k++] = *q;
            stocks_syms[k] = 0; stocks_at = cnt_now();
        }
        kputs(good ? "stocks: live prices fetched\n" : "stocks: the reply held no prices\n");
    } else kputs("stocks: could not fetch prices\n");
    heap_release(mark);
    return kept;
}
void feeds_stocks(void) { feeds_stocks_for(0); }
static char weather_txt[1024];
static unsigned weather_len;
static unsigned long weather_at;
static int weather_get(const char *url, char *out, unsigned cap) {   /* WEATHER.TXT's lines into out: their length, 0 when they did not come */
    unsigned long mark = heap_mark();
    char *body = 0; unsigned n = 0;
    int st = get(url, &body, &n);
    int ok = st == 200 && body && n > 5 && n < cap && body[0] == 'c' && body[1] == 'i' && body[2] == 't' && body[3] == 'y' && body[4] == ' ';
    for (unsigned i = 0; ok && i < n; i++) if ((unsigned char)body[i] < ' ' && body[i] != '\n') ok = 0;   /* text lines only */
    for (unsigned i = 0; ok && i < n; i++) out[i] = body[i];
    heap_release(mark);
    return ok ? (int)n : 0;
}
int feeds_weather_of(const char *town, char *out, unsigned cap) {   /* 26.24.0, Samantha: letters, spaces, - and ' only (samlocal.h) */
    char url[sizeof WEATHER_URL + 6 + 3 * 40]; unsigned k = 0;
    if (!net_get_gateway()) return 0;
    for (const char *p = WEATHER_URL "?city="; *p; p++) url[k++] = *p;
    for (; *town && k + 4 < sizeof url; town++) { if (*town == ' ') { url[k++] = '%'; url[k++] = '2'; url[k++] = '0'; } else url[k++] = *town; }
    url[k] = 0;
    return weather_get(url, out, cap);
}
/* 30.4.0: the town the person told Samantha to show (TOWN.TXT, samfiles.h); none is wherever the Pi is. Read here, on the desktop's
   own time and never in the fetch beside it; a reading for another town is not shown as this one's. */
unsigned town_get(char *out);   /* ufile.c */
static char weather_town[41];
static void weather_where(void) {
    char t[41]; unsigned i = 0; town_get(t);
    while (t[i] && t[i] == weather_town[i]) i++;
    if (t[i] == weather_town[i]) return;
    for (i = 0; (weather_town[i] = t[i]); i++) ;
    weather_len = 0;
}
int feeds_weather_put(const char *txt) {   /* a reading Samantha fetched for the town she has just kept */
    unsigned n = 0; weather_where(); while (txt[n] && n < sizeof weather_txt) n++;
    for (unsigned i = 0; i < n; i++) weather_txt[i] = txt[i];
    weather_len = n; weather_at = cnt_now(); return 1;
}
int feeds_weather_stale(void) { weather_where(); return net_get_gateway() && !(weather_len && fresh(weather_at, WEATHER_FRESH_S)); }
void app_reload(const char *name);   /* appwin.c */
static void weather_fetch(void) {   /* 30.28.1: beside the desktop (nettask.c); an open Weather is told to read again */
    int n = weather_town[0] ? feeds_weather_of(weather_town, weather_txt, sizeof weather_txt) : weather_get(WEATHER_URL, weather_txt, sizeof weather_txt);
    if (n) { weather_len = (unsigned)n; weather_at = cnt_now(); app_reload("weather"); }
    kputs(n ? "weather: live reading fetched\n" : "weather: could not fetch a reading\n");
}
void feeds_weather(void) {   /* the same: a failed fetch keeps the last good reading. Samantha's: she reads it straight after */
    if (!net_get_gateway()) { kputs("weather: no network, no reading\n"); return; }
    if (weather_len && fresh(weather_at, WEATHER_FRESH_S)) { kputs("weather: reading still fresh, kept\n"); return; }
    weather_fetch();
}
/* 30.28.1: the TLS handshake held the whole Pi 6 to 7 s as Weather opened (the board, 2026-12-20). It opens at once now, with the
   last reading or none, and redraws when this one comes. With the one task taken (Samantha mid-answer), as before. */
static void weather_open(void) {
    if (!net_get_gateway() || (weather_len && fresh(weather_at, WEATHER_FRESH_S))) { feeds_weather(); return; }
    if (nettask_start(weather_fetch)) { kputs("weather: fetching beside the desktop\n"); return; }
    weather_fetch();
}
/* ufile.c's readfile: STOCKS.TXT or WEATHER.TXT from RAM when a fetch kept one; -1 sends it on to the card. */
static int named(const char *leaf, const char *w) {
    unsigned i = 0;
    for (; w[i]; i++) { char a = leaf[i]; if (a >= 'a' && a <= 'z') a -= 32; if (a != w[i]) return 0; }
    return !leaf[i];
}
int feeds_read(const char *leaf, char *buf, unsigned cap) {
    const char *src; unsigned len;
    if (named(leaf, "STOCKS.TXT")) { src = stocks_txt; len = stocks_len; }
    else if (named(leaf, "WEATHER.TXT")) { src = weather_txt; len = weather_len; }
    else return -1;
    if (!len) return -1;
    unsigned k = len < cap ? len : cap;
    for (unsigned j = 0; j < k; j++) buf[j] = src[j];
    return (int)k;
}
void feeds_for(const char *app) {   /* appwin.c's app_go, before an app starts: the data it reads, fetched now */
    if (named(app, "WEATHER")) { weather_where(); weather_open(); }   /* 7.7.0: Stocks asks itself (JT_SYS_FEED), with its own watchlist */
}
