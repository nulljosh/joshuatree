/* quotes: the film-quote guessing game, as a real ring-3 program.
 *
 * The fourth app to leave the kernel (roadmap 2.0), done exactly the way
 * user/keyrate.c, user/toroid.c and user/calculator.c were. Same deck and
 * game drivers/app_quotestreak.c ran in ring 0: a line from a film, four
 * titles, pick the right one and the streak grows, miss and it resets.
 * Built with no kernel include path, linked flat, loaded off the VFS by
 * exec_user, and it reaches the machine only through int 0x80:
 * SYS_WINDOW_OPEN for a framebuffer, SYS_WINDOW_POLL for input and the
 * present, SYS_EXIT to leave.
 *
 * Glyphs: the kernel's 8x16 VGA fallback font, same as Keyrate, Toroid
 * and Calculator. The backquote key (`) is the deliberate crash, same as
 * the other three: a write through a null pointer, a page fault at ring
 * 3, reaped by the kernel. tools/checks/ring3quotes-check.py presses it
 * on purpose.
 *
 * 19.0.0: the window opens hires (libjt/hires.h), so on a 1080p Pi screen at scale 2 its boxes and text are drawn at
 * device pixels, sharp, not a 1x picture doubled. At scale 1 and on i386 it draws as before.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"   /* 19.0.0 */

/* 19.7.0: each colour is a pair, Dark's first; qs_draw() asks the theme (jt_dark, JT_SYS_THEME) and so does the idle
   loop. Light is the old palette to the bit. In Dark the right answer is a deep green and a miss a deep red, both
   still telling the two apart, with white text. On i386, which has no JT_SYS_THEME, dark is the constant 0. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BG    (dark ? 0x001C1C1Eu : 0x00FAF8F6u) /* GUI_BG */
#define OPT   (dark ? 0x002C2C2Eu : 0x00F1EDE7u)
#define RIGHT (dark ? 0x001F4A2Bu : 0x00CFE8D2u)
#define MISS  (dark ? 0x00552724u : 0x00F0D0CCu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x0075726Eu)

#define QS_OPT_Y0 150
#define QS_OPT_H  34

typedef struct { const char *line; const char *film; } QsQuote;
#include "quotes_deck.h"   /* 15.12.0: 107 film lines from Coda; 30.29.0: its TV and game lines too. tools/gen/gen_quotes_deck.py */
/* 30.29.0, caught up with Coda (nulljosh/coda): three decks, as it has. D or a click on a name at the top changes the
   deck; the streak carries over, the round starts again. Each deck's length is coprime with 7 (the walk) and over 13
   (the three wrong answers sit 3, 8 and 13 rows on): the generator and tools/checks/coda-deck-check.py hold that. */
#define QS_ROWS(a) ((int)(sizeof(a) / sizeof((a)[0])))
static const struct { const QsQuote *rows; int n; const char *name, *ask; } QS_DECKS[3] = {
    {QS_FILM, QS_ROWS(QS_FILM), "Films", "Which film is this from?"},
    {QS_TV,   QS_ROWS(QS_TV),   "TV",    "Which show is this from?"},
    {QS_GAME, QS_ROWS(QS_GAME), "Games", "Which game is this from?"},
};
static int qs_deck JT_DATA = 0;
#define QS_DECK  (QS_DECKS[qs_deck].rows)
#define QS_COUNT (QS_DECKS[qs_deck].n)
#define QS_TAB_Y 12

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static int qs_round JT_DATA = 0, qs_streak JT_DATA = 0, qs_best JT_DATA = 0, qs_pick JT_DATA = -1;

static int qs_seed JT_DATA = 0;   /* 15.12.0: where this game starts in the deck, from the clock */
static int qs_cur(void){ return (qs_seed + qs_round * 7) % QS_COUNT; } /* 7 is coprime with every deck's length, so every line comes up once per lap */
/* Option slot -> deck index. The right answer sits in slot (round % 4);
   the other three are the next deck rows that are not the answer. */
