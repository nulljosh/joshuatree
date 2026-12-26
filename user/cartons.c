/* cartons: UPS packages as a ring-3 program (30.47.0, the Pi).
 *
 * Joshua's Cartons (cartons.jaybulb.com): type a UPS number, see how many days until it comes, where it was last scanned and which
 * step it is on. Each number is read by JT_SYS_HTTP_GET from /api/cartons?n= (worker.js). UPS takes 15 to 30 seconds, so that answers
 * "wait" and this asks again every four; one package at a time. The numbers and the last answer for each are JT/CARTONS.TXT, so the
 * list is there with no network. A package that has come is not asked about again, the others every fifteen minutes while this is open.
 * The replies and the file are not trusted: bytes forced printable, every field cut to its room, a row that is not whole dropped.
 * tools/checks/arm64-cartons-check.py adds, waits, removes, breaks it and takes the network away. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x006A6763u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F5F3F0u)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define LINK  (dark ? 0x00E8BD86u : 0x008A5320u)   /* the box's cardboard */
#define PICK  (dark ? 0x00453420u : 0x00F7E9D7u)

#define BOXES 12
#define STEPS 8
#define NUM 18
#define PAD 20
#define TOP 62
#define ROW 46
#define WAIT_T 400            /* ticks, 100 a second: UPS is still being read */
#define AGAIN_T 90000
#define TRIES 14              /* waits before giving up: a minute and more */

