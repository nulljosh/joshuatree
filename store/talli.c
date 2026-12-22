/* talli: when your BC assistance cheque lands, with no account */
/* A store app: `install talli`, then `userrun talli` or Spotlight. The real Talli (talli.jaybulb.com) signs in to My Self
   Serve. This one never asks for a password: you type your amount once, and it shows the next cheque day and what is
   coming, and lets you tick a cheque off when it lands. Everything stays in JT/TALLI.TXT on the card.

   E, or a click on the amount, edits it: digits and a point, Enter keeps it, Esc leaves it. Space, or a click on the row,
   ticks the last cheque. Esc closes.

   DAYS is BC's own list (gov.bc.ca, payment dates), the same one Talli's site serves at /api/open/pay-dates. When it runs
   out the app says so and shows no guess. tools/checks/arm64-talli-check.py drives it; the amount is never said on the UART. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define PAGE  (dark ? 0x00000000u : 0x00F1F2F6u)
#define CARD  (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001D1D1Fu)
#define DIM   (dark ? 0x00A1A1A8u : 0x006A6A70u)
#define RULE  (dark ? 0x0038383Au : 0x00DDDFE4u)
#define BLUE  (dark ? 0x007DB4EAu : 0x002F6FB0u)   /* something you can press */
#define GOLD  0x00FFBC2Fu                          /* counted, never a button */
#define ROW   38
#define PAD   16

static const unsigned DAYS[] = {
    20260121, 20260225, 20260325, 20260422, 20260527, 20260624, 20260729, 20260826, 20260923, 20261021, 20261118, 20261216,
    20270120, 20270224, 20270324, 20270421, 20270519, 20270623, 20270721, 20270825, 20270922, 20271020, 20271124, 20271222,
};
#define N ((int)(sizeof(DAYS) / sizeof(DAYS[0])))
static const char *const MONTH[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const char *const WEEKDAY[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static int today JT_DATA = 0;                 /* days since 1970, 0 while the clock is not set */
static int cents JT_DATA = 0;                 /* 0: nothing typed yet */
static unsigned paid JT_DATA = 0;             /* bit i: DAYS[i] is ticked off */
static int next JT_DATA = 0, last JT_DATA = -1;   /* the cheque coming (N when the list has run out) and the one before it */
static int editing JT_DATA = 0, nosave JT_DATA = 0, el JT_DATA = 0;
static char entry[10] JT_DATA, file[600] JT_DATA;
static int amount_y0 JT_DATA, amount_y1 JT_DATA, tick_y0 JT_DATA, tick_y1 JT_DATA, col_x JT_DATA, col_w JT_DATA;

static int cat(char *b, int p, const char *s) { while (*s && p < 90) b[p++] = *s++; b[p] = 0; return p; }
static int num(char *b, int p, unsigned v, int pad) {
    char t[10]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n < pad) t[n++] = '0';
    while (n) b[p++] = t[--n];
    b[p] = 0;
    return p;
}
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }

/* 20270120 to days since 1970 (Howard Hinnant's days_from_civil, for years after 1970). */
static int day_number(unsigned d) {
    int y = (int)(d / 10000), m = (int)(d / 100 % 100), dd = (int)(d % 100);
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + dd - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static int date(char *b, int p, unsigned d, int weekday) {   /* "Wednesday, January 20" */
    if (weekday) { p = cat(b, p, WEEKDAY[(day_number(d) + 4) % 7]); p = cat(b, p, ", "); }
    p = cat(b, p, MONTH[d / 100 % 100 - 1]); p = cat(b, p, " ");
    return num(b, p, d % 100, 0);
}
static int iso(char *b, int p, unsigned d) { p = num(b, p, d / 10000, 4); p = cat(b, p, "-"); p = num(b, p, d / 100 % 100, 2); p = cat(b, p, "-"); return num(b, p, d % 100, 2); }
static int away(char *b, int p, int n) {
    if (n == 0) return cat(b, p, "Today");
    if (n == 1) return cat(b, p, "Tomorrow");
    p = cat(b, p, "in "); p = num(b, p, (unsigned)n, 0); return cat(b, p, " days");
}
static int money(char *b, int p, int c) {   /* 1,750 and 1,750.50: no cents when there are none */
    unsigned d = (unsigned)c / 100;
    if (d >= 1000) { p = num(b, p, d / 1000, 0); p = cat(b, p, ","); p = num(b, p, d % 1000, 3); } else p = num(b, p, d, 0);
    if (c % 100) { p = cat(b, p, "."); p = num(b, p, (unsigned)c % 100, 2); }
    return p;
}

/* Where the calendar stands. 1 when the day has changed since the last look. */
static int look(void) {
    unsigned t = 0; jt_time(&t);
    int d = (int)(t / 86400), was = today;
    today = d > 20000 ? d : 0;   /* before October 2024 the clock is simply not set */
    next = 0; last = -1;
    if (today) { while (next < N && day_number(DAYS[next]) < today) next++; }
    if (today) last = next < N && day_number(DAYS[next]) == today ? next : next - 1;   /* on the day itself it can be ticked */
    return today != was;
}

/* TALLI.TXT: "amount 1750.00", then "paid 2026-12-16" a line. */
static void load(void) {
    int n = jt_readfile("TALLI.TXT", file, sizeof(file) - 1);
    cents = 0; paid = 0;
    if (n <= 0) return;
    if (n > (int)sizeof(file) - 1) n = (int)sizeof(file) - 1;
    file[n] = 0;
    for (char *p = file; *p; ) {
        unsigned v = 0; int digits = 0;
        char kind = *p;
        while (*p && *p != '\n' && *p != ' ') p++;
        for (; *p && *p != '\n'; p++) if (*p >= '0' && *p <= '9' && digits < 8) { v = v * 10 + (unsigned)(*p - '0'); digits++; }
        if (*p) p++;
        if (kind == 'a' && digits > 2 && v <= 999999) cents = (int)v;
        if (kind == 'p') for (int i = 0; i < N; i++) if (DAYS[i] == v) paid |= 1u << i;
    }
}
static void save(void) {
    int p = 0;
    if (cents) { p = cat(file, p, "amount "); p = num(file, p, (unsigned)cents / 100, 0); p = cat(file, p, "."); p = num(file, p, (unsigned)cents % 100, 2); file[p++] = '\n'; }
    for (int i = 0; i < N; i++) if (paid >> i & 1) {
        char l[24]; int k = cat(l, 0, "paid "); k = iso(l, k, DAYS[i]);
        for (int j = 0; j < k; j++) file[p++] = l[j];
        file[p++] = '\n';
    }
    if (!p) file[p++] = '\n';
    nosave = jt_writefile("TALLI.TXT", file, (unsigned)p) < 0;
    say(nosave ? "talli: no card, not saved\n" : "talli: saved\n");
}

static unsigned mix(unsigned o, unsigned c, int a, int of) {
    unsigned r = 0;
    for (int s = 0; s < 24; s += 8) { int p = (int)(o >> s & 255), q = (int)(c >> s & 255); r |= (unsigned)(p + (q - p) * a / of) << s; }
    return r;
}
static void card(int x, int y, int w, int h) {   /* a round-cornered card, 4 by 4 samples a device pixel at the corners */
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k, r = 16 * k, R = r * 4;
    x *= k; y *= k; w *= k; h *= k;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        if (x + i < 0 || x + i >= W || y + j < 0 || y + j >= H) continue;
        int n = 16, ex = i < r ? r - i : i >= w - r ? i - (w - r) + 1 : 0, ey = j < r ? r - j : j >= h - r ? j - (h - r) + 1 : 0;
        if (ex && ey) { n = 0; for (int b = 0; b < 4; b++) for (int a = 0; a < 4; a++) { int u = ex * 4 - a - 1, v = ey * 4 - b - 1; n += u * u + v * v <= R * R; } }
        unsigned *q = &win.pixels[(unsigned)(y + j) * (unsigned)W + (unsigned)(x + i)];
        *q = mix(*q, CARD, n, 16);
    }
}
/* The hills along the bottom, from Talli's icon. Each line is heights in 256ths of `tall`, evenly spaced across the window. */
static void ridge(const unsigned char *pt, int n, int tall, unsigned c, int smooth) {
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k;
    for (int x = 0; x < W; x++) {
        int at = x * (n - 1) * 256 / W, i = at / 256, f = at % 256;
        if (smooth) f = f * f / 256 * (768 - 2 * f) / 256;
        int h16 = (pt[i] * 256 + (pt[i + 1] - pt[i]) * f) / 16 * tall * k / 256;   /* 16ths of a device pixel */
        int top = H - h16 / 16 - 1;
        if (top >= 0 && top < H) { unsigned *q = &win.pixels[(unsigned)top * (unsigned)W + (unsigned)x]; *q = mix(*q, c, h16 % 16, 16); }
        for (int y = top + 1 < 0 ? 0 : top + 1; y < H; y++) win.pixels[(unsigned)y * (unsigned)W + (unsigned)x] = c;
    }
}
static void hills(int tall) {
    static const unsigned char far[] = {120, 206, 138, 116, 128, 108, 122, 250, 150, 176}, mid[] = {150, 112, 86, 118, 140}, near[] = {66, 84, 52, 40, 58};
    ridge(far, 10, tall, dark ? 0x00263C72 : 0x007E93CC, 0);
    ridge(mid, 5, tall, dark ? 0x00132D57 : 0x0024528F, 1);
    ridge(near, 5, tall, dark ? 0x000A1B38 : 0x000F305F, 1);
}

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int text(int face, const char *s, int x, int y, unsigned c) { return jt_text_draw(&win, face, x, y, c, s); }
static void right(int face, const char *s, int x, int y, unsigned c) { text(face, s, x - jt_text_width(face, s), y, c); }
static void rule(int x, int y, int w) { int k = jt_scale(&win); jt_fill_dev(&win, x * k, y * k, w * k, 1, RULE); }

