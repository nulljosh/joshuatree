/* paddle: Paddle, a bounce game against the computer (the Pong idea under our own name), as a ring-3 program.
 *
 * Same shape as user/mines.c, plus a clock: the game steps once per kernel
 * tick (100 a second, from SYS_TASKS) whenever poll has nothing, so the ball
 * moves at the same speed on any machine. Up and Down (or w and s) move your
 * paddle on the left; the computer plays the right one and is beatable. First
 * to 7 wins, space plays again, p pauses, esc closes.
 *
 * Only what moved is repainted: the old ball and paddles are wiped to the
 * court colour and drawn again, so a step is a few hundred pixels.
 *
 * 13.24.0 (Joshua's board test: "we can't even control our character"): a key
 * press glides the paddle instead of jumping it, and the key's own repeat keeps
 * it gliding while held; a click or drag in the court puts it under the
 * pointer and the wheel nudges it. The ball leaves a short trail, a paddle
 * flashes when it returns the ball, each hit, wall and point has a short
 * blip, the score sits big in the middle of the band, and the band counts the
 * rally and keeps the best one. The ball blinks while it waits to serve.
 * tools/checks/ring3-paddle-check.py watches the ball move, a key move the
 * paddle and a point get scored.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. Light is the old palette to the bit. On i386, which has no JT_SYS_THEME, dark is the constant 0. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
/* 26.21.1, Joshua: "works perfectly but looks like shit, give it some color". A blue table under a navy scoreboard;
   you are amber, the computer is mint, the ball a lit pale yellow with a glow and a trail, sparks off every return and
   the goal edge glowing in the scorer's colour. Light and Dark share the players; Dark deepens the table and the band. */
#define BAND    (dark ? 0x000A1226u : 0x000E1C44u)   /* the scoreboard */
#define COURT   (dark ? 0x0012347Au : 0x001D62D6u)   /* the table, at its middle */
#define COURTHI (dark ? 0x00184292u : 0x002A74EAu)   /* its top, lit; it shades to COURTLO at the bottom */
#define COURTLO (dark ? 0x000D2862u : 0x00174FBEu)
#define RAIL    (dark ? 0x002E5AB0u : 0x0062A0F5u)   /* the top and bottom rails the ball bounces off */
#define LINE    (dark ? 0x003557A3u : 0x005C93ECu)   /* the centre dashes and spot */
#define EDGE    (dark ? 0x004F74C4u : 0x008DB6F7u)   /* the goal mouths at each end */
#define GLOW    (dark ? 0x00556FA0u : 0x0071A0EEu)   /* the ball's halo */
#define TRAILC  (dark ? 0x007386B8u : 0x009BBDF6u)   /* the ball's trail, washed toward the table */
#define CARD    (dark ? 0x000A1A40u : 0x000C2257u)   /* the court card */
#define TEXTW   (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define BANDDIM (dark ? 0x009BAAD0u : 0x00A9B9E2u)
#define SUBINK  (dark ? 0x00B6C4E6u : 0x00B6C4E6u)
/* The players and the ball, the same in both themes. ring3-paddle-check.py finds your paddle by AMBER or HITC in the
   window's left strip and the ball by BALLC anywhere: no text, spark or glow may use those three exactly. */
#define AMBER   0x00FFB020u
#define AMBERHI 0x00FFD474u
#define MINT    0x0034D399u
#define MINTHI  0x009AF0CCu
#define HITC    0x00FFF3DDu   /* a returned paddle flashes white-hot */
#define BALLC   0x00FFF1B8u
#define SPARKA  0x00FFE3A3u
#define SPARKM  0x00C4F7E1u

