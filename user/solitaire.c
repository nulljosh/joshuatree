/* solitaire: Klondike, draw one, as a ring-3 program (roadmap "Apps after 2.2").
 *
 * Same shape as user/mines.c: SYS_WINDOW_OPEN for a framebuffer,
 * SYS_WINDOW_POLL for input and the present, SYS_EXIT to leave.
 *
 * Keys: d or space draws (and turns the waste back over when the stock is
 * empty). Pick a source, then a place: w is the waste, 1 to 7 the columns,
 * f the foundations. a sends every card that can go up to the foundations.
 * r deals again, esc closes. A click on a pile does what its key does.
 *
 * The first deal of every run comes from a fixed seed, so
 * tools/checks/ring3-solitaire-check.py deals the same cards with the same
 * xorshift, plays the same game by keyboard and expects the same moves.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. On i386, which has no JT_SYS_THEME, dark is the constant 0.
   26.21.5: Solitaire joined the games' arcade look: green felt, white cards with round corners, a navy back with an
   amber diamond, amber for the picked pile, and a side card with the cards up in scoreboard digits. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define TABLE   (dark ? 0x000A3A2Cu : 0x000E5240u)   /* the felt: ring3-solitaire-check.py counts it */
#define PANEL   (dark ? 0x00072A20u : 0x000A3D30u)   /* the side card */
#define SLOTC   (dark ? 0x001A5444u : 0x002A6E5Au)   /* an empty place's outline and mark */
#define FACE    (dark ? 0x00E8ECF4u : 0x00FFFFFFu)   /* cards stay light in both themes, as real ones do */
#define EDGE    (dark ? 0x00A8B0C0u : 0x00C8CEDAu)
#define INK     (dark ? 0x001C1C1Eu : 0x001C1C1Eu)
#define RED     (dark ? 0x00C0362Cu : 0x00C0362Cu)
#define TEXTW   (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define HINT    (dark ? 0x00A9C9BCu : 0x00B4D6C8u)
#define BACKC   0x0024408Fu   /* the card back: navy, a lighter inset, an amber diamond */
#define BACKIN  0x002E52B0u
#define SEL     0x00FFB020u
#define AMBERHI 0x00FFD474u
#define WINC    0x0034D399u

#define CW 54
#define CH 72
#define GAP 10
#define PAD 16
#define TOPY 12
#define TABY (TOPY + CH + 14)
#define UP 0x80

/* Piles: 0 stock, 1 waste, 2..5 foundations (by suit), 6..12 the columns. A card is suit * 13 + rank - 1;
   suit 0 spades, 1 hearts, 2 diamonds, 3 clubs. UP marks a face-up card. */
#define STOCK 0
#define WASTE 1
#define FOUND 2
#define TAB   6
struct pile { unsigned char c[52]; int n; };

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct pile p[13] JT_DATA = {{{0}, 0}};
static int sel JT_DATA = -1, won JT_DATA = 0;
static unsigned seed JT_DATA = 0x2545F491u;

static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}

static int rank(int c) { return (c & 0x7F) % 13 + 1; }
static int suit(int c) { return (c & 0x7F) / 13; }
static int red(int c) { return suit(c) == 1 || suit(c) == 2; }
static int top(int i) { return p[i].n ? p[i].c[p[i].n - 1] : -1; }
static void push(int i, int c) { p[i].c[p[i].n++] = (unsigned char)c; }
static int pop(int i) { return p[i].c[--p[i].n]; }
static void name(int c, char *s) { s[0] = "A23456789TJQK"[rank(c) - 1]; s[1] = "SHDC"[suit(c)]; s[2] = 0; }

static void deal(void) {
    unsigned char deck[52];
    for (int i = 0; i < 52; i++) deck[i] = (unsigned char)i;
    for (int i = 51; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)); unsigned char t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
    for (int i = 0; i < 13; i++) p[i].n = 0;
    int k = 0;
    for (int col = 0; col < 7; col++)
        for (int row = 0; row <= col; row++) push(TAB + col, deck[k++] | (row == col ? UP : 0));
    while (k < 52) push(STOCK, deck[k++]);
    sel = -1; won = 0;
    char line[64] = "solitaire: tops"; int l = 15;
    for (int col = 0; col < 7; col++) { line[l++] = ' '; name(top(TAB + col), line + l); l += 2; }
    line[l++] = '\n'; line[l] = 0;
    say(line);
}