/* A disc, or a ring when ri is not 0, about the point (cx, cy): 4 by 4 samples a device pixel, so the rim is smooth at 1x too. */
static void mark(int cx, int cy, int ro, int ri, unsigned c) {
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k, O = ro * k * 8, I = ri * k * 8;
    for (int y = (cy - ro) * k; y < (cy + ro) * k; y++) for (int x = (cx - ro) * k; x < (cx + ro) * k; x++) {
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        int n = 0;
        for (int b = 0; b < 4; b++) for (int a = 0; a < 4; a++) {
            int u = (x - cx * k) * 8 + a * 2 + 1, v = (y - cy * k) * 8 + b * 2 + 1, d = u * u + v * v;
            n += d <= O * O && d >= I * I;
        }
        unsigned *q = &win.pixels[(unsigned)y * (unsigned)W + (unsigned)x]; *q = mix(*q, c, n, 16);
    }
}
/* The amount. The display face has digits and no "$", comma or point, so the dollar sign is small and bold at the top left, as
   in the other Talli apps, the comma is drawn, and the cents are small and bold on the line. Returns the x after it. */
static int amount(const char *s, int x, int y) {
    int line = y + jt_text_ascent(JT_FACE_DISPLAY), cents_on = 0;
    x = text(JT_FACE_BOLD, "$", x, y + 4, DIM) + 3;
    for (; *s; s++) {
        char one[2] = {*s, 0};
        if (*s == '.') cents_on = 1;
        if (*s == ',') { mark(x + 4, line - 3, 3, 0, INK); for (int i = 0; i < 6; i++) rect(x + 5 - i / 2, line - 1 + i, 2, 1, INK); x += 9; }
        else if (cents_on) x = text(JT_FACE_BOLD, one, x + (*s == '.' ? 2 : 0), line - jt_text_ascent(JT_FACE_BOLD), INK);
        else x = text(JT_FACE_DISPLAY, one, x, y, INK);
    }
    return x;
}

