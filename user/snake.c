/* snake: Snake, as a ring-3 program (roadmap "Paddle ... and Snake").
 *
 * A grid sized to the window, a snake that grows by one cell for each apple, and walls that end the run, as does
 * your own tail. The arrows (or w, a, s, d) turn it; it cannot reverse onto itself. It moves on the kernel tick
 * clock like user/paddle.c, a cell every eight ticks to start and a little faster with every five apples, and only
 * the cells that changed are repainted. p pauses, and n then moves one cell a press (how a script plays it exactly);
 * space plays again, esc closes.
 *
 * Apples come from a fixed xorshift seed, so tools/checks/ring3-snake-check.py knows where the first one is,
 * steers onto it and expects "snake: apple 1".
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. On i386, which has no JT_SYS_THEME, dark is the constant 0.
   26.21.3: Snake joined Paddle and Bricks: a night-teal board in the navy arena, a rounded mint snake with eyes that
   look where it goes, an amber apple with a leaf, the apples in scoreboard digits and a card for what it waits for. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BAND    (dark ? 0x000A1226u : 0x000E1C44u)   /* the arena and its scoreboard */
#define FIELD   (dark ? 0x000C2230u : 0x00103040u)   /* the board round the grid */
#define SQA     (dark ? 0x00102A3Au : 0x00143A4Cu)   /* the checker's two squares */
#define SQB     (dark ? 0x000D2533u : 0x00113444u)
#define CARD    (dark ? 0x00050A1Cu : 0x000A1536u)
#define TEXTW   (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define BANDDIM (dark ? 0x009BAAD0u : 0x00A9B9E2u)
#define SUBINK  (dark ? 0x00B6C4E6u : 0x00B6C4E6u)
#define BODY    0x0034D399u   /* the snake */
#define HEAD    0x009AF0CCu   /* its head, lit */
#define EYE     0x00FFFFFFu
#define PUPIL   0x000A1226u
#define APPLE   0x00FB923Cu   /* an amber-orange apple */
#define APPLEHI 0x00FFD7A8u
#define LEAF    0x0034D399u
#define AMBER   0x00FFB020u
#define AMBERHI 0x00FFD474u

#define BANDH 64      /* the scoreboard */
#define TOP   (BANDH + 8)   /* the board's top edge */
#define OX    14      /* the arena's margin round the board */
#define MB    14
#define CR    12
#define CELL  16
#define MAXW  64
#define MAXH  40
#define MAXN  (MAXW * MAXH)

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static unsigned short body[MAXN] JT_DATA = {0};   /* cells as y * MAXW + x, head first */
static int len JT_DATA = 0, gw JT_DATA = 0, gh JT_DATA = 0, dir JT_DATA = 0, next_dir JT_DATA = 0, carded JT_DATA = 0;
static int apple JT_DATA = -1, apples JT_DATA = 0, over JT_DATA = 0, paused JT_DATA = 0, every JT_DATA = 8, wait JT_DATA = 0, moving JT_DATA = 0;   /* moving: an arrow started it */
static unsigned seed JT_DATA = 0x1B8735E3u;   /* 26.21.3: re-chosen for the inset board (47 by 15), so the first apple sits ahead of the head in the default window */

