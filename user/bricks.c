/* bricks: Bricks, the brick-breaking game (the Breakout idea Jobs and Wozniak built at Atari, under our own name),
 * as a ring-3 program.
 *
 * 26.21.2: in Paddle's colours (see the palette below).
 *
 * Same clock as user/paddle.c: one step per kernel tick (100 a second, from SYS_TASKS) when poll has nothing, and only
 * what moved is repainted. Left and Right (or a and d) move the paddle along the bottom. Six rows of bricks; clear
 * them all to win, lose the ball three times and it is over. p pauses, space plays again, esc closes.
 *
 * tools/checks/ring3-bricks-check.py watches the ball move, a key move the paddle and the first serve break a brick.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. On i386, which has no JT_SYS_THEME, dark is the constant 0.
   26.21.2: Bricks is in Paddle's colours now: a night-blue field inset in a navy arena, lit bricks with a highlight and a
   shadow, an amber paddle, a glowing ball with a short trail, sparks in a brick's colour when it breaks, the score in
   scoreboard digits and the balls left as balls. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BAND    (dark ? 0x000A1226u : 0x000E1C44u)   /* the arena and its scoreboard */
#define FIELDHI (dark ? 0x00141F48u : 0x001C3478u)   /* the field, lit at the top */
#define FIELDLO (dark ? 0x00080D22u : 0x000F1E4Cu)   /* and deeper at the bottom */
#define RAIL    (dark ? 0x002E5AB0u : 0x004F82E0u)   /* the field's rim */
#define GLOW    (dark ? 0x003A4E84u : 0x004A64A8u)   /* the ball's halo */
#define TRAILC  (dark ? 0x005A6EA4u : 0x006F86C4u)
#define CARD    (dark ? 0x00050A1Cu : 0x000A1536u)
#define TEXTW   (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define BANDDIM (dark ? 0x009BAAD0u : 0x00A9B9E2u)
#define SUBINK  (dark ? 0x00B6C4E6u : 0x00B6C4E6u)
#define AMBER   0x00FFB020u   /* the paddle and the score: ring3-bricks-check.py and arm64-games-check.py find the paddle by it */
#define AMBERHI 0x00FFD474u
#define MINT    0x0034D399u
#define HITC    0x00FFF3DDu   /* the paddle's flash as it returns the ball */
#define BALLC   0x00FFF1B8u   /* the ball: ring3-bricks-check.py finds it by this */

#define BANDH 64      /* the scoreboard at the window's top */
#define TOP   (BANDH + 8)   /* the field's top edge: it floats in the arena with room round it */
#define OX    14      /* the arena's margin left and right of the field */
#define MB    14      /* and below it */
#define CR    12      /* the field's corner radius */
#define PW    72
#define PH    8
#define BS    8
#define FP    16
#define ROWS  6
#define COLS  12
#define BH    18
#define BGAP  6
#define BTOP  (TOP + 30)
#define LIVES 3
#define TRAIL 4
#define NSPARK 16

static const unsigned ROWC[2][ROWS] = {{0x00A78BFA, 0x0060A5FA, 0x0022D3EE, 0x0034D399, 0x00FACC15, 0x00FB923C},   /* Light: violet to orange, */
                                       {0x00A78BFA, 0x0060A5FA, 0x0022D3EE, 0x0034D399, 0x00FACC15, 0x00FB923C}};  /* lit on the night field in both */

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static unsigned char alive[ROWS][COLS] JT_DATA = {{0}};
static int bx JT_DATA = 0, by JT_DATA = 0, vx JT_DATA = 0, vy JT_DATA = 0;
static int px JT_DATA = 0, left JT_DATA = 0, lives JT_DATA = 0, score JT_DATA = 0, wait JT_DATA = 0, paused JT_DATA = 0, over JT_DATA = 0, held JT_DATA = 1;   /* held: the ball rides the paddle until space */
static int oldbx JT_DATA = -1, oldby JT_DATA = -1, oldpx JT_DATA = -1, flash JT_DATA = 0, carded JT_DATA = 0;
static int tx[TRAIL] JT_DATA, ty[TRAIL] JT_DATA;
static int spx[NSPARK] JT_DATA, spy[NSPARK] JT_DATA, svx[NSPARK] JT_DATA, svy[NSPARK] JT_DATA, slife[NSPARK] JT_DATA, sdx[NSPARK] JT_DATA, sdy[NSPARK] JT_DATA;
static unsigned scol[NSPARK] JT_DATA;
static unsigned sseed JT_DATA = 0x2545F491u;
static int srnd(int n) { sseed ^= sseed << 13; sseed ^= sseed >> 17; sseed ^= sseed << 5; return (int)(sseed % (unsigned)n); }