#define BANDH 64      /* the scoreboard at the window's top (13.24.0; 40 before) */
#define TOP   (BANDH + 8)   /* the table's top edge: 26.21.1, the table floats in the arena with room round it */
#define OX    14      /* the arena's margin left and right of the table */
#define MB    14      /* and below it */
#define CR    12      /* the table's corner radius */
#define PW    8
#define PH    56
#define BS    8
#define PX    20      /* the paddles' distance from the sides */
#define FP    16      /* positions are in sixteenths of a pixel */
#define WIN_AT 7
#define GLIDE  4      /* pixels a tick while a key holds the paddle */
#define HOLD   7      /* ticks one press glides: a tap moves 28 px; the key repeat keeps a held key going */
#define TRAIL  4
#define NSPARK 8
#define GOALT  40      /* ticks the goal edge glows after a point */
#define FLASH  8
#define RATE   8000

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static int bx JT_DATA = 0, by JT_DATA = 0, vx JT_DATA = 0, vy JT_DATA = 0;   /* the ball, in FP units */
static int ly JT_DATA = 0, ry JT_DATA = 0;                                   /* paddle tops, in pixels */
static int me JT_DATA = 0, cpu JT_DATA = 0, wait JT_DATA = 0, paused JT_DATA = 0, over JT_DATA = 0, ready JT_DATA = 0;   /* ready: space served the first ball */
static int oldbx JT_DATA = -1, oldby JT_DATA = -1, oldly JT_DATA = -1, oldry JT_DATA = -1;
static unsigned seed JT_DATA = 0x6D2B79F5u;
static int pv JT_DATA = 0, hold JT_DATA = 0, aim JT_DATA = -1, dragged JT_DATA = 0;   /* dragged: a drag ended by this click, which only lets go */   /* the glide: direction and ticks left; aim: a pointer's target top, -1 none */
static int tx[TRAIL] JT_DATA = {-1, -1, -1, -1}, ty[TRAIL] JT_DATA = {-1, -1, -1, -1};   /* the trail, newest first */
static int lflash JT_DATA = 0, rflash JT_DATA = 0, rally JT_DATA = 0, best JT_DATA = 0;
static unsigned char blip[RATE / 12] JT_DATA = {0};
static int spx[NSPARK] JT_DATA = {0}, spy[NSPARK] JT_DATA = {0}, svx[NSPARK] JT_DATA = {0}, svy[NSPARK] JT_DATA = {0}, slife[NSPARK] JT_DATA = {0};   /* FP units */
static int sdx[NSPARK] JT_DATA = {0}, sdy[NSPARK] JT_DATA = {0}, scol[NSPARK] JT_DATA = {0};   /* where each was drawn last, -1 none; its side */
static int goalt JT_DATA = 0, goalside JT_DATA = 0;   /* the glowing end: -1 left (the computer scored), +1 right */

static void beep(unsigned hz, unsigned ms, unsigned vol) {   /* a soft square wave with a quick fade: hit, wall, point */
    unsigned n = RATE * ms / 1000; if (n > sizeof blip) n = sizeof blip;
    unsigned half = RATE / hz / 2; if (!half) half = 1;
    for (unsigned i = 0; i < n; i++) {
        unsigned amp = vol * (n - i) / n;
        blip[i] = (unsigned char)((i / half) & 1 ? 128 + amp : 128 - amp);
    }
    jt_audio_play(blip, n, RATE, JT_AUDIO_END);
}

static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }

static int cw(void) { return (int)win.width - 2 * OX; }   /* the table's width: the game plays in table coordinates, x from 0 */
static int cbot(void) { return (int)win.height - MB; }    /* the row under the table */
static int chh(void) { return cbot() - TOP; }
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x + OX, y, w, h, c); }   /* table coordinates */
static void wrect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }      /* window coordinates */
static void cdisc(int cx, int cy, int r, unsigned c) { jt_disc(&win, cx + OX, cy, r, c); }
static int text(const char *s, int x, int y, unsigned fg, int face) { return jt_text_draw(&win, face, x, y, fg, s); }

static void serve(int toward) {   /* toward: +1 the computer, -1 you */
    bx = (cw() / 2 - BS / 2) * FP; by = (TOP + chh() / 2 - BS / 2) * FP;
    vx = toward * 3 * FP;
    vy = (int)(rnd() % 5) * 8 - 16;   /* -16..16: a slight angle, up or down */
    if (!vy) vy = 8;
    wait = 70;
}
static void reset(void) {
    me = cpu = over = paused = ready = 0; goalt = 0;
    ly = ry = TOP + chh() / 2 - PH / 2;
    serve(1);
}

static int card0 JT_DATA = 0, card1 JT_DATA = 0;   /* the court card's rows, 0 when none: the dashes skip it */
static unsigned sseed JT_DATA = 0x2545F491u;   /* the sparks' own dice, so the serves stay what they were */
static int srnd(int n) { sseed ^= sseed << 13; sseed ^= sseed >> 17; sseed ^= sseed << 5; return (int)(sseed % (unsigned)n); }