static void draw(void) {
    char b[96];
    int w = (int)win.width, h = (int)win.height, line = jt_text_height(JT_FACE_BODY), off = (ROW - line) / 2;
    col_w = w - 2 * PAD < 480 ? w - 2 * PAD : 480; col_x = (w - col_w) / 2;
    int x = col_x + 20, r = col_x + col_w - 20, dh = jt_text_height(JT_FACE_DISPLAY);
    int top_h = 14 + line + 6 + dh + 6 + line + 14;
    int room = h - (PAD + top_h + 12 + 24 + line + PAD), rows = 1;   /* the tick row, then as many paydays as fit */
    int coming = next < N ? N - next - 1 : 0;
    while (rows < 5 && rows - 1 < coming && (rows + 1) * ROW <= room) rows++;
    int used = top_h + 12 + rows * ROW, y = PAD;
    dark = jt_dark();
    rect(0, 0, w, h, PAGE);
    { int spare = h - PAD - used; hills(spare > 150 ? 150 : spare < 70 ? 70 : spare); }

    card(col_x, y, col_w, top_h);
    int ty = y + 14;
    text(JT_FACE_BODY, "Next payment", x, ty, DIM);
    if (editing) right(JT_FACE_BODY, "Enter keeps it", r, ty, DIM);
    ty += line + 6; amount_y0 = ty; amount_y1 = ty + dh;
    if (editing) {
        int e = amount(entry, x, ty);
        rect(e + 2, ty + 4, 2, dh - 8, BLUE);
    } else if (cents) {
        money(b, 0, cents); amount(b, x, ty);
        right(JT_FACE_BODY, "Change", r, ty + (dh - line) / 2, BLUE);
    } else text(JT_FACE_BOLD, "Type in your amount", x, ty + (dh - line) / 2, BLUE);
    ty += dh + 6;
    if (!today) text(JT_FACE_BODY, "Set the clock to see the next cheque day", x, ty, DIM);
    else if (next == N) text(JT_FACE_BODY, "No cheque days published after December 2027 yet", x, ty, DIM);
    else {
        date(b, 0, DAYS[next], 1); text(JT_FACE_BODY, b, x, ty, INK);
        away(b, 0, day_number(DAYS[next]) - today); right(JT_FACE_BOLD, b, r, ty, INK);
    }
    y += top_h + 12;

    card(col_x, y, col_w, rows * ROW);
    tick_y0 = tick_y1 = 0;
    if (last >= 0) {
        int on = (int)(paid >> last & 1), cy = y + ROW / 2;
        tick_y0 = y; tick_y1 = y + ROW;
        mark(x + 9, cy, 9, on ? 0 : 7, on ? GOLD : BLUE);
        if (on) for (int i = 0; i < 8; i++) mark(x + (i < 3 ? 5 + i : 4 + i), cy + (i < 3 ? i : 5 - i), 1, 0, 0x001D1D1F);   /* the tick: down, then up */
        int p = date(b, 0, DAYS[last], 0); cat(b, p, " cheque"); text(JT_FACE_BODY, b, x + 30, y + off, INK);
        right(JT_FACE_BOLD, on ? "Paid" : "Paid yet?", r, y + off, on ? DIM : BLUE);
    } else text(JT_FACE_BODY, "Coming up", x, y + off, DIM);
    for (int i = 1; i < rows; i++) {
        int ry = y + i * ROW, d = next + i;
        rule(x, ry, col_w - 20);
        date(b, 0, DAYS[d], 1); text(JT_FACE_BODY, b, x, ry + off, INK);
        if (today) { away(b, 0, day_number(DAYS[d]) - today); right(JT_FACE_BODY, b, r, ry + off, DIM); }
    }
    {
        const char *foot = nosave ? "No card, so this is not kept." : "Only on this card. No account, nothing sent.";
        int fw = jt_text_width(JT_FACE_BODY, foot);
        text(JT_FACE_BODY, foot, (w - fw) / 2, h - PAD - line, 0x00DCE6F5);
    }
}