static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }

static int cw(void) { return (int)win.width - 2 * OX; }   /* the field's width: the game plays in field coordinates, x from 0 */
static int cbot(void) { return (int)win.height - MB; }    /* the row under the field */
static int py(void) { return cbot() - 28; }
static int brick_w(void) { return (cw() - 32 - (COLS - 1) * BGAP) / COLS; }
static int brick_x(int c) { return 16 + c * (brick_w() + BGAP); }
static int brick_y(int r) { return BTOP + r * (BH + BGAP); }
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x + OX, y, w, h, c); }   /* field coordinates */
static void wrect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }      /* window coordinates */
static void cdisc(int cx, int cy, int r, unsigned c) { jt_disc(&win, cx + OX, cy, r, c); }
static int text(const char *s, int x, int y, unsigned fg, int face) { return jt_text_draw(&win, face, x, y, fg, s); }

static unsigned fieldc(int y) {   /* the field's colour on row y, in 32 steps */
    int n = cbot() - TOP, t = y - TOP; if (t < 0) t = 0; if (t > n) t = n;
    return jt_mix(FIELDHI, FIELDLO, t * 32 / (n ? n : 1), 32);
}
static void wipe(int x, int y, int w, int h) {   /* the field back under something that moved, clipped to the field */
    if (y < TOP) { h -= TOP - y; y = TOP; }
    if (y + h > cbot()) h = cbot() - y;
    if (x < 0) { w += x; x = 0; }
    if (x + w > cw()) w = cw() - x;
    if (w <= 0 || h <= 0) return;
    int y1 = y + h;
    while (y < y1) {   /* one fill per band of rows that share a colour */
        unsigned c = fieldc(y); int z = y + 1;
        while (z < y1 && fieldc(z) == c) z++;
        rect(x, y, w, z - y, c); y = z;
    }
}
static void brick(int r, int c) {   /* a lit tile: a rounded body, a highlight along its top, a shadow along its foot */
    unsigned col = ROWC[dark][r]; int X = brick_x(c) + OX, Y = brick_y(r), w = brick_w();
    jt_rrect(&win, X, Y, w, BH, 4, col);
    wrect(X + 4, Y + 2, w - 8, 3, jt_mix(col, 0x00FFFFFF, 2, 5));
    wrect(X + 4, Y + BH - 4, w - 8, 2, jt_mix(col, 0x00000000, 1, 3));
}
static void unbrick(int r, int c) { wipe(brick_x(c) - 1, brick_y(r) - 1, brick_w() + 2, BH + 2); }
static void mend(int x, int y, int w, int h) {   /* a wipe near the wall may have shaved a brick: draw again any it touched */
    if (y > brick_y(ROWS) || y + h < BTOP - 1) return;
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        if (!alive[r][c]) continue;
        int X = brick_x(c) - 1, Y = brick_y(r) - 1;
        if (x + w <= X || x >= X + brick_w() + 2 || y + h <= Y || y >= Y + BH + 2) continue;
        unbrick(r, c); brick(r, c);
    }
}
static void wipe_m(int x, int y, int w, int h) { wipe(x, y, w, h); mend(x, y, w, h); }

static void serve(void) {   /* from just above the paddle, up and a little to the right */
    bx = (px + PW / 2 - BS / 2) * FP; by = (py() - BS - 2) * FP;
    vx = 24; vy = -3 * FP;
    wait = 0; held = 1;
}
static void reset(void) {
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) alive[r][c] = 1;
    left = ROWS * COLS; lives = LIVES; score = 0; over = paused = 0;
    px = cw() / 2 - PW / 2;
    serve();
}