static unsigned mix(unsigned a, unsigned b, int t, int n) {   /* a to b, t of n of the way */
    unsigned out = 0;
    for (int sh = 0; sh < 24; sh += 8) { int u = (int)(a >> sh & 255), v = (int)(b >> sh & 255); out |= (unsigned)(u + (v - u) * t / n) << sh; }
    return out;
}
static unsigned courtc(int y) {   /* the table's colour on row y: lit at the top, deeper at the bottom, in 32 steps */
    int n = chh(), t = y - TOP; if (t < 0) t = 0; if (t > n) t = n;
    int k = t * 32 / (n ? n : 1);
    return k < 16 ? mix(COURTHI, COURT, k, 16) : mix(COURT, COURTLO, k - 16, 16);
}
static void wipe(int x, int y, int w, int h) {   /* the table back under something that moved; never the band */
    if (y < TOP) { h -= TOP - y; y = TOP; }
    if (y + h > cbot()) h = cbot() - y;
    if (x < 0) { w += x; x = 0; }
    if (x + w > cw()) w = cw() - x;
    if (w <= 0 || h <= 0) return;
    int y1 = y + h;
    while (y < y1) {   /* one fill per band of rows that share a colour */
        unsigned c = courtc(y); int z = y + 1;
        while (z < y1 && courtc(z) == c) z++;
        rect(x, y, w, z - y, c); y = z;
    }
}
static void rrect(int x, int y, int w, int h, int r, unsigned c) {   /* a rounded panel in window coordinates */
    wrect(x + r, y, w - 2 * r, h, c);
    wrect(x, y + r, r, h - 2 * r, c);
    wrect(x + w - r, y + r, r, h - 2 * r, c);
    jt_disc(&win, x + r, y + r, r, c);         jt_disc(&win, x + w - 1 - r, y + r, r, c);
    jt_disc(&win, x + r, y + h - 1 - r, r, c); jt_disc(&win, x + w - 1 - r, y + h - 1 - r, r, c);
}
static void bat(int x, int y, unsigned body, unsigned lit) {   /* a rounded paddle, 8 wide, with a lit stripe down it */
    rect(x, y + 3, PW, PH - 6, body);
    cdisc(x + 3, y + 3, 3, body);      cdisc(x + 4, y + 3, 3, body);
    cdisc(x + 3, y + PH - 4, 3, body); cdisc(x + 4, y + PH - 4, 3, body);
    rect(x + 2, y + 5, 2, PH - 10, lit);
}
static void ball(int x, int y) {   /* the lit ball and its halo, centred in its BS box; past a goal line it is gone */
    if (x < 0 || x + BS + 1 > cw()) return;
    if (y - 2 > TOP && y + BS + 3 < cbot() && x - 2 >= 0 && x + BS + 3 < cw()) cdisc(x + 4, y + 4, 6, GLOW);
    cdisc(x + 4, y + 4, 4, BALLC);
}
static void corners(void) {   /* the table's rounded corners, cut into the arena at device resolution */
    int k = jt_scale(&win), R = CR * k, W = (int)win.width * k;
    int x0 = OX * k, x1 = (OX + cw()) * k, y0 = TOP * k, y1 = cbot() * k;
    (void)W;
    for (int j = 0; j < R; j++) {
        int dy = 2 * R - 2 * j - 1, q = 4 * R * R - dy * dy, s2 = 0;   /* half the chord at this row, doubled */
        while ((s2 + 1) * (s2 + 1) <= q) s2++;
        int cut = R - s2 / 2; if (cut <= 0) continue;
        jt_fill_dev(&win, x0, y0 + j, cut, 1, BAND);      jt_fill_dev(&win, x1 - cut, y0 + j, cut, 1, BAND);
        jt_fill_dev(&win, x0, y1 - 1 - j, cut, 1, BAND);  jt_fill_dev(&win, x1 - cut, y1 - 1 - j, cut, 1, BAND);
    }
}
/* The table's markings, every frame: exact fills, so drawing them again changes no pixel unless something moved over them.
   The band's edge, the goal mouths (lit in the scorer's colour for a moment after a point), the dashed centre line and
   the centre spot the ball is served from. */
