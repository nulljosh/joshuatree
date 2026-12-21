/* calendar: Day, Week, Month and Year views over EVENTS.TXT, as a real ring-3 program.
 *
 * The seventeenth app to leave the kernel (roadmap 2.0), done the way
 * user/reminders.c was. Same job kernel/calendar.h did in ring 0: the four
 * views, 1-4 to pick one, left/right (up/down, a/d) to step by the view's own
 * unit, [ and ] to move the selected day, t for today, Enter to edit the
 * selected day's one event, Esc to close. Built with no kernel include path,
 * linked flat, loaded off the VFS by exec_user, and it reaches the machine
 * only through int 0x80: SYS_WINDOW_OPEN for a framebuffer, SYS_WINDOW_POLL
 * for input and the present, SYS_TIME for today, and the ordinary file calls
 * (open, read, write, close) for EVENTS.TXT. No new syscall.
 *
 * Today comes from SYS_TIME's seconds since the epoch, so the date math the
 * kernel used to do off the CMOS registers now happens here: days since 1970
 * to a civil date (Howard Hinnant's algorithm, integer only), then Zeller's
 * congruence for the weekday, exactly as calendar.h had it. Both sit above
 * the CALENDAR_MATH_ONLY guard so tools/checks/check-calendar.sh can pull
 * them into a host build and sweep every day 1900-2099 against libc.
 *
 * File format, unchanged: one line per date, "YYYY-MM-DD|text". One event
 * per date; saving a day rewrites its line in place, then the whole file.
 * Samantha's calendar_today tool in kernel/chat.h reads the same file fresh
 * on every call, so the two never disagree.
 *
 * A flat binary has no .bss, so the event list lives in the zeroed pages
 * past _user_end (exec_user zeroes the whole image window before loading).
 *
 * Layout: every y is written as T + offset with T = -32, the same numbers
 * calendar.h used inside a dock window, so tools/checks/calviews-check.py
 * and apptop-check.py probe the same pixels they always did. Glyphs use the
 * shared antialiased DejaVu face; the Year view halves its coverage to fit
 * all six week rows.
 * tools/checks/ring3calendar-check.py drives all of it.
 */

/* ---- pure date math, shared with tools/checks/check-calendar.sh ---- */
#define CAL_DATE_LEN 10 /* "YYYY-MM-DD", not counting the nul */

