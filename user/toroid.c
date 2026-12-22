/* toroid: Conway's Game of Life on a torus, as a real ring-3 program.
 *
 * The second app to leave the kernel (roadmap 2.0), done exactly the way
 * user/keyrate.c was. Same game drivers/app_toroid.c ran in ring 0: both
 * edges wrap, a quarter of the cells start alive, space pauses, r reseeds,
 * c clears (and pauses), s steps one generation while paused, a click toggles a cell, a click off the grid or
 * esc closes. Built with no kernel include path, linked flat, loaded off
 * the VFS by exec_user, and it reaches the machine only through int 0x80:
 * SYS_WINDOW_OPEN for a framebuffer, SYS_WINDOW_POLL for input and the
 * present, SYS_TIME to pace the generations, SYS_EXIT to leave.
 *
 * Where the grids live: two 160x80 boards, one bit per cell, in this
 * program's own .data (1600 bytes each, 3200 in all). The in-kernel
 * version kept them as 2x 160x80 bytes on the kernel heap; a flat binary
 * has a 7-page image window (user/note.ld) and no .bss, so byte grids
 * would have eaten most of it. Bits fit with room to spare, and the
 * kernel never sees them at all.
 *
 * Pacing: SYS_TIME is whole seconds, the finest clock the ABI has, so the
 * program counts its own poll+yield rounds per second and steps every
 * rounds/speed of them.
 *
 * 16.5.0, caught up with the real Toroid (nulljosh/toroid): keys 1 to 6
 * stamp its named patterns (Glider, Blinker, Toad, Pulsar, Gosper gun,
 * R-pentomino) centred on a cleared board, as its play page does; + and -
 * set the speed, 1 to 60 generations a second, 12 to start; live cells are
 * its blue. The board and patterns are user/toroid_life.h, held to that
 * repo's own tests by tools/checks/toroid-life-check.py. A stamp writes
 * "toroid: stamp NAME" to serial.
 *
 * 30.26.0, caught up again (Toroid 1.1.0): n turns to the next of its seven
 * rules (Conway's Life, HighLife, Day and Night, Seeds, Maze, Replicator,
 * Life without Death) and v to the next of five colours for live cells
 * (ours, then its blue, orange, pink and rainbow). A turn of the rule
 * writes "toroid: rule NAME" to serial, a colour "toroid: colour NAME".
 *
 * The backquote key (`) is the deliberate crash, same as Keyrate: a write
 * through a null pointer, a page fault at ring 3, reaped by the kernel.
 * tools/checks/ring3toroid-check.py presses it on purpose.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"
#include "toroid_life.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. Light is the old palette to the bit. On i386, which has no JT_SYS_THEME, dark is the constant 0. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
/* 26.21.8: Toroid joined the games' arcade look: the navy arena, the board in a dark well, live cells in lit mint,
   the generation in bold and the pattern's name in amber. The grid is where it was, cell for cell (the checks read it). */
#define BG     (dark ? 0x000A1226u : 0x000E1C44u)   /* the arena */
#define BOARD  (dark ? 0x00050A1Cu : 0x000A1536u)   /* the well */
#define INK    (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define CELL   (dark ? 0x0034D399u : 0x0034D399u)   /* a live cell, lit along its top */
#define CELLHI 0x009AF0CCu
#define HINT   (dark ? 0x009BAAD0u : 0x00A9B9E2u)
#define AMBERHI 0x00FFD474u