static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static void say_n(const char *pfx, int v) {
    char line[48]; int l = 0;
    while (*pfx) line[l++] = *pfx++;
    l += utoa10((unsigned)v, line + l); line[l++] = '\n'; line[l] = 0;
    say(line);
}
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int text(const char *s, int x, int y, unsigned fg, int face) { return jt_text_draw(&win, face, x, y, fg, s); }
static int cbot(void) { return (int)win.height - MB; }
static int ox(void) { return ((int)win.width - gw * CELL) / 2; }
static int oy(void) { return TOP + (cbot() - TOP - gh * CELL) / 2; }
static int cx_(int c) { return ox() + (c % MAXW) * CELL; }
static int cy_(int c) { return oy() + (c / MAXW) * CELL; }
static void square(int c) { rect(cx_(c), cy_(c), CELL, CELL, ((c % MAXW) + (c / MAXW)) & 1 ? SQB : SQA); }
static int on_snake(int c) { for (int i = 0; i < len; i++) if (body[i] == c) return 1; return 0; }
static void seg(int i) {   /* body cell i, rounded, bridged to the cells before and after it so the snake is one piece */
    int c = body[i], x = cx_(c), y = cy_(c);
    unsigned col = i ? BODY : HEAD;
    square(c);
    jt_rrect(&win, x + 2, y + 2, CELL - 4, CELL - 4, 5, col);
    for (int k = -1; k <= 1; k += 2) {
        int j = i + k; if (j < 0 || j >= len) continue;
        int d = (int)body[j] - c;
        if (d == 1) rect(x + CELL / 2, y + 2, CELL / 2, CELL - 4, col);
        else if (d == -1) rect(x, y + 2, CELL / 2, CELL - 4, col);
        else if (d == MAXW) rect(x + 2, y + CELL / 2, CELL - 4, CELL / 2, col);
        else if (d == -MAXW) rect(x + 2, y, CELL - 4, CELL / 2, col);
    }
    if (!i) {   /* two eyes, looking the way it goes */
        int fx = dir == 0 ? 1 : dir == 2 ? -1 : 0, fy = dir == 1 ? 1 : dir == 3 ? -1 : 0;
        int ex = x + CELL / 2 + fx * 2, ey = y + CELL / 2 + fy * 2;
        int px = fy ? 4 : 0, py = fx ? 4 : 0;   /* the eyes sit side by side across the way it faces */
        if (!fx && !fy) { px = 0; py = 4; }
        for (int s = -1; s <= 1; s += 2) {
            jt_disc(&win, ex + s * px, ey + s * py, 2, EYE);
            rect(ex + s * px + fx, ey + s * py + fy, 1, 1, PUPIL);
        }
    }
}
static void draw_apple(void) {
    int x = cx_(apple), y = cy_(apple);
    square(apple);
    jt_disc(&win, x + CELL / 2, y + CELL / 2 + 1, 6, APPLE);
    jt_disc(&win, x + CELL / 2 - 2, y + CELL / 2 - 1, 1, APPLEHI);
    rect(x + CELL / 2, y + 1, 3, 2, LEAF); rect(x + CELL / 2 + 1, y, 2, 1, LEAF);
}
static void place_apple(void) {
    do { int y = (int)(rnd() % (unsigned)gh); apple = y * MAXW + (int)(rnd() % (unsigned)gw); } while (on_snake(apple));
    draw_apple();
    say_n("snake: apple at ", apple);
}

static void band(void) {
    int W = (int)win.width, y = (BANDH - JT_DH) / 2 + 2, th = jt_text_height(JT_FACE_BOLD);
    rect(0, 0, W, TOP - 2, BAND);
    int x = OX + 4 + jt_number(&win, OX + 4, y, (unsigned)apples, AMBER) + 14;
    x = text("Apples", x, BANDH / 2 - th / 2, AMBERHI, JT_FACE_BOLD) + 24;
    const char *msg = over ? "Space plays again   esc closes" : paused ? "p plays on   n moves one cell" : !moving ? "An arrow starts it   p pauses   esc closes" : "Arrows steer   p pauses   esc closes";
    char fit[96];
    msg = jt_text_hints(JT_FACE_BODY, msg, W - OX - 4 - x, fit);
    int mw = jt_text_width(JT_FACE_BODY, msg);
    text(msg, W - OX - 4 - mw, BANDH / 2 - jt_text_height(JT_FACE_BODY) / 2, BANDDIM, JT_FACE_BODY);
}
static void card(void) {   /* what it waits for, on a dark card in the board's upper half, clear of the snake's start row */
    carded = 0;
    const char *head = over ? (len >= gw * gh ? "The board is full" : "Game over") : paused ? "Paused" : !moving ? "Eat the apples" : 0;
    if (!head) return;
    const char *sub = over ? "Space plays again" : paused ? "p plays on, n moves one cell" : "An arrow starts it. Not into the walls or your tail.";
    int big = jt_scale(&win) >= 2, hh = jt_text_height(JT_FACE_BOLD) * (big ? 2 : 1), th = jt_text_height(JT_FACE_BODY);
    int hw = jt_text_width(JT_FACE_BOLD, head) * (big ? 2 : 1), sw = jt_text_width(JT_FACE_BODY, sub);
    int pw = (hw > sw ? hw : sw) + 64, ph = 16 + hh + 6 + th + 16;
    if (pw > gw * CELL - 16) pw = gw * CELL - 16;
    int y = oy() + 8, room = (gh / 2) * CELL - 16;
    if (!over && !paused && room < ph) return;   /* the first card only where it clears the snake's row; the band says it too */
    int x = ((int)win.width - pw) / 2;
    jt_rrect(&win, x, y, pw, ph, 14, CARD);
    unsigned hc = over ? AMBERHI : TEXTW;
    int hx = ((int)win.width - hw) / 2, hy = y + 16;
    if (!big || jt_text_draw_pct(&win, JT_FACE_BOLD, hx, hy, hc, head, 200) < 0) text(head, hx, hy, hc, JT_FACE_BOLD);
    text(sub, ((int)win.width - sw) / 2, hy + hh + 6, SUBINK, JT_FACE_BODY);
    carded = 1;
}
static void full(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    int W = (int)win.width;
    rect(0, 0, W, (int)win.height, BAND);   /* the arena */
    rect(OX, TOP, W - 2 * OX, cbot() - TOP, FIELD);
    jt_round_corners(&win, OX, TOP, W - OX, cbot(), CR, BAND);
    for (int y = 0; y < gh; y++) for (int x = 0; x < gw; x++) square(y * MAXW + x);
    if (apple >= 0) draw_apple();
    for (int i = len - 1; i >= 0; i--) seg(i);
    band();
    card();
}
static void start(void) {
    gw = ((int)win.width - 2 * OX - 16) / CELL; if (gw > MAXW) gw = MAXW;
    gh = (cbot() - TOP - 16) / CELL; if (gh > MAXH) gh = MAXH;
    len = 4; dir = next_dir = 0; apples = 0; over = paused = moving = 0; every = 8; wait = 0; apple = -1;
    int y = gh / 2;
    for (int i = 0; i < len; i++) body[i] = (unsigned short)(y * MAXW + 6 - i);
    full();
    place_apple();
}

