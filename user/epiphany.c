/* epiphany: markets, portfolio, the Autopilot rule and a macro brief, as a
 * real ring-3 program.
 *
 * The nineteenth app to leave the kernel (roadmap 2.0), done
 * the way user/curbfind.c was. Same four tabs the old kernel/epiphany.h drew in
 * ring 0: Markets (a 40-ticker watchlist you add to and remove from, plus
 * crypto, commodities and fear and greed), Portfolio (five holdings valued
 * off the same prices, P/L, an allocation bar, +/- edits shares), Autopilot
 * and Situation (macro pulse and a brief). The / command bar runs
 * "TICKER GP" and "TICKER DES".
 *
 * Autopilot (16.3.0) replaced the random-walk Simulator, whose mean-reversion
 * readout said the opposite of what the real Epiphany (nulljosh/epiphany)
 * found. It shows that app's one trading rule, from its WHITEPAPER.md: hold
 * SSO while the S&P 500 is above its 200-day average, else BIL, trading only
 * when the side flips. /api/trend works out the side, the days on it, both
 * funds and 60 days of SPY against its average; offline it is a labelled
 * sample. tools/apps-upstream.json tracks how far this copy is behind.
 *
 * Live prices come from joshuatree.jaybulb.com/api/quotes through
 * SYS_HTTP_GET (387), one "SYM price prev" line per ticker, about 700
 * bytes, well inside JT_HTTP_BODY_MAX. Any failure leaves the compiled-in
 * prices on screen and the hint line says offline.
 *
 * The one thing that did not move: the GP chart used to draw Stocks' intraday
 * series (stx_data), which only the kernel holds and which cannot cross
 * the 2 KB syscall body (eight symbols of 64 points is about 3 KB). Here GP
 * draws previous close to last price, a straight line from the two numbers
 * /api/quotes does carry, and says so under the chart. It works for all 40
 * tickers, where the old chart only covered eight. Market cap and P/E in DES
 * still show for those eight, from a compiled-in table.
 *
 * 18.4.0: price alerts, the real app's AlertWatcher (user/epiphany_alerts.h):
 * "AAPL ABOVE 250", "AAPL BELOW 220" or "NVDA MOVE 5" in the command bar sets
 * one (the same ticker and kind again replaces it), "AAPL OFF" clears a
 * ticker's. After every live fetch, once a minute, each alert whose price is
 * crossed or whose day's move is that big fires once: jt_notify, and
 * "epiphany: alert AAPL: above $250.00, now $262.30" on serial. Sample prices
 * never fire one. Eight at most, while the app is open. The PC kernel has
 * no menu bar notices, so a fired alert also shows in red in the command bar,
 * "Alert hit, AAPL: above $600.00, now $612.30", until / opens the bar again.
 *
 * 18.6.0: the real app's Situation map, as a list. Its earthquakes layer
 * (server/api/earthquakes.js) through worker.js's /api/quakes: the past day's
 * M2.5 and up within 500 km of wherever the machine is (Cloudflare's own
 * lookup, as Weather does), newest first, five at most, beside the macro
 * pulse with magnitude, place, distance and age. Fetched as the app opens and
 * on r; "epiphany: quakes 2 near Vancouver" on serial, or the fetch's error.
 *
 * 18.7.0: the map's weather warnings layer (server/api/weather-alerts.js)
 * through worker.js's /api/wxalerts: Environment Canada's warnings where the
 * machine is in Canada, the US Weather Service's in the US, worst first,
 * three at most, under the earthquakes with a red, orange or yellow mark.
 * "epiphany: warnings 1 near Vancouver" on serial, or the fetch's error.
 *
 * Type: the antialiased libjt face. Every state change writes
 * one serial line, which the checks read, and the command bar keeps the
 * "epicmd=" markers tools/checks/epiphany-cmdbar-check.py asserts on.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "epiphany_alerts.h"

#if defined(__i386__)   /* 30.41.0: each colour is a pair, Dark's first, as in Coda; the PC has no JT_SYS_THEME, so it stays Light */
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BG     (dark ? 0x001C1C1Eu : 0x00FAF8F6u) /* GUI_BG */
#define INK    (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define MUTED  (dark ? 0x00AEAEB2u : 0x00807468u)
#define GREEN  (dark ? 0x0032D74Bu : 0x0041854Bu)
#define RED    (dark ? 0x00FF6961u : 0x00B51616u)
#define RULE   (dark ? 0x0038383Au : 0x00E0D8CEu)
#define SELBG  (dark ? 0x002F2F31u : 0x00E2D9CCu)
#define ACCENT 0x000A84FF
#define TOP    8
#define ORANGE 0x00E8710A /* 18.7.0: the warning marks, as Environment Canada colours them */
#define YELLOW 0x00F2C200

typedef struct { const char *sym, *name; int price, bp; } row_t; /* price x100, change in basis points */