static int fresh(void) { return held && !over && left == ROWS * COLS && lives == LIVES; }
static void band(void) {
    /* The scoreboard: the score in amber digits on the left, the balls left as balls on the right, what to press between. */
    int W = (int)win.width, y = (BANDH - JT_DH) / 2 + 2, th = jt_text_height(JT_FACE_BOLD);
    wrect(0, 0, W, TOP - 2, BAND);
    int x = OX + 4 + jt_number(&win, OX + 4, y, (unsigned)score, AMBER) + 14;
    x = text("Score", x, BANDH / 2 - th / 2, AMBERHI, JT_FACE_BOLD) + 24;
    int bx0 = W - OX - 4 - LIVES * 22 + 4;   /* three balls, the lost ones dim */
    for (int i = 0; i < LIVES; i++) {
        int cx = bx0 + i * 22 + 7;
        jt_disc(&win, cx, BANDH / 2 + 1, 8, i < lives ? jt_mix(BALLC, BAND, 3, 4) : jt_mix(BANDDIM, BAND, 3, 4));
        jt_disc(&win, cx, BANDH / 2 + 1, 6, i < lives ? BALLC : jt_mix(BANDDIM, BAND, 1, 2));
    }
    int lx = bx0 - 14 - jt_text_width(JT_FACE_BOLD, "Balls");
    text("Balls", lx, BANDH / 2 - th / 2, BANDDIM, JT_FACE_BOLD);
    const char *msg = over ? "Space plays again   esc closes" : paused ? "p plays on   esc closes"
                    : held ? "Space launches   Left and Right move" : "Left and Right move   p pauses   esc closes";
    char fit[96];
    msg = jt_text_hints(JT_FACE_BODY, msg, lx - 24 - x, fit);
    int mw = jt_text_width(JT_FACE_BODY, msg), mx = W / 2 - mw / 2;
    if (mx < x) mx = x;
    if (mx + mw > lx - 24) mx = lx - 24 - mw;
    if (mx >= x) text(msg, mx, BANDH / 2 - jt_text_height(JT_FACE_BODY) / 2, BANDDIM, JT_FACE_BODY);
}
static void card(void) {   /* what the game waits for, on a dark card between the wall and the paddle */
    carded = 0;
    const char *head = over ? (left ? "Out of balls" : "Cleared") : paused ? "Paused" : fresh() ? "Clear the wall" : 0;
    if (!head) return;
    const char *sub = over ? "Space plays again" : paused ? "p plays on" : "Space launches. Left and Right or the mouse move.";
    int big = jt_scale(&win) >= 2, hh = jt_text_height(JT_FACE_BOLD) * (big ? 2 : 1), th = jt_text_height(JT_FACE_BODY);
    int hw = jt_text_width(JT_FACE_BOLD, head) * (big ? 2 : 1), sw = jt_text_width(JT_FACE_BODY, sub);
    int pw = (hw > sw ? hw : sw) + 64, ph = 16 + hh + 6 + th + 16;
    if (pw > cw() - 32) pw = cw() - 32;
    int wb = brick_y(ROWS), room = py() - BS - 10 - wb;
    if (room < ph && !over && !paused) return;   /* the first launch's card only where it clears the wall; the band says it too */
    int y = room >= ph ? wb + (room - ph) / 2 : TOP + (py() - TOP - ph) / 2;   /* a stopped game's card may sit over the wall */
    int x = OX + (cw() - pw) / 2;
    jt_rrect(&win, x, y, pw, ph, 14, CARD);
    unsigned hc = over ? (left ? AMBERHI : MINT) : TEXTW;
    int hx = OX + (cw() - hw) / 2, hy = y + 16;
    if (!big || jt_text_draw_pct(&win, JT_FACE_BOLD, hx, hy, hc, head, 200) < 0) text(head, hx, hy, hc, JT_FACE_BOLD);
    text(sub, OX + (cw() - sw) / 2, hy + hh + 6, SUBINK, JT_FACE_BODY);
    carded = 1;
}
static void full(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    wrect(0, 0, (int)win.width, (int)win.height, BAND);   /* the arena */
    wipe(0, TOP, cw(), cbot() - TOP);
    wrect(OX, TOP, cw(), 2, RAIL);   /* a lit rim along the field's top */
    jt_round_corners(&win, OX, TOP, OX + cw(), cbot(), CR, BAND);
    band();
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) if (alive[r][c]) brick(r, c);
    card();
    oldbx = oldby = oldpx = -1;
    for (int i = 0; i < TRAIL; i++) tx[i] = ty[i] = -1;
    for (int i = 0; i < NSPARK; i++) { slife[i] = 0; sdx[i] = -1; }
}
static void burst(int x, int y, unsigned col) {   /* sparks from a broken brick, in its colour */
    for (int i = 0, n = 0; i < NSPARK && n < 8; i++) if (!slife[i]) {
        spx[i] = x * FP; spy[i] = y * FP;
        svx[i] = srnd(41) - 20; svy[i] = -srnd(24);
        slife[i] = 10 + srnd(10); scol[i] = col; n++;
    }
}
static void paddle(int x, unsigned body, unsigned lit) {   /* a rounded bar with a lit stripe along its top */
    int y = py();
    rect(x + 3, y, PW - 6, PH, body);
    cdisc(x + 3, y + 3, 3, body);          cdisc(x + 3, y + 4, 3, body);
    cdisc(x + PW - 4, y + 3, 3, body);     cdisc(x + PW - 4, y + 4, 3, body);
    rect(x + 6, y + 2, PW - 12, 2, lit);
}
static void frame(void) {   /* wipe what moved, mend the wall where a wipe touched it, draw it again */
    if (paused && oldbx >= 0) return;   /* nothing moves while paused */
    int nbx = bx / FP, nby = by / FP, live = !over && !held;
    for (int i = 0; i < TRAIL; i++) if (tx[i] >= 0) wipe_m(tx[i] - 1, ty[i] - 1, BS + 2, BS + 2);
    if (oldbx >= 0) {   /* every frame, moved or not: the disc's rim blends, so drawing it over itself would thicken it */
        wipe_m(oldbx - 3, oldby - 3, BS + 7, BS + 7);
        if (live && (oldbx != nbx || oldby != nby)) {
            for (int i = TRAIL - 1; i > 0; i--) { tx[i] = tx[i - 1]; ty[i] = ty[i - 1]; }
            tx[0] = oldbx; ty[0] = oldby;
        }
    }
    for (int i = 0; i < NSPARK; i++) if (sdx[i] >= 0) { wipe_m(sdx[i] - 1, sdy[i] - 1, 5, 5); sdx[i] = -1; }
    if (oldpx >= 0) wipe(oldpx - 1, py() - 1, PW + 2, PH + 2);
    if (!live) for (int i = 0; i < TRAIL; i++) tx[i] = ty[i] = -1;
    for (int i = TRAIL - 1; i >= 0; i--) if (tx[i] >= 0 && tx[i] - 1 > 0 && tx[i] + BS + 1 < cw() && ty[i] - 1 > TOP)
        cdisc(tx[i] + 4, ty[i] + 4, i < 2 ? 3 : 2, TRAILC);
    for (int i = 0; i < NSPARK; i++) if (slife[i]) {
        int x = spx[i] / FP, y = spy[i] / FP;
        if (y > TOP && y < cbot() - 3 && x >= 0 && x < cw() - 3) {
            int z = slife[i] > 8 ? 3 : 2;
            rect(x, y, z, z, jt_mix(scol[i], fieldc(y), 12 - (slife[i] > 12 ? 12 : slife[i]), 14)); sdx[i] = x; sdy[i] = y;
        }
    }
    paddle(px, flash ? HITC : AMBER, flash ? HITC : AMBERHI);
    if (!over) {
        if (nby - 2 > TOP && nbx - 2 >= 0 && nbx + BS + 3 < cw() && nby + BS + 3 < cbot()) cdisc(nbx + 4, nby + 4, 6, GLOW);
        cdisc(nbx + 4, nby + 4, 4, BALLC);
    }
    oldbx = nbx; oldby = nby; oldpx = px;
}

