/* stocks_pi: Stocks for the ARM64 build (Pi and QEMU), a small ring-3 program: a watchlist on the left (symbol, name,
 * price, a green or red change pill, a tiny trend line) and an anti-aliased line chart of the selected symbol on the right.
 *
 * The i386 Stocks (user/stocks.c) is fed by the kernel's stocks_fetch, which the ARM kernel does not have, so this is its
 * own, smaller program with the same data contract: it reads STOCKS.TXT through jt_readfile (the card's JT/STOCKS.TXT,
 * the lines stocks.c documents: "r range sel", then per symbol "i stale price prev time dprice dprev n p0 .. pn-1", all
 * prices in cents). Since 7.6.0 the kernel fetches today's quotes when Stocks opens and serves STOCKS.TXT from RAM
 * (arch/arm64/feeds.c); a card copy is read when there is none. With neither it shows no prices and says why: no sample,
 * no made-up numbers. Nothing is fetched here, no key.
 *
 * Up and Down pick a symbol, a click on a row picks it, Esc or the red dot closes it. One line per pick tells
 * tools/checks/arm64-stocks-check.py what was drawn.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

/* 18.15.0: the page follows the theme (Settings, Display, Theme; jt_dark). Light is the page as it always was. Dark is
   near-black with white ink, and the up and down colours brighter so they read on it (tools/checks/arm64-theme-check.py
   holds every ink to 4.5 to 1 on every surface it is drawn on). The pills keep their colours in both: white reads on them. */
static int dark JT_DATA;
#define BG     (dark ? 0x001C1C1Eu : 0x00F5F0EBu)
#define SIDEBG (dark ? 0x00242426u : 0x00F1ECE6u)
#define RULE   (dark ? 0x0038383Au : 0x00E0D8CEu)
#define SELBG  (dark ? 0x002F2F31u : 0x00E2D9CCu)
#define INK    (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define MUTED  (dark ? 0x00AEAEB2u : 0x00807468u)
#define GREEN  (dark ? 0x0032D74Bu : 0x0041854Bu)
#define RED    (dark ? 0x00FF6961u : 0x00B51616u)
#define PILL_UP   0x0041854Bu
#define PILL_DOWN 0x00B51616u
#define ROWS   8
#define PTS    32
#define SIDE_W 300
#define ROW_H  54
#define TOP    12

static struct jt_window_info win JT_DATA;
static char file[4096] JT_DATA;
static int sel JT_DATA, first JT_DATA, saved JT_DATA, range JT_DATA;
static int have[ROWS] JT_DATA, stale[ROWS] JT_DATA, price[ROWS] JT_DATA, prev[ROWS] JT_DATA, stamp[ROWS] JT_DATA;
static int dprice[ROWS] JT_DATA, dprev[ROWS] JT_DATA, np[ROWS] JT_DATA, pts[ROWS][PTS] JT_DATA;
static const char *const DEF_SYM[ROWS] = {"AAPL", "MSFT", "GOOGL", "AMZN", "TSLA", "NVDA", "META", "NFLX"};
static const char *const DEF_NAME[ROWS] = {"Apple Inc.", "Microsoft", "Alphabet Inc.", "Amazon.com", "Tesla Inc.", "NVIDIA", "Meta Platforms", "Netflix"};
/* 7.7.0: the watchlist is the person's own, up to 8 symbols in JT/WATCH.TXT (one a line). + adds one, Delete or Backspace
   takes the selected one off; with no file it is the eight above. The kernel fetches exactly these (JT_SYS_FEED). */
