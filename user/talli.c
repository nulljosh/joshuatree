/* talli: Talli as a ring-3 program (30.50.0, the Pi), for people on disability assistance in BC.
 *
 * Joshua's cheque tracker (talli.jaybulb.com) without the sign-in: when the next cheque lands, what it should be for your household and
 * your rent, every payday the province has published, and the benefits with who each is for and how to ask. The dates, the rates and the
 * benefits are Talli's own tables (user/talli_data.h, made by tools/gen/talli-data.mjs). It never goes online: the household and the rent stay
 * in JT/TALLI.TXT. The real app reads the ministry's site for you, which needs a BCeID, and no BCeID goes on a Pi's card.
 * A date past the last one published is never guessed. tools/checks/arm64-talli-check.py holds the sums to Talli's. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "talli_data.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F2F4F7u)
#define RULE  (dark ? 0x0038383Au : 0x00D5DBE3u)
#define LINK  (dark ? 0x0085BDF2u : 0x00235F9Cu)
#define PICK  (dark ? 0x00223A52u : 0x00DDEBF8u)
#define GOLD  0x00FFBC2Fu

#define DATES ((int)(sizeof t_dates / sizeof t_dates[0]))
#define HELPS ((int)(sizeof t_helps / sizeof t_helps[0]))
#define KIDS 10
#define RENT 10000
#define TYPED 40
#define PAD 20
#define TOP 50
#define ROW 44
#define LINE 21

static struct jt_window_info win JT_DATA;
static int view JT_DATA, sel JT_DATA, top JT_DATA, open JT_DATA, scroll JT_DATA, more JT_DATA, nr JT_DATA, tlen JT_DATA;
static int type JT_DATA, kids JT_DATA, rent JT_DATA = -1;   /* the household: t_support's row, children, whole dollars or -1 */
static int today JT_DATA;                                    /* yyyymmdd, 0 until the clock is set */
static short row[HELPS] JT_DATA;
static char typed[TYPED + 1] JT_DATA;
static const char *note JT_DATA;
static const char *const views[] = {"Home", "Paydays", "Benefits"};
static const char *const homes[] = {"One adult, on PWD", "A couple, one on PWD", "A couple, both on PWD", "A single parent, on PWD"};
static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const char *const days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static int money(char *d, int n, int c) {   /* cents: "$1,483.50", and no cents when there are none */
    d[n++] = '$'; if (c >= 100000) { n = num(d, n, c / 100000); d[n++] = ','; int r = c / 100 % 1000; d[n++] = (char)('0' + r / 100); d[n++] = (char)('0' + r / 10 % 10); d[n++] = (char)('0' + r % 10); } else n = num(d, n, c / 100);
    if (c % 100) { d[n++] = '.'; d[n++] = (char)('0' + c / 10 % 10); d[n++] = (char)('0' + c % 10); }
    d[n] = 0; return n;
}
static void say(const char *a, int v) { char l[64]; int n = num(l, put(l, 0, a), v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}

/* ---- dates: yyyymmdd, and days since 1970 ------------------------------------ */
static int serial(int d) { int y = d / 10000, m = d / 100 % 100, a = d % 100; if (m < 3) { y--; m += 12; } return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + a - 1 - 719468; }
static int now(void) {
    int t = jt_time(0); if (t < 1700000000) return 0;
    int s = t / 86400, y = 1970, m = 1, d; while (serial((y + 1) * 10000 + 101) <= s) y++;
    while (m < 12 && serial(y * 10000 + (m + 1) * 100 + 1) <= s) m++;
    d = s - serial(y * 10000 + m * 100 + 1) + 1; return y * 10000 + m * 100 + d;
}
static int next(void) { for (int i = 0; i < DATES; i++) if (t_dates[i] >= today) return i; return -1; }   /* the first on or after today, or none published */
static int day(char *t, int n, int d, int year) {
    n = put(t, n, days[(serial(d) + 4) % 7]); n = put(t, n, ", "); n = put(t, n, months[d / 100 % 100 - 1]); t[n++] = ' '; n = num(t, n, d % 100);
    if (year) { n = put(t, n, ", "); n = num(t, n, d / 10000); }
    return n;
}
static const char *covers(int d) { return months[d / 100 % 100 % 12]; }   /* the month after */

/* ---- what it should be, as Talli's household.js works it out ----------------- */
struct sum { int support, least, most, shelter, bus, all; };   /* cents; shelter is what the rent comes to, or the most when it is not known */
static struct sum work(void) {
    struct sum s; int adults = type == 1 || type == 2 ? 2 : 1, unit = adults + kids;
    s.support = t_support[type][(unit > 4 ? 4 : unit) - 1];
    int past = unit > 10 ? unit - 10 : 0, u = past ? 9 : unit - 1;
    s.least = t_shelter[u][0] + past * t_more[0]; s.most = t_shelter[u][1] + past * t_more[1];
    int r = rent * 100; s.shelter = rent < 0 || r > s.most ? s.most : r < s.least ? s.least : r;
    s.bus = T_BUS * (type == 2 ? 2 : 1); s.all = s.support + s.shelter;
    return s;
}
static void settle(void) { if (type == 0) kids = 0; if (type == 3 && !kids) kids = 1; }
static void keep(void) {
    char t[48]; int n = put(t, 0, "talli 1\n"); n = num(t, n, type); t[n++] = ' '; n = num(t, n, kids); t[n++] = ' '; if (rent < 0) t[n++] = '-'; else n = num(t, n, rent); t[n++] = '\n';
    if (jt_writefile("TALLI.TXT", t, (unsigned)n) != n) note = "The card would not keep that, so it is only here until you close this.";
    say("talli: expects ", work().all);
}
static int whole(const char **p, int most) { int v = 0, n = 0; while (**p >= '0' && **p <= '9' && n < 6) { v = v * 10 + *(*p)++ - '0'; n++; } return n && v <= most ? v : -1; }
static void load(void) {   /* all of it or none of it */
    char t[48]; int n = jt_readfile("TALLI.TXT", t, sizeof t - 1); if (n <= 0 || n >= (int)sizeof t) return;
    t[n] = 0; const char *p = t, *h = "talli 1\n"; while (*h) if (*p++ != *h++) return;
    int a = whole(&p, 3); if (a < 0 || *p++ != ' ') return;
    int b = whole(&p, KIDS); if (b < 0 || *p++ != ' ') return;
    int c = -1; if (*p == '-') p++; else if ((c = whole(&p, RENT)) < 0) return;
    if (*p != '\n') return;
    type = a; kids = b; rent = c; settle(); say("talli: kept ", work().all);
}

static int has(const char *s) { for (; *s; s++) { int j = 0; while (j < tlen && low(s[j]) == typed[j]) j++; if (j == tlen) return 1; } return 0; }
static void sift(void) {
    nr = 0; for (int i = 0; i < HELPS; i++) if (!tlen || has(t_helps[i].name) || has(t_helps[i].value) || has(t_helps[i].why)) row[nr++] = (short)i;
    if (sel >= nr) sel = nr ? nr - 1 : 0;
}
static int page(void) { return ((int)win.height - 66 - 36) / LINE; }
/* a label and what it says, wrapped, from screen line `on`: the line after it */
static int fact(const char *what, const char *s, int on) {
    const int x = PAD + 84, w = (int)win.width - PAD - x; int i = 0;
    if (!s[0]) return on;
    if (on >= scroll && on < scroll + page()) jt_text_draw(&win, JT_FACE_BODY, PAD, 66 + (on - scroll) * LINE, HINT, what);
    while (s[i]) {
        char t[164]; int k = 0, cut = 0, j = i;
        while (s[j] && k < 160) { t[k++] = s[j++]; t[k] = 0; if (jt_text_width(JT_FACE_BODY, t) > w) { k--; break; } if (!s[j] || s[j] == ' ') cut = k; }
        if (!cut) cut = k ? k : 1;
        t[cut] = 0; i += cut; while (s[i] == ' ') i++;
        if (on >= scroll && on < scroll + page()) jt_text_draw(&win, JT_FACE_BODY, x, 66 + (on - scroll) * LINE, INK, t);
        on++;
    }
    return on;
}
static int right(const char *s, int face, int y, unsigned c) { int x = (int)win.width - PAD - 14 - jt_text_width(face, s); jt_text_draw(&win, face, x, y, c, s); return x; }
static void home(void) {
    int W = (int)win.width, i = next(), n; char t[120]; struct sum s = work();
    rect(PAD, TOP, W - 2 * PAD, 96, FIELD); rect(PAD, TOP, 4, 96, GOLD);
    if (!today) { fit("The clock is not set yet, so it cannot tell which payday is next.", JT_FACE_BODY, PAD + 18, TOP + 12, W - 2 * PAD - 32, INK); }
    else if (i < 0) fit("The province's next paydays are not in here yet. Update the Pi.", JT_FACE_BODY, PAD + 18, TOP + 12, W - 2 * PAD - 32, INK);
    else {
        int d = serial(t_dates[i]) - serial(today); n = put(t, 0, "Next cheque, for "); put(t, n, covers(t_dates[i])); fit(t, JT_FACE_BODY, PAD + 18, TOP + 10, W - 200, HINT);
        if (!d) put(t, 0, "today"); else { n = num(t, put(t, 0, "in "), d); put(t, n, d == 1 ? " day" : " days"); } right(t, JT_FACE_BOLD, TOP + 10, LINK);
        day(t, 0, t_dates[i], 1); fit(t, JT_FACE_BOLD, PAD + 18, TOP + 32, W - 2 * PAD - 32, INK);
    }
    n = put(t, 0, rent < 0 ? "Up to " : ""); n = money(t, n, s.all); n = put(t, n, " a month, and "); n = money(t, n, s.bus); put(t, n, " more for the bus or a pass");
    fit(t, JT_FACE_BOLD, PAD + 18, TOP + 64, W - 2 * PAD - 32, INK);
    static const char *const ask[] = {"Household", "Children", "Rent"};
    for (int r = 0; r < 3; r++) {
        int y = TOP + 108 + r * 30; if (r == sel) rect(PAD, y - 4, W - 2 * PAD, 28, PICK);
        jt_text_draw(&win, JT_FACE_BODY, PAD + 14, y, HINT, ask[r]);
        if (r == 0) put(t, 0, homes[type]); else if (r == 1) { if (type) num(t, 0, kids); else put(t, 0, "None"); } else if (rent < 0) put(t, 0, "type what you pay"); else money(t, 0, rent * 100);
        int x = right(t, JT_FACE_BOLD, y, r == 2 && rent < 0 ? HINT : INK); if (r == 2 && r == sel && rent >= 0) rect(W - PAD - 12, y, 2, 18, LINK); (void)x;
    }
    int y = TOP + 206; n = money(t, put(t, 0, "Support "), s.support); n = put(t, n, "   Shelter "); n = money(t, n, s.shelter); n = put(t, n, " (from "); n = money(t, n, s.least); n = put(t, n, " to "); n = money(t, n, s.most); put(t, n, ")");
    fit(t, JT_FACE_BODY, PAD, y, W - 2 * PAD, HINT);
    if (rent * 100 > s.most) { n = put(t, 0, "Your rent is "); n = money(t, n, rent * 100 - s.most); put(t, n, " more than shelter pays."); fit(t, JT_FACE_BODY, PAD, y + LINE, W - 2 * PAD, INK); }
    fit("BC's disability rates, checked " T_CHECKED ". Your stub is the truth.", JT_FACE_BODY, PAD, (int)win.height - 28 - LINE - 2, W - 2 * PAD, HINT);
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD, n; char t[120]; const char *foot = "";
    rect(0, 0, W, H, BG);
    if (open) {
        const struct t_help *h = &t_helps[row[sel]]; int on = 0;
        fit(h->name, JT_FACE_BOLD, PAD, 14, W - 2 * PAD, INK); fit(h->value, JT_FACE_BODY, PAD, 36, W - 2 * PAD, LINK);
        on = fact("For you if", h->why, on);
        for (int i = 0; i < T_HOW && h->how[i]; i++) on = fact(i ? "" : "How", h->how[i], on);
        on = fact("Say", h->say, on); on = fact("Call", h->phone, on); on = fact("Read", h->link, on);
        more = on > scroll + page(); foot = more || scroll ? "up/down scrolls   left/right benefit   esc back" : "left/right benefit   esc back";
    } else {
        for (int i = 0; i < 3; i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 16, i == view ? LINK : HINT, views[i]) + 18;
        if (x + jt_text_width(JT_FACE_BODY, "Not the government's app") < W - PAD) right("Not the government's app", JT_FACE_BODY, 16, HINT);   /* the real app says so on its own pages */
        if (view == 0) { home(); foot = sel == 2 ? "type your rent   up/down   tab next page" : "left/right changes it   up/down   tab next page"; }
        else if (view == 1) {
            int i = next(), R = (H - TOP - 36) / LINE; if (!today) i = 0;
            if (i < 0) fit("The province's next paydays are not in here yet. Update the Pi.", JT_FACE_BODY, PAD, TOP, W - 2 * PAD, HINT);
            else for (int k = 0; k < R && i + top + k < DATES; k++) {
                int d = t_dates[i + top + k], y = TOP + k * LINE; day(t, 0, d, 1); jt_text_draw(&win, today && !top && !k ? JT_FACE_BOLD : JT_FACE_BODY, PAD, y, INK, t);
                n = put(t, 0, "for "); put(t, n, covers(d)); right(t, JT_FACE_BODY, y, HINT);
            }
            more = i >= 0 && i + top + R < DATES; foot = "the day it is issued   up/down   tab next page";
        } else {
            int R = (H - TOP - 40 - 36) / ROW;
            rect(PAD, TOP - 6, W - 2 * PAD, 30, RULE); rect(PAD + 1, TOP - 5, W - 2 * PAD - 2, 28, FIELD);
            x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, TOP, INK, typed);
            if (tlen) rect(x + 1, TOP, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, TOP, HINT, "type rent, dental, bus, kids...");
            if (sel < top) top = sel;
            if (sel >= top + R) top = sel - R + 1;
            if (!nr) fit("No benefit has that.", JT_FACE_BODY, PAD, TOP + 40, W - 2 * PAD, HINT);
            for (int i = 0; i < R && top + i < nr; i++) {
                const struct t_help *h = &t_helps[row[top + i]]; int y = TOP + 36 + i * ROW;
                if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
                fit(h->name, JT_FACE_BOLD, PAD, y + 2, W - 2 * PAD, INK); fit(h->value, JT_FACE_BODY, PAD, y + 21, W - 2 * PAD, HINT);
            }
            foot = "up/down   enter opens   tab next page";
        }
    }
    fit(note ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, note ? INK : HINT);
}
static void look(int v) { view = v; sel = top = open = 0; if (v == 2) { sift(); say("talli: benefits ", nr); } else say("talli: page ", v); }
static void show(int i) { char l[80]; sel = i; open = 1; scroll = 0; int n = put(l, 0, "talli: opens "); const char *s = t_helps[row[i]].name; for (int k = 0; s[k] && k < 60; k++) l[n++] = s[k]; l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int turn(int by) {   /* left or right on a home row; 0 when it did nothing */
    if (sel == 0) type = (type + 4 + by) % 4; else if (sel == 1 && type && kids + by >= (type == 3) && kids + by <= KIDS) kids += by; else return 0;
    settle(); keep(); return 1;
}
static int click(int x, int y) {
    if (open) return 0;
    if (y < TOP - 8) { int p = PAD; for (int i = 0; i < 3; i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= p - 9 && x < p + w + 9) { look(i); return 1; } p += w + 18; } return 0; }
    if (view == 0) { int r = (y - TOP - 104) / 30; if (y < TOP + 104 || r > 2) return 0; if (r == sel) return turn(1); sel = r; return 1; }
    int i = (y - TOP - 36) / ROW; if (view != 2 || y < TOP + 36 || i >= ((int)win.height - TOP - 40 - 36) / ROW || top + i >= nr) return 0;
    show(top + i); return 1;
}
static int key(int k) {   /* 0 when it did nothing */
    int up = k == JT_KEY_UP, down = k == JT_KEY_DOWN, side = k == JT_KEY_RIGHT ? 1 : k == JT_KEY_LEFT ? -1 : 0, rub = k == '\b' || k == 127;
    if (open) {
        if (k == JT_KEY_ESC || rub) open = 0; else if (down) { if (more) scroll++; } else if (up) { if (scroll) scroll--; }
        else if (side && sel + side >= 0 && sel + side < nr) show(sel + side); else return 0;
    } else if (k == '\t') look((view + 1) % 3);
    else if (view == 0) {
        if (up) { if (sel) sel--; } else if (down) { if (sel < 2) sel++; }
        else if (side) return turn(side);
        else if (k >= '0' && k <= '9') { int v = (sel == 2 && rent > 0 ? rent : 0) * 10 + k - '0'; if (v > RENT) return 0; sel = 2; rent = v; keep(); }
        else if (rub && rent >= 0) { sel = 2; rent = rent > 9 ? rent / 10 : -1; keep(); }
        else return 0;
    } else if (view == 1) { if (down) { if (more) top++; } else if (up) { if (top) top--; } else return 0; }
    else if (up) { if (sel) sel--; } else if (down) { if (sel + 1 < nr) sel++; }
    else if (k == '\n' || k == JT_KEY_ENTER) { if (nr) show(sel); }
    else if (rub) { if (!tlen) return 0; typed[--tlen] = 0; look(2); }
    else if (k >= ' ' && k < 127 && (tlen || k != ' ')) { if (tlen < TYPED) typed[tlen++] = (char)low(k); typed[tlen] = 0; look(2); }
    else return 0;
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "talli: no window\n", 17); jt_exit(1); }
    today = now(); load(); int i = next(); say("talli: next ", today && i >= 0 ? t_dates[i] : 0); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            int d = now(); if (d != today) { today = d; draw(); flags = JT_POLL_PRESENT; continue; }   /* the clock was set, or it is tomorrow */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        note = 0;
        if (!open && ev.a == JT_KEY_ESC) { if (view != 2 || !tlen) break; typed[tlen = 0] = 0; look(2); }
        else if (!key(ev.a)) continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "talli: closed\n", 14);
    jt_exit(0);
}