static int cal_is_leap(int y){ return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

static int cal_days_in_month(int y, int m){
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (m == 2 && cal_is_leap(y)) ? 29 : days[m - 1];
}

/* 0 = Sunday .. 6 = Saturday. y is the full year (2026, not 26). Zeller's
   congruence, Gregorian form, January/February counted as months 13/14
   of the previous year. */
static int cal_dow(int y, int m, int q){
    if (m < 3) { m += 12; y--; }
    int K = y % 100, J = y / 100;
    int h = (q + 13 * (m + 1) / 5 + K + K / 4 + J / 4 + 5 * J) % 7;
    return (h + 6) % 7;
}

/* Zero-padded YYYY-MM-DD, the key EVENTS.TXT and the event dot both use.
   out must hold CAL_DATE_LEN+1 bytes. */
static void cal_date_str(int y, int m, int d, char *out){
    out[0] = '0' + (y / 1000) % 10;
    out[1] = '0' + (y / 100) % 10;
    out[2] = '0' + (y / 10) % 10;
    out[3] = '0' + y % 10;
    out[4] = '-';
    out[5] = '0' + (m / 10) % 10;
    out[6] = '0' + m % 10;
    out[7] = '-';
    out[8] = '0' + (d / 10) % 10;
    out[9] = '0' + d % 10;
    out[10] = 0;
}

/* Seconds since 1970-01-01 (what SYS_TIME returns) to a civil date. */
static void cal_ymd_from_epoch(unsigned t, int *y, int *m, int *d){
    long z = (long)(t / 86400u) + 719468;
    long era = z / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}

#ifndef CALENDAR_MATH_ONLY

#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

/* 27.0.0, the mobbin pass (Fantastical, Google, Notion, Readdle, Apple's own): white and cool grey with one blue; the month
   fills the window, names what is on each day and shows the days around it; a panel beside it has the chosen day and what
   comes next; a day, a view, the arrows, Today and New are all to click; an event is written, changed and deleted in a card. */
#define BAR_Y  9
#define BAR_H  22
#define HEAD_Y 42          /* the weekday names, and the rule under them */
#define GRID_Y 61
#define SIDE_W 220
/* 19.2.0: each colour is a pair, Dark's first; draw() asks the theme (jt_dark, JT_SYS_THEME) and so does the idle loop.
   The accent's fills and the white on them stay as they are in both; a person's own event is blue and a subscribed one
   green, on a tint of the same. On i386, which has no
   JT_SYS_THEME (it answers -ENOSYS and logs it), dark is the constant 0 and Calendar stays Light, as Notes does. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BG     (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define ACCENT 0x000062CC
#define INK    (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define DIM    (dark ? 0x009A9A9Fu : 0x0074747Au)   /* weekends and quiet words */
#define HINT   (dark ? 0x00AEAEB2u : 0x00636368u)
#define FAINT  (dark ? 0x00636368u : 0x00B4B4BCu)   /* the days of the months either side */
#define TITLE  (dark ? 0x006BB2F8u : 0x000062CCu)
#define SEL    (dark ? 0x00203448u : 0x00EAF3FEu)
#define RULE   (dark ? 0x0038383Au : 0x00E3E3E8u)
#define PILL   (dark ? 0x00303032u : 0x00EFEFF3u)
#define PANEL  (dark ? 0x00242426u : 0x00F7F7FAu)
#define EVENT  (dark ? 0x008CC4FFu : 0x00004C9Eu)
#define EV_BG  (dark ? 0x001F3A58u : 0x00D6E8FCu)
#define SUBS   (dark ? 0x007FD6AEu : 0x001B6644u)
#define SUB_BG (dark ? 0x001E3C2Fu : 0x00D8F1E4u)
#define FIELD  (dark ? 0x00303032u : 0x00FFFFFFu)   /* the editor's entry field: white in Light, and in Dark a grey INK reads on (19.9.0) */
#define CARD   (dark ? 0x002C2C2Eu : 0x00F7F7FAu)
#define WHITE  0x00FFFFFF

#define VIEW_DAY   0
#define VIEW_WEEK  1
#define VIEW_MONTH 2
#define VIEW_YEAR  3

#define EVENTS_MAX     64
#define EVENT_TEXT_MAX 40

struct event { char date[CAL_DATE_LEN + 2]; char text[EVENT_TEXT_MAX]; char sub; };   /* sub: from SUBS.TXT (6.19.0), read only, never saved */
extern char _user_end[];

static const char *MONTHS[12] = {"January", "February", "March", "April", "May", "June",
                                 "July", "August", "September", "October", "November", "December"};
static const char *WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *WD_FULL[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *VIEW_NAMES[4] = {"Day", "Week", "Month", "Year"};

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct event *events JT_DATA = 0;
static int count JT_DATA = 0;
static int ty JT_DATA = 2026, tm JT_DATA = 1, td JT_DATA = 1;   /* today */
static int vy JT_DATA = 2026, vm JT_DATA = 1, sel_d JT_DATA = 1; /* the selected day */
static int view JT_DATA = VIEW_MONTH;
static int editing JT_DATA = 0;
static char entry[EVENT_TEXT_MAX] JT_DATA = {0};
static int entry_len JT_DATA = 0;

/* ---- drawing: antialiased libjt text and a few shapes ---- */
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static void put(int x, int y, unsigned c) { jt_pixel(&win, x, y, c); }
static void text(const char *s, int x, int y, unsigned fg) { jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static int text_w(const char *s) { return jt_text_width(JT_FACE_BODY, s); }
static void text_bold(const char *s, int x, int y, unsigned fg) { jt_text_draw(&win, JT_FACE_BOLD, x, y, fg, s); }
static void fill_circle(int cx, int cy, int r, unsigned c) { jt_disc(&win, cx, cy, r, c); }   /* the same footprint, antialiased at scale 2 */
/* A pill from centre (x0,cy) to centre (x1,cy), radius r. */
static void capsule(int x0, int x1, int cy, int r, unsigned c) {
    rect(x0, cy - r, x1 - x0 + 1, 2 * r + 1, c);
    fill_circle(x0, cy, r, c);
    fill_circle(x1, cy, r, c);
}
/* Word-wrapped text, 18px lines, clipped to w by h. Breaks at word
   boundaries by pixel width; a word wider than the box is cut with "...". */
static void wrapped(const char *s, int x, int y, int w, int h, unsigned fg) {
    int lines = h / 18;
    if (w < 8 || lines < 1) return;
    char line[96];
    for (int ln = 0; *s && ln < lines; ln++) {
        int len = 0;
        for (;;) {
            int st = len ? len + 1 : 0; /* where the next word starts, after one space */
            int we = st; while (s[we] && s[we] != ' ') we++;
            if (we >= (int)sizeof line - 4) break;
            for (int i = 0; i < we; i++) line[i] = s[i];
            line[we] = 0;
            if (len && text_w(line) > w) break;
            len = we;
            if (!s[len]) break;
        }
        for (int i = 0; i < len; i++) line[i] = s[i];
        line[len] = 0;
        if (text_w(line) > w) {
            while (len > 0) {
                line[len] = 0;
                char t[100]; int k = 0;
                for (int i = 0; i < len; i++) t[k++] = line[i];
                t[k++] = '.'; t[k++] = '.'; t[k++] = '.'; t[k] = 0;
                if (text_w(t) <= w) { for (int i = 0; i <= k; i++) line[i] = t[i]; break; }
                len--;
            }
        }
        text(line, x, y + ln * 18, fg);
        while (s[len] && s[len] != ' ') len++; /* skip the rest of a cut word */
        s += len;
        while (*s == ' ') s++;
    }
}

/* ---- small string builders, no libc ---- */
static int cal_put(char *out, int p, const char *s){ while (*s) out[p++] = *s++; out[p] = 0; return p; }
static int cal_put_num(char *out, int p, int v){
    char t[12]; int n = 0;
    if (v == 0) t[n++] = '0';
    while (v > 0) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) out[p++] = t[--n];
    out[p] = 0; return p;
}
static int cal_put_mon3(char *out, int p, int m){
    const char *s = MONTHS[m - 1];
    for (int i = 0; i < 3 && s[i]; i++) out[p++] = s[i];
    out[p] = 0; return p;
}
static void say(const char *pfx, const char *s) { /* one line, one write: what the check reads */
    char line[80]; int l = 0;
    while (*pfx && l < 70) line[l++] = *pfx++;
    while (*s && l < 78) line[l++] = *s++;
    line[l++] = '\n';
    jt_write(1, line, (unsigned)l);
}
static void say_num(const char *pfx, int v) {
    char num[12]; cal_put_num(num, 0, v);
    say(pfx, num);
}

/* ---- EVENTS.TXT ---- */
static int str_eq(const char *a, const char *b){ while (*a && *a == *b) { a++; b++; } return *a == *b; }

static int find(const char *ds){
    for (int i = 0; i < count; i++) if (str_eq(events[i].date, ds)) return i;
    return -1;
}

static int taking_sub JT_DATA = 0;   /* load() is reading SUBS.TXT: a date the person already has keeps theirs */
static void take_line(const char *line, int n){
    if (n < CAL_DATE_LEN || count >= EVENTS_MAX) return;
    if (taking_sub) { char d[CAL_DATE_LEN + 1]; int k = 0; for (; k < CAL_DATE_LEN; k++) d[k] = line[k]; d[k] = 0; if (find(d) >= 0) return; }
    struct event *e = &events[count];
    e->sub = (char)taking_sub;
    int i = 0, j = 0;
    while (i < n && line[i] != '|' && j < CAL_DATE_LEN) e->date[j++] = line[i++];
    e->date[j] = 0;
    if (i < n && line[i] == '|') i++;
    j = 0;
    while (i < n && j < EVENT_TEXT_MAX - 1) e->text[j++] = line[i++];
    e->text[j] = 0;
    count++;
}

static void load_file(const char *name) {
    int fd = jt_open(name, JT_O_RDONLY);
    if (fd < 0) return;
    char chunk[128], line[CAL_DATE_LEN + EVENT_TEXT_MAX + 4];
    int p = 0, n;
    while ((n = jt_read(fd, chunk, sizeof chunk)) > 0) {
        for (int i = 0; i < n; i++) {
            char ch = chunk[i];
            if (ch == '\r') continue;
            if (ch == '\n') { take_line(line, p); p = 0; continue; }
            if (p < (int)sizeof line) line[p++] = ch;
        }
    }
    if (p) take_line(line, p); /* last line had no newline */
    jt_close(fd);
}
static void load(void) {
    count = 0;
    load_file("EVENTS.TXT");
    int mine = count;
    taking_sub = 1; load_file("SUBS.TXT"); taking_sub = 0;   /* 6.19.0: a subscribed calendar, written by the kernel's `calendar subscribe URL` */
    if (count > mine) say_num("calendar: subscribed events ", count - mine);
}

static int unsaved JT_DATA = 0;   /* 27.0.0: the window closes its sheet and redraws first, then the loop writes the file: a card can take a second or two */
static int save(void) {
    unsaved = 0;
    int fd = jt_open("EVENTS.TXT", JT_O_WRONLY | JT_O_CREAT | JT_O_TRUNC);
    if (fd < 0) { jt_write(1, "calendar: save failed\n", 22); return 0; }
    char line[CAL_DATE_LEN + EVENT_TEXT_MAX + 4];
    int kept = 0;
    for (int i = 0; i < count; i++) {
        if (events[i].sub) continue;   /* a subscribed event belongs to its feed */
        kept++;
        int l = cal_put(line, 0, events[i].date);
        line[l++] = '|';
        l = cal_put(line, l, events[i].text);
        line[l++] = '\n';
        jt_write(fd, line, (unsigned)l);
    }
    if (jt_close(fd) < 0) { jt_write(1, "calendar: save failed\n", 22); return 0; }
    say_num("calendar: saved ", kept);
    return 1;
}

/* One event per date: overwrite the existing line for ds in place. */
static void set_event(const char *ds, const char *txt){
    int idx = find(ds);
    if (idx < 0) {
        if (count >= EVENTS_MAX) return;
        idx = count++;
        cal_put(events[idx].date, 0, ds);
    }
    events[idx].sub = 0;   /* editing a subscribed day makes it the person's own */
    int c = 0;
    for (; txt[c] && c < EVENT_TEXT_MAX - 1; c++) events[idx].text[c] = txt[c];
    events[idx].text[c] = 0;
    unsaved = 1;
    say("calendar: event ", ds);
}

static void drop_event(const char *ds){
    int i = find(ds); if (i < 0 || events[i].sub) return;   /* a subscribed one is its feed's */
    for (count--; i < count; i++) events[i] = events[i + 1];
    unsaved = 1; say("calendar: removed ", ds);
}

static int str_after(const char *a, const char *b){ while (*a && *a == *b) { a++; b++; } return (unsigned char)*a > (unsigned char)*b; }   /* dates sort as text */
static int date_of(const char *s, int *y, int *m, int *d){   /* a line of a file is anyone's: 0 unless it is a real date */
    for (int i = 0; i < CAL_DATE_LEN; i++) if (i == 4 || i == 7 ? s[i] != '-' : s[i] < '0' || s[i] > '9') return 0;
    *y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + s[3] - '0'; *m = (s[5] - '0') * 10 + s[6] - '0'; *d = (s[8] - '0') * 10 + s[9] - '0';
    return *m >= 1 && *m <= 12 && *d >= 1 && *d <= cal_days_in_month(*y, *m);
}
static int event_on(int y, int m, int d){   /* its number, or -1 */
    char ds[CAL_DATE_LEN + 1]; cal_date_str(y, m, d, ds);
    return find(ds);
}

/* ---- date stepping, rolling month and year ends ---- */
static void add_days(int *y, int *m, int *d, int delta){
    *d += delta;
    while (*d < 1) { if (--*m < 1) { *m = 12; --*y; } *d += cal_days_in_month(*y, *m); }
    while (*d > cal_days_in_month(*y, *m)) { *d -= cal_days_in_month(*y, *m); if (++*m > 12) { *m = 1; ++*y; } }
}
static void add_months(int *y, int *m, int *d, int delta){
    int k = (*y) * 12 + (*m - 1) + delta;
    *y = k / 12; *m = k % 12 + 1;
    if (*d > cal_days_in_month(*y, *m)) *d = cal_days_in_month(*y, *m);
}

static void read_today(void){
    unsigned now = 0; jt_time(&now);
    cal_ymd_from_epoch(now, &ty, &tm, &td);
}

/* ---- the views, calendar.h's own layout ---- */
static int side(void){ return view != VIEW_YEAR && win.width >= 700 ? SIDE_W : 0; }
static int wide(void){ return (int)win.width - side(); }
static void slab(int x, int y, int w, int h, int r, unsigned c){   /* round corners */
    rect(x + r, y, w - 2 * r, h, c); rect(x, y + r, w, h - 2 * r, c);
    for (int i = 0; i < 4; i++) fill_circle(i & 1 ? x + w - 1 - r : x + r, i & 2 ? y + h - 1 - r : y + r, r, c);
}
static void clipped(int face, const char *t, int x, int y, int w, unsigned fg){   /* cut with .. to fit w */
    char b[EVENT_TEXT_MAX + 3]; int n = 0; while (t[n] && n < EVENT_TEXT_MAX) { b[n] = t[n]; n++; }
    b[n] = 0;
    if (jt_text_width(face, b) > w) do { b[--n] = '.'; b[n + 1] = '.'; b[n + 2] = 0; } while (n > 0 && jt_text_width(face, b) > w);
    jt_text_draw(&win, face, x, y, fg, b);
}
static void chip(int e, int x, int y, int w){   /* an event's name on its colour */
    slab(x, y, w, 18, 4, events[e].sub ? SUB_BG : EV_BG);
    clipped(JT_FACE_BODY, events[e].text, x + 6, y + 1, w - 10, events[e].sub ? SUBS : EVENT);
}
static void number(int d, int cx, int cy, int today, unsigned fg){
    char num[4]; cal_put_num(num, 0, d);
    if (today) fill_circle(cx, cy, 11, ACCENT);
    text(num, cx - text_w(num) / 2, cy - 8, today ? WHITE : fg);
}

/* The bar, right to left: New, the four views, the arrows with Today between. Item 0 to 3 is a view, 4 and 6 the arrows, 5
   Today, 7 New. */
static int today_w(void){ return win.width < 464 ? 0 : 56; }   /* 30.17.4: no room for the word in a narrow window, where it sat on the month's name; the arrows close up */
static int bar_x(int i, int *w){
    int r = (int)win.width - 12, tod = today_w(), seg = tod ? 54 : 48, x;
    if (i == 7) { *w = 28; return r - 28; }
    r -= 38; x = r - 4 * seg;
    if (i < 4) { *w = seg; return x + i * seg; }
    x -= 10; if (i == 6) { *w = 24; return x - 24; }
    if (i == 5) { *w = tod; return x - 24 - tod; }
    *w = 24; return x - 24 - tod - 24;
}
static void draw_header(void){
    int w, x = bar_x(0, &w), cy = BAR_Y + BAR_H / 2;
    capsule(x + 11, x + 4 * w - 11, cy, 11, PILL);
    for (int i = 0; i < 4; i++) {
        x = bar_x(i, &w);
        if (i == view) capsule(x + 11, x + w - 11, cy, 10, ACCENT);
        text(VIEW_NAMES[i], x + (w - text_w(VIEW_NAMES[i])) / 2, cy - 8, i == view ? WHITE : HINT);
    }
    int x0 = bar_x(4, &w), span = 48 + today_w(); capsule(x0 + 11, x0 + span - 11, cy, 11, PILL);
    for (int k = 0; k < 5; k++) {   /* the arrows, two strokes each */
        rect(x0 + 10 + k, cy - k, 2, 1, HINT); rect(x0 + 10 + k, cy + k, 2, 1, HINT);
        rect(x0 + span - 12 - k, cy - k, 2, 1, HINT); rect(x0 + span - 12 - k, cy + k, 2, 1, HINT);
    }
    x = bar_x(5, &w); if (w) text("Today", x + (w - text_w("Today")) / 2, cy - 8, INK);
    x = bar_x(7, &w); capsule(x + 11, x + w - 11, cy, 11, ACCENT);
    rect(x + w / 2 - 5, cy - 1, 10, 2, WHITE); rect(x + w / 2 - 1, cy - 5, 2, 10, WHITE);
}

static void draw_title(const char *title){
    char t[48]; int w, n = cal_put(t, 0, title), room = bar_x(4, &w) - 14 - 12;
    for (int i = n - 6; i > 0 && jt_text_width(JT_FACE_BOLD, t) > room; i--)   /* it would run under the arrows: a year goes, the last one first */
        if (t[i] == ',' && t[i + 2] >= '1' && t[i + 2] <= '9') cal_put(t, i, t + i + 6);
    if (jt_text_width(JT_FACE_BOLD, t) <= room + 12) text_bold(t, 14, BAR_Y + 3, INK);   /* narrower than anything else needs: the arrows and the days still say where you are */
}
static void weekday(int c, int x, int w){ text(WD[c], x + (w - text_w(WD[c])) / 2, HEAD_Y, (c == 0 || c == 6) ? DIM : HINT); }

/* The month's cells: column c starts at cell_x(c), and row r is cell_h() tall from GRID_Y. */
static int cell_x(int c){ return wide() * c / 7; }
static int month_rows(void){ return (cal_dow(vy, vm, 1) + cal_days_in_month(vy, vm) + 6) / 7; }
static int cell_h(void){ return ((int)win.height - GRID_Y) / month_rows(); }

static void draw_month(void){
    int first = cal_dow(vy, vm, 1), rows = month_rows(), h = cell_h();
    char title[24]; int p = cal_put(title, 0, MONTHS[vm - 1]);
    p = cal_put(title, p, " "); cal_put_num(title, p, vy);
    int tw; if (jt_text_width(JT_FACE_BOLD, title) > bar_x(4, &tw) - 14 - 12) { p = cal_put_mon3(title, 0, vm); p = cal_put(title, p, " "); cal_put_num(title, p, vy); }   /* half a screen: Sep 2026 */
    draw_title(title);
    for (int c = 0; c < 7; c++) weekday(c, cell_x(c), cell_x(c + 1) - cell_x(c));
    int y = vy, m = vm, d = 1; add_days(&y, &m, &d, -first);
    for (int i = 0; i < rows * 7; i++) {
        int c = i % 7, x = cell_x(c), w = cell_x(c + 1) - x, top = GRID_Y + i / 7 * h, in = m == vm;
        if (in && d == sel_d) rect(x + 1, top, w - 1, h - 1, SEL);
        rect(x, top - 1, w, 1, RULE); if (c) rect(x, top, 1, h - 1, RULE);
        number(d, x + w - 16, top + 13, y == ty && m == tm && d == td, !in ? FAINT : (c == 0 || c == 6) ? DIM : INK);
        int e = event_on(y, m, d);
        if (e >= 0 && h >= 44) chip(e, x + 4, top + 25, w - 7);
        else if (e >= 0) fill_circle(x + 10, top + 13, 3, events[e].sub ? SUBS : ACCENT);
        add_days(&y, &m, &d, 1);
    }
}

static void draw_week(void){
    int sy = vy, sm = vm, sd = sel_d;
    add_days(&sy, &sm, &sd, -cal_dow(sy, sm, sd));
    int ey = sy, em = sm, ed = sd;
    add_days(&ey, &em, &ed, 6);

    char title[40]; int p = cal_put_mon3(title, 0, sm);
    p = cal_put(title, p, " "); p = cal_put_num(title, p, sd);
    if (sy != ey) { p = cal_put(title, p, ", "); p = cal_put_num(title, p, sy); }
    p = cal_put(title, p, " - ");
    if (em != sm) { p = cal_put_mon3(title, p, em); p = cal_put(title, p, " "); }
    p = cal_put_num(title, p, ed); p = cal_put(title, p, ", "); cal_put_num(title, p, ey);
    draw_title(title);

    int bottom = (int)win.height, y = sy, m = sm, d = sd;
    for (int c = 0; c < 7; c++) {
        int x = cell_x(c), w = cell_x(c + 1) - x;
        if (y == vy && m == vm && d == sel_d) rect(x + 1, GRID_Y, w - 1, bottom - GRID_Y, SEL);
        if (c) rect(x, GRID_Y, 1, bottom - GRID_Y, RULE);
        weekday(c, x, w);
        number(d, x + w / 2, GRID_Y + 18, y == ty && m == tm && d == td, (c == 0 || c == 6) ? DIM : INK);
        int e = event_on(y, m, d);
        if (e >= 0) {   /* a card, as long as its words need */
            int lines = text_w(events[e].text) / (w - 24) + 1; if (lines > 5) lines = 5;
            slab(x + 4, GRID_Y + 38, w - 7, lines * 18 + 10, 5, events[e].sub ? SUB_BG : EV_BG);
            wrapped(events[e].text, x + 10, GRID_Y + 43, w - 18, lines * 18 + 2, events[e].sub ? SUBS : EVENT);
        }
        add_days(&y, &m, &d, 1);
    }
    rect(0, GRID_Y - 1, wide(), 1, RULE);
}

static int long_date(char *o, int y, int m, int d){   /* "Saturday, October 3" */
    int p = cal_put(o, 0, WD_FULL[cal_dow(y, m, d)]); p = cal_put(o, p, ", ");
    p = cal_put(o, p, MONTHS[m - 1]); p = cal_put(o, p, " "); return cal_put_num(o, p, d);
}
static void draw_day(void){
    char title[48]; int p = cal_put(title, 0, WD[cal_dow(vy, vm, sel_d)]), w = wide();
    p = cal_put(title, p, ", "); p = cal_put_mon3(title, p, vm); p = cal_put(title, p, " "); p = cal_put_num(title, p, sel_d);
    p = cal_put(title, p, ", "); cal_put_num(title, p, vy);
    draw_title(title);
    rect(0, BAR_Y + BAR_H + 9, w, 1, RULE);
    number(sel_d, 30, 64, vy == ty && vm == tm && sel_d == td, INK); text(WD_FULL[cal_dow(vy, vm, sel_d)], 50, 56, HINT);
    int e = event_on(vy, vm, sel_d);
    if (e >= 0) {
        int lines = text_w(events[e].text) / (w - 76) + 1;
        slab(16, 86, w - 32, lines * 18 + 38, 8, events[e].sub ? SUB_BG : EV_BG);
        rect(26, 96, 3, lines * 18 + 18, events[e].sub ? SUBS : ACCENT);
        text(events[e].sub ? "Subscribed" : "All day", 38, 94, HINT);
        wrapped(events[e].text, 38, 114, w - 64, lines * 18 + 2, events[e].sub ? SUBS : EVENT);
    } else {
        const char *a = "Nothing on this day", *b = "Click New, or press Enter, to add something";
        text_bold(a, (w - jt_text_width(JT_FACE_BOLD, a)) / 2, (int)win.height / 2 - 6, INK);
        text(b, (w - text_w(b)) / 2, (int)win.height / 2 + 16, HINT);
    }
}

/* Beside the grid: the chosen day, then what comes after it, soonest first. */
static void draw_side(void){
    int x = wide(), w = side(), y = BAR_Y + BAR_H + 10; if (!w) return;
    rect(x, y, w, (int)win.height - y, PANEL); rect(x, y, 1, (int)win.height - y, RULE); rect(x, y, w, 1, RULE);
    char b[48], last[CAL_DATE_LEN + 1]; long_date(b, vy, vm, sel_d); y += 12;
    text_bold(b, x + 14, y, vy == ty && vm == tm && sel_d == td ? TITLE : INK); y += 24;
    int e = event_on(vy, vm, sel_d);
    if (e >= 0) chip(e, x + 14, y, w - 28); else text("No events", x + 14, y + 1, HINT);
    y += 34; text_bold("Coming up", x + 14, y, INK); y += 24;
    cal_date_str(vy, vm, sel_d, last);
    int shown = 0;
    for (; y + 38 < (int)win.height; y += 42, shown++) {
        int best = -1;
        for (int i = 0; i < count; i++) if (str_after(events[i].date, last) && (best < 0 || str_after(events[best].date, events[i].date))) best = i;
        if (best < 0) break;
        for (int i = 0; i <= CAL_DATE_LEN; i++) last[i] = events[best].date[i];
        int ey, em, ed; if (!date_of(last, &ey, &em, &ed)) break;
        int p = cal_put(b, 0, WD[cal_dow(ey, em, ed)]); p = cal_put(b, p, ", "); p = cal_put_mon3(b, p, em); p = cal_put(b, p, " "); p = cal_put_num(b, p, ed);
        if (ey != vy) { p = cal_put(b, p, ", "); cal_put_num(b, p, ey); }
        rect(x + 14, y + 1, 3, 34, events[best].sub ? SUBS : ACCENT);
        text(b, x + 24, y, HINT); clipped(JT_FACE_BODY, events[best].text, x + 24, y + 18, w - 38, INK);
    }
    if (!shown) text("Nothing yet", x + 14, y, HINT);
}

/* Half-size dates reuse the normal antialiased face, averaging each 2x2 coverage block. */
static void small_date(const char *s, int cx, int cy, unsigned fg) {
    if (jt_scale(&win) > 1) {   /* a hi-res window: the face at half size, drawn by the kernel, instead of averaging 2x2 blocks */
        int w = (text_w(s) + 1) / 2;
        jt_text_draw_half(&win, JT_FACE_BODY, cx - w / 2, cy - 4, fg, s);
        return;
    }
    unsigned pixels[32 * 16] = {0};
    struct jt_window_info scratch = {32, 16, 32, pixels};
    jt_text_draw(&scratch, JT_FACE_BODY, 0, 0, WHITE, s);
    int w = (text_w(s) + 1) / 2;
    for (int y = 0; y < 8; y++) for (int x = 0; x < w; x++) {
        unsigned a = 0;
        for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++)
            a += pixels[(y * 2 + dy) * 32 + x * 2 + dx] & 255;
        a /= 4;
        int px = cx - w / 2 + x, py = cy - 4 + y;
        if (!a || px < 0 || py < 0 || px >= (int)win.width || py >= (int)win.height) continue;
        unsigned bg = win.pixels[(unsigned)py * win.width + (unsigned)px], rgb = 0;
        for (unsigned shift = 0; shift < 24; shift += 8)
            rgb |= ((((fg >> shift) & 255) * a + ((bg >> shift) & 255) * (255 - a)) / 255) << shift;
        put(px, py, rgb);
    }
}

static int year_top(void){ return BAR_Y + BAR_H + 14; }
static void draw_year(void){
    char title[8]; cal_put_num(title, 0, vy);
    draw_title(title);
    int ww = (int)win.width, top = year_top(), bottom = (int)win.height - 6;
    int mw = (ww - 40) / 4, mh = (bottom - top) / 3;
    for (int mo = 1; mo <= 12; mo++) {
        int gx = 20 + ((mo - 1) % 4) * mw, gy = top + ((mo - 1) / 4) * mh;
        int cur = mo == vm;
        int col_w = (mw - 16) / 7;
        int gx0 = gx + (mw - col_w * 7) / 2;
        text_bold(MONTHS[mo - 1], gx0 + 2, gy, cur ? TITLE : HINT);
        int row_top = gy + 20, row_h = (mh - 24) / 6;
        if (row_h < 4) row_h = 4;
        int first = cal_dow(vy, mo, 1), n = cal_days_in_month(vy, mo);
        for (int d = 1; d <= n; d++) {
            int idx = first + d - 1, r = idx / 7, c = idx % 7;
            int cx = gx0 + c * col_w + col_w / 2, cy = row_top + r * row_h + row_h / 2;
            int today = (vy == ty && mo == tm && d == td);
            int sel = cur && d == sel_d;
            int ev = event_on(vy, mo, d) >= 0;
            unsigned fg = today ? WHITE : ev ? EVENT : ((c == 0 || c == 6) ? DIM : INK);
            int half = row_h / 2;
            if (sel) rect(cx - col_w / 2 + 1, cy - half, col_w - 2, row_h, SEL);
            if (today) fill_circle(cx, cy, half > 1 ? half : 2, ACCENT);
            char num[4]; cal_put_num(num, 0, d);
            if (row_h >= 16 && text_w(num) + 2 <= col_w) {
                text(num, cx - text_w(num) / 2, cy - 8, fg);
            } else if (row_h >= 8 && (text_w(num) + 1) / 2 + 2 <= col_w) {
                small_date(num, cx, cy, fg);
            } else if (!today) {
                rect(cx - 1, cy - 1, 3, 3, fg);
            }
        }
    }
}

/* The editor, a card over the page. Button 0 is Save, 1 Cancel, 2 Delete (an event of the person's own). */
#define ED_W 380
#define ED_H 138
static int ed_x(void){ return ((int)win.width - ED_W) / 2; }
static int ed_y(void){ return ((int)win.height - ED_H) / 2 - 10; }
static int ed_own(void){ int e = event_on(vy, vm, sel_d); return e >= 0 && !events[e].sub; }
static int ed_button(int i){ return ed_x() + (i == 0 ? ED_W - 16 - 72 : i == 1 ? ED_W - 16 - 72 - 8 - 72 : 16); }
static void draw_editor(void){
    int x = ed_x(), y = ed_y(); char b[48];
    static const char *const N[] = { "Save", "Cancel", "Delete" };
    slab(x - 1, y - 1, ED_W + 2, ED_H + 2, 11, RULE); slab(x - 1, y + 1, ED_W + 2, ED_H + 3, 11, RULE); slab(x, y, ED_W, ED_H, 10, CARD);
    text_bold(event_on(vy, vm, sel_d) >= 0 ? "Edit Event" : "New Event", x + 16, y + 12, INK);
    long_date(b, vy, vm, sel_d); text(b, x + ED_W - 16 - text_w(b), y + 12, HINT);
    slab(x + 16, y + 44, ED_W - 32, 30, 6, ACCENT); slab(x + 17, y + 45, ED_W - 34, 28, 5, FIELD);
    const char *tl = entry; while (*tl && text_w(tl) > ED_W - 32 - 24) tl++;   /* keep the tail in view */
    if (!entry_len) text("What is happening?", x + 28, y + 51, DIM);
    int ex = entry_len ? jt_text_draw(&win, JT_FACE_BODY, x + 26, y + 51, INK, tl) : x + 25;
    rect(ex + 1, y + 51, 1, 16, ACCENT);   /* caret */
    for (int i = 0; i < (ed_own() ? 3 : 2); i++) {
        int bx = ed_button(i); capsule(bx + 12, bx + 72 - 12, y + 104, 12, i ? PILL : ACCENT);
        text(N[i], bx + (72 - text_w(N[i])) / 2, y + 96, i == 0 ? WHITE : INK);
    }
    jt_write(1, "calendarprompt\n", 15); /* one per redraw: what the keystroke checks count */
}

static void draw(void){
#if !defined(__i386__)
    dark = jt_dark();
#endif
    rect(0, 0, (int)win.width, (int)win.height, BG);
    draw_header();
    if (view == VIEW_DAY) draw_day();
    else if (view == VIEW_WEEK) draw_week();
    else if (view == VIEW_YEAR) draw_year();
    else draw_month();
    draw_side();
    if (editing) draw_editor();
}

static void begin_edit(void){
    editing = 1; entry_len = 0; entry[0] = 0;
    char ds[CAL_DATE_LEN + 1]; cal_date_str(vy, vm, sel_d, ds);
    int e = find(ds);
    if (e >= 0) { int c = 0; while (events[e].text[c] && c < EVENT_TEXT_MAX - 1) { entry[c] = events[e].text[c]; c++; } entry_len = c; entry[c] = 0; }
}

static void finish_edit(void){
    editing = 0;
    entry[entry_len] = 0;
    char ds[CAL_DATE_LEN + 1]; cal_date_str(vy, vm, sel_d, ds);
    if (entry_len == 0) { drop_event(ds); return; }   /* emptied: it is gone */
    set_event(ds, entry);
}

static void go(int step){   /* one day, week, month or year on or back */
    if (view == VIEW_DAY) add_days(&vy, &vm, &sel_d, step);
    else if (view == VIEW_WEEK) add_days(&vy, &vm, &sel_d, 7 * step);
    else if (view == VIEW_YEAR) add_months(&vy, &vm, &sel_d, 12 * step);
    else add_months(&vy, &vm, &sel_d, step);
}
static void go_today(void){ read_today(); vy = ty; vm = tm; sel_d = td; }
static void set_view(int v){ view = v; say_num("calendar: view ", view); }
static void pick(int y, int m, int d){   /* a day clicked: chosen; clicked again, written on */
    if (y == vy && m == vm && d == sel_d) { begin_edit(); return; }
    vy = y; vm = m; sel_d = d;
    char ds[CAL_DATE_LEN + 1]; cal_date_str(y, m, d, ds); say("calendar: picked ", ds);
}
static void on_click(int x, int y){
    int w;
    if (editing) {
        int cx = ed_x(), cy = ed_y();
        if (x < cx || x >= cx + ED_W || y < cy || y >= cy + ED_H) { editing = 0; return; }
        for (int i = 0; i < (ed_own() ? 3 : 2) && y >= cy + 90 && y < cy + 118; i++) if (x >= ed_button(i) && x < ed_button(i) + 72) {
            if (i == 2) entry_len = 0;
            if (i == 1) editing = 0; else finish_edit();
            return;
        }
        return;
    }
    if (y < BAR_Y + BAR_H + 4) {
        for (int i = 0; i < 8; i++) { int bx = bar_x(i, &w); if (x < bx || x >= bx + w) continue;
            if (i < 4) set_view(i); else if (i == 5) go_today(); else if (i == 7) begin_edit(); else go(i - 5);
        }
        return;
    }
    if (view == VIEW_YEAR) {   /* a month */
        int c = (x - 20) * 4 / ((int)win.width - 40), r = (y - year_top()) * 3 / ((int)win.height - 6 - year_top());
        if (x < 20 || c > 3 || r < 0 || r > 2) return;
        vm = r * 4 + c + 1; if (sel_d > cal_days_in_month(vy, vm)) sel_d = cal_days_in_month(vy, vm);
        set_view(VIEW_MONTH); return;
    }
    if (x >= wide() || y < GRID_Y || view == VIEW_DAY) return;
    int c = 0; while (c < 6 && x >= cell_x(c + 1)) c++;
    int py = vy, pm = vm, pd;
    if (view == VIEW_WEEK) { pd = sel_d; add_days(&py, &pm, &pd, c - cal_dow(vy, vm, sel_d)); }
    else { int r = (y - GRID_Y) / cell_h(); if (r >= month_rows()) return; pd = 1; add_days(&py, &pm, &pd, r * 7 + c - cal_dow(vy, vm, 1)); }
    pick(py, pm, pd);
}

/* Returns 1 when the window should close. */
static int on_key(int k){
    if (editing) {
        if (k == JT_KEY_ESC) editing = 0;
        else if (k == JT_KEY_ENTER) finish_edit();
        else if (k == 8) { if (entry_len > 0) entry[--entry_len] = 0; }
        else if (k >= 32 && k < 127 && entry_len < EVENT_TEXT_MAX - 1) { entry[entry_len++] = (char)k; entry[entry_len] = 0; }
        return 0;
    }
    if (k == JT_KEY_ESC) return 1;
    if (k == '`') { jt_write(1, "calendar: crashing on purpose\n", 30); *(volatile int *)0 = 1; } /* deliberate crash, as in every ring-3 app */
    if (k >= '1' && k <= '4') { set_view(k - '1'); return 0; }
    int step = 0;
    if (k == JT_KEY_LEFT || k == JT_KEY_UP || k == 'a') step = -1;
    else if (k == JT_KEY_RIGHT || k == JT_KEY_DOWN || k == 'd') step = 1;
    if (step) go(step);
    else if (k == 't') go_today();
    else if (k == '[') add_days(&vy, &vm, &sel_d, -1);
    else if (k == ']') add_days(&vy, &vm, &sel_d, 1);
    else if (k == JT_KEY_ENTER || k == 'n') begin_edit();
    return 0;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) {
        jt_write(2, "calendar: no window\n", 20);
        jt_exit(1);
    }
    {   /* one line, one write: what tools/checks/ring3calendar-check.py asserts on */
        char line[48]; int l = cal_put(line, 0, "calendar: ring-3 window ");
        l = cal_put_num(line, l, (int)win.width); line[l++] = 'x';
        l = cal_put_num(line, l, (int)win.height); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }

    events = (struct event *)(((unsigned long)_user_end + 15ul) & ~15ul);
    read_today();
    vy = ty; vm = tm; sel_d = td;
    {   /* the date and weekday this program computed from SYS_TIME, for the check to compare */
        char line[48]; int l = cal_put(line, 0, "calendar: today ");
        char ds[CAL_DATE_LEN + 1]; cal_date_str(ty, tm, td, ds);
        l = cal_put(line, l, ds); l = cal_put(line, l, " dow ");
        l = cal_put_num(line, l, cal_dow(ty, tm, td)); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    load();
    say_num("calendar: loaded ", count);
    draw();

    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; } /* JT_EV_RESIZE: remapped, repaint at the new size */
        flags = 0;
        if (r == -11 /* -EAGAIN */) {
#if !defined(__i386__)
            if (jt_dark() != dark) { draw(); jt_write(1, dark ? "calendar: theme dark\n" : "calendar: theme light\n", dark ? 21 : 22); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            if (unsaved && ++unsaved > 3) save();   /* two passes of the desktop later, the redraw is on the screen */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;

        if (ev.kind == JT_EV_CLICK) {
            if (ev.a < 0 || ev.b < 0 || ev.a >= (int)win.width || ev.b >= (int)win.height) break; /* chrome X or dock */
            on_click(ev.a, ev.b); draw(); flags = JT_POLL_PRESENT; continue;
        }
        if (ev.kind == 6 && !unsaved) { load(); draw(); flags = JT_POLL_PRESENT; continue; }   /* 30.2.0, JT_EV_RELOAD (user/notes.c): Samantha kept a day */
        if (ev.kind != JT_EV_KEY) { flags = JT_POLL_PRESENT; continue; }
        if (on_key(ev.a)) break;
        draw(); flags = JT_POLL_PRESENT;
    }
    if (unsaved) save();
    jt_write(1, "calendar: closed\n", 17);
    jt_exit(0);
}

#endif /* CALENDAR_MATH_ONLY */