static void lose(void) {
    lives--;
    say("bricks: ball lost\n");
    wipe_m(oldbx - 3, oldby - 3, BS + 7, BS + 7); oldbx = -1;
    if (lives <= 0) { over = 1; say("bricks: game over\n"); full(); return; }
    serve();
    band();
}
static int hit_brick(void) {   /* the brick under the ball, broken; returns 1 when one was */
    int x = bx / FP, y = by / FP;
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        if (!alive[r][c]) continue;
        int X = brick_x(c), Y = brick_y(r);
        if (x + BS <= X || x >= X + brick_w() || y + BS <= Y || y >= Y + BH) continue;
        alive[r][c] = 0; left--; score += (ROWS - r) * 10;
        unbrick(r, c);
        burst(X + brick_w() / 2, Y + BH / 2, ROWC[dark][r]);
        /* bounce off the side it came through: the smaller overlap */
        int ox = vx > 0 ? x + BS - X : X + brick_w() - x, oy = vy > 0 ? y + BS - Y : Y + BH - y;
        if (ox < oy) vx = -vx; else vy = -vy;
        char line[40] = "bricks: brick "; int l = 14;
        l += utoa10((unsigned)(ROWS * COLS - left), line + l); line[l++] = '\n'; line[l] = 0;
        say(line);
        if (!left) { over = 1; say("bricks: cleared\n"); wipe_m(oldbx - 3, oldby - 3, BS + 7, BS + 7); oldbx = -1; full(); return 1; }
        band();
        return 1;
    }
    return 0;
}
static int clampx(int x) { if (x < 0) x = 0; if (x > cw() - PW) x = cw() - PW; return x; }