#define TR_CELL 10
#define TR_TOP  48
#define TR_PAD  20

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct tl_board B JT_DATA = {0, 0, 0, {{0}}, {{0}}};
static int tr_paused JT_DATA = 0, tr_speed JT_DATA = 12, tr_pat JT_DATA = -1, tr_col JT_DATA = 0;
#define TR_COLOURS 5
static const char *const TR_COLOUR[TR_COLOURS] = {"Mint", "Blue", "Orange", "Pink", "Rainbow"};
static unsigned tr_hue(int k, int of) {   /* the rainbow: once round the wheel from corner to corner, never dim */
    int h = of > 0 ? k * 1530 / of : 0, s = h / 255 % 6, f = h % 255, lo = 70, up = lo + (255 - lo) * f / 255, dn = 255 - (255 - lo) * f / 255;
    int r = s == 0 || s == 5 ? 255 : s == 1 ? dn : s == 4 ? up : lo, g = s == 1 || s == 2 ? 255 : s == 0 ? up : s == 3 ? dn : lo, b = s == 3 || s == 4 ? 255 : s == 2 ? up : s == 5 ? dn : lo;
    return (unsigned)(r << 16 | g << 8 | b);
}
static unsigned tr_cell(int x, int y) {
    return tr_col == 1 ? 0x004DA3FFu : tr_col == 2 ? 0x00FF9F0Au : tr_col == 3 ? 0x00FF7AB8u : tr_col == 4 ? tr_hue(x + y, B.w + B.h) : 0x0034D399u;
}
static unsigned tr_lit(unsigned c) { return ((c >> 1) & 0x007F7F7Fu) + 0x00808080u; }   /* halfway to white: the light along a cell's top */
static void tr_say(const char *what, const char *name) {
    char l[56]; int n = 0; const char *p = "toroid: ";
    while (*p) l[n++] = *p++;
    while (*what) l[n++] = *what++;
    l[n++] = ' ';
    while (*name && n < 54) l[n++] = *name++;
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
static unsigned tr_seed JT_DATA = 2463534242u;

static unsigned tr_rand(void) { tr_seed ^= tr_seed << 13; tr_seed ^= tr_seed >> 17; tr_seed ^= tr_seed << 5; return tr_seed; }
static void tr_reseed(void) {
    for (int y = 0; y < B.h; y++) for (int x = 0; x < B.w; x++) tl_set(&B, x, y, (tr_rand() % 4) == 0);
    B.gen = 0; tr_pat = -1;
}

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static int text(const char *s, int x, int y, unsigned fg) { return jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}

static void arena(void) {   /* the whole window: the navy, the well round the board, the title */
    rect(0, 0, (int)win.width, (int)win.height, BG);
    jt_rrect(&win, TR_PAD - 8, TR_TOP - 8, B.w * TR_CELL + 16, B.h * TR_CELL + 16, 10, BOARD);
    jt_text_draw(&win, JT_FACE_BOLD, TR_PAD, (TR_TOP - 8 - jt_text_height(JT_FACE_BOLD)) / 2, INK, "Toroid");
    const char *sub = "the Game of Life on a board whose edges meet";
    jt_text_draw(&win, JT_FACE_BODY, TR_PAD + jt_text_width(JT_FACE_BOLD, "Toroid") + 12, (TR_TOP - 8 - jt_text_height(JT_FACE_BOLD)) / 2, HINT, sub);
}
static void tr_draw(void) {
#if !defined(__i386__)
    int was = dark;
    dark = jt_dark();
    if (dark != was) arena();   /* the theme turned: the whole window */
#endif
    rect(TR_PAD, TR_TOP, B.w * TR_CELL, B.h * TR_CELL, BOARD);
    for (int y = 0; y < B.h; y++) for (int x = 0; x < B.w; x++)
        if (tl_get(&B, x, y)) {
            unsigned c = tr_col ? tr_cell(x, y) : CELL;
            rect(TR_PAD + x * TR_CELL + 1, TR_TOP + y * TR_CELL + 1, TR_CELL - 2, TR_CELL - 2, c);
            rect(TR_PAD + x * TR_CELL + 2, TR_TOP + y * TR_CELL + 1, TR_CELL - 4, 1, tr_col ? tr_lit(c) : CELLHI);
        }
    int ly = (int)win.height - 30;
    rect(TR_PAD, ly - 2, (int)win.width - 2 * TR_PAD, 20, BG);
    char num[12]; utoa10((unsigned)B.gen, num);
    int x = text("generation ", TR_PAD, ly, HINT);
    x = jt_text_draw(&win, JT_FACE_BOLD, x, ly, INK, num);
    utoa10((unsigned)tr_speed, num);
    x = text("   ", x, ly, HINT); x = text(num, x, ly, HINT); x = text("/s", x, ly, HINT);
    if (tr_pat >= 0) { x = text("   ", x, ly, HINT); x = jt_text_draw(&win, JT_FACE_BOLD, x, ly, AMBERHI, TL_PATTERNS[tr_pat].name); }
    if (B.rule) { x = text("   ", x, ly, HINT); x = jt_text_draw(&win, JT_FACE_BOLD, x, ly, AMBERHI, TL_RULES[B.rule].name); }
    if (tr_paused) x = text("   paused", x, ly, HINT);
    {   const char *h = "1-6 patterns   n rule   v colour   +/- speed   space pause   r reseed   c clear";
        int hx0 = (int)win.width - TR_PAD - jt_text_width(JT_FACE_BODY, h);
        if (hx0 < x + 24) h = "1-6 patterns   n rule   v colour   +/- speed   space pause";
        int hx = (int)win.width - TR_PAD - jt_text_width(JT_FACE_BODY, h);
        if (hx < x + 24) { h = "1-6  n  v  +/-  space  r  c"; hx = (int)win.width - TR_PAD - jt_text_width(JT_FACE_BODY, h); }
        if (hx >= x + 24) text(h, hx, ly, HINT);
    }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) {
        jt_write(2, "toroid: no window\n", 18);
        jt_exit(1);
    }
    {   /* one line, one write: what tools/checks/ring3toroid-check.py asserts on */
        char line[48]; int l = 0;
        const char *pfx = "toroid: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    unsigned now = 0; jt_time(&now);
    tr_seed ^= now; if (!tr_seed) tr_seed = 2463534242u;
    B.w = ((int)win.width - 2 * TR_PAD) / TR_CELL;
    B.h = ((int)win.height - TR_TOP - 44) / TR_CELL;
    if (B.w > TL_MAXW) B.w = TL_MAXW;
    if (B.h > TL_MAXH) B.h = TL_MAXH;
    if (B.w < 8) B.w = 8;
    if (B.h < 8) B.h = 8;
    tr_paused = 0;
    tr_reseed();
    arena();
    tr_draw();

    /* Rounds of poll+yield per generation, recalibrated every second from
       SYS_TIME so the cadence tracks the machine: tr_speed steps a second. */
    unsigned rounds_per_step = 40, rounds_this_sec = 0, last_sec = now, since_step = 0;
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { arena(); tr_draw(); flags = JT_POLL_PRESENT; continue; } /* JT_EV_RESIZE: remapped, repaint at the new size */
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_CLICK) {
                int cx = (ev.a - TR_PAD) / TR_CELL, cy = (ev.b - TR_TOP) / TR_CELL;
                if (ev.a < TR_PAD || ev.b < TR_TOP || cx < 0 || cy < 0 || cx >= B.w || cy >= B.h) break; /* titlebar X, or off the grid */
                tl_set(&B, cx, cy, !tl_get(&B, cx, cy));
            } else if (ev.kind == JT_EV_KEY) {
                if (ev.a == JT_KEY_ESC) break;
                if (ev.a == '`') {
                    jt_write(1, "toroid: crashing on purpose\n", 28);
                    *(volatile int *)0 = 1;
                }
                if (ev.a == ' ') tr_paused = !tr_paused;
                else if (ev.a == 's' && tr_paused) tl_step(&B); /* paused: one generation per press */
                else if (ev.a == 'r') tr_reseed();
                else if (ev.a == 'c') { tl_clear(&B); tr_pat = -1; tr_paused = 1; }
                else if (ev.a >= '1' && ev.a < '1' + TL_PATTERN_N) {   /* the play page's picker */
                    tr_pat = ev.a - '1'; tl_stamp_centred(&B, tr_pat);
                    char l[48]; int n = 0; const char *p = "toroid: stamp ", *q = TL_PATTERNS[tr_pat].name;
                    while (*p) l[n++] = *p++;
                    while (*q) l[n++] = *q++;
                    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
                }
                else if (ev.a == 'n') { B.rule = (B.rule + 1) % TL_RULE_N; tr_say("rule", TL_RULES[B.rule].name); }
                else if (ev.a == 'v') { tr_col = (tr_col + 1) % TR_COLOURS; tr_say("colour", TR_COLOUR[tr_col]); }
                else if ((ev.a == '+' || ev.a == '=') && tr_speed < 60) tr_speed = tr_speed < 10 ? tr_speed + 1 : tr_speed + 5 > 60 ? 60 : tr_speed + 5;
                else if (ev.a == '-' && tr_speed > 1) tr_speed = tr_speed <= 10 ? tr_speed - 1 : tr_speed - 5;
            }
            tr_draw(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
#if !defined(__i386__)
        if (jt_dark() != dark) { jt_write(1, dark ? "toroid: theme light\n" : "toroid: theme dark\n", dark ? 20 : 19); tr_draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
        jt_sched_yield();
        rounds_this_sec++;
        unsigned t = 0; jt_time(&t);
        if (t != last_sec) {
            if (rounds_this_sec >= (unsigned)tr_speed) rounds_per_step = rounds_this_sec / (unsigned)tr_speed;
            rounds_this_sec = 0; last_sec = t;
        }
        if (!tr_paused && ++since_step >= rounds_per_step) {
            since_step = 0;
            tl_step(&B); tr_draw(); flags = JT_POLL_PRESENT;
        }
    }
    jt_write(1, "toroid: closed\n", 15);
    jt_exit(0);
}