static void court(void) {
    int cx = cw() / 2, cy = TOP + chh() / 2;
    if (goalt && goalside < 0) rect(0, TOP, 8, chh(), MINT); else wipe(0, TOP, 8, chh());
    if (goalt && goalside > 0) rect(cw() - 8, TOP, 8, chh(), AMBER); else wipe(cw() - 8, TOP, 8, chh());
    rect(0, TOP, cw(), 3, RAIL); rect(0, cbot() - 3, cw(), 3, RAIL);
    rect(0, TOP, 3, chh(), goalt && goalside < 0 ? MINTHI : EDGE);
    rect(cw() - 3, TOP, 3, chh(), goalt && goalside > 0 ? AMBERHI : EDGE);
    int spot = !card1 || card1 < cy - 10;
    if (spot) wipe(cx - 9, cy - 8, 18, 18);
    for (int y = TOP + 9; y < cbot() - 9; y += 18) if (!card1 || y + 10 <= card0 || y >= card1) rect(cx - 1, y, 2, 10, LINE);
    if (spot) { cdisc(cx, cy, 7, LINE); cdisc(cx, cy, 4, courtc(cy)); }
    wrect(OX - 2, TOP - 2, cw() + 4, 2, BAND); wrect(OX - 2, cbot(), cw() + 4, 2, BAND);   /* the arena's ring round the table: a disc's soft rim may */
    wrect(OX - 2, TOP, 2, chh(), BAND);        wrect(OX + cw(), TOP, 2, chh(), BAND);     /* reach half a pixel out, and nothing else repaints there */
    corners();
}
static void side(const char *s, int x, int right, int lo, int hi, unsigned c, int face) {   /* a band caption, drawn only where it fits between lo and hi */
    int w = jt_text_width(face, s);
    if (right) x -= w;
    if (x >= lo && x + w <= hi) text(s, x, BANDH / 2 - 9, c, face);
}
/* The score in scoreboard digits: seven rounded bars each, drawn with the same discs and fills on every machine, so the
   numbers are as heavy on the PC's 1x window as on the Pi's 2x one (the DISPLAY face is thin, and only digits). */