static void log_move(const char *src, const char *dst, int c) {
    char line[48] = "solitaire: move "; int l = 16;
    while (*src) line[l++] = *src++;
    line[l++] = ' ';
    while (*dst) line[l++] = *dst++;
    line[l++] = ' '; name(c, line + l); l += 2;
    line[l++] = '\n'; line[l] = 0;
    say(line);
}
static void check_state(void) {   /* every card once, 52 in all */
    unsigned char seen[52] = {0}; int n = 0;
    for (int i = 0; i < 13; i++) for (int j = 0; j < p[i].n; j++) { int c = p[i].c[j] & 0x7F; if (c < 52 && !seen[c]) { seen[c] = 1; n++; } }
    int total = 0; for (int i = 0; i < 13; i++) total += p[i].n;
    if (n != 52 || total != 52) say("solitaire: bad state\n");
    if (!won && p[FOUND].n + p[FOUND + 1].n + p[FOUND + 2].n + p[FOUND + 3].n == 52) { won = 1; say("solitaire: won\n"); }
}

static void draw_card(void) {
    if (p[STOCK].n) { push(WASTE, pop(STOCK) | UP); }
    else if (p[WASTE].n) { while (p[WASTE].n) push(STOCK, pop(WASTE) & 0x7F); say("solitaire: recycled\n"); }
    sel = -1;
}
static int fits_found(int c) { return (c & UP) && rank(c) == p[FOUND + suit(c)].n + 1; }
static int fits_col(int c, int col) {
    int t = top(TAB + col);
    if (t < 0) return rank(c) == 13;
    return (t & UP) && red(t) != red(c) && rank(t) == rank(c) + 1;
}
static void flip(int col) { int i = TAB + col; if (p[i].n && !(p[i].c[p[i].n - 1] & UP)) p[i].c[p[i].n - 1] |= UP; }