static char wsym[ROWS][12] JT_DATA, adding_buf[12] JT_DATA;
static int nrows JT_DATA, adding JT_DATA;
static const char *SYM_(int i) { return wsym[i]; }
static const char *NAME_(int i) { for (int k = 0; k < ROWS; k++) { const char *a = DEF_SYM[k], *b = wsym[i]; while (*a && *a == *b) { a++; b++; } if (!*a && !*b) return DEF_NAME[k]; } return ""; }
#define SYM(i) SYM_(i)
#define NAME(i) NAME_(i)
static int sym_ok(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-'; }
static void watch_load(void) {
    static char w[256] JT_DATA;
    int n = jt_readfile("WATCH.TXT", w, sizeof w - 1);
    nrows = 0;
    for (int i = 0, k = 0; n > 0 && i <= n && nrows < ROWS; i++) {
        char c = i < n ? w[i] : '\n';
        if (c >= 'a' && c <= 'z') c -= 32;
        if (sym_ok(c) && k < 10) wsym[nrows][k++] = c;
        else if (k) { wsym[nrows][k] = 0; nrows++; k = 0; }
    }
    if (!nrows) for (; nrows < ROWS; nrows++) { int k = 0; for (; DEF_SYM[nrows][k]; k++) wsym[nrows][k] = DEF_SYM[nrows][k]; wsym[nrows][k] = 0; }
}
static void watch_save(void) {
    char w[ROWS * 12]; unsigned n = 0;
    for (int i = 0; i < nrows; i++) { for (const char *p = wsym[i]; *p; p++) w[n++] = *p; w[n++] = '\n'; }
    if (jt_writefile("WATCH.TXT", w, n) < 0) jt_write(1, "stocks: watchlist not saved\n", 28);
}
static void fetch(void) {   /* the kernel gets today's quotes for this list into STOCKS.TXT */
    char a[ROWS * 12]; int n = 0;
    for (int i = 0; i < nrows; i++) { if (i) a[n++] = ','; for (const char *p = wsym[i]; *p; p++) a[n++] = *p; }
    a[n] = 0;
    if (jt_feed(1, a) < 0) jt_write(1, "stocks: no fetch\n", 17);
}
static int cat(char *b, int p, const char *s) { while (*s && p < 62) b[p++] = *s++; b[p] = 0; return p; }
static int num(const char **p) {
    int v = 0;
    while (**p == ' ') (*p)++;
    while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0';
    return v;
}
static void eol(const char **p) { while (**p && **p != '\n') (*p)++; if (**p) (*p)++; }
static void load(void) {
    saved = 0;
    for (int i = 0; i < ROWS; i++) have[i] = stale[i] = np[i] = 0;
    int n = jt_readfile("STOCKS.TXT", file, sizeof file - 1);
    file[n < 0 ? 0 : n] = 0;
    const char *p = file;
    if (*p == 'r') {
        p++; range = num(&p); (void)num(&p);   /* the file's sel is always 0: the one on screen stays (7.7.0, after an add) */
        if (range < 0 || range >= 5) range = 0;
        if (sel < 0 || sel >= nrows) sel = 0;
        eol(&p);
        while (*p) {
            int i = num(&p);
            if (i < 0 || i >= nrows) { eol(&p); continue; }
            stale[i] = num(&p); price[i] = num(&p); prev[i] = num(&p); stamp[i] = num(&p);
            dprice[i] = num(&p); dprev[i] = num(&p); np[i] = num(&p);
            if (np[i] > PTS) np[i] = PTS;
            for (int j = 0; j < np[i]; j++) pts[i][j] = num(&p);
            have[i] = np[i] > 1;
            if (have[i]) saved++;
            eol(&p);
        }
    }
}

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static int text(const char *s, int x, int y, unsigned fg, int bold) { return jt_text_draw(&win, bold ? JT_FACE_BOLD : JT_FACE_BODY, x, y, fg, s); }
static int tw(const char *s, int bold) { return jt_text_width(bold ? JT_FACE_BOLD : JT_FACE_BODY, s); }

/* Antialiased line, in device pixels (hires.h: a logical pixel is k by k of them): each step spreads its coverage over the
   four nearest pixels. At scale 1 these are the logical pixels the line always used. */
static void blend(int x, int y, unsigned c, int a) {
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k;
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    unsigned *d = &win.pixels[(unsigned)y * (unsigned)W + (unsigned)x], o = *d, r = 0;
    for (int s = 0; s < 24; s += 8) r |= ((((c >> s) & 255) * (unsigned)a + ((o >> s) & 255) * (unsigned)(255 - a)) / 255) << s;
    *d = r;
}
static void line(int x0, int y0, int x1, int y1, unsigned c) {   /* logical end points; drawn from the pixel centres' device positions */
    int k = jt_scale(&win);
    x0 = x0 * k + (k - 1) / 2; y0 = y0 * k + (k - 1) / 2; x1 = x1 * k + (k - 1) / 2; y1 = y1 * k + (k - 1) / 2;
    int dx = x1 - x0, dy = y1 - y0, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    for (int o = 0; o < 2 * k; o++) {   /* two logical pixels thick */
        if (!n) { blend(x0, y0 + o, c, 255); continue; }
        for (int i = 0; i <= n; i++) {
            int fx = x0 * 256 + dx * 256 * i / n, fy = (y0 + o) * 256 + dy * 256 * i / n;
            int ix = fx >> 8, iy = fy >> 8, ax = fx & 255, ay = fy & 255;
            blend(ix, iy, c, (256 - ax) * (256 - ay) >> 8); blend(ix + 1, iy, c, ax * (256 - ay) >> 8);
            blend(ix, iy + 1, c, (256 - ax) * ay >> 8); blend(ix + 1, iy + 1, c, ax * ay >> 8);
        }
    }
}
/* 32-bit only: no __divdi3 in a flat binary, so shrink both terms until the product fits. */
static int scale(int d, int span, int h) { while (span > (1 << 20)) { d >>= 1; span >>= 1; } return span ? d * h / span : 0; }
static void chart(int x, int y, int w, int h, const int *v, int n, unsigned c) {
    if (n < 2) return;
    int lo = v[0], hi = v[0];
    for (int i = 1; i < n; i++) { if (v[i] < lo) lo = v[i]; if (v[i] > hi) hi = v[i]; }
    if (hi - lo < 4) { hi += 2; lo -= 2; }
    int px = x, py = y + h - 1 - scale(v[0] - lo, hi - lo, h - 1);
    for (int i = 1; i < n; i++) {
        int cx = x + i * (w - 1) / (n - 1), cy = y + h - 1 - scale(v[i] - lo, hi - lo, h - 1);
        line(px, py, cx, cy, c); px = cx; py = cy;
    }
}

static void fmt_price(int x100, char *b) {
    char t[12]; int tn = 0, p = 0, d = x100 / 100, c = x100 % 100;
    if (!d) t[tn++] = '0';
    while (d) { t[tn++] = (char)('0' + d % 10); d /= 10; }
    while (tn) { b[p++] = t[--tn]; if (tn && tn % 3 == 0) b[p++] = ','; }
    b[p++] = '.'; b[p++] = (char)('0' + c / 10); b[p++] = (char)('0' + c % 10); b[p] = 0;
}
static void fmt_signed(int x100, int dollar, char *b) {
    int p = cat(b, 0, x100 < 0 ? "-" : "+"); char t[20];
    if (dollar) p = cat(b, p, "$");
    fmt_price(x100 < 0 ? -x100 : x100, t); cat(b, p, t);
}
static void fmt_pct(int bp, char *b) {
    int p = cat(b, 0, bp < 0 ? "-" : "+"); char t[20];
    fmt_price(bp < 0 ? -bp : bp, t); p = cat(b, p, t); cat(b, p, "%");
}
static int bp_of(int change, int now) {
    int pv = now - change;
    while ((change < 0 ? -change : change) > 200000) { change /= 2; pv /= 2; }
    return pv > 0 ? change * 10000 / pv : 0;
}
/* The day change, the one number the row and the detail both show: the latest quote against the previous close (dprice and
   dprev are the same 1D quote, the kernel's feed). The chart's range change is never a day change. */
static int day_chg(int i) { return dprice[i] - dprev[i]; }
static int day_bp(int i) { return bp_of(day_chg(i), dprice[i]); }
static int row_bp[ROWS] JT_DATA;   /* what the last frame drew in each row's pill, in basis points */
static int det_bp JT_DATA;         /* what it drew in the detail line */
static int put_int(char *b, int p, int v) {
    if (v < 0) { b[p++] = '-'; v = -v; }
    char t[12]; int k = 0;
    do t[k++] = (char)('0' + v % 10); while ((v /= 10) > 0);
    while (k) b[p++] = t[--k];
    b[p] = 0; return p;
}

static int rows_visible(void) { int n = ((int)win.height - (TOP + 28) - 8) / ROW_H; return n < 1 ? 1 : n; }

static void draw(void) {
    int WW = (int)win.width, HH = (int)win.height, vis = rows_visible(), px = SIDE_W + 24, pw = WW - px - 24;
    char b[64];
    static int drawn JT_DATA;   /* the theme line prints whichever way the repaint came (idle poll, focus, resize) */
    int was = dark; dark = jt_dark();
    if (drawn && was != dark) jt_write(1, dark ? "stocks: theme dark\n" : "stocks: theme light\n", dark ? 19 : 20);
    drawn = 1;
    if (sel < first) first = sel;
    if (sel >= first + vis) first = sel - vis + 1;
    rect(0, 0, WW, HH, BG);
    rect(0, 0, SIDE_W, HH, SIDEBG);
    rect(SIDE_W, 0, 1, HH, RULE);
    text("Watchlist", 20, TOP, INK, 1);
    for (int r = 0; r < vis && first + r < nrows; r++) {
        int i = first + r, y = TOP + 28 + r * ROW_H;
        if (i == sel) rect(8, y, SIDE_W - 16, ROW_H - 4, SELBG);
        text(SYM(i), 20, y + 6, INK, 1);
        text(NAME(i), 20, y + 28, MUTED, 0);
        if (!have[i]) { text("--", SIDE_W - 40, y + 6, MUTED, 0); continue; }
        unsigned col = price[i] >= prev[i] ? GREEN : RED, pill = price[i] >= prev[i] ? PILL_UP : PILL_DOWN;
        chart(118, y + 10, 60, 26, pts[i], np[i], col);
        fmt_price(price[i], b);
        text(b, SIDE_W - 16 - tw(b, 0), y + 6, INK, 0);
        row_bp[i] = day_bp(i); fmt_pct(row_bp[i], b);
        int pw2 = tw(b, 0) + 12;
        rect(SIDE_W - 16 - pw2, y + 26, pw2, 20, pill);
        text(b, SIDE_W - 16 - pw2 + 6, y + 28, 0x00FFFFFF, 0);
    }
    text(SYM(sel), px, TOP, MUTED, 0);
    text(NAME(sel), px, TOP + 22, INK, 1);
    int n = have[sel] ? np[sel] : 0, delta = 0;
    if (n) delta = day_chg(sel);
    unsigned col = delta >= 0 ? GREEN : RED;
    if (n) {
        fmt_price(price[sel], b); text(b, px, TOP + 50, INK, 1);
        fmt_signed(delta, 1, b); int dx = text(b, px, TOP + 72, col, 0);   /* its own row: the window can be narrow */
        det_bp = day_bp(sel); fmt_pct(det_bp, b); text(b, dx + 14, TOP + 72, col, 0);
    } else text("Prices unavailable", px, TOP + 50, MUTED, 0);
    int cy0 = TOP + 108, ch = HH - cy0 - 72;
    if (ch < 60) ch = 60;
    rect(px, cy0 - 4, pw, 1, RULE);
    chart(px, cy0, pw, ch, pts[sel], n, col);
    rect(px, cy0 + ch + 4, pw, 1, RULE);
    int sy = cy0 + ch + 14;
    if (saved && stale[sel]) text("Saved quote, USD", px, sy, MUTED, 0);   /* a card copy's row the fetch marked stale */
    else if (saved) {   /* the quote's own date and time, in UTC: the reader can see how fresh it is */
        static const char *const MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        int q = cat(b, 0, "USD / ");
        if (stamp[sel] > 0) {   /* days since 1970 to a civil date (Hinnant's days_from_civil, run backwards) */
            unsigned t = (unsigned)stamp[sel], z = t / 86400 + 719468, era = z / 146097, doe = z - era * 146097;
            unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
            unsigned mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9, h = t % 86400;
            q = cat(b, q, MON[m - 1]); b[q++] = ' ';
            if (d >= 10) b[q++] = (char)('0' + d / 10);
            b[q++] = (char)('0' + d % 10); b[q++] = ','; b[q++] = ' ';
            b[q++] = (char)('0' + h / 36000); b[q++] = (char)('0' + h / 3600 % 10); b[q++] = ':';
            b[q++] = (char)('0' + h / 600 % 6); b[q++] = (char)('0' + h / 60 % 10); b[q] = 0; cat(b, q, " UTC");
        } else cat(b, q, "time unknown");
        text(b, px, sy, MUTED, 0);
    } else text("Prices unavailable right now", px, sy, MUTED, 0);
    {   /* 15.1.4: at 800x600 the whole hint ran past the window edge; the short one fits */
        static const char HINT[] = "+ adds a symbol, Delete takes one off";
        text(tw(HINT, 0) <= pw ? HINT : "+ adds, Delete removes", px, sy + 22, MUTED, 0);
    }
    if (adding) {   /* the symbol being typed, in the watchlist's own row style, under the last row */
        int ay = TOP + 28 + (nrows - first < vis ? nrows - first : vis - 1) * ROW_H;
        rect(8, ay, SIDE_W - 16, ROW_H - 4, SELBG);
        int q = cat(b, 0, "Add: "); q = cat(b, q, adding_buf); cat(b, q, "_");
        text(b, 20, ay + 16, INK, 1);
    }
    int ln = cat(b, cat(b, 0, "stocks: sel "), SYM(sel)); b[ln++] = '\n'; jt_write(1, b, (unsigned)ln);
    if (n) {   /* one line per pick: the row's and the detail's day change in basis points, for tools/checks/arm64-stocks-check.py */
        ln = cat(b, cat(b, 0, "stocks: day "), SYM(sel));
        ln = cat(b, ln, " row "); ln = put_int(b, ln, row_bp[sel]);
        ln = cat(b, ln, " detail "); ln = put_int(b, ln, det_bp); b[ln++] = '\n'; jt_write(1, b, (unsigned)ln);
    }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "stocks: no window\n", 18); jt_exit(1); }
    watch_load();
    fetch();
    load();
    jt_write(1, saved ? "stocks: prices\n" : "stocks: no prices\n", saved ? 15 : 18);
    draw();
    struct jt_event ev;
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11 /* -EAGAIN */) {   /* idle: Auto may have turned the theme, or Settings changed it */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; }
            else jt_sched_yield();
            continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            int mx = ev.a, my = ev.b;
            if (mx < 0 || my < 0 || mx >= (int)win.width || my >= (int)win.height) break;   /* chrome X or dock; clicks inside never close */
            if (mx < SIDE_W && my >= TOP + 28) {
                int row = (my - (TOP + 28)) / ROW_H;
                if (first + row < nrows && row < rows_visible()) { sel = first + row; draw(); }
            }
        } else if (ev.kind == 6) {   /* 30.2.0, JT_EV_RELOAD (user/notes.c): Samantha changed the list */
            watch_load(); fetch(); load(); draw(); flags = JT_POLL_PRESENT; continue;
        } else if (ev.kind == JT_EV_KEY) {
            if (adding) {   /* 7.7.0: typing a symbol to add */
                int n = 0; while (adding_buf[n]) n++;
                if (ev.a == JT_KEY_ESC) { adding = 0; draw(); }
                else if (ev.a == JT_KEY_ENTER || ev.a == '\n' || ev.a == '\r') {
                    adding = 0;
                    if (n && nrows < ROWS) {
                        int k = 0; for (; adding_buf[k]; k++) wsym[nrows][k] = adding_buf[k];
                        wsym[nrows][k] = 0; sel = nrows++;
                        char l[32]; int q = cat(l, 0, "stocks: watch "); q = cat(l, q, adding_buf); l[q++] = '\n'; jt_write(1, l, (unsigned)q);
                        watch_save(); fetch(); load();
                    } else if (n) jt_write(1, "stocks: watchlist full\n", 23);
                    draw();
                }
                else if ((ev.a == 8 || ev.a == 127) && n) { adding_buf[n - 1] = 0; draw(); }
                else { int c = ev.a; if (c >= 'a' && c <= 'z') c -= 32; if (c < 128 && sym_ok((char)c) && n < 10) { adding_buf[n] = (char)c; adding_buf[n + 1] = 0; draw(); } }
                flags = JT_POLL_PRESENT; continue;
            }
            if (ev.a == '+' || ev.a == '=') { adding = 1; adding_buf[0] = 0; draw(); flags = JT_POLL_PRESENT; continue; }
            if ((ev.a == JT_KEY_DELETE || ev.a == 8 || ev.a == 127) && nrows > 1) {   /* take the selected symbol off */
                char l[32]; int q = cat(l, 0, "stocks: unwatch "); q = cat(l, q, wsym[sel]); l[q++] = '\n'; jt_write(1, l, (unsigned)q);
                for (int i = sel; i < nrows - 1; i++) for (int k = 0; k < 12; k++) wsym[i][k] = wsym[i + 1][k];
                nrows--; if (sel >= nrows) sel = nrows - 1;
                watch_save(); fetch(); load(); draw(); flags = JT_POLL_PRESENT; continue;
            }
            if (ev.a == JT_KEY_ESC) break;
            if (ev.a == JT_KEY_UP && sel > 0) { sel--; draw(); }
            else if (ev.a == JT_KEY_DOWN && sel < nrows - 1) { sel++; draw(); }
        }
        flags = JT_POLL_PRESENT;
    }
    jt_write(1, "stocks: closed\n", 15);
    jt_exit(0);
}
