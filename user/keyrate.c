/* keyrate: the typing test, as a real ring-3 program.
 *
 * The first app to leave the kernel (roadmap 2.0, step one). It reaches the
 * machine only through int 0x80: SYS_WINDOW_OPEN for a framebuffer,
 * SYS_WINDOW_POLL for input, SYS_TASKS for the 100 Hz clock, SYS_EXIT to
 * leave. A bug here is this program's problem, not the kernel's.
 *
 * 16.4.0: it plays like the real Keyrate (nulljosh/keyrate). A run is 30
 * seconds from the first key. Every keystroke counts: a letter you pass turns
 * brown, a wrong one gets a red underline, extra letters show red, backspace
 * fixes the word but a slip still counts as a miss. Space moves to the next
 * word. Then a result: wpm, raw and accuracy scored by user/keyrate_score.h
 * (the real app's rules, checked against its own vectors by
 * tools/checks/keyrate-score-check.py), and a keyboard with your five worst
 * keys in blue. R or Return starts again. One serial line per result,
 * "keyrate: result wpm N raw N acc N". Not ported: the 1,000-word list,
 * quotes, modes, lessons and accounts. tools/apps-upstream.json tracks it.
 *
 * The backquote key (`) is the deliberate crash: it writes through a null
 * pointer, which is a page fault at ring 3. The kernel reaps this task,
 * drops its window and goes back to the desktop. tools/checks/
 * ring3app-check.py presses it on purpose and asserts exactly that.
 *
 * Glyphs: antialiased DejaVu via libjt/text.h. There is no font syscall and a
 * program draws its own pixels, so it carries its own letters. No .bss in a
 * flat binary, so every global is JT_DATA.
 */
#include "jtsys.h"
#include "libjt/string.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "keyrate_score.h"

#define BG    0x00FAF8F6
#define INK   0x001C1C1E
#define DONE  0x00884B16   /* a passed letter: tools/checks/ring3app-check.py counts this brown */
#define HINT  0x0075726E
#define WRONG 0x00B51616
#define LIT   0x000062CC   /* brand blue: the keys you missed most */
#define KEYBG 0x00E8E5E0
#define RUN_TICKS 3000     /* 30 seconds at 100 Hz */

static const char *WORDS[] = {
    "the","quick","brown","fox","jumps","over","lazy","dog","time","people",
    "water","first","would","these","other","after","words","world","school",
    "still","every","great","might","under","never","found","those","while",
    "place","right","small","sound","between","name","home","read","hand",
    "large","spell","add","even","land","here","must","big","high","such",
    "follow","act","why","ask","men","change","went","light","kind","off",
    "need","house","try","again","animal","point","mother","near","self",
    "work","part","take","get","made","live","where","much","back","only",
};
#define WORD_COUNT (int)(sizeof(WORDS) / sizeof(WORDS[0]))
#define TYPED_MAX 32

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static char target[256] JT_DATA;
static unsigned char st[256] JT_DATA;      /* per target letter: 0 not yet, 1 right, 2 wrong or skipped */
static char typed[TYPED_MAX] JT_DATA;      /* the word being typed now */
static int tlen JT_DATA, ws JT_DATA, tn JT_DATA, phase JT_DATA;   /* phase: 0 waiting, 1 running, 2 result */
static unsigned rng JT_DATA, start JT_DATA;
static struct kr_tally tally JT_DATA;
static unsigned misses[27] JT_DATA;
static struct kr_stats res JT_DATA;
static int top[5] JT_DATA, ntop JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static void text(const char *s, int x, int y, unsigned fg) { jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static int width(const char *s) { return jt_text_width(JT_FACE_BODY, s); }

/* One glyph at a time so typed and untyped letters take different inks; returns the advance. */
static int put1(char c, int x, int y, unsigned fg) {
    char t[2] = { c, 0 };
    jt_text_draw(&win, JT_FACE_BODY, x, y, fg, t);
    return width(t);
}

static int gen_words(char *buf, int cap, unsigned *r) {
    int len = 0;
    while (len < cap - 12) {
        if (len > 0) buf[len++] = ' ';
        *r = *r * 1103515245u + 12345u;
        const char *w = WORDS[((*r >> 16) & 0x7fff) % WORD_COUNT];
        while (*w) buf[len++] = *w++;
    }
    buf[len] = 0;
    return len;
}

static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int n = 0, k = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) buf[k++] = tmp[--n];
    buf[k] = 0;
    return k;
}
static int cat(char *b, int p, const char *s) { while (*s && p < 94) b[p++] = *s++; b[p] = 0; return p; }
static int catn(char *b, int p, unsigned v) { char t[12]; utoa10(v, t); return cat(b, p, t); }