/* Move from a source (WASTE or a column pile) to dst: -1 the foundations, else a column 0..6. Returns 1 on a move. */
static int move(int src, int dst) {
    char s[2] = {src == WASTE ? 'w' : (char)('1' + src - TAB), 0}, d[2] = {dst < 0 ? 'f' : (char)('1' + dst), 0};
    if (!p[src].n || src == TAB + dst) return 0;
    if (dst < 0) {
        int c = top(src);
        if (!fits_found(c)) return 0;
        push(FOUND + suit(c), pop(src));
        log_move(s, d, c);
    } else if (src == WASTE) {
        int c = top(src);
        if (!fits_col(c, dst)) return 0;
        push(TAB + dst, pop(src));
        log_move(s, d, c);
    } else {
        int i = 0;
        while (i < p[src].n && !(p[src].c[i] & UP)) i++;
        for (; i < p[src].n && !fits_col(p[src].c[i], dst); i++) {}
        if (i >= p[src].n) return 0;
        int c = p[src].c[i], n = p[src].n - i;
        for (int k = 0; k < n; k++) push(TAB + dst, p[src].c[i + k]);
        p[src].n = i;
        log_move(s, d, c);
    }
    if (src >= TAB) flip(src - TAB);
    check_state();
    return 1;
}
static void auto_up(void) {
    int moved = 0, again = 1;
    while (again) {
        again = 0;
        if (move(WASTE, -1)) { moved++; again = 1; }
        for (int col = 0; col < 7; col++) if (move(TAB + col, -1)) { moved++; again = 1; }
    }
    char line[32] = "solitaire: auto "; int l = 16;
    l += utoa10((unsigned)moved, line + l); line[l++] = '\n'; line[l] = 0;
    say(line);
}
/* One pick: a source first, then where it goes. pick is WASTE, a column pile, or -1 for the foundations. */
static void pick(int what) {
    if (sel < 0) {
        if (what >= WASTE && p[what].n && (top(what) & UP)) sel = what;
        return;
    }
    if (what != sel && (what < 0 || what >= TAB)) move(sel, what < 0 ? -1 : what - TAB);   /* the waste is never a place: it just cancels */
    sel = -1;
}

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void frame(int x, int y, int w, int h, int t, unsigned c) { rect(x, y, w, t, c); rect(x, y + h - t, w, t, c); rect(x, y, t, h, c); rect(x + w - t, y, t, h, c); }
static int text(const char *s, int x, int y, unsigned fg) { return jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static int bold(const char *s, int x, int y, unsigned fg) { return jt_text_draw(&win, JT_FACE_BOLD, x, y, fg, s); }
static int colx(int i) { return PAD + i * (CW + GAP); }

/* A suit, centred on cx, cy and about 2r + 1 tall, from discs and rows so it stays a shape at any size. */
static void suit_at(int st, int cx, int cy, int r, unsigned c) {
    int h = r / 2;
    if (st == 2) { for (int dy = -r; dy <= r; dy++) { int w = (r - (dy < 0 ? -dy : dy)) * 3 / 4; rect(cx - w, cy + dy, 2 * w + 1, 1, c); } return; }
    if (st == 1) {   /* heart: two lobes over a point */
        jt_disc(&win, cx - h, cy - h + 1, h, c); jt_disc(&win, cx + h, cy - h + 1, h, c);
        for (int dy = 0; dy <= r; dy++) { int w = r - dy; rect(cx - w, cy - h / 2 + dy, 2 * w + 1, 1, c); }
        return;
    }
    if (st == 0) {   /* spade: a point over two lobes and a stem */
        for (int dy = 0; dy <= r; dy++) { int w = dy; rect(cx - w, cy - r + dy, 2 * w + 1, 1, c); }
        jt_disc(&win, cx - h, cy + h / 2, h, c); jt_disc(&win, cx + h, cy + h / 2, h, c);
    } else {         /* club: three leaves and a stem */
        jt_disc(&win, cx, cy - h - 1, h, c); jt_disc(&win, cx - h - 1, cy + h / 2, h, c); jt_disc(&win, cx + h + 1, cy + h / 2, h, c);
    }
    rect(cx - (r > 5 ? 1 : 0), cy, r > 5 ? 3 : 1, r, c);
    rect(cx - h, cy + r - (r > 5 ? 2 : 1), 2 * h + 1, r > 5 ? 2 : 1, c);
}
static void slot(int x, int y) {   /* an empty place: a rounded outline on the felt */
    jt_rrect(&win, x, y, CW, CH, 6, SLOTC);
    jt_rrect(&win, x + 2, y + 2, CW - 4, CH - 4, 5, TABLE);
}
static void card(int c, int x, int y, int h) {   /* drawn whole; the next card of a fan covers all but its top h rows */
    (void)h;
    if (!(c & UP)) {
        jt_rrect(&win, x, y, CW, CH, 6, BACKC);
        jt_rrect(&win, x + 4, y + 4, CW - 8, CH - 8, 4, BACKIN);
        int cx = x + CW / 2, cy = y + CH / 2;
        for (int dy = -8; dy <= 8; dy++) { int w = 6 - (dy < 0 ? -dy : dy) * 6 / 8; rect(cx - w, cy + dy, 2 * w + 1, 1, SEL); }
        return;
    }
    unsigned ink = red(c) ? RED : INK;
    jt_rrect(&win, x, y, CW, CH, 6, EDGE);
    jt_rrect(&win, x + 1, y + 1, CW - 2, CH - 2, 5, FACE);
    static const char *R[13] = {"A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};
    int x2 = bold(R[rank(c) - 1], x + 5, y + 2, ink);
    suit_at(suit(c), x2 + 7, y + 10, 4, ink);
    suit_at(suit(c), x + CW / 2, y + CH / 2 + 6, 10, ink);
}
static void ring(int x, int y, int w, int h) { frame(x, y, w, h, 2, SEL); }   /* the picked pile */

static void draw(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    rect(0, 0, (int)win.width, (int)win.height, TABLE);
    /* the top row: stock, waste, then the four foundations */
    if (p[STOCK].n) card(p[STOCK].c[p[STOCK].n - 1], colx(0), TOPY, CH); else slot(colx(0), TOPY);
    if (p[WASTE].n) card(top(WASTE), colx(1), TOPY, CH); else slot(colx(1), TOPY);
    if (sel == WASTE) ring(colx(1) - 3, TOPY - 3, CW + 6, CH + 6);
    for (int s = 0; s < 4; s++) {
        int x = colx(3 + s);
        if (p[FOUND + s].n) card(top(FOUND + s), x, TOPY, CH);
        else { slot(x, TOPY); suit_at(s, x + CW / 2, TOPY + CH / 2, 10, SLOTC); }
    }
    /* the columns, fanned to fit the window */
    int narrow = (int)win.width - (colx(7) + 14) < 200;   /* the Pi's 560-wide window: the help moves to two lines at the bottom */
    int avail = (int)win.height - TABY - 8 - (narrow ? 44 : 0);
    for (int col = 0; col < 7; col++) {
        struct pile *q = &p[TAB + col];
        int x = colx(col), y = TABY, down = 0, ups = 0;
        for (int i = 0; i < q->n; i++) { if (q->c[i] & UP) ups++; else down++; }
        int fan = 16;
        if (ups > 1 && down * 6 + (ups - 1) * fan + CH > avail) fan = (avail - CH - down * 6) / (ups - 1);
        if (fan < 6) fan = 6;
        if (!q->n) slot(x, y);
        int sely = -1;
        for (int i = 0; i < q->n; i++) {
            int last = i == q->n - 1, step = (q->c[i] & UP) ? fan : 6;
            if (sel == TAB + col && sely < 0 && (q->c[i] & UP)) sely = y;
            card(q->c[i], x, y, last ? CH : step);
            if (!last) y += step;
        }
        if (sely >= 0) ring(x - 3, sely - 3, CW + 6, y + CH - sely + 6);
    }
    /* the side panel: a darker card with the title, the cards up in scoreboard digits, what to do next, the keys */
    int up = p[FOUND].n + p[FOUND + 1].n + p[FOUND + 2].n + p[FOUND + 3].n;
    const char *status = won ? "You won." : sel >= 0 ? "Now pick where it goes." : "Klondike, draw one";
    unsigned scol = won ? WINC : sel >= 0 ? AMBERHI : TEXTW;
    if (narrow) {
        int by = (int)win.height - 44;
        text(status, PAD, by, scol);
        const char *keys = "d draws   w, 1 to 7 picks   1 to 7 or f moves   a sends up   r deals   esc closes";   /* 26.28.0: the whole line, or one that fits */
        if (jt_text_width(JT_FACE_BODY, keys) > (int)win.width - 2 * PAD) keys = "d draws   1 to 7 picks, then moves   a sends up   r deals";
        text(keys, PAD, by + 22, HINT);
        return;
    }
    int kx = colx(7) + 6, kw = (int)win.width - 12 - kx, kh = (int)win.height - 2 * TOPY;
    jt_rrect(&win, kx, TOPY, kw, kh, 12, PANEL);
    int tx = kx + 18, ty = TOPY + 14, th = jt_text_height(JT_FACE_BOLD), big = jt_scale(&win) >= 2;
    if (!big || jt_text_draw_pct(&win, JT_FACE_BOLD, tx, ty, TEXTW, "Solitaire", 200) < 0) bold("Solitaire", tx, ty, TEXTW);
    ty += th * (big ? 2 : 1) + 12;
    int w1 = jt_number(&win, tx, ty, (unsigned)up, SEL);
    bold("of 52 up", tx + w1 + 10, ty + JT_DH - th, AMBERHI);
    ty += JT_DH + 16;
    bold(status, tx, ty, scol); ty += th + 14;
    const char *keys[5] = {"d or space draws", "w, 1 to 7 picks a pile", "then 1 to 7 or f moves it", "a sends cards up", "r deals again   esc closes"};
    for (int i = 0; i < 5 && ty + th < TOPY + kh - 8; i++) { text(keys[i], tx, ty, HINT); ty += th + 5; }
}

/* A click is the same as the key for the pile under it. */
static void click(int x, int y) {
    int col = (x - PAD) / (CW + GAP);
    if (x < PAD || col > 6 || x - colx(col) >= CW) return;
    if (y >= TOPY && y < TOPY + CH) {
        if (col == 0) draw_card();
        else if (col == 1) pick(WASTE);
        else if (col >= 3) pick(-1);
    } else if (y >= TABY) pick(TAB + col);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("solitaire: no window\n"); jt_exit(1); }
    {   char line[48]; int l = 0;
        const char *pfx = "solitaire: ring-3 window ";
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
            if (ev.kind == JT_EV_CLICK) click(ev.a, ev.b);
            else if (ev.kind == JT_EV_KEY) {
                int k = ev.a;
                if (k == '`') { say("solitaire: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                else if (k == 'r') { unsigned t = 0; jt_time(&t); seed ^= t * 2654435761u; if (!seed) seed = 1; deal(); }
                else if (k == 'd' || k == ' ') draw_card();
                else if (k == 'w') pick(WASTE);
                else if (k == 'f') pick(-1);
                else if (k >= '1' && k <= '7') pick(TAB + k - '1');
                else if (k == 'a') { sel = -1; auto_up(); }
            }
            draw(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
#if !defined(__i386__)
        if (jt_dark() != dark) { jt_write(1, dark ? "solitaire: theme light\n" : "solitaire: theme dark\n", dark ? 23 : 22); draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
        jt_sched_yield();
    }
    say("solitaire: closed\n");
    jt_exit(0);
}