struct box {
    char num[NUM + 1], when[32], status[42], last[48], service[42], to[42], step[STEPS][32];
    int got, done, day, ns, st[STEPS], tries; unsigned at, next; const char *err;
};
static struct jt_window_info win JT_DATA;
static struct box bx[BOXES] JT_DATA;
static int nb JT_DATA, sel JT_DATA, top JT_DATA, open JT_DATA, sure JT_DATA, tlen JT_DATA;
static char typed[NUM + 1] JT_DATA, file[16384] JT_DATA;
static const char *note JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, unsigned v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *a, const char *b, int v) { char l[120]; int n = put(l, put(l, 0, a), b); if (v < 0) { l[n++] = '-'; v = -v; } n = num(l, n, (unsigned)v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static unsigned ticks(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static unsigned local(void) { int t = jt_time(0); return t > 1700000000 ? (unsigned)t : 0; }   /* 0 until the network has told this Pi the time */

/* A field of a row into d, cut to cap; 0 when the line ends before stop. */
static int field(const char **p, char stop, char *d, int cap) {
    int n = 0;
    for (; **p && **p != '\n' && **p != stop; (*p)++) if (n < cap - 1) d[n++] = **p;
    d[n] = 0;
    if (**p != stop) return 0;
    if (stop != '\n') (*p)++;
    return 1;
}
static int number(const char **p, char stop, unsigned *v) { char t[12]; if (!field(p, stop, t, sizeof t) || !t[0]) return 0; *v = 0; for (int i = 0; t[i]; i++) { if (t[i] < '0' || t[i] > '9' || i > 9) return 0; *v = *v * 10 + (unsigned)(t[i] - '0'); } return 1; }
static int valid(const char *s) { if (s[0] != '1' || s[1] != 'Z') return 0; int n = 0; for (; s[n]; n++) if (!((s[n] >= '0' && s[n] <= '9') || (s[n] >= 'A' && s[n] <= 'Z'))) return 0; return n == NUM; }
/* An "s " row and the "p " rows after it, from *p, into b. 0, and b as it was, when the s row is not whole. */
static int answer(const char **p, struct box *b) {
    static struct box g JT_DATA; unsigned done, day; const char *q = *p;
    if (q[0] != 's' || q[1] != ' ') return 0;
    q += 2;
    if (!number(&q, '|', &done) || !number(&q, '|', &day) || day > 99999 || !field(&q, '|', g.when, sizeof g.when) || !field(&q, '|', g.status, sizeof g.status) || !g.status[0]
        || !field(&q, '|', g.last, sizeof g.last) || !field(&q, '|', g.service, sizeof g.service) || !field(&q, '\n', g.to, sizeof g.to)) return 0;
    q++; g.ns = 0;
    while (q[0] == 'p' && q[1] == ' ' && g.ns < STEPS) {
        unsigned s; q += 2;
        if (!number(&q, '|', &s) || s > 2 || !field(&q, '\n', g.step[g.ns], sizeof g.step[0])) break;
        q++; g.st[g.ns++] = (int)s;
    }
    for (int i = 0; i <= NUM; i++) g.num[i] = b->num[i];
    g.got = 1; g.done = done == 1; g.day = (int)day; g.tries = 0; g.at = b->at; g.next = b->next; g.err = 0;
    *b = g; *p = q;
    return 1;
}
static void clean(char *s, int n) { s[n] = 0; for (int i = 0; i < n; i++) if (s[i] != '\n' && (s[i] < 0x20 || s[i] > 0x7e)) s[i] = '?'; }

static void save(void) {   /* at most 12 boxes of about 500 bytes, so file always has the room */
    int n = put(file, 0, "cartons 1\n");
    for (int i = 0; i < nb; i++) {
        const struct box *b = &bx[i];
        n = put(file, put(file, put(file, n, "n "), b->num), "|"); n = put(file, num(file, n, b->at), "\n");
        if (!b->got) continue;
        n = put(file, n, "s "); n = put(file, num(file, n, (unsigned)b->done), "|"); n = put(file, num(file, n, (unsigned)b->day), "|");
        const char *f[] = {b->when, b->status, b->last, b->service, b->to};
        for (int k = 0; k < 5; k++) n = put(file, put(file, n, f[k]), k < 4 ? "|" : "\n");
        for (int k = 0; k < b->ns; k++) { n = put(file, n, "p "); n = put(file, num(file, n, (unsigned)b->st[k]), "|"); n = put(file, put(file, n, b->step[k]), "\n"); }
    }
    if (jt_writefile("CARTONS.TXT", file, (unsigned)n) < 0) note = "The card would not take the list. It is only kept until you close this.";
}
static int known(const char *s) { for (int i = 0; i < nb; i++) { int k = 0; while (s[k] && s[k] == bx[i].num[k]) k++; if (!s[k]) return i; } return -1; }
static struct box *add(const char *s) { struct box *b = &bx[nb++]; *b = (struct box){0}; for (int i = 0; i < NUM; i++) b->num[i] = s[i]; b->next = ticks(); return b; }
static void load(void) {
    int n = jt_readfile("CARTONS.TXT", file, sizeof file - 1); if (n <= 0) return;
    clean(file, n); const char *p = file; struct box *b = 0;
    const char *h = "cartons 1\n"; for (; *h; h++) if (*p++ != *h) return;
    while (*p) {
        if (p[0] == 'n' && p[1] == ' ') {
            char t[NUM + 2]; unsigned at; p += 2; b = 0;
            if (field(&p, '|', t, sizeof t) && number(&p, '\n', &at) && valid(t) && nb < BOXES && known(t) < 0) { b = add(t); b->at = at; }
        } else if (b && !b->got && answer(&p, b)) {
            unsigned now = local(), was = now > b->at ? now - b->at : 0;
            if (now && b->at && was < AGAIN_T / 100) b->next = ticks() + AGAIN_T - was * 100;
            continue;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    say("cartons: kept ", "", nb);
}
/* Ask about one box when it is time. One is seen through before the next is asked. 1 when there is something new to draw. */
static int ask(void) {
    int i = 0; unsigned t = ticks();
    while (i < nb && !bx[i].tries) i++;
    if (i == nb) for (i = 0; i < nb && (bx[i].done || (int)(t - bx[i].next) < 0); i++) {}
    if (i == nb || (int)(t - bx[i].next) < 0) return 0;
    struct box *b = &bx[i]; char path[48], r[2048]; put(path, put(path, 0, "/api/cartons?n="), b->num);
    int n = jt_http_get(path, r, sizeof r - 1); const char *p = r + 7, *h = "have 1\n"; int ours = n > 7;
    say("cartons: fetch ", "", n);
    if (n > 0) clean(r, n);
    for (int k = 0; ours && k < 7; k++) ours = r[k] == h[k];
    if (ours && p[0] == 'w' && b->tries < TRIES) { b->tries++; b->next = ticks() + WAIT_T; return b->tries == 1; }
    b->tries = 0; b->next = ticks() + AGAIN_T;
    if (ours && answer(&p, b)) { b->at = local(); save(); say("cartons: read ", b->status, b->day); return 1; }
    if (n == -16) { b->next = ticks() + WAIT_T; return 0; }   /* another app has the network */
    if (n == -19) b->next = ticks() + 6000;
    b->err = n == -19 ? "No network." : ours && p[0] == 'n' ? "UPS can't find this number yet." : "UPS did not answer.";
    say("cartons: ", b->err, i);
    return 1;
}

static int days(const struct box *b, char *t) {   /* "3 days", and 1 when it is that close it stands out */
    unsigned now = local(); int d = now ? b->day - (int)(now / 86400) : 0;
    if (!b->got) { t[0] = 0; return 0; }
    if (b->done) { put(t, 0, "Delivered"); return 0; }
    if (!b->day) { put(t, 0, "No date yet"); return 0; }
    if (!now) { put(t, 0, b->when); return 0; }
    if (d <= 0) { put(t, 0, "Today"); return 1; }
    put(t, num(t, 0, (unsigned)d), d == 1 ? " day" : " days");
    return d == 1;
}
static void ago(const struct box *b, char *t) {
    unsigned now = local(), s = now > b->at ? now - b->at : 0; int n;
    if (b->tries || (!b->got && !b->err)) { put(t, 0, "asking UPS, up to half a minute"); return; }
    if (b->err) { n = put(t, 0, b->err); if (b->got) put(t, n, " This is the last it said."); return; }
    if (!now || !b->at) { t[0] = 0; return; }
    if (s < 60) { put(t, 0, "checked just now"); return; }
    n = num(t, put(t, 0, "checked "), s < 3600 ? s / 60 : s < 86400 ? s / 3600 : s / 86400);
    put(t, n, s < 3600 ? " min ago" : s < 7200 ? " hour ago" : s < 86400 ? " hours ago" : s < 172800 ? " day ago" : " days ago");
}
static int rows(void) { return ((int)win.height - TOP - 36) / ROW; }
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, w = W - 2 * PAD; char t[160]; const char *foot;
    rect(0, 0, W, H, BG);
    if (open) {
        const struct box *b = &bx[sel]; int y = 58, near = days(b, t);
        int x = W - PAD - jt_text_width(JT_FACE_BOLD, t);
        jt_text_draw(&win, JT_FACE_BOLD, x, 16, near ? LINK : INK, t);
        fit(b->got ? b->status : "New package", JT_FACE_BOLD, PAD, 16, x - PAD - 12, INK);
        fit(b->num, JT_FACE_BODY, PAD, 36, w, HINT);
        for (int i = 0; i < b->ns; i++, y += 22) {
            rect(PAD, y + 5, 10, 10, b->st[i] ? LINK : RULE);
            fit(b->step[i], b->st[i] == 1 ? JT_FACE_BOLD : JT_FACE_BODY, PAD + 20, y, w - 20, b->st[i] ? INK : HINT);
            if (i + 1 < b->ns) rect(PAD + 4, y + 15, 2, 12, RULE);
        }
        y += 8;
        const char *k[] = {b->done ? "Delivered" : "Expected", "Last scan", "Service", "Ship to"}, *v[] = {b->when, b->last, b->service, b->to};
        for (int i = 0; i < 4; i++) if (v[i][0]) { jt_text_draw(&win, JT_FACE_BODY, PAD, y, HINT, k[i]); fit(v[i], JT_FACE_BODY, PAD + 90, y, w - 90, INK); y += 20; }
        ago(b, t); fit(t, JT_FACE_BODY, PAD, y + 4, w, HINT);
        foot = sure ? "Remove this package? Enter removes it, Esc keeps it." : "left/right package   r checks again   delete removes   esc back";
    } else {
        rect(PAD, 12, w, 30, RULE); rect(PAD + 1, 13, w - 2, 28, FIELD);
        int x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, INK, typed);
        if (tlen) rect(x + 1, 18, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, HINT, "type a UPS number, it starts with 1Z");
        if (sel < top) top = sel;
        if (sel >= top + rows()) top = sel - rows() + 1;
        if (!nb) fit("No packages yet.", JT_FACE_BODY, PAD, TOP, w, HINT);
        for (int i = 0; i < rows() && top + i < nb; i++) {
            const struct box *b = &bx[top + i]; int y = TOP + i * ROW, near = days(b, t);
            if (top + i == sel) rect(PAD - 6, y, w + 12, ROW - 2, PICK);
            x = W - PAD - jt_text_width(JT_FACE_BOLD, t); jt_text_draw(&win, JT_FACE_BOLD, x, y + 12, near ? LINK : INK, t);
            fit(b->got ? b->status : b->num, JT_FACE_BOLD, PAD, y + 3, x - PAD - 12, INK);
            if (b->got && !b->err) { int n = put(t, 0, b->num); if (b->last[0]) put(t, put(t, n, "   "), b->last); } else ago(b, t);
            fit(t, JT_FACE_BODY, PAD, y + 22, x - PAD - 12, HINT);
        }
        foot = tlen ? "enter adds it   esc clears" : nb ? "up/down   enter opens" : "";
    }
    fit(note ? note : foot, JT_FACE_BODY, PAD, H - 28, w, note || sure ? INK : HINT);
}
static void show(int i) { sel = i; open = 1; sure = 0; say("cartons: shows ", bx[i].num, i); }
static void enter(void) {
    if (!tlen) { if (nb) show(sel); return; }
    if (!valid(typed)) { note = "That doesn't look like a UPS number. They are 18 long and start with 1Z."; return; }
    int i = known(typed);
    if (i < 0 && nb == BOXES) { note = "That is twelve packages, all the room there is. Remove one first."; return; }
    if (i < 0) { add(typed); i = nb - 1; save(); say("cartons: adds ", bx[i].num, i); }
    sel = i; typed[tlen = 0] = 0;
}
static int click(int x, int y) {
    int i = (y - TOP) / ROW; (void)x;
    if (open || y < TOP || i >= rows() || top + i >= nb) return 0;
    show(top + i); return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "cartons: no window\n", 19); jt_exit(1); }
    load(); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (ask() || jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a, ret = k == '\n' || k == JT_KEY_ENTER, del = k == '\b' || k == 127 || k == JT_KEY_DELETE; note = 0;
        if (open && sure) {
            sure = 0;
            if (ret) { say("cartons: removes ", bx[sel].num, sel); for (int i = sel; i + 1 < nb; i++) bx[i] = bx[i + 1]; nb--; if (sel && sel == nb) sel--; open = 0; save(); }
        }
        else if (open) {
            if (k == JT_KEY_ESC) open = 0;
            else if (del) sure = 1;
            else if (k == 'r') { bx[sel].next = ticks(); bx[sel].tries = 1; bx[sel].err = 0; }   /* as one being waited for: asked first, even when it has come */
            else if (k == JT_KEY_RIGHT && sel + 1 < nb) show(sel + 1);
            else if (k == JT_KEY_LEFT && sel) show(sel - 1);
            else continue;
        }
        else if (k == JT_KEY_ESC) { if (!tlen) break; typed[tlen = 0] = 0; }
        else if (ret) enter();
        else if (k == JT_KEY_DOWN) { if (sel + 1 < nb) sel++; }
        else if (k == JT_KEY_UP) { if (sel) sel--; }
        else if (del) { if (!tlen) continue; typed[--tlen] = 0; }
        else if ((k >= '0' && k <= '9') || ((k | 32) >= 'a' && (k | 32) <= 'z' && k < 128)) { if (tlen < NUM) typed[tlen++] = (char)(k >= 'a' ? k - 32 : k); typed[tlen] = 0; }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "cartons: closed\n", 16);
    jt_exit(0);
}