static void advance(void);
static void step(void) {   /* on the clock: one cell every `every` ticks */
    if (over || paused || !moving) return;
    if (++wait < every) return;
    wait = 0;
    advance();
}
static void advance(void) {   /* one cell. dir: 0 right, 1 down, 2 left, 3 up */
    dir = next_dir;
    int hx = body[0] % MAXW, hy = body[0] / MAXW;
    hx += dir == 0 ? 1 : dir == 2 ? -1 : 0;
    hy += dir == 1 ? 1 : dir == 3 ? -1 : 0;
    int nc = hy * MAXW + hx, grow = nc == apple;
    if (hx < 0 || hy < 0 || hx >= gw || hy >= gh || (on_snake(nc) && !(nc == body[len - 1] && !grow))) {
        over = 1; say_n("snake: over ", apples); band(); card(); return;
    }
    if (!grow) square(body[len - 1]);
    else len++;
    for (int i = len - 1; i > 0; i--) body[i] = body[i - 1];
    body[0] = (unsigned short)nc;
    if (!grow) seg(len - 1);   /* the new tail loses its bridge to the cell it left */
    seg(1); seg(0);
    if (grow) {
        apples++; say_n("snake: apple ", apples);
        if (apples % 5 == 0 && every > 3) every--;
        if (len >= gw * gh) { over = 1; say("snake: full\n"); band(); card(); return; }
        place_apple(); band();
    }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("snake: no window\n"); jt_exit(1); }
    {   char line[48]; int l = 0;
        const char *pfx = "snake: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    start();
    say_n("snake: grid ", gw * 1000 + gh);
    say_n("snake: first apple ", apple);
    unsigned flags = JT_POLL_PRESENT, last = now();
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { full(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a, want = -1;
                if (k == '`') { say("snake: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                if (k == JT_KEY_RIGHT || k == 'd') want = 0;
                else if (k == JT_KEY_DOWN || k == 's') want = 1;
                else if (k == JT_KEY_LEFT || k == 'a') want = 2;
                else if (k == JT_KEY_UP || k == 'w') want = 3;
                else if (k == 'p' && !over) { paused = !paused; if (paused) { band(); card(); } else full(); }
                else if (k == 'n' && paused && !over) advance();   /* paused: one cell per press, for a scripted game */
                else if (k == ' ' && over) start();
                if (want >= 0 && !moving && !over) { moving = 1; if (carded) full(); else band(); }
                if (want >= 0 && want != (dir + 2) % 4) next_dir = want;   /* never straight back onto the neck */
            }
            flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 5) n = 5;
            while (n--) step();
            last = t; flags = JT_POLL_PRESENT;
        } else {
#if !defined(__i386__)
            if (jt_dark() != dark) { jt_write(1, dark ? "snake: theme light\n" : "snake: theme dark\n", dark ? 19 : 18); full(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            jt_sched_yield();
        }
    }
    say("snake: closed\n");
    jt_exit(0);
}