static unsigned ticks(void) { struct jt_tasks t; jt_tasks(&t, 0); return t.ticks; }
static int word_len(void) { int n = 0; while (ws + n < tlen && target[ws + n] != ' ') n++; return n; }

static void new_words(void) { tlen = gen_words(target, sizeof target, &rng); memset(st, 0, sizeof st); ws = 0; }
static void new_run(void) {
    new_words();
    tn = 0; phase = 0; ntop = 0;
    tally.correct = tally.wrong = tally.words = 0;
    memset(misses, 0, sizeof misses);
}
static void miss(char want) { int s = want ? kr_slot(want) : -1; if (s >= 0) misses[s]++; }

/* The run so far, the word being typed counted as the last one (no space after it). */
static void score(unsigned el, struct kr_stats *o) {
    struct kr_tally f = tally;
    if (tn) kr_word(&f, typed, tn, target + ws, word_len(), 0);
    kr_stats(&f, el * 10u, o);
}
static void finish(void) {
    score(RUN_TICKS, &res);
    ntop = kr_top(misses, top);
    phase = 2;
    char l[64]; int p = cat(l, 0, "keyrate: result wpm ");
    p = catn(l, p, res.wpm); p = cat(l, p, " raw "); p = catn(l, p, res.raw); p = cat(l, p, " acc "); p = catn(l, p, res.accuracy);
    l[p++] = '\n';
    jt_write(1, l, (unsigned)p);
}

static void key(int k) {
    int twn = word_len();
    if (k == '\b' || k == 127) {
        if (tn > 0) { tn--; if (tn < twn) st[ws + tn] = 0; }
        return;
    }
    if (k == ' ') {
        if (!tn) return;                           /* a space at a word's start does nothing */
        miss(kr_missed(typed, tn, target + ws, twn, tn));
        for (int c = tn; c < twn; c++) st[ws + c] = 2;   /* skipped letters */
        kr_word(&tally, typed, tn, target + ws, twn, 1);
        tn = 0;
        ws += twn + 1;
        if (ws >= tlen) new_words();
        return;
    }
    if (k < 33 || k > 126 || tn >= TYPED_MAX) return;
    typed[tn] = (char)k;
    miss(kr_missed(typed, tn + 1, target + ws, twn, tn));
    if (tn < twn) st[ws + tn] = typed[tn] == target[ws + tn] ? 1 : 2;
    tn++;
}

static void draw_run(int W, int H) {
    int x = 20, y = 44, i = 0, twn = word_len();
    while (i < tlen) {   /* wrap at word boundaries: a word that will not fit moves down whole */
        int e = i, ww = 0, cur = i == ws;
        while (e < tlen && target[e] != ' ') { char t[2] = { target[e], 0 }; ww += width(t); e++; }
        if (cur) for (int c = twn; c < tn; c++) { char t[2] = { typed[c], 0 }; ww += width(t); }
        if (x > 20 && x + ww > W - 20) { x = 20; y += 24; }
        for (; i < e; i++) {
            if (cur && i - ws == tn) rect(x, y, 2, 19, LIT);   /* the caret */
            int a = put1(target[i], x, y, st[i] ? DONE : INK);
            if (st[i] == 2) rect(x, y + 19, a, 2, WRONG);
            x += a;
        }
        if (cur) for (int c = twn; c < tn; c++) x += put1(typed[c], x, y, WRONG);   /* extra letters */
        if (cur && tn >= twn) rect(x, y, 2, 19, LIT);
        if (i < tlen) { x += put1(' ', x, y, INK); i++; }
    }
    char b[96];
    if (phase == 1) {
        unsigned el = ticks() - start;
        int p = catn(b, 0, el >= RUN_TICKS ? 0 : (RUN_TICKS - el + 99) / 100); p = cat(b, p, " s left");
        if (el >= 100) { struct kr_stats o; score(el, &o); p = cat(b, p, "   "); p = catn(b, p, o.wpm); cat(b, p, " wpm"); }
        text(b, 20, H - 30, DONE);
    } else text("type to begin: 30 seconds   esc closes", 20, H - 30, HINT);
}