#define POOL_N 40
static row_t pool[POOL_N] JT_DATA = {
    {"AAPL", "Apple", 23800, 106}, {"MSFT", "Microsoft", 41900, -43}, {"GOOGL", "Alphabet", 14200, 252},
    {"AMZN", "Amazon", 19100, -164}, {"TSLA", "Tesla", 24200, 372}, {"NVDA", "NVIDIA", 12800, 330},
    {"META", "Meta", 58000, -109}, {"NFLX", "Netflix", 66000, 182}, {"AMD", "AMD", 15600, 290},
    {"DIS", "Disney", 9800, -60}, {"JPM", "JPMorgan", 21500, 45}, {"COIN", "Coinbase", 24800, 540},
    {"SHOP", "Shopify", 8900, 210}, {"UBER", "Uber", 7400, -85}, {"INTC", "Intel", 2300, -120},
    {"CRM", "Salesforce", 27000, 80}, {"ORCL", "Oracle", 16500, 140}, {"ADBE", "Adobe", 46000, -70},
    {"PYPL", "PayPal", 7200, 30}, {"SQ", "Block", 6800, 190}, {"ABNB", "Airbnb", 13500, -40},
    {"SNOW", "Snowflake", 12000, 260}, {"PLTR", "Palantir", 4200, 410}, {"BA", "Boeing", 17500, -150},
    {"GS", "Goldman Sachs", 52000, 60}, {"BAC", "Bank of America", 4100, 25}, {"V", "Visa", 29000, 50},
    {"MA", "Mastercard", 47000, 40}, {"WMT", "Walmart", 8200, 70}, {"COST", "Costco", 89000, 30},
    {"KO", "Coca-Cola", 6300, -10}, {"PEP", "PepsiCo", 16800, -20}, {"NKE", "Nike", 7800, -130},
    {"SBUX", "Starbucks", 9600, 90}, {"MCD", "McDonald's", 29500, 15}, {"XOM", "Exxon", 11800, 110},
    {"CVX", "Chevron", 15500, 95}, {"PFE", "Pfizer", 2800, -45}, {"JNJ", "Johnson & Johnson", 16000, 20},
    {"UNH", "UnitedHealth", 52500, -210},
};
/* Market cap in billions and P/E x10 for the first eight pool tickers. */
static const struct { int cap_b, pe_x10; } FUND[8] = {
    {3600, 312}, {3100, 350}, {1750, 245}, {2000, 340}, {780, 610}, {3100, 550}, {1480, 280}, {290, 470},
};
static const row_t ALT[] = {
    {"BTC", "Bitcoin", 6420000, 210}, {"ETH", "Ethereum", 245000, -140},
    {"GC", "Gold", 265000, 35}, {"CL", "WTI Crude", 7240, -90}, {"SI", "Silver", 3120, 120},
};
#define ALT_N 5
static const char *TAB_NAME[4] = {"Markets", "Portfolio", "Autopilot", "Situation"};
#define HOLD_N 5
static struct { int pool; int shares; int cost; } hold[HOLD_N] JT_DATA = {
    {0, 40, 19500}, {1, 12, 38000}, {2, 25, 11800}, {4, 10, 26000}, {5, 30, 9200},
};

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static char body[JT_HTTP_BODY_MAX] JT_DATA;
static int watch[POOL_N] JT_DATA;
static int scroll_top JT_DATA, adding JT_DATA, live JT_DATA;
static int tab JT_DATA, sel JT_DATA;

/* autopilot: SPY against its 200-day average, prices in cents */
#define AP_PTS 60
static int ap_live JT_DATA, ap_spy JT_DATA, ap_ma JT_DATA, ap_sso JT_DATA, ap_since JT_DATA, ap_exact JT_DATA, ap_logged JT_DATA;
static int ap_q[2][2] JT_DATA;   /* SSO then BIL: price, previous close */
static int ap_c[AP_PTS] JT_DATA, ap_m[AP_PTS] JT_DATA, ap_n JT_DATA;
static int ap_tc[AP_PTS] JT_DATA, ap_tm[AP_PTS] JT_DATA;   /* a fetch parses into these, then commits whole */