static int qs_option(int slot){
    int right = qs_round % 4, cur = qs_cur();
    if (slot == right) return cur;
    int n = slot < right ? slot : slot - 1;
    return (cur + 3 + n * 5) % QS_COUNT == cur ? (cur + 1) % QS_COUNT : (cur + 3 + n * 5) % QS_COUNT;
}

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* 19.0.0: hires.h, logical pixels, sharp at scale 2 */
static int text(const char *s, int x, int y, unsigned fg) { /* returns the x after the last glyph */
    return jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s);
}
static void etext(const char *s, int x, int y, int maxw, unsigned fg) {
    char t[72]; int n = 0;
    while (s[n] && n < 64) { t[n] = s[n]; n++; }
    t[n] = 0;
    if (jt_text_width(JT_FACE_BODY, t) > maxw) {
        while (n > 0) {
            t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0;
            if (jt_text_width(JT_FACE_BODY, t) <= maxw) break;
            t[--n] = 0;
        }
        if (n == 0) t[0] = 0;
    }
    jt_text_draw(&win, JT_FACE_BODY, x, y, fg, t);
}
/* Word wrap in the bold face, breaking only at spaces, 22 px a line. */
static void bwrap(const char *s, int x, int y, int w, int ymax, unsigned fg) {
    char line[96]; int ll = 0;
    while (*s && y + 20 <= ymax) {
        int we = 0;
        while (s[we] && s[we] != ' ') we++;
        char trial[96]; int tl = 0;
        for (int i = 0; i < ll; i++) trial[tl++] = line[i];
        if (ll) trial[tl++] = ' ';
        for (int i = 0; i < we && tl < 94; i++) trial[tl++] = s[i];
        trial[tl] = 0;
        if (ll && jt_text_width(JT_FACE_BOLD, trial) > w) {
            line[ll] = 0; jt_text_draw(&win, JT_FACE_BOLD, x, y, fg, line); y += 22; ll = 0;
            continue;
        }
        for (int i = 0; i <= tl; i++) line[i] = trial[i];
        ll = tl; s += we;
        while (*s == ' ') s++;
    }
    if (ll && y + 20 <= ymax) { line[ll] = 0; jt_text_draw(&win, JT_FACE_BOLD, x, y, fg, line); }
}
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}

static void qs_draw(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    rect(0, 0, (int)win.width, (int)win.height, BG);
    for (int d = 0, x = 20; d < 3; d++) {   /* 30.29.0: the three decks, the open one in bold */
        x = jt_text_draw(&win, d == qs_deck ? JT_FACE_BOLD : JT_FACE_BODY, x, QS_TAB_Y, d == qs_deck ? INK : HINT, QS_DECKS[d].name) + 18;
    }
    text(QS_DECKS[qs_deck].ask, 20, 40, HINT);
    bwrap(QS_DECK[qs_cur()].line, 20, 70, (int)win.width - 40, QS_OPT_Y0 - 8, INK);
    int right = qs_round % 4;
    for (int s = 0; s < 4; s++) {
        int y = QS_OPT_Y0 + s * QS_OPT_H;
        unsigned bg = OPT;
        if (qs_pick >= 0 && s == right) bg = RIGHT;   /* the answer, shown once you have picked */
        else if (qs_pick == s) bg = MISS;              /* your miss */
        rect(20, y, (int)win.width - 40, QS_OPT_H - 6, bg);
        char lab[2] = {(char)('1' + s), 0};
        text(lab, 30, y + 5, HINT);
        etext(QS_DECK[qs_option(s)].film, 56, y + 5, (int)win.width - 96, INK);
    }
    char line[40]; int l = 0;
    const char *t;
    for (t = "streak "; *t; t++) line[l++] = *t;
    l += utoa10((unsigned)qs_streak, line + l);
    for (t = "   best "; *t; t++) line[l++] = *t;
    l += utoa10((unsigned)qs_best, line + l);
    line[l] = 0;
    int low = (int)win.height - 52 < QS_OPT_Y0 + 4 * QS_OPT_H;   /* 27.0.0: a half-screen window is short, and the line ran under the last answer: the top right then */
    text(line, low ? (int)win.width - 20 - jt_text_width(JT_FACE_BODY, line) : 20, low ? 40 : (int)win.height - 52, INK);
    etext(qs_pick < 0 ? "1-4 or click to answer   d: next deck   esc closes" : (qs_pick == right ? "right. any key for the next one" : "missed. any key for the next one"), 20, low ? QS_OPT_Y0 + 4 * QS_OPT_H - 4 : (int)win.height - 30, (int)win.width - 40, HINT);
}