static void start_edit(void) { editing = 1; el = 0; entry[0] = 0; if (cents) { el = num(entry, 0, (unsigned)cents / 100, 0); if (cents % 100) { el = cat(entry, el, "."); el = num(entry, el, (unsigned)cents % 100, 2); } } say("talli: editing\n"); }
static void keep_edit(void) {
    int v = 0, dec = -1;
    for (int i = 0; i < el; i++) { if (entry[i] == '.') dec = 0; else { v = v * 10 + (entry[i] - '0'); if (dec >= 0) dec++; } }
    if (dec < 0) dec = 0;
    while (dec++ < 2) v *= 10;
    cents = v; editing = 0; save();
}
static void edit_key(int k) {
    int point = -1;
    for (int i = 0; i < el; i++) if (entry[i] == '.') point = i;
    if (k == JT_KEY_ENTER) keep_edit();
    else if (k == JT_KEY_ESC) editing = 0;
    else if (k == 8 || k == 127) { if (el) entry[--el] = 0; }
    else if (k == '.' && point < 0 && el) { entry[el++] = '.'; entry[el] = 0; }
    else if (k >= '0' && k <= '9' && (point < 0 ? el < 4 : el - point < 3)) { if (el == 1 && entry[0] == '0') el = 0; entry[el++] = (char)k; entry[el] = 0; }
}
static void tick(void) {
    if (last < 0) return;
    char l[40]; paid ^= 1u << last;
    int p = cat(l, 0, paid >> last & 1 ? "talli: ticked " : "talli: unticked "); p = iso(l, p, DAYS[last]); l[p++] = '\n'; l[p] = 0;
    say(l); save();
}
static void status(void) {
    char l[60]; int p = cat(l, 0, "talli: next ");
    if (!today) p = cat(l, p, "unknown, no clock");
    else if (next == N) p = cat(l, p, "none listed");
    else { p = iso(l, p, DAYS[next]); p = cat(l, p, " "); p = away(l, p, day_number(DAYS[next]) - today); }
    l[p++] = '\n'; l[p] = 0; say(l);
}

__attribute__((section(".text.start"), used))
void _start(void) {
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("talli: no window\n"); jt_exit(1); }
    load(); look(); draw(); status();
    say(cents ? "talli: has an amount\n" : "talli: no amount yet\n");
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11 /* -EAGAIN */) {
            if (jt_dark() != dark || look()) { draw(); status(); flags = JT_POLL_PRESENT; }   /* the theme, or midnight */
            else jt_sched_yield();
            continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            if (ev.a < 0 || ev.b < 0 || ev.a >= (int)win.width || ev.b >= (int)win.height) break;   /* the red dot */
            if (ev.a < col_x || ev.a >= col_x + col_w) continue;
            if (!editing && ev.b >= amount_y0 && ev.b < amount_y1) start_edit();
            else if (!editing && ev.b >= tick_y0 && ev.b < tick_y1) tick();
            else continue;
        } else if (ev.kind == JT_EV_KEY) {
            if (editing) edit_key(ev.a);
            else if (ev.a == JT_KEY_ESC) break;
            else if (ev.a == 'e' || ev.a == 'E' || ev.a == JT_KEY_ENTER) start_edit();
            else if (ev.a == ' ') tick();
            else continue;
        } else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    say("talli: closed\n");
    jt_exit(0);
}