/* command bar */
#define CMD_MAX 24
#define V_NONE 0
#define V_GP   1
#define V_DES  2
static char cmd_buf[CMD_MAX + 1] JT_DATA, cmd_err[40] JT_DATA, cmd_note[64] JT_DATA;   /* cmd_note: 18.4.0, the alert just set (64: cat stops at 62) */
static char fired[64] JT_DATA;   /* 18.11.1: the last alert that fired, in red in the command bar until / */
static struct ea_alert alerts[EA_MAX] JT_DATA;
static int nalerts JT_DATA;
#define QK_MAX 5   /* 18.6.0: /api/quakes sends five at most */
static struct { int mag10, km, mins; char place[48]; } qk[QK_MAX] JT_DATA;
static int qk_n JT_DATA, qk_live JT_DATA;
static int mood JT_DATA, mood_live JT_DATA;   /* 30.30.0: the fear and greed score; the sample 62 until /api/mood answers */
static char qk_near[24] JT_DATA;
#define WX_MAX 3   /* 18.7.0: /api/wxalerts sends three at most */
static struct { int rank; char text[64]; } wx[WX_MAX] JT_DATA;
static int wx_n JT_DATA, wx_live JT_DATA, wx_none JT_DATA;
static char wx_near[24] JT_DATA;
static int cmd_len JT_DATA, cmd_focus JT_DATA, cmd_view JT_DATA, cmd_idx JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* 30.41.0: hires.h, logical pixels, sharp at scale 2 */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int text(const char *s, int x, int y, unsigned fg) { return jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static void right(const char *s, int xr, int y, unsigned fg) { text(s, xr - jt_text_width(JT_FACE_BODY, s), y, fg); }
/* Draw s at (x, y) cut with "..." so it never runs past maxw pixels. */
static void text_fit(const char *s, int x, int y, int maxw, unsigned fg) {
    char out[128]; int n = 0;
    while (s[n] && n < (int)sizeof out - 4) { out[n] = s[n]; n++; }
    out[n] = 0;
    if (s[n] || jt_text_width(JT_FACE_BODY, out) > maxw) {
        while (n > 0) {
            out[n] = '.'; out[n + 1] = '.'; out[n + 2] = '.'; out[n + 3] = 0;
            if (jt_text_width(JT_FACE_BODY, out) <= maxw) break;
            out[--n] = 0;
        }
    }
    text(out, x, y, fg);
}
static void pset(int x, int y, unsigned c) { jt_pixel(&win, x, y, c); }
static void line(int x0, int y0, int x1, int y1, unsigned c) { /* Bresenham, two pixels thick */
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        pset(x0, y0, c); pset(x0, y0 + 1, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void plot(int x, int y, int w, int h, const int *v, int n, int lo, int hi, unsigned c) {
    int px = x, py = y + h - 1 - (int)((long)(v[0] - lo) * (h - 1) / (hi - lo));
    for (int i = 1; i < n; i++) {
        int cx = x + i * (w - 1) / (n - 1), cy = y + h - 1 - (int)((long)(v[i] - lo) * (h - 1) / (hi - lo));
        line(px, py, cx, cy, c); px = cx; py = cy;
    }
}
static void span(const int *v, int n, int *lo, int *hi) { for (int i = 0; i < n; i++) { if (v[i] < *lo) *lo = v[i]; if (v[i] > *hi) *hi = v[i]; } }
static void chart(int x, int y, int w, int h, const int *v, int n, unsigned c) {
    if (n < 2) return;
    int lo = v[0], hi = v[0];
    span(v, n, &lo, &hi);
    if (hi - lo < 4) { hi += 2; lo -= 2; }
    plot(x, y, w, h, v, n, lo, hi, c);
}

static int cat(char *b, int p, const char *s) { while (*s && p < 62) b[p++] = *s++; b[p] = 0; return p; }
static int itoa10(int v, char *buf) {
    char tmp[12]; int tn = 0, n = 0; unsigned u = v < 0 ? (unsigned)(-v) : (unsigned)v;
    if (v < 0) buf[n++] = '-';
    do { tmp[tn++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static void say(const char *pfx, int a) {
    char l[64]; int n = cat(l, 0, pfx);
    n += itoa10(a, l + n); l[n++] = '\n';
    jt_write(1, l, (unsigned)n);
}
static void price_fmt(int x100, char *b) { /* "1,234.56" */
    int dollars = x100 / 100, cents = x100 % 100, p = 0;
    if (dollars == 0) b[p++] = '0';
    else {
        char t[12]; int ti = 0;
        while (dollars > 0) { t[ti++] = (char)('0' + dollars % 10); dollars /= 10; }
        while (ti > 0) { b[p++] = t[--ti]; if (ti > 0 && ti % 3 == 0) b[p++] = ','; }
    }
    b[p++] = '.'; b[p++] = (char)('0' + cents / 10); b[p++] = (char)('0' + cents % 10); b[p] = 0;
}
static void money(int x100, char *b) {
    int p = cat(b, 0, x100 < 0 ? "-$" : "$");
    char t[24]; price_fmt(x100 < 0 ? -x100 : x100, t); cat(b, p, t);
}
static void pct(int bp, char *b) { int p = cat(b, 0, bp < 0 ? "-" : "+"); char t[24]; price_fmt(bp < 0 ? -bp : bp, t); p = cat(b, p, t); cat(b, p, "%"); }
static unsigned col(int v) { return v >= 0 ? GREEN : RED; }

static int nth(int want, int k) { for (int i = 0; i < POOL_N; i++) if (!!watch[i] == want && k-- == 0) return i; return -1; }
static int count(int want) { int n = 0; for (int i = 0; i < POOL_N; i++) n += !!watch[i] == want; return n; }
static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static int streq_ci(const char *a, const char *b) { while (*a && *b) { if (up(*a) != up(*b)) return 0; a++; b++; } return *a == *b; }
static int find_pool(const char *sym) { for (int i = 0; i < POOL_N; i++) if (streq_ci(sym, pool[i].sym)) return i; return -1; }

static void alerts_fire(void);
/* "SYM price prev" per line from /api/quotes; a 0 price keeps the last number. */
static void fetch_quotes(void) {
    live = 0;
    int n = jt_http_get("/api/quotes", body, sizeof(body) - 1);
    say("epiphany: fetch ", n);
    if (n <= 0 || n >= (int)sizeof(body) - 1) return;
    body[n] = 0;
    for (const char *p = body; *p;) {
        char sym[8]; int si = 0, price = 0, prev = 0;
        while (*p && *p != ' ' && *p != '\n' && si < 7) sym[si++] = *p++;
        sym[si] = 0;
        if (*p == ' ') { p++; while (*p >= '0' && *p <= '9') price = price * 10 + (*p++ - '0'); }
        if (*p == ' ') { p++; while (*p >= '0' && *p <= '9') prev = prev * 10 + (*p++ - '0'); }
        while (*p && *p != '\n') p++;
        if (*p) p++;
        if (price <= 0 || prev < 100) continue;
        int i = find_pool(sym);
        if (i < 0) continue;
        pool[i].price = price;
        pool[i].bp = (price - prev) * 100 / (prev / 100); /* no 64-bit divide without libgcc */
        live++;
    }
    alerts_fire();
}

/* ---- autopilot ---- */
/* The offline face: a labelled sample, never passed off as today's market. */
static void ap_sample(void) {
    ap_live = 0; ap_spy = 68250; ap_ma = 61840; ap_sso = 1; ap_since = 143; ap_exact = 1;
    ap_q[0][0] = 11420; ap_q[0][1] = 11310; ap_q[1][0] = 9155; ap_q[1][1] = 9154;
    ap_n = AP_PTS;
    for (int i = 0; i < AP_PTS; i++) { ap_c[i] = 64100 + i * 70 + ((i * 37) % 11 - 5) * 90; ap_m[i] = 60600 + i * 21; }
    ap_c[AP_PTS - 1] = ap_spy; ap_m[AP_PTS - 1] = ap_ma;
}
static const char *num(const char *p, int *v) {
    int x = 0;
    while (*p == ' ') p++;
    while (*p >= '0' && *p <= '9') { if (x < 100000000) x = x * 10 + (*p - '0'); p++; }
    *v = x; return p;
}
static int key_is(const char *p, const char *k) { while (*k) if (*p++ != *k++) return 0; return *p == ' '; }
static int nums(const char *p, int *out) { int n = 0; while (*p == ' ' && n < AP_PTS) { p = num(p, &out[n]); if (out[n] > 0) n++; } return n; }
/* /api/trend's lines (worker.js, handleTrend); anything missing keeps what is on screen. */
static void fetch_trend(void) {
    int n = jt_http_get("/api/trend", body, sizeof(body) - 1);
    say("epiphany: trend fetch ", n);
    if (n <= 0 || n >= (int)sizeof(body) - 1) return;
    body[n] = 0;
    int have = 0, spy = 0, ma = 0, side = -1, since = 0, exact = 0, q[2][2] = {{0, 0}, {0, 0}}, cn = 0, mn = 0;
    for (const char *p = body; *p;) {
        if (key_is(p, "have")) num(p + 4, &have);
        else if (key_is(p, "spy")) num(num(p + 3, &spy), &ma);
        else if (key_is(p, "side")) side = p[5] == 'S' ? 1 : p[5] == 'B' ? 0 : -1;
        else if (key_is(p, "since")) num(num(p + 5, &since), &exact);
        else if (key_is(p, "sso")) num(num(p + 3, &q[0][0]), &q[0][1]);
        else if (key_is(p, "bil")) num(num(p + 3, &q[1][0]), &q[1][1]);
        else if (key_is(p, "c")) cn = nums(p + 1, ap_tc);
        else if (key_is(p, "m")) mn = nums(p + 1, ap_tm);
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    if (have != 1 || spy <= 0 || ma < 100 || side < 0 || q[0][1] < 100 || q[1][1] < 100 || cn < 2 || cn != mn) return;
    ap_spy = spy; ap_ma = ma; ap_sso = side; ap_since = since; ap_exact = exact;
    for (int i = 0; i < 2; i++) { ap_q[i][0] = q[i][0]; ap_q[i][1] = q[i][1]; }
    for (int i = 0; i < cn; i++) { ap_c[i] = ap_tc[i]; ap_m[i] = ap_tm[i]; }
    ap_n = cn; ap_live = 1;
}

/* 30.30.0: /api/mood (worker.js, handleMood): "have 1", then "mood SCORE". Anything else keeps what is on screen. */
static const char *mood_word(int v) {   /* the real app's bounds (server/api/fear-greed.js, ratingFor) */
    return v < 25 ? "Extreme fear" : v < 45 ? "Fear" : v <= 55 ? "Neutral" : v < 75 ? "Greed" : "Extreme greed";
}
static void fetch_mood(void) {
    int n = jt_http_get("/api/mood", body, sizeof(body) - 1);
    say("epiphany: mood fetch ", n);
    if (n <= 0 || n >= (int)sizeof(body) - 1) return;
    body[n] = 0;
    int have = 0, v = -1;
    for (const char *p = body; *p;) {
        if (key_is(p, "have")) num(p + 4, &have);
        else if (key_is(p, "mood")) num(p + 4, &v);
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    if (have != 1 || v < 0 || v > 100) return;
    mood = v; mood_live = 1;
    say("epiphany: mood ", mood);
}

/* 18.6.0: /api/quakes (worker.js, handleQuakes): "have 1", "near CITY", then "q MAGx10 KM MINUTES PLACE".
   Anything but "have 1" keeps what is on screen. */
static int copy_line(const char *s, char *out, int cap) {   /* the rest of the line, printable ASCII only, bounded */
    int i = 0; while (*s == ' ') s++;
    for (; *s && *s != '\n'; s++) if (*s >= ' ' && *s <= '~' && i < cap - 1) out[i++] = *s;
    out[i] = 0; return i;
}
static void fetch_quakes(void) {
    int n = jt_http_get("/api/quakes", body, sizeof(body) - 1);
    say("epiphany: quakes fetch ", n);
    if (n <= 0 || n >= (int)sizeof(body) - 1) return;
    body[n] = 0;
    if (!key_is(body, "have") || body[5] != '1') return;
    qk_n = 0; qk_near[0] = 0;
    for (const char *p = body; *p;) {
        if (key_is(p, "near")) copy_line(p + 4, qk_near, (int)sizeof qk_near);
        else if (key_is(p, "q") && qk_n < QK_MAX) {
            const char *s = num(num(num(p + 1, &qk[qk_n].mag10), &qk[qk_n].km), &qk[qk_n].mins);
            if (copy_line(s, qk[qk_n].place, (int)sizeof qk[qk_n].place) && qk[qk_n].mag10 > 0) qk_n++;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    qk_live = 1;
    char l[64]; int k = cat(l, 0, "epiphany: quakes "); k += itoa10(qk_n, l + k); k = cat(l, k, " near "); k = cat(l, k, qk_near[0] ? qk_near : "you");
    l[k++] = '\n'; jt_write(1, l, (unsigned)k);
}

/* 18.7.0: /api/wxalerts (worker.js, handleWxAlerts): "have 1", "near CITY", "src ec|nws|none", then
   "w RANK TEXT" (3 red, 2 orange, 1 yellow). Anything but "have 1" keeps what is on screen. */
static void fetch_wx(void) {
    int n = jt_http_get("/api/wxalerts", body, sizeof(body) - 1);
    say("epiphany: warnings fetch ", n);
    if (n <= 0 || n >= (int)sizeof(body) - 1) return;
    body[n] = 0;
    if (!key_is(body, "have") || body[5] != '1') return;
    wx_n = 0; wx_near[0] = 0; wx_none = 0;
    for (const char *p = body; *p;) {
        if (key_is(p, "near")) copy_line(p + 4, wx_near, (int)sizeof wx_near);
        else if (key_is(p, "src")) wx_none = p[4] == 'n' && p[5] == 'o';
        else if (key_is(p, "w") && wx_n < WX_MAX) {
            const char *s = num(p + 1, &wx[wx_n].rank);
            if (wx[wx_n].rank >= 1 && wx[wx_n].rank <= 3 && copy_line(s, wx[wx_n].text, (int)sizeof wx[wx_n].text)) wx_n++;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    wx_live = 1;
    char l[64]; int k = cat(l, 0, "epiphany: warnings "); k += itoa10(wx_n, l + k); k = cat(l, k, " near "); k = cat(l, k, wx_near[0] ? wx_near : "you");
    l[k++] = '\n'; jt_write(1, l, (unsigned)k);
}

/* ---- command bar ---- */
static int cmd_split(const char *in, char *ticker, char *code) {
    int len = slen(in), sp = -1;
    for (int i = len - 1; i >= 0; i--) if (in[i] == ' ') { sp = i; break; }
    if (sp <= 0 || sp >= len - 1) return 0;
    int ti = 0; for (int i = 0; i < sp && ti < 7; i++) ticker[ti++] = up(in[i]); ticker[ti] = 0;
    int ci = 0; for (int i = sp + 1; i < len && ci < 7; i++) code[ci++] = up(in[i]); code[ci] = 0;
    return ti > 0 && ci > 0;
}
static void emit(const char *pfx, const char *a, const char *b) {
    char l[64]; int n = cat(l, 0, pfx); n = cat(l, n, a);
    if (b) { n = cat(l, n, " "); n = cat(l, n, b); }
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
/* 18.4.0: the bar's words, at most three of up to eleven characters each; 4 when there are more or one is longer */
static int tokens(const char *in, char t[3][12]) {
    int n = 0, k = 0;
    for (;; in++) {
        if (*in == ' ' || !*in) { if (k) { t[n][k] = 0; n++; k = 0; } if (!*in) return n; continue; }
        if (n == 3 || k >= 11) return 4;
        t[n][k++] = up(*in);
    }
}
/* Every alert that fires on these prices: once each, and only on live ones (ea_next). */
static void alerts_fire(void) {
    int pr[POOL_N], bp[POOL_N];
    for (int i = 0; i < POOL_N; i++) { pr[i] = pool[i].price; bp[i] = pool[i].bp; }
    for (int i; (i = ea_next(alerts, nalerts, live, pr, bp)) >= 0;) {
        char s[40], l[64]; ea_summary(&alerts[i], s);
        int p = cat(l, 0, pool[alerts[i].pool].sym); p = cat(l, p, ": "); p = cat(l, p, s); p = cat(l, p, ", now $");
        if (p < 50) p += ea_fmt(pool[alerts[i].pool].price, l + p);
        jt_notify(l);   /* a menu bar notice where the kernel has them; the i386 one has none */
        cat(fired, cat(fired, 0, "Alert hit, "), l);   /* 18.11.1: so it shows in the window itself */
        emit("epiphany: alert ", l, 0);
    }
}
static void alert_set(char t[3][12]) {
    int idx = find_pool(t[0]), kind = ea_kind(t[1]), v = 0;
    if (idx < 0) { int p = cat(cmd_err, 0, "Unknown ticker: "); cat(cmd_err, p, t[0]); emit("epicmd=unknown_ticker:", t[0], 0); return; }
    if (!ea_num(t[2], &v) || (kind == EA_MOVE && v > 10000)) {
        cat(cmd_err, 0, kind == EA_MOVE ? "A move is a percent: NVDA MOVE 5" : "A price: AAPL ABOVE 250");
        emit("epicmd=bad_number:", t[2], 0); return;
    }
    int i = ea_add(alerts, &nalerts, idx, kind, v);
    if (i < 0) { cat(cmd_err, 0, "8 alerts at most: AAPL OFF clears"); emit("epicmd=alerts_full:", t[0], 0); return; }
    cmd_err[0] = 0; watch[idx] = 1;
    char s[40]; ea_summary(&alerts[i], s);
    int p = cat(cmd_note, 0, "Alert: "); p = cat(cmd_note, p, t[0]); p = cat(cmd_note, p, " "); cat(cmd_note, p, s);
    emit("epicmd=alert:", t[0], s);
    alerts_fire();   /* already true on live prices: it fires now, as the real app's next check would */
}
static void alert_off(const char *ticker) {
    int idx = find_pool(ticker);
    if (idx < 0) { int p = cat(cmd_err, 0, "Unknown ticker: "); cat(cmd_err, p, ticker); emit("epicmd=unknown_ticker:", ticker, 0); return; }
    char n[12]; itoa10(ea_clear(alerts, &nalerts, idx), n);
    cmd_err[0] = 0;
    int p = cat(cmd_note, 0, "Alerts off: "); p = cat(cmd_note, p, ticker); p = cat(cmd_note, p, " ("); p = cat(cmd_note, p, n); cat(cmd_note, p, ")");
    emit("epicmd=alerts_off:", ticker, n);
}
static void cmd_run(void) {
    cmd_buf[cmd_len] = 0;
    cmd_note[0] = 0;
    {
        char t[3][12]; int nt = tokens(cmd_buf, t);
        if (nt == 3 && ea_kind(t[1])) { alert_set(t); return; }
        if (nt == 2 && streq_ci(t[1], "OFF")) { alert_off(t[0]); return; }
    }
    char ticker[8], code[8];
    if (!cmd_split(cmd_buf, ticker, code)) { cat(cmd_err, 0, "Type TICKER CODE, e.g. AAPL GP"); return; }
    int id = streq_ci(code, "GP") ? V_GP : streq_ci(code, "DES") ? V_DES : V_NONE;
    if (id == V_NONE) { int p = cat(cmd_err, 0, "Unknown code: "); cat(cmd_err, p, code); emit("epicmd=unknown_code:", code, 0); return; }
    int idx = find_pool(ticker);
    if (idx < 0) { int p = cat(cmd_err, 0, "Unknown ticker: "); cat(cmd_err, p, ticker); emit("epicmd=unknown_ticker:", ticker, 0); return; }
    cmd_err[0] = 0;
    watch[idx] = 1; /* GP and DES both put the ticker on the watchlist */
    cmd_view = id; cmd_idx = idx;
    emit("epicmd=run:", ticker, code);
}

/* ---- drawing ---- */
static void draw_head(const row_t *s, int x, int y) {
    char b[64];
    text(s->sym, x, y, MUTED); text(s->name, x, y + 22, INK);
    price_fmt(s->price, b); text(b, x, y + 50, INK);
    pct(s->bp, b); text(b, x + 140, y + 50, col(s->bp));
}
static void draw_gp(int x, int y, int w, int h) {
    const row_t *s = &pool[cmd_idx];
    draw_head(s, x, y);
    int ch = h - 90; if (ch < 60) ch = 60;
    rect(x, y + 74, w, 1, RULE);
    int prev = (int)((long)s->price * 10000 / (10000 + s->bp)), v[2] = {prev, s->price};
    chart(x, y + 82, w, ch, v, 2, col(s->bp));
    text_fit("Previous close to last price. Intraday history is not in ring 3 yet.", x, y + 82 + ch + 14, w, MUTED);
}
static void draw_des(int x, int y) {
    const row_t *s = &pool[cmd_idx]; char b[64];
    draw_head(s, x, y);
    if (cmd_idx < 8) {
        text("Market cap", x, y + 88, MUTED);
        itoa10(FUND[cmd_idx].cap_b, b); cat(b, slen(b), "B"); text(b, x, y + 108, INK);
        text("P/E", x + 200, y + 88, MUTED);
        int p = itoa10(FUND[cmd_idx].pe_x10 / 10, b); b[p++] = '.'; b[p++] = (char)('0' + FUND[cmd_idx].pe_x10 % 10); b[p] = 0;
        text(b, x + 200, y + 108, INK);
    } else text("Market cap and P/E unavailable for this ticker.", x, y + 88, MUTED);
}
static void draw_markets(int x, int y, int w) {
    char b[64];
    int narrow = w < 560;   /* a phone: one full-width list, the side column would collide with it */
    int cw = narrow ? w - 8 : (w - 32) / 2, x2 = x + cw + 32;
    text(adding ? "Add to watchlist (enter or space adds, esc cancels)" : "Watchlist", x, y, adding ? ACCENT : MUTED);
    int want = adding ? 0 : 1, n = count(want);
    int vis = ((int)win.height - y - (narrow ? 100 : 84)) / 22; /* 30.41.0: a narrow list keeps a row for its keys; rows end above the command bar rule */ if (vis < 3) vis = 3;
    if (sel < scroll_top) scroll_top = sel;
    if (sel >= scroll_top + vis) scroll_top = sel - vis + 1;
    if (scroll_top > n - vis) scroll_top = n - vis;
    if (scroll_top < 0) scroll_top = 0;
    if (n == 0) text(adding ? "Everything is already watched" : "Empty, press a to add", x, y + 24, MUTED);
    if (!adding && n) { itoa10(n, b); cat(b, slen(b), " watched"); right(b, x + cw, y, MUTED); }
    for (int r = scroll_top; r < n && r < scroll_top + vis; r++) {
        const row_t *s = &pool[nth(want, r)]; int ry = y + 24 + (r - scroll_top) * 22;
        if (r == sel) rect(x - 8, ry - 4, cw + 16, 22, SELBG);
        text(s->sym, x, ry, INK);
        price_fmt(s->price, b); right(b, x + cw - (narrow ? 76 : 90), ry, INK);
        pct(s->bp, b); right(b, x + cw, ry, col(s->bp));
    }
    if (narrow) { if (!adding) text("a add   d remove", x, y + 24 + vis * 22 + 4, MUTED); return; }
    text("Crypto and commodities", x2, y, MUTED);
    for (int i = 0; i < ALT_N; i++) {
        int ry = y + 24 + i * 22;
        text(ALT[i].sym, x2, ry, INK);
        price_fmt(ALT[i].price, b); right(b, x2 + cw - 90, ry, INK);
        pct(ALT[i].bp, b); right(b, x2 + cw, ry, col(ALT[i].bp));
    }
    int y3 = y + 24 + ALT_N * 22 + 16, fg = mood;
    text("Fear and greed", x2, y3, MUTED);
    if (!mood_live) right("sample", x2 + cw, y3, MUTED);   /* 30.30.0: said plainly until the live score is in */
    rect(x2, y3 + 24, cw, 10, RULE);
    rect(x2, y3 + 24, cw * fg / 100, 10, col(fg - 50));
    itoa10(fg, b); cat(b, slen(b), "  "); cat(b, slen(b), mood_word(fg)); text(b, x2, y3 + 40, INK);
    if (!adding) text("a add   d remove", x2, y3 + 60, MUTED);
}
static void draw_portfolio(int x, int y, int w) {
    char b[64];
    static const char *hd[4] = {"Shares", "Cost", "Value", "P/L"};
    int cx[4] = {x + 170, x + 290, x + 430, x + w};
    if (w < 560) { cx[0] = x + w * 30 / 100; cx[1] = x + w * 52 / 100; cx[2] = x + w * 76 / 100; }   /* a phone: the columns scale with the window */
    text("Holding", x, y, MUTED);
    for (int i = 0; i < 4; i++) right(hd[i], cx[i], y, MUTED);
    int total = 0, cost = 0;
    for (int i = 0; i < HOLD_N; i++) {
        const row_t *s = &pool[hold[i].pool];
        int val = hold[i].shares * s->price, cb = hold[i].shares * hold[i].cost;
        total += val; cost += cb;
        int ry = y + 24 + i * 22;
        if (i == sel) rect(x - 8, ry - 4, w + 16, 22, SELBG);
        text(s->sym, x, ry, INK);
        itoa10(hold[i].shares, b); right(b, cx[0], ry, INK);
        money(cb, b); right(b, cx[1], ry, MUTED);
        money(val, b); right(b, cx[2], ry, INK);
        money(val - cb, b); right(b, cx[3], ry, col(val - cb));
    }
    int ty = y + 24 + HOLD_N * 22 + 10;
    rect(x, ty - 6, w, 1, RULE);
    text("Total", x, ty + 4, INK);
    money(total, b); right(b, cx[2], ty + 4, INK);
    money(total - cost, b); right(b, cx[3], ty + 4, col(total - cost));
    int p = cost > 100 ? ((total - cost) / 100) * 10000 / (cost / 100) : 0;
    pct(p, b); right(b, cx[3], ty + 26, col(p));
    text("Allocation", x, ty + 48, MUTED);
    static const unsigned seg[HOLD_N] = {0x000A84FF, 0x0041854B, 0x00C98A1B, 0x00B51616, 0x00707070};
    int ax = x;
    for (int i = 0; i < HOLD_N && total > 0; i++) {
        int sw = (int)((long)hold[i].shares * pool[hold[i].pool].price * w / total);
        rect(ax, ty + 70, sw, 12, seg[i]); ax += sw;
    }
    right("up/down pick   + / - shares", x + w, ty + 48, MUTED); /* same row as the Allocation label, clear of the command bar below */
}
static void draw_autopilot(int x, int y, int w, int h) {
    char b[64], t[24]; int p;
    if (!ap_logged) { emit("epiphany: autopilot hold ", ap_sso ? "SSO" : "BIL", ap_live ? "live" : "sample"); ap_logged = 1; }
    text("Autopilot", x, y, MUTED);
    right(ap_live ? "Practice only, not advice" : "Sample, offline. Not advice", x + w, y, MUTED);
    text(ap_sso ? "Hold SSO, the S&P 500 twice over" : "Hold BIL, close to cash", x, y + 22, ap_sso ? GREEN : INK);
    int gap = (ap_spy - ap_ma) * 100 / (ap_ma / 100);   /* basis points; no 64-bit divide without libgcc */
    p = cat(b, 0, "SPY "); price_fmt(ap_spy, t); p = cat(b, p, t); p = cat(b, p, ", ");
    price_fmt(gap < 0 ? -gap : gap, t); p = cat(b, p, t); p = cat(b, p, gap < 0 ? "% under its 200-day average " : "% over its 200-day average ");
    price_fmt(ap_ma, t); cat(b, p, t);
    text_fit(b, x, y + 44, w, INK);
    p = cat(b, 0, ap_exact ? "" : "Over "); p += itoa10(ap_since, b + p);
    cat(b, p, " trading days on this side; it trades only on a flip.");
    text_fit(b, x, y + 66, w, MUTED);
    int ch = h - 152; if (ch < 40) ch = 40;   /* 345 px window: the stats row ends 6 px above the command bar */
    rect(x, y + 92, w, 1, RULE);
    if (ap_n > 1) {   /* SPY and its average on one scale: the grey line is the rule's line in the sand */
        int lo = ap_c[0], hi = ap_c[0];
        span(ap_c, ap_n, &lo, &hi); span(ap_m, ap_n, &lo, &hi);
        if (hi - lo < 4) { hi += 2; lo -= 2; }
        plot(x, y + 100, w, ch, ap_m, ap_n, lo, hi, MUTED);
        plot(x, y + 100, w, ch, ap_c, ap_n, lo, hi, ap_sso ? GREEN : RED);
    }
    int by = y + 100 + ch + 10;
    int n1 = w < 560 ? w * 25 / 100 : 190, n2 = w < 560 ? w * 50 / 100 : 380, n3 = w < 560 ? w * 75 / 100 : 570;   /* the stats row scales on a phone */
    static const char *fund[2] = {"SSO", "BIL"};
    for (int i = 0; i < 2; i++) {
        int fx = x + (i ? n1 : 0), bp = (ap_q[i][0] - ap_q[i][1]) * 100 / (ap_q[i][1] / 100);
        text(fund[i], fx, by, MUTED);
        price_fmt(ap_q[i][0], b); p = slen(b); b[p++] = ' '; pct(bp, b + p);
        text(b, fx, by + 20, INK);
    }
    text(w < 560 ? "Rule, 1976 on" : "The rule since 1976", x + n2, by, MUTED); text("14.4% a year", x + n2, by + 20, INK);
    text(w < 560 ? "S&P, 1976 on" : "Holding the S&P", x + n3, by, MUTED); text("12.1% a year", x + n3, by + 20, INK);
}
static void draw_situation(int x, int y, int bot) {   /* bot: the command bar's rule; nothing is drawn past it */
    static const struct { const char *n, *v; int bp; } r[] = {
        {"VIX", "16.42", -310}, {"US 10Y", "4.18%", 120}, {"DXY", "103.9", 20}, {"Fed funds", "4.50%", 0}, {"S&P 500", "5,812", 45},
    };
    enum { SR = 20 };   /* 18.7.0: rows 20 apart, so both lists and the brief clear the bar in an 804x345 window */
    int side = (int)win.width - 20 >= x + 420 + 320;   /* 30.41.0: too narrow for both (the Pi's window, a phone): the live lists, not the samples */
    if (side) text("Macro pulse", x, y, MUTED);
    for (int i = 0; side && i < 5; i++) {
        int ry = y + 24 + i * SR;
        text(r[i].n, x, ry, INK); right(r[i].v, x + 260, ry, INK);
        if (r[i].bp) { char b[32]; pct(r[i].bp, b); right(b, x + 380, ry, col(r[i].bp)); }
    }
    int by = y + 24 + 5 * SR + 14;
    if (side) {
        text("Daily brief", x, by, MUTED);
        int bw = (int)win.width - x - 20; if (bw > 400) bw = 400;   /* 18.7.0: the warnings sit beside the brief */
        text_fit("Risk appetite firm: fear and greed in Greed, volatility soft.", x, by + 24, bw, INK);
        text_fit("Rates steady, dollar flat. Mega-cap tech leads, retail lags.", x, by + 24 + SR, bw, INK);
        if (by + 68 + 16 <= bot) text_fit("Pulse and brief are samples. The People graph is to come.", x, by + 68, bw, MUTED);
    }
    /* 18.6.0: the map as a list, beside the macro pulse: the past day's earthquakes near here */
    int qx = side ? x + 420 : x, qw = side ? 320 : (int)win.width - 2 * x;
    char h[64]; int p = cat(h, 0, "Earthquakes near "); p = cat(h, p, qk_near[0] ? qk_near : "you"); cat(h, p, ", past day");
    text_fit(h, qx, y, qw, MUTED);
    if (!qk_live) text_fit("Offline: the list needs the network", qx, y + 24, qw, MUTED);
    else if (!qk_n) text_fit("None of M2.5 or more within 500 km", qx, y + 24, qw, INK);
    for (int i = 0; i < qk_n; i++) {
        int ry = y + 24 + i * SR, m = qk[i].mag10 > 99 ? 99 : qk[i].mag10;
        char mg[8] = { 'M', (char)('0' + m / 10), '.', (char)('0' + m % 10), 0 };
        text(mg, qx, ry, m >= 45 ? RED : INK);
        char d[32]; int k = itoa10(qk[i].km, d); k = cat(d, k, " km  ");
        k += itoa10(qk[i].mins < 60 ? qk[i].mins : qk[i].mins / 60, d + k); cat(d, k, qk[i].mins < 60 ? "m" : "h");
        right(d, qx + qw, ry, MUTED);
        text_fit(qk[i].place, qx + 46, ry, qw - 56 - jt_text_width(JT_FACE_BODY, d), INK);
    }
    /* 18.7.0: weather warnings, level with the brief: a mark in the warning's own colour, then what and where */
    int wy = side ? by : y + 24 + (qk_n ? qk_n : 1) * SR + 10;
    p = cat(h, 0, "Weather warnings near "); cat(h, p, wx_near[0] ? wx_near : "you");
    text_fit(h, qx, wy, qw, MUTED);
    if (!wx_live) text_fit("Offline: the list needs the network", qx, wy + 24, qw, MUTED);
    else if (wx_none) text_fit("Warnings cover Canada and the US for now", qx, wy + 24, qw, INK);
    else if (!wx_n) text_fit("None in effect", qx, wy + 24, qw, INK);
    for (int i = 0; i < wx_n; i++) {
        int ry = wy + 24 + i * SR;
        if (ry + 16 > bot) break;
        rect(qx, ry + 3, 10, 10, wx[i].rank == 3 ? RED : wx[i].rank == 2 ? ORANGE : YELLOW);
        text_fit(wx[i].text, qx + 18, ry, qw - 18, INK);
    }
}
static void draw(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    int WW = (int)win.width, HH = (int)win.height;
    rect(0, 0, WW, HH, BG);
    for (int i = 0; i < 4; i++) {
        int tx = 24 + i * 110;
        if (i == tab) { rect(tx - 8, TOP, 100, 26, ACCENT); text(TAB_NAME[i], tx, TOP + 4, 0x00FFFFFF); }
        else text(TAB_NAME[i], tx, TOP + 4, MUTED);
    }
    rect(0, TOP + 32, WW, 1, RULE);
    int x = 32, y = TOP + 48, w = WW - 64; if (w > 760) w = 760;
    if (tab != 2 || cmd_view) ap_logged = 0;   /* one autopilot line each time the tab is shown */
    int bar_y = HH - 56;
    if (cmd_view == V_GP) draw_gp(x, y, w, bar_y - y - 12);
    else if (cmd_view == V_DES) draw_des(x, y);
    else if (tab == 0) draw_markets(x, y, w);
    else if (tab == 1) draw_portfolio(x, y, w);
    else if (tab == 2) draw_autopilot(x, y, w, bar_y - y);
    else draw_situation(x, y, bar_y - 4);
    rect(20, bar_y, WW - 40, 1, RULE);
    if (cmd_err[0]) text(cmd_err, 20, bar_y + 8, RED);
    else if (cmd_focus) { char s[CMD_MAX + 4]; int p = cat(s, 0, "/ "); p = cat(s, p, cmd_buf); cat(s, p, "_"); text(s, 20, bar_y + 8, ACCENT); }
    else if (fired[0]) text_fit(fired, 20, bar_y + 8, WW - 40, RED);   /* 18.11.1: an alert that fired outranks the note */
    else if (cmd_note[0]) text_fit(cmd_note, 20, bar_y + 8, WW - 40, ACCENT);
    else text_fit(nalerts ? "/ command   AAPL GP   AAPL DES   AAPL ABOVE 250   AAPL OFF" : "/ command   AAPL GP   AAPL DES   AAPL ABOVE 250   NVDA MOVE 5",
                  20, bar_y + 8, WW - 40, MUTED);
    text_fit(live ? "Live quotes, crypto and macro are sample   r refresh   left/right tabs   esc closes"
                  : "Offline, sample prices   r retry   left/right tabs   esc closes", 20, HH - 26, WW - 40, MUTED);
}

/* Returns 0 when the program should close. */
static int handle(const struct jt_event *ev) {
    int k = ev->a;
    if (ev->kind == JT_EV_CLICK) {
        int mx = ev->a, my = ev->b;
        if (mx < 0 || my < 0 || mx >= (int)win.width || my >= (int)win.height) return 0; /* chrome X or dock */
        if (my >= TOP && my < TOP + 28)
            for (int i = 0; i < 4; i++) if (mx >= 16 + i * 110 && mx < 116 + i * 110) { tab = i; sel = 0; adding = 0; cmd_view = 0; }
        return 1;
    }
    if (ev->kind != JT_EV_KEY) return 1;
    if (k == '`') { jt_write(1, "epiphany: crashing on purpose\n", 30); *(volatile int *)0 = 1; } /* deliberate crash, as in every ring-3 app */
    if (cmd_focus) {
        if (k == JT_KEY_ESC) { cmd_focus = 0; cmd_len = 0; cmd_err[0] = 0; }
        else if (k == '\n' || k == JT_KEY_ENTER) { cmd_focus = 0; cmd_run(); }
        else if (k == '\b' || k == 127) { if (cmd_len > 0) cmd_len--; }
        else if (k >= 32 && k < 127 && cmd_len < CMD_MAX) cmd_buf[cmd_len++] = (char)k;
        return 1;
    }
    if (k == '/') { cmd_focus = 1; cmd_len = 0; cmd_buf[0] = 0; cmd_err[0] = 0; cmd_note[0] = 0; fired[0] = 0; return 1; }
    int lim = tab == 0 ? count(adding ? 0 : 1) : HOLD_N;
    if (k == JT_KEY_ESC) {
        if (cmd_view) { cmd_view = 0; cmd_err[0] = 0; return 1; }
        if (adding) { adding = 0; sel = 0; return 1; }
        return 0;
    }
    if (tab == 0 && k == 'a' && !adding && count(0) > 0) { adding = 1; sel = 0; }
    else if (tab == 0 && adding && (k == JT_KEY_ENTER || k == '\n' || k == ' ')) { int p = nth(0, sel); if (p >= 0) watch[p] = 1; adding = 0; sel = 0; }
    else if (tab == 0 && !adding && k == 'd') { int p = nth(1, sel); if (p >= 0) watch[p] = 0; if (sel > 0 && sel >= count(1)) sel--; }
    else if (k == JT_KEY_LEFT && tab > 0) { tab--; sel = 0; cmd_view = 0; }
    else if (k == JT_KEY_RIGHT && tab < 3) { tab++; sel = 0; cmd_view = 0; }
    else if (!adding && k >= '1' && k <= '4') { tab = k - '1'; sel = 0; cmd_view = 0; }
    else if (k == JT_KEY_UP && sel > 0) sel--;
    else if (k == JT_KEY_DOWN && sel < lim - 1) sel++;
    else if (tab == 1 && (k == '+' || k == '=') && hold[sel].shares < 9999) hold[sel].shares++;
    else if (tab == 1 && k == '-' && hold[sel].shares > 0) hold[sel].shares--;
    else if (k == 'r' || k == 'R') { fetch_quotes(); say("epiphany: live ", live); fetch_trend(); fetch_mood(); fetch_quakes(); fetch_wx(); ap_logged = 0; }
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) {
        jt_write(2, "epiphany: no window\n", 20);
        jt_exit(1);
    }
    {   /* one line, one write: what tools/checks/ring3epiphany-check.py asserts on */
        char l[60]; int n = cat(l, 0, "epiphany: ring-3 window ");
        n += itoa10((int)win.width, l + n); l[n++] = 'x';
        n += itoa10((int)win.height, l + n); l[n++] = '\n';
        jt_write(1, l, (unsigned)n);
    }
    for (int i = 0; i < POOL_N; i++) watch[i] = 1;
    ap_sample(); mood = 62;
    draw(); /* first frame before the network round trip, so the window never opens blank */
    struct jt_event ev;
    int step = 0;   /* 30.41.0: the first fetches go one a pass, so each shows as it comes and a key between two is answered: five in a row held the window for all of them */

    struct jt_tasks t; jt_tasks(&t, 0);
    unsigned last_fetch = t.ticks;
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; } /* JT_EV_RESIZE: remapped, repaint at the new size */
        flags = 0;
        if (r == -11 /* -EAGAIN */) {
#if !defined(__i386__)
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            jt_tasks(&t, 0);
            if (step < 5) {
                switch (step++) {
                case 0: fetch_quotes(); say(live ? "epiphany: live " : "epiphany: offline ", live); break;
                case 1: fetch_trend(); break;
                case 2: fetch_mood(); break;     /* 30.30.0: the fear and greed score */
                case 3: fetch_quakes(); break;   /* 18.6.0: the Situation list */
                case 4: fetch_wx(); break;       /* 18.7.0: and its weather warnings */
                }
                draw(); flags = JT_POLL_PRESENT; last_fetch = t.ticks;
            } else if (t.ticks - last_fetch >= 6000) { last_fetch = t.ticks; fetch_quotes(); draw(); flags = JT_POLL_PRESENT; } /* once a minute */
            else jt_sched_yield();
            continue;
        }
        if (r != 1) break;
        if (ev.kind != JT_EV_KEY && ev.kind != JT_EV_CLICK) { flags = JT_POLL_PRESENT; continue; }
        if (!handle(&ev)) break;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "epiphany: closed\n", 17);
    jt_exit(0);
}