#define DW 30
#define DH 44
#define DT 8
static void digit(int x, int y, int d, unsigned c) {
    static const unsigned char SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};   /* a b c d e f g, bit 0 first */
    unsigned m = SEG[d % 10]; int r = DT / 2, half = (DH + DT) / 2, mid = (DH - DT) / 2;
    if (d == 1) x += (DW - DT) / 2;   /* a one stands in the middle of its cell */
    if (m & 1)  rrect(x, y, DW, DT, r, c);
    if (m & 2)  rrect(x + DW - DT, y, DT, half, r, c);
    if (m & 4)  rrect(x + DW - DT, y + mid, DT, half, r, c);
    if (m & 8)  rrect(x, y + DH - DT, DW, DT, r, c);
    if (m & 16) rrect(x, y + mid, DT, half, r, c);
    if (m & 32) rrect(x, y, DT, half, r, c);
    if (m & 64) rrect(x, y + mid, DW, DT, r, c);
}
static int number(int x, int y, int v, unsigned c) {   /* returns the width drawn */
    char t[12]; int n = utoa10((unsigned)v, t);
    for (int i = 0; i < n; i++) digit(x + i * (DW + 8), y, t[i] - '0', c);
    return n * DW + (n - 1) * 8;
}
static int numw(int v) { char t[12]; int n = utoa10((unsigned)v, t); return n * DW + (n - 1) * 8; }
static void scores(void) {
    /* The band is the scoreboard: your number in amber, the computer's in mint, each name in bold beside it, the rally
       on the left and the keys on the right. ring3-paddle-check.py finds your paddle by AMBER from the window's top in
       its left strip: the band's left end never uses it. */
    int W = (int)win.width;
    wrect(0, 0, W, TOP - 2, BAND);
    int mid = W / 2, aw = numw(me), bw = numw(cpu), y = (BANDH - DH) / 2 + 2;
    number(mid - 18 - aw, y, me, AMBER);
    number(mid + 18, y, cpu, MINT);
    wrect(mid - 1, y + 8, 2, DH - 16, BANDDIM);   /* a short rule between the numbers */
    int youx = mid - 18 - aw - 16, cpux = mid + 18 + bw + 16;
    side("You", youx, 1, 0, youx, AMBERHI, JT_FACE_BOLD);
    side("Computer", cpux, 0, cpux, W, MINTHI, JT_FACE_BOLD);
    int lo = youx - jt_text_width(JT_FACE_BOLD, "You") - 24, hi = cpux + jt_text_width(JT_FACE_BOLD, "Computer") + 24;
    if (ready && !over) {   /* the rally, and the best one this session */
        char line[32] = "Rally "; int l = 6;
        l += utoa10((unsigned)rally, line + l);
        const char *bb = "   best "; while (*bb) line[l++] = *bb++;
        l += utoa10((unsigned)best, line + l); line[l] = 0;
        side(line, OX + 4, 0, 0, lo, BANDDIM, JT_FACE_BODY);
        if (!paused) side("p pauses   esc closes", W - OX - 4, 1, hi, W, BANDDIM, JT_FACE_BODY);
    }
}
static void card(void) {   /* what the game waits for, on a navy card in the court's upper half: serve, paused, or who won */
    card0 = card1 = 0;
    const char *head = over ? (me > cpu ? "You win" : "The computer wins") : paused ? "Paused" : !ready ? "First to 7" : 0;
    if (!head) return;
    const char *sub = over ? "Space or a click plays again" : paused ? "p plays on" : "Space serves. Up and Down or the mouse move.";
    /* the headline is bold at twice its size where the window is hi-res (the Pi at 2x); DISPLAY has digits only */
    int big = jt_scale(&win) >= 2, hh = jt_text_height(JT_FACE_BOLD) * (big ? 2 : 1), th = jt_text_height(JT_FACE_BODY);
    int hw = jt_text_width(JT_FACE_BOLD, head) * (big ? 2 : 1), sw = jt_text_width(JT_FACE_BODY, sub);
    int pw = (hw > sw ? hw : sw) + 64, ph = 18 + hh + 8 + th + 18;
    if (pw > cw() - 2 * (PX + PW + 12)) pw = cw() - 2 * (PX + PW + 12);
    int px = (cw() - pw) / 2, py = TOP + (chh() / 2 - 16 - ph) / 2; if (py < TOP + 8) py = TOP + 8;
    card0 = py; card1 = py + ph;
    rrect(px + OX, py, pw, ph, 14, CARD);
    unsigned hc = over ? (me > cpu ? AMBER : MINT) : TEXTW;   /* AMBER sits mid-court, far from the strip the check reads */
    int hx = OX + (cw() - hw) / 2, hy = py + 18;
    if (!big || jt_text_draw_pct(&win, JT_FACE_BOLD, hx, hy, hc, head, 200) < 0) text(head, hx, hy, hc, JT_FACE_BOLD);
    text(sub, OX + (cw() - sw) / 2, hy + hh + 8, SUBINK, JT_FACE_BODY);
}
static void full(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    wrect(0, 0, (int)win.width, (int)win.height, BAND);   /* the arena */
    wipe(0, TOP, cw(), chh());
    scores(); card(); court();
    oldbx = oldby = oldly = oldry = -1;
    for (int i = 0; i < TRAIL; i++) tx[i] = ty[i] = -1;
    for (int i = 0; i < NSPARK; i++) { slife[i] = 0; sdx[i] = -1; }
}
static void burst(int x, int y, int dir, int who) {   /* six sparks fan out from a return, away from the paddle */
    for (int i = 0, n = 0; i < NSPARK && n < 6; i++) if (!slife[i]) {
        spx[i] = x * FP; spy[i] = y * FP;
        svx[i] = dir * (10 + srnd(22)); svy[i] = srnd(41) - 20;
        slife[i] = 9 + srnd(8); scol[i] = who; n++;
    }
}
static void frame(void) {   /* wipe what moved, put the markings back, draw it again */
    if (paused && oldbx >= 0) return;   /* nothing moves while paused, and the ball may sit under the card */
    int nbx = bx / FP, nby = by / FP;
    int live = !over && !wait && ready;
    int show = !over && (!wait || !ready || (wait / 12) % 2 == 0);   /* it blinks while it waits to serve */
    for (int i = 0; i < TRAIL; i++) if (tx[i] >= 0) wipe(tx[i] - 1, ty[i] - 1, BS + 2, BS + 2);   /* the old trail goes first */
    if (oldbx >= 0) {   /* every frame, moved or not: the disc's rim blends, so drawing it over itself would thicken it */
        wipe(oldbx - 3, oldby - 3, BS + 7, BS + 7);
        if (oldbx != nbx || oldby != nby) {
            for (int i = TRAIL - 1; i > 0; i--) { tx[i] = tx[i - 1]; ty[i] = ty[i - 1]; }
            tx[0] = oldbx; ty[0] = oldby;
        }
    }
    for (int i = 0; i < NSPARK; i++) if (sdx[i] >= 0) { wipe(sdx[i] - 1, sdy[i] - 1, 5, 5); sdx[i] = -1; }
    if (oldly >= 0) wipe(PX - 1, oldly - 1, PW + 2, PH + 2);
    if (oldry >= 0) wipe(cw() - PX - PW - 1, oldry - 1, PW + 2, PH + 2);
    court();
    if (!live) for (int i = 0; i < TRAIL; i++) tx[i] = ty[i] = -1;
    for (int i = TRAIL - 1; i >= 0; i--) if (tx[i] >= 0 && tx[i] + BS < cw() && ty[i] - 1 > TOP)   /* each older one smaller, centred on where the ball was */
        cdisc(tx[i] + 4, ty[i] + 4, i < 2 ? 3 : 2, TRAILC);
    for (int i = 0; i < NSPARK; i++) if (slife[i]) {
        int x = spx[i] / FP, y = spy[i] / FP;
        if (y > TOP && y < cbot() - 3 && x >= 0 && x < cw() - 3) {
            int z = slife[i] > 5 ? 3 : 2;
            rect(x, y, z, z, scol[i] ? SPARKM : SPARKA); sdx[i] = x; sdy[i] = y;
        }
    }
    bat(PX, ly, lflash ? HITC : AMBER, lflash ? HITC : AMBERHI);
    bat(cw() - PX - PW, ry, rflash ? HITC : MINT, rflash ? HITC : MINTHI);
    if (show) ball(nbx, nby);
    oldbx = nbx; oldby = nby; oldly = ly; oldry = ry;
}