static int qs_tab_at(int x, int y) {   /* which deck name a click landed on, or -1 */
    if (y < QS_TAB_Y - 4 || y >= QS_TAB_Y + 22) return -1;
    for (int d = 0, x0 = 20; d < 3; d++) {
        int w = jt_text_width(d == qs_deck ? JT_FACE_BOLD : JT_FACE_BODY, QS_DECKS[d].name);
        if (x >= x0 - 6 && x < x0 + w + 6) return d;
        x0 += w + 18;
    }
    return -1;
}
static void qs_open(int d) {
    qs_deck = d; qs_round = 0; qs_pick = -1;
    { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); qs_seed = (int)(t.ticks % (unsigned)QS_COUNT); }
    char line[40]; int l = 0;
    const char *t;
    for (t = "quotes: deck "; *t; t++) line[l++] = *t;
    for (t = QS_DECKS[d].name; *t; t++) line[l++] = *t;
    line[l++] = ' '; l += utoa10((unsigned)QS_COUNT, line + l); line[l++] = '\n';
    jt_write(1, line, (unsigned)l);   /* one line, one write: what the checks read */
    qs_draw();
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) {
        jt_write(2, "quotes: no window\n", 19);
        jt_exit(1);
    }
    {   /* one line, one write: what tools/checks/ring3quotes-check.py asserts on */
        char line[48]; int l = 0;
        const char *pfx = "quotes: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }

    { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); qs_seed = (int)(t.ticks % (unsigned)QS_COUNT); }
    qs_round = 0; qs_streak = 0; qs_best = 0; qs_pick = -1;
    qs_draw();

    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { qs_draw(); flags = JT_POLL_PRESENT; continue; } /* JT_EV_RESIZE: remapped, repaint at the new size */
        flags = 0;
        if (r == -11 /* -EAGAIN */) {
#if !defined(__i386__)
            if (jt_dark() != dark) { qs_draw(); jt_write(1, dark ? "quotes: theme dark\n" : "quotes: theme light\n", dark ? 19 : 20); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            jt_sched_yield(); continue;
        }
        if (r != 1) break;

        int slot = -1;
        if (ev.kind == JT_EV_CLICK) {
            int tab = qs_tab_at(ev.a, ev.b);
            if (tab >= 0) { if (tab != qs_deck) qs_open(tab); flags = JT_POLL_PRESENT; continue; }
            if (ev.b >= QS_OPT_Y0 && ev.b < QS_OPT_Y0 + 4 * QS_OPT_H && ev.a >= 20 && ev.a < (int)win.width - 20)
                slot = (ev.b - QS_OPT_Y0) / QS_OPT_H;
            else
                break; /* the titlebar X, or anywhere off the answers, same as every other app */
        } else if (ev.kind == JT_EV_KEY) {
            if (ev.a == JT_KEY_ESC) break;
            if (ev.a == '`') {
                jt_write(1, "quotes: crashing on purpose\n", 29);
                *(volatile int *)0 = 1;
            }
            if (ev.a == 'd' || ev.a == 'D') { qs_open((qs_deck + 1) % 3); flags = JT_POLL_PRESENT; continue; }
            if (ev.a >= '1' && ev.a <= '4') slot = ev.a - '1';
        } else {
            flags = JT_POLL_PRESENT;
            continue;
        }

        if (qs_pick >= 0) {
            qs_pick = -1; qs_round++;
            /* One line, one write: the marker tools/checks/ring3quotes-check.py
               reads to confirm the round advanced past a picked answer. */
            char line[16]; int l = 0;
            const char *pfx = "quotes: next\n"; while (*pfx) line[l++] = *pfx++;
            jt_write(1, line, (unsigned)l);
            qs_draw(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (slot < 0) { flags = JT_POLL_PRESENT; continue; }
        qs_pick = slot;
        int right = qs_round % 4;
        if (slot == right) { qs_streak++; if (qs_streak > qs_best) qs_best = qs_streak; }
        else qs_streak = 0;
        /* One line, one write: what tools/checks/ring3quotes-check.py reads
           to confirm the real parser/answer logic ran, not just the draw. */
        char line[32]; int l = 0;
        const char *pfx = "quotes: pick "; while (*pfx) line[l++] = *pfx++;
        line[l++] = (char)('1' + slot);
        const char *sfx = slot == right ? " right\n" : " miss\n";
        while (*sfx) line[l++] = *sfx++;
        jt_write(1, line, (unsigned)l);
        qs_draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "quotes: closed\n", 16);
    jt_exit(0);
}