static void draw_result(int W, int H) {
    char b[96]; int p;
    p = catn(b, 0, res.wpm); p = cat(b, p, " wpm      "); p = catn(b, p, res.raw); p = cat(b, p, " raw      ");
    p = catn(b, p, res.accuracy); cat(b, p, "% accuracy");
    text(b, 20, 20, INK);
    static const char *rows[4] = {"qwertyuiop", "asdfghjkl", "zxcvbnm", " "};
    int pitch = (W - 40) / 10; if (pitch > 38) pitch = 38; if (pitch < 16) pitch = 16;
    int kw = pitch - 4, kh = pitch * 30 / 38, x0 = (W - (10 * pitch - 4)) / 2, y0 = 60;
    for (int r = 0; r < 4; r++) {
        int n = (int)strlen(rows[r]), y = y0 + r * (kh + 6);
        for (int c = 0; c < n; c++) {
            char k = rows[r][c];
            int x = r == 3 ? (W - (5 * pitch - 4)) / 2 : x0 + c * pitch + r * pitch / 2;
            int w = r == 3 ? 5 * pitch - 4 : kw, lit = 0;
            for (int i = 0; i < ntop; i++) if (kr_key(top[i]) == k) lit = 1;
            rect(x, y, w, kh, lit ? LIT : KEYBG);
            if (k != ' ') { char t[2] = { (char)(k - 32), 0 }; text(t, x + (w - width(t)) / 2, y + (kh - 18) / 2, lit ? 0x00FFFFFF : INK); }
        }
    }
    int ly = y0 + 4 * (kh + 6) + 8;
    if (!ntop) cat(b, 0, "no keys missed");
    else {
        p = cat(b, 0, "missed most: ");
        for (int i = 0; i < ntop; i++) {
            if (i) p = cat(b, p, ", ");
            char k[2] = { kr_key(top[i]), 0 };
            p = cat(b, p, k[0] == ' ' ? "space" : k); p = cat(b, p, " "); p = catn(b, p, misses[top[i]]);
        }
    }
    text(b, x0, ly, INK);
    text("r or return: again   esc closes", 20, H - 30, HINT);
}

static void draw(void) {
    int W = (int)win.width, H = (int)win.height;
    rect(0, 0, W, H, BG);
    if (phase == 2) draw_result(W, H); else draw_run(W, H);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) {
        jt_write(2, "keyrate: no window\n", 19);
        jt_exit(1);
    }
    {   /* one line, one write: what tools/checks/ring3app-check.py asserts on */
        char line[48]; int l = 0;
        const char *pfx = "keyrate: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    unsigned now = 0; jt_time(&now);
    rng = now | 1;
    new_run();

    /* Poll + yield, not a blocking read: int 0x80 runs with interrupts off, so the kernel
       cannot sleep a program inside it. Present only on the poll after a redraw. */
    int dirty = 1, present = 0;
    unsigned shown = 0;
    for (;;) {
        if (dirty) { draw(); dirty = 0; present = 1; }
        struct jt_event ev;
        int r = jt_window_poll(&ev, present ? JT_POLL_PRESENT : 0);
        present = 0;
        if (r == -11 /* -EAGAIN */) {
            if (phase == 1) {
                unsigned el = ticks() - start;
                if (el >= RUN_TICKS) { finish(); dirty = 1; continue; }
                if (el / 100 != shown) { shown = el / 100; dirty = 1; continue; }   /* the countdown, once a second */
            }
            jt_sched_yield();
            continue;
        }
        if (r != 1) break;
        if (jt_window_resized(&ev, &win)) { dirty = 1; continue; }   /* JT_EV_RESIZE */
        if (ev.kind != JT_EV_KEY) continue;
        if (ev.a == JT_KEY_ESC) break;
        if (ev.a == '`') {
            /* The deliberate crash. Announced first so the check can tell a
               requested fault from an accidental one. */
            jt_write(1, "keyrate: crashing on purpose\n", 29);
            *(volatile int *)0 = 1;
        }
        if (phase == 2) {
            if (ev.a == 'r' || ev.a == 'R' || ev.a == '\n' || ev.a == JT_KEY_ENTER) { new_run(); dirty = 1; }
            continue;
        }
        if (ev.a > 255) continue;
        if (phase == 0) {
            if (ev.a == ' ' || ev.a == '\b' || ev.a == 127 || ev.a < 33) continue;   /* only a letter starts the clock */
            phase = 1; start = ticks(); shown = 0;
        }
        key(ev.a);
        dirty = 1;
    }
    jt_write(1, "keyrate: closed\n", 16);
    jt_exit(0);
}
