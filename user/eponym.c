/* eponym: a dictionary that shows where a word came from, as a ring-3 program (30.42.0, the Pi).
 *
 * Joshua's Eponym (eponym.jaybulb.com): type a word, press Enter, and read what it means on the left and the words it grew
 * from on the right, nearest first. Like the real app it keeps no dictionary of its own: every word comes through
 * JT_SYS_HTTP_GET from /api/eponym (worker.js), which asks the real app's API, which reads Wiktionary (CC BY-SA).
 * The reply is untrusted: bytes are forced printable, every count is capped, and a reply that is not "have 1" is no word.
 * tools/checks/arm64-eponym-check.py types a word, a hyphen, a word there is no entry for, and one with the network gone. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FAF8F6u)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x0075726Eu)
#define FIELD (dark ? 0x002C2C2Eu : 0x00FFFFFFu)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define LINK  (dark ? 0x006CB0FFu : 0x000062CCu)

#define WORD_MAX 40
#define DEFS 8
#define FROM 10
#define PAD 20
#define LINE 20

static struct jt_window_info win JT_DATA;
static char body[4097] JT_DATA;
static char typed[WORD_MAX + 1] JT_DATA = "word";   /* the real app opens on "word" too */
static int tlen JT_DATA = 4, fresh JT_DATA = 1;     /* fresh: the next letter starts a new word */
static const char *word JT_DATA, *note JT_DATA = "Looking it up...";
static const char *dpos[DEFS] JT_DATA, *dtext[DEFS] JT_DATA, *lang[FROM] JT_DATA, *old[FROM] JT_DATA, *rel[FROM] JT_DATA;
static int nd JT_DATA, nf JT_DATA, top JT_DATA, more JT_DATA;   /* top: the first line of the meanings shown; more: there are lines below */

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void say(const char *a, int v) {
    char l[64]; int n = 0, k = 0; char t[12];
    while (a[n] && n < 48) { l[n] = a[n]; n++; }
    if (v < 0) { l[n++] = '-'; v = -v; }
    do t[k++] = (char)('0' + v % 10); while ((v /= 10));
    while (k) l[n++] = t[--k];
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
/* s cut to w px with "..." */
static void fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[104]; int n = 0;
    while (s[n] && n < 100) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    jt_text_draw(&win, face, x, y, c, t);
}

/* the next field: up to stop or the line's end; 0 when the line ends first and it had to have a stop */
static char *field(char **p, char stop) {
    char *s = *p;
    while (**p && **p != '\n' && **p != stop) (*p)++;
    if (**p != stop) return 0;
    *(*p)++ = 0;
    return s;
}
static int parse(int n) {
    body[n] = 0; nd = nf = top = 0; word = 0;
    for (int i = 0; i < n; i++) if (body[i] != '\n' && (body[i] < 0x20 || body[i] > 0x7e)) body[i] = '?';
    const char *h = "have 1\n"; for (int i = 0; h[i]; i++) if (body[i] != h[i]) return 0;
    for (char *p = body + 7; *p; ) {
        char k = *p, *q = p + 2, *a, *b;
        if (k == 'w' && len(p) > 5) { q = p + 5; if ((a = field(&q, '\n'))) word = a; }
        else if (k == 'd' && p[1] == ' ' && nd < DEFS) { if ((a = field(&q, '|')) && (b = field(&q, '\n'))) { dpos[nd] = a; dtext[nd++] = b; } }
        else if (k == 'o' && p[1] == ' ' && nf < FROM) {
            if ((a = field(&q, '|')) && (b = field(&q, '|'))) { char *c = field(&q, '\n'); if (c) { lang[nf] = a; old[nf] = b; rel[nf++] = c; } }
        } else { while (*q && *q != '\n') q++; if (*q) q++; }
        if (q <= p) break;
        p = q;
    }
    return word != 0;
}

/* One meaning, wrapped to w. ln counts lines through the whole list; those from top on that fit are drawn. */
static int wrap(const char *s, int x, int y0, int w, int rows, int ln, unsigned c) {
    char t[100]; int n = 0;
    while (*s) {
        int k = 0; while (s[k] && s[k] != ' ') k++;
        int was = n;
        if (n) t[n++] = ' ';
        for (int i = 0; i < k && n < 98; i++) t[n++] = s[i];
        t[n] = 0;
        if (was && jt_text_width(JT_FACE_BODY, t) > w) {
            t[was] = 0;
            if (ln >= top && ln < top + rows) jt_text_draw(&win, JT_FACE_BODY, x, y0 + (ln - top) * LINE, c, t);
            ln++; n = 0; continue;
        }
        s += k; while (*s == ' ') s++;
    }
    if (n) { if (ln >= top && ln < top + rows) jt_text_draw(&win, JT_FACE_BODY, x, y0 + (ln - top) * LINE, c, t); ln++; }
    return ln;
}