static void step(void) {
    if (over || paused) return;
    if (flash) flash--;
    for (int i = 0; i < NSPARK; i++) if (slife[i]) { spx[i] += svx[i]; spy[i] += svy[i]; svy[i] += 3; slife[i]--; }
    if (held || wait) { if (wait) wait--; bx = (px + PW / 2 - BS / 2) * FP; return; }   /* the ball rides the paddle until space */
    bx += vx; by += vy;
    int lo = 0, hi = (cw() - BS) * FP, top = TOP * FP;
    if (bx < lo) { bx = lo; vx = -vx; }
    if (bx > hi) { bx = hi; vx = -vx; }
    if (by < top) { by = top; vy = -vy; }
    int x = bx / FP, y = by / FP;
    if (vy > 0 && y + BS >= py() && y <= py() + PH && x + BS >= px && x <= px + PW) {
        by = (py() - BS) * FP; vy = -vy; flash = 8;
        vx = (x + BS / 2 - (px + PW / 2)) * 2;   /* steeper off the ends */
        if (vy > -3 * FP) vy = -3 * FP;
        if (vx > -8 && vx < 8) vx = x + BS / 2 < px + PW / 2 ? -8 : 8;   /* never straight up: a centre hit bounced in one cleared column forever */
    }
    hit_brick();
    if (y > cbot()) lose();
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("bricks: no window\n"); jt_exit(1); }
    {   char line[48]; int l = 0;
        const char *pfx = "bricks: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    reset();
    full(); frame();
    unsigned flags = JT_POLL_PRESENT, last = now();
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { px = clampx(px); full(); frame(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a;
                if (k == '`') { say("bricks: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                if (k == JT_KEY_LEFT || k == 'a') px = clampx(px - 28);
                else if (k == JT_KEY_RIGHT || k == 'd') px = clampx(px + 28);
                else if (k == 'p' && !over) { paused = !paused; if (paused) { band(); card(); } else full(); }
                else if (k == ' ' && over) { reset(); full(); }
                else if (k == ' ' && held) { held = 0; if (carded) full(); else band(); }
            } else if (ev.kind == JT_EV_CLICK || ev.kind == JT_EV_DRAG) px = clampx(ev.a - OX - PW / 2);   /* a click or drag puts the paddle there */
            frame(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 5) n = 5;
            int h = paused || over ? 0 : jt_held(), v = (h & JT_HELD_RIGHT ? 5 : 0) - (h & JT_HELD_LEFT ? 5 : 0);   /* 15.12.0: a held key slides the paddle */
            while (n--) { if (v) px = clampx(px + v); step(); }
            last = t;
            frame(); flags = JT_POLL_PRESENT;
        } else {
#if !defined(__i386__)
            if (jt_dark() != dark) { jt_write(1, dark ? "bricks: theme light\n" : "bricks: theme dark\n", dark ? 20 : 19); full(); frame(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            jt_sched_yield();
        }
    }
    say("bricks: closed\n");
    jt_exit(0);
}