static void point(int mine) {
    if (mine) me++; else cpu++;
    beep(mine ? 660 : 196, 140, 60); rally = 0;
    char line[40] = "paddle: score "; int l = 14;
    l += utoa10((unsigned)me, line + l); line[l++] = '-';
    l += utoa10((unsigned)cpu, line + l); line[l++] = '\n'; line[l] = 0;
    say(line);
    if (me >= WIN_AT || cpu >= WIN_AT) { over = 1; say(me > cpu ? "paddle: you win\n" : "paddle: cpu wins\n"); }
    else serve(mine ? -1 : 1);
    goalt = GOALT; goalside = mine ? 1 : -1;   /* the end the ball went out of glows in the scorer's colour */
    wipe(oldbx - 3, oldby - 3, BS + 7, BS + 7); oldbx = -1;
    if (over) full(); else scores();
}
static int clampy(int y) { if (y < TOP) y = TOP; if (y > cbot() - PH) y = cbot() - PH; return y; }

static void glide(void) {   /* the player's paddle, every tick, served or not */
    if (over || paused) return;
    if (hold) { ly = clampy(ly + pv); hold--; }
    else if (aim >= 0) {   /* ease toward the pointer: a third of the way each tick, at least a pixel */
        int d = aim - ly; if (!d) { aim = -1; return; }
        int m = d / 3; if (!m) m = d > 0 ? 1 : -1;
        ly = clampy(ly + m);
        if (ly == clampy(aim)) aim = -1;
    }
    if (lflash) lflash--;
    if (rflash) rflash--;
    if (goalt) goalt--;
    for (int i = 0; i < NSPARK; i++) if (slife[i]) { spx[i] += svx[i]; spy[i] += svy[i]; svy[i] += 2; slife[i]--; }
}
static void step(void) {
    if (over || paused || !ready) return;
    /* the computer follows the ball once it crosses into its half, a little slower than the ball can move: without
       the half-court wait a steady player and the computer rallied forever (tools/checks/games-sim-check.py) */
    int target = by / FP + BS / 2 - PH / 2;
    if (vx > 0 && bx / FP > cw() / 2) { if (ry < target - 2) ry += 2; else if (ry > target + 2) ry -= 2; }
    ry = clampy(ry);
    if (wait) { wait--; return; }
    bx += vx; by += vy;
    int top = TOP * FP, bot = (cbot() - BS - 1) * FP;
    if (by < top) { by = top; vy = -vy; beep(330, 20, 22); }
    if (by > bot) { by = bot; vy = -vy; beep(330, 20, 22); }
    int x = bx / FP, y = by / FP;
    /* a paddle sends it back, steeper the further from the middle it hits, and a touch faster */
    if (vx < 0 && x <= PX + PW && x + BS >= PX && y + BS >= ly && y <= ly + PH) {
        bx = (PX + PW) * FP; vx = -vx + 2; vy = (y + BS / 2 - (ly + PH / 2)) * 2;
        if (vx > 7 * FP) vx = 7 * FP;
        lflash = FLASH; rally++; if (rally > best) best = rally; beep(523, 35, 50); scores();
        burst(PX + PW, y + BS / 2, 1, 0);
    }
    int rx = cw() - PX - PW;
    if (vx > 0 && x + BS >= rx && x <= rx + PW && y + BS >= ry && y <= ry + PH) {
        bx = (rx - BS) * FP; vx = -vx - 2; vy = (y + BS / 2 - (ry + PH / 2)) * 2;
        if (vx < -7 * FP) vx = -7 * FP;
        rflash = FLASH; beep(392, 35, 40);
        burst(rx, y + BS / 2, -1, 1);
    }
    if (x + BS < 0) point(0);
    else if (x > cw()) point(1);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("paddle: no window\n"); jt_exit(1); }
    {   char line[48]; int l = 0;
        const char *pfx = "paddle: ring-3 window ";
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
        if (r == 1 && jt_window_resized(&ev, &win)) { ly = clampy(ly); ry = clampy(ry); full(); frame(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a;
                if (k == '`') { say("paddle: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                if (k == JT_KEY_UP || k == 'w') { pv = -GLIDE; hold = HOLD; aim = -1; }
                else if (k == JT_KEY_DOWN || k == 's') { pv = GLIDE; hold = HOLD; aim = -1; }
                else if (k == 'p' && !over && ready) { paused = !paused; full(); }
                else if (k == ' ' && over) { reset(); full(); }
                else if (k == ' ' && !ready) { ready = 1; full(); }
            } else if (ev.kind == JT_EV_CLICK || ev.kind == JT_EV_DRAG) {   /* the paddle goes under the pointer; a plain click serves or plays again */
                if (ev.b >= TOP) { aim = clampy(ev.b - PH / 2); hold = 0; }
                if (ev.kind == JT_EV_DRAG) dragged = jt_syscall(JT_SYS_HELD, 0, 0, 0) < 0;   /* the Pi sends no click for the release */
                else if (dragged) dragged = 0;   /* the release that ends a drag (jtsys.h): it never restarts or serves */
                else if (ev.b >= TOP) { if (over) { reset(); full(); } else if (!ready) { ready = 1; full(); } }
            } else if (ev.kind == JT_EV_WHEEL) { pv = ev.a > 0 ? -GLIDE : GLIDE; hold = HOLD; aim = -1; }   /* a > 0 is wheel up, as in claude.c and portfolio.c */
            frame(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 5) n = 5;   /* a long stall does not fast-forward the game */
            int h = jt_held();   /* 15.12.0: a held key keeps the glide going */
            if (h & (JT_HELD_UP | JT_HELD_DOWN)) { pv = h & JT_HELD_UP ? -GLIDE : GLIDE; hold = (int)n; aim = -1; }
            while (n--) { glide(); step(); }
            last = t;
            frame(); flags = JT_POLL_PRESENT;
        } else {
#if !defined(__i386__)
            if (jt_dark() != dark) { jt_write(1, dark ? "paddle: theme light\n" : "paddle: theme dark\n", dark ? 20 : 19); full(); frame(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            jt_sched_yield();
        }
    }
    say("paddle: closed\n");
    jt_exit(0);
}