static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, side = W >= 480 ? W * 2 / 5 : 0, lw = W - 2 * PAD - (side ? side + 16 : 0);
    rect(0, 0, W, H, BG);
    rect(PAD, 12, W - 2 * PAD, 30, RULE); rect(PAD + 1, 13, W - 2 * PAD - 2, 28, FIELD);
    int x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, INK, typed);
    rect(x + 1, 18, 2, 18, LINK);
    if (fresh && x < W - 170) jt_text_draw(&win, JT_FACE_BODY, x + 12, 18, HINT, "type a word");
    int y = 56, rows = (H - 40 - (y + 30)) / LINE;
    more = 0;
    if (note) fit(note, JT_FACE_BODY, PAD, y, W - 2 * PAD, HINT);
    else {
        fit(word, JT_FACE_BOLD, PAD, y, lw, INK);
        int ln = 0;
        for (int i = 0; i < nd; i++) {
            if (!i || dpos[i][0] != dpos[i - 1][0] || dpos[i][1] != dpos[i - 1][1]) ln = wrap(dpos[i], PAD, y + 26, lw, rows, ln, HINT);
            ln = wrap(dtext[i], PAD + 12, y + 26, lw - 12, rows, ln, INK);
        }
        if (!nd) wrap("No meaning listed, only where it came from.", PAD, y + 26, lw, rows, 0, HINT);
        more = ln > top + rows;
        int fx = side ? W - PAD - side : 0;
        if (side) {
            rect(fx - 12, y, 1, H - 40 - y, RULE);
            jt_text_draw(&win, JT_FACE_BOLD, fx, y, INK, "Where it came from");
            if (!nf) fit("No history listed.", JT_FACE_BODY, fx, y + 26, side, HINT);
            int step = nf && (H - 40 - (y + 26)) / nf < 40 ? LINE : 40;   /* many steps: a line each, the language after the word */
            for (int i = 0; i < nf; i++) {
                int ry = y + 26 + i * step;
                if (ry + step > H - 36) break;
                if (step == 40) { fit(old[i], JT_FACE_BODY, fx, ry, side, LINK); fit(lang[i], JT_FACE_BODY, fx, ry + 17, side, HINT); }
                else { fit(old[i], JT_FACE_BODY, fx, ry, side / 2 - 8, LINK); fit(lang[i], JT_FACE_BODY, fx + side / 2, ry, side / 2, HINT); }
            }
        }
    }
    fit(note ? "enter looks it up   esc closes" : more || top ? "enter looks it up   up/down scrolls   from Wiktionary, CC BY-SA" : "enter looks it up   esc closes   from Wiktionary, CC BY-SA", JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, HINT);
}

static void look(void) {
    char path[24 + WORD_MAX]; int n = 0;
    for (const char *s = "/api/eponym?w="; *s; s++) path[n++] = *s;
    for (int i = 0; i < tlen; i++) path[n++] = typed[i] == ' ' ? '+' : typed[i];
    path[n] = 0;
    int r = jt_http_get(path, body, sizeof body - 1);
    say("eponym: fetch ", r);
    if (r > 0 && r < (int)sizeof body && parse(r)) note = 0;
    else note = r > 0 || r == -400 ? "No entry for that word." : r == -19 ? "No network. Eponym looks its words up online." : "The dictionary did not answer. Press Enter to try again.";
    if (note) { nd = nf = 0; }
    say("eponym: meanings ", nd); say("eponym: origins ", nf);
    fresh = 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "eponym: no window\n", 18); jt_exit(1); }
    draw();
    unsigned flags = JT_POLL_PRESENT;
    int want = 1;   /* a word waits to be looked up: only once the window with "Looking it up" is on the screen */
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want) { want = 0; look(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; continue; }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a;
        if (k == JT_KEY_ESC) break;
        if (k >= 'A' && k <= 'Z') k += 32;
        if (k == '\n' || k == JT_KEY_ENTER) { while (tlen && typed[tlen - 1] == ' ') typed[--tlen] = 0; if (tlen) { want = 1; top = 0; note = "Looking it up..."; } }
        else if (k == '\b' || k == 127) { fresh = 0; if (tlen) typed[--tlen] = 0; }
        else if (k == JT_KEY_DOWN) { if (more) top++; }
        else if (k == JT_KEY_UP) { if (top) top--; }
        else if ((k >= 'a' && k <= 'z') || ((k == ' ' || k == '-' || k == '\'') && !fresh && tlen)) {
            if (fresh) { fresh = 0; tlen = 0; }
            if (tlen < WORD_MAX) typed[tlen++] = (char)k;
            typed[tlen] = 0;
        } else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "eponym: closed\n", 15);
    jt_exit(0);
}
