/* mines: Minesweeper as a ring-3 program (roadmap "Apps after 2.2").
 *
 * The beginner board: 9x9 cells, 10 mines. Same shape as user/toroid.c:
 * SYS_WINDOW_OPEN for a framebuffer, SYS_WINDOW_POLL for input and the
 * present, SYS_EXIT to leave. A click reveals a cell; the keyboard works
 * too: arrows move a cursor, space or Enter reveals, f flags, r deals a
 * new board, esc closes. The desktop handles the title bar X.
 *
 * The first board of every run comes from a fixed seed, so a check can
 * replay the same game blind: tools/checks/ring3mines-check.py grows the
 * same board from the same xorshift and reveals every safe cell by
 * keyboard, then expects "mines: won". r reseeds from SYS_TIME.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. On i386, which has no JT_SYS_THEME, dark is the constant 0.
   26.21.4: Mines joined Paddle, Bricks and Snake: the board sits in a dark well in the navy arena, hidden cells are
   raised blue tiles, opened ones are sunk, the numbers are bold and bright, flags are amber, and a side card counts
   the mines left and the cells opened in scoreboard digits. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BAND    (dark ? 0x000A1226u : 0x000E1C44u)   /* the arena */
#define PANEL   (dark ? 0x00050A1Cu : 0x000A1536u)   /* the board's well and the side card */
#define HIDDEN  (dark ? 0x002550B0u : 0x002A64D0u)   /* a raised tile */
#define HIDHI   (dark ? 0x003A6CD0u : 0x004A86ECu)   /* its lit top edge */
#define HIDLO   (dark ? 0x001A3C88u : 0x001E4CA8u)   /* its shadow */
#define SHOWN   (dark ? 0x000E1A3Cu : 0x0013224Au)   /* an opened cell, sunk */
#define TEXTW   (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define BANDDIM (dark ? 0x009BAAD0u : 0x00A9B9E2u)
#define SUBINK  (dark ? 0x00B6C4E6u : 0x00B6C4E6u)
#define AMBER   0x00FFB020u   /* flags, the cursor, the mines left */
#define AMBERHI 0x00FFD474u
#define MINT    0x0034D399u
#define BOOM    0x00FB923Cu   /* the cell that went off */
#define MINEC   0x00C9D4F0u   /* a pale mine, so it reads on the sunk cells and the orange one */

#define MW 9
#define MH 9
#define NMINES 10
#define CELL 32       /* 26.21.4: the board fills the window's height (9 x 32 + the well = 345 less the margins) */
#define OX   14       /* the arena's margin */
#define WELL 12       /* the well's padding round the board */
#define TOP  (OX + WELL)   /* the board's top-left corner */
#define PAD  (OX + WELL)

#define C_MINE  1
#define C_OPEN  2
#define C_FLAG  4

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static unsigned char cells[MH][MW] JT_DATA = {{0}};
static int cx JT_DATA = 0, cy JT_DATA = 0, opened JT_DATA = 0, over JT_DATA = 0, won JT_DATA = 0;
static int boomy JT_DATA = -1, boomx JT_DATA = -1;   /* the mine that went off */
static unsigned seed JT_DATA = 0x9E3779B9u; /* shortcut: fixed first deal for replay; seed at launch when tests can pass a seed */

static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }

static void deal(void) {
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) cells[y][x] = 0;
    for (int i = 0; i < NMINES; ) {
        unsigned r = rnd() % (MW * MH);
        if (cells[r / MW][r % MW] & C_MINE) continue;
        cells[r / MW][r % MW] |= C_MINE;
        i++;
    }
    cx = cy = opened = over = won = 0;
    boomy = boomx = -1;
}
static int count(int y, int x) {
    int n = 0;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        int yy = y + dy, xx = x + dx;
        if ((dy || dx) && yy >= 0 && yy < MH && xx >= 0 && xx < MW && (cells[yy][xx] & C_MINE)) n++;
    }
    return n;
}
static void reveal(int y, int x) {
    if (y < 0 || y >= MH || x < 0 || x >= MW) return;
    if (cells[y][x] & (C_OPEN | C_FLAG)) return;
    cells[y][x] |= C_OPEN;
    if (cells[y][x] & C_MINE) { over = 1; boomy = y; boomx = x; say("mines: boom\n"); return; }
    opened++;
    if (count(y, x) == 0)
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (dy || dx) reveal(y + dy, x + dx);
    if (opened == MW * MH - NMINES && !won) { won = over = 1; say("mines: won\n"); }
}

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static int text(const char *s, int x, int y, unsigned fg) { return jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static int bold(const char *s, int x, int y, unsigned fg) { return jt_text_draw(&win, JT_FACE_BOLD, x, y, fg, s); }

static void tile(int px, int py) {   /* a raised tile: lit along its top and left, shadowed along its foot */
    jt_rrect(&win, px + 1, py + 1, CELL - 2, CELL - 2, 4, HIDLO);
    jt_rrect(&win, px + 1, py + 1, CELL - 2, CELL - 4, 4, HIDDEN);
    rect(px + 5, py + 2, CELL - 10, 2, HIDHI);
}
static void flag(int px, int py) {   /* an amber pennant on a short pole */
    rect(px + 11, py + 7, 2, 17, TEXTW);
    for (int i = 0; i < 6; i++) rect(px + 13, py + 7 + i, 11 - i * 2, 1, AMBER), rect(px + 13, py + 18 - i, 11 - i * 2, 1, AMBER);
    rect(px + 8, py + 23, 9, 2, TEXTW);
}
static void mine(int px, int py) {   /* a dark mine with four spikes and a glint */
    int cx = px + CELL / 2, cy = py + CELL / 2;
    rect(cx - 1, cy - 11, 2, 22, MINEC); rect(cx - 11, cy - 1, 22, 2, MINEC);
    jt_disc(&win, cx, cy, 8, MINEC);
    jt_disc(&win, cx - 2, cy - 2, 2, 0x000A1226u);   /* its dark glint */
}
static void draw(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    static const unsigned NUM[9] = {0, 0x0060A5FA, 0x0034D399, 0x00FFB020, 0x00A78BFA, 0x00FB923C, 0x0022D3EE, 0x00F2F6FF, 0x00A9B9E2};   /* bright on the sunk cells in both themes */
    int W = (int)win.width, H = (int)win.height;
    rect(0, 0, W, H, BAND);
    jt_rrect(&win, OX, OX, MW * CELL + 2 * WELL, MH * CELL + 2 * WELL, 12, PANEL);
    int flags = 0;
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) {
        int px = PAD + x * CELL, py = TOP + y * CELL;
        unsigned char c = cells[y][x];
        int show = (c & C_OPEN) || (over && (c & C_MINE));
        if (c & C_FLAG) flags++;
        if (show) {
            jt_rrect(&win, px + 1, py + 1, CELL - 2, CELL - 2, 4, y == boomy && x == boomx ? BOOM : SHOWN);
            if (c & C_MINE) mine(px, py);
            else {
                int n = count(y, x);
                if (n) {   /* the count, bold, half again as big where the window is hi-res */
                    char d[2] = {(char)('0' + n), 0}; int k = jt_scale(&win) >= 2 ? 150 : 100;
                    int w = jt_text_width(JT_FACE_BOLD, d) * k / 100, h = jt_text_height(JT_FACE_BOLD) * k / 100;
                    if (k == 100 || jt_text_draw_pct(&win, JT_FACE_BOLD, px + (CELL - w) / 2, py + (CELL - h) / 2, NUM[n], d, k) < 0)
                        bold(d, px + (CELL - jt_text_width(JT_FACE_BOLD, d)) / 2, py + (CELL - jt_text_height(JT_FACE_BOLD)) / 2, NUM[n]);
                }
            }
        } else {
            tile(px, py);
            if (c & C_FLAG) flag(px, py);
        }
        if (x == cx && y == cy && !over) { rect(px, py, CELL, 2, AMBER); rect(px, py + CELL - 2, CELL, 2, AMBER); rect(px, py, 2, CELL, AMBER); rect(px + CELL - 2, py, 2, CELL, AMBER); }
    }
    /* the side card: the title, the mines left and the cells opened in scoreboard digits, what happened, the keys */
    int kx = OX + MW * CELL + 2 * WELL + 14, kw = W - OX - kx, kh = MH * CELL + 2 * WELL;
    if (kw < 140) return;
    int slim = kw < 220;   /* 26.29.0: a half-screen window has 150: the card shows there too, in fewer words */
    jt_rrect(&win, kx, OX, kw, kh, 12, PANEL);
    int tx = kx + 20, ty = OX + 16, th = jt_text_height(JT_FACE_BOLD);
    int big = jt_scale(&win) >= 2;
    if (!big || jt_text_draw_pct(&win, JT_FACE_BOLD, tx, ty, TEXTW, "Mines", 200) < 0) bold("Mines", tx, ty, TEXTW);
    ty += th * (big ? 2 : 1) + 14;
    int left = NMINES - flags; if (left < 0) left = 0;
    int w1 = jt_number(&win, tx, ty, (unsigned)left, AMBER);
    bold("left", tx + w1 + 10, ty + JT_DH - th, AMBERHI);
    int ox2 = tx + w1 + 10 + jt_text_width(JT_FACE_BOLD, "left") + 28;
    if (ox2 + jt_numw((unsigned)opened) + 80 < kx + kw) {
        int w2 = jt_number(&win, ox2, ty, (unsigned)opened, MINT);
        bold("opened", ox2 + w2 + 10, ty + JT_DH - th, MINT);
    }
    ty += JT_DH + 18;
    bold(won ? (slim ? "All clear." : "You cleared the board.") : over ? (slim ? "Boom." : "Boom. r deals again.") : slim ? "Ten mines" : "Ten mines are hidden.", tx, ty, won ? MINT : over ? BOOM : TEXTW);
    ty += th + 14;
    text(slim ? "space opens" : "Click or space opens a cell", tx, ty, SUBINK); ty += th + 6;
    text(slim ? "f flags it" : "f flags it   arrows move", tx, ty, BANDDIM); ty += th + 6;
    text(slim ? "r deals again" : "r deals again   esc closes", tx, ty, BANDDIM);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("mines: no window\n"); jt_exit(1); }
    {   char line[48]; int l = 0;
        const char *pfx = "mines: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    deal();
    draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_CLICK) {
                int x = (ev.a - PAD) / CELL, y = (ev.b - TOP) / CELL;
                if (ev.a < PAD || ev.b < TOP || x >= MW || y >= MH) continue;
                cx = x; cy = y;
                if (!over) reveal(y, x);
            } else if (ev.kind == JT_EV_KEY) {
                if (ev.a == '`') { say("mines: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (ev.a == JT_KEY_ESC) break;
                else if (ev.a == 'r') { unsigned t = 0; jt_time(&t); seed ^= t * 2654435761u; if (!seed) seed = 1; deal(); }
                else if (ev.a == JT_KEY_UP && cy > 0) cy--;
                else if (ev.a == JT_KEY_DOWN && cy < MH - 1) cy++;
                else if (ev.a == JT_KEY_LEFT && cx > 0) cx--;
                else if (ev.a == JT_KEY_RIGHT && cx < MW - 1) cx++;
                else if (!over && (ev.a == ' ' || ev.a == JT_KEY_ENTER)) reveal(cy, cx);
                else if (!over && ev.a == 'f' && !(cells[cy][cx] & C_OPEN)) cells[cy][cx] ^= C_FLAG;
            }
            draw(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
#if !defined(__i386__)
        if (jt_dark() != dark) { jt_write(1, dark ? "mines: theme light\n" : "mines: theme dark\n", dark ? 19 : 18); draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
        jt_sched_yield();
    }
    say("mines: closed\n");
    jt_exit(0);
}
