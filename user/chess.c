/* chess: Chess against the computer, as a ring-3 program (roadmap "Chess, fully playable in the OS").
 *
 * You are White. Move with the arrows and Enter (once on the piece, once on its square), a click on each, or by
 * typing the move, "e2e4" (a pawn that reaches the last rank becomes a queen). The rules and the opponent live in
 * user/chess_core.h, which tools/checks/chess-core-check.py builds on the host and counts against the standard
 * perft numbers. The opponent searches 2, 3 then 4 plies (with captures played out) and stops deepening once a
 * depth costs more than 40,000 positions, so it answers in about a second and the same game always goes the same way.
 * Checkmate, stalemate and bare kings end the game; n starts a new one, esc closes.
 *
 * Every move goes to the serial line ("chess: you e2e4", "chess: tree e7e5"), so tools/checks/ring3-chess-check.py
 * can replay the game through the same rules and know it was legal.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"
#define CH_DATA JT_DATA
#include "chess_core.h"

/* 19.11.0: each colour is a pair, Dark's first; the full repaint asks the theme (jt_dark, JT_SYS_THEME) and so does the
   idle loop. Light is the old palette to the bit. On i386, which has no JT_SYS_THEME, dark is the constant 0. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
/* 26.21.6: Chess joined the games' arcade look: a blue board in a dark well in the navy arena, amber on the last move
   and the picked piece, and a side card with what is happening, the move number in scoreboard digits and the keys. */
#define BAND    (dark ? 0x000A1226u : 0x000E1C44u)   /* the arena */
#define PANEL   (dark ? 0x00050A1Cu : 0x000A1536u)   /* the board's well and the side card */
#define TEXTW   (dark ? 0x00F2F6FFu : 0x00F2F6FFu)
#define BANDDIM (dark ? 0x009BAAD0u : 0x00A9B9E2u)
#define SUBINK  (dark ? 0x00B6C4E6u : 0x00B6C4E6u)
#define LIGHT  0x00DCE6F7   /* the squares, the same in both themes */
#define DARK   0x006E8CC6
#define AMBER  0x00FFB020
#define AMBERHI 0x00FFD474
#define SEL    AMBER
#define INK    0x000E1C44   /* the pieces' outline and the cursor */
#define CREAM  0x00FFFFFF
#define EBONY  0x001C2233
#define WIN    0x0034D399
#define OX     14         /* the arena's margin */
#define PADW   10         /* the well's padding */
#define LBL    14         /* room for the rank numbers and the file letters */

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct ch_pos game JT_DATA;
static int sq JT_DATA = 0, bx JT_DATA = 0, by JT_DATA = 0;
static int cur JT_DATA = 12, sel JT_DATA = -1, last_from JT_DATA = -1, last_to JT_DATA = -1, over JT_DATA = 0, moves JT_DATA = 0;
static char typed[6] JT_DATA = {0}, said[48] JT_DATA = {0};

/* 14 by 14 silhouettes, P N B R Q K: drawn in blocks, each block outlined by a pixel. */
static const char *const art[6][14] = {
    {"..............", "......##......", ".....####.....", ".....####.....", "......##......", ".....####.....", "....######....",
     ".....####.....", ".....####.....", "....######....", "...########...", "..##########..", "..##########..", ".............."},
    {"..............", "......##......", ".....####.....", "....######....", "...#######....", "..########....", "..###.####....",
     "......####....", ".....#####....", "....######....", "...########...", "..##########..", "..##########..", ".............."},
    {"......##......", ".....####.....", "....###.##....", "....##.###....", "....######....", ".....####.....", "......##......",
     ".....####.....", ".....####.....", "....######....", "...########...", "..##########..", "..##########..", ".............."},
    {"..............", "..##..##..##..", "..##########..", "..##########..", "...########...", "....######....", "....######....",
     "....######....", "....######....", "...########...", "..##########..", "..##########..", "..............", ".............."},
    {".#....##....#.", ".#....##....#.", ".##..####..##.", ".###.####.###.", ".############.", "..##########..", "...########...",
     "....######....", ".....####.....", "....######....", "...########...", "..##########..", "..##########..", ".............."},
    {"......##......", "....######....", "....######....", "......##......", "..##..##..##..", "..##########..", "...########...",
     "....######....", ".....####.....", "....######....", "...########...", "..##########..", "..##########..", ".............."},
};

static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int text(const char *s, int x, int y, unsigned fg, int face) { return jt_text_draw(&win, face, x, y, fg, s); }
static void copy(char *d, const char *s) { while ((*d++ = *s++)) {} }

static void piece(int pc, int x, int y) {
    int u = sq / 16 > 0 ? sq / 16 : 1, ox = x + (sq - 14 * u) / 2, oy = y + (sq - 14 * u) / 2;
    const char *const *a = art[CH_TYPE(pc) - 1];
    for (int r = 0; r < 14; r++) for (int c = 0; c < 14; c++) if (a[r][c] == '#') rect(ox + c * u - 1, oy + r * u - 1, u + 2, u + 2, INK);
    for (int r = 0; r < 14; r++) for (int c = 0; c < 14; c++) if (a[r][c] == '#') rect(ox + c * u, oy + r * u, u, u, CH_SIDE(pc) ? EBONY : CREAM);
}
static void square(int i) {   /* a1 is bottom left: White plays up the screen */
    int f = i & 7, r = i >> 3, x = bx + f * sq, y = by + (7 - r) * sq, light = (f + r) & 1;
    int last = i == last_from || i == last_to;
    unsigned base = light ? LIGHT : DARK;
    rect(x, y, sq, sq, last ? jt_mix(base, AMBER, 2, 5) : base);
    if (game.b[i]) piece(game.b[i], x, y);
    if (i == sel) { rect(x, y, sq, 3, SEL); rect(x, y + sq - 3, sq, 3, SEL); rect(x, y, 3, sq, SEL); rect(x + sq - 3, y, 3, sq, SEL); }
    else if (i == cur && !over) { rect(x + 2, y + 2, sq - 4, 2, INK); rect(x + 2, y + sq - 4, sq - 4, 2, INK); rect(x + 2, y + 2, 2, sq - 4, INK); rect(x + sq - 4, y + 2, 2, sq - 4, INK); }
}
static const char *fits(const char *s, const char *brief, int w, int face) { return jt_text_width(face, s) > w ? brief : s; }   /* 26.28.0: a narrow window has half the card, and the words ran past it */
static void band(void) {   /* the side card: the title, the move number, what is happening, the keys */
    int W = (int)win.width, H = (int)win.height;
    int kx = bx + 8 * sq + PADW + 14, kw = W - OX - kx, kh = H - 2 * OX;
    if (kw < 140) return;
    jt_rrect(&win, kx, OX, kw, kh, 12, PANEL);
    int st = ch_status(&game);
    const char *msg = st == 1 ? (game.side ? "Checkmate. You win." : "Checkmate. The computer wins.")
                    : st == 2 ? "Stalemate, a draw." : st == 3 ? "Only kings left, a draw."
                    : typed[0] ? typed : ch_in_check(&game) ? "Check. Your move." : said[0] ? said : "Your move. You play White.";
    if (msg == said) { if (said[0] == 'T' && said[4] == 'c') msg = fits(said, said + 13, kw - 36, JT_FACE_BOLD); }   /* "played e7e5" */
    else if (msg[0] == 'Y') msg = fits(msg, "You play White.", kw - 36, JT_FACE_BOLD);
    if (st == 1 && !game.side) msg = fits(msg, "Checkmate. You lose.", kw - 36, JT_FACE_BOLD);
    if (st == 3) msg = fits(msg, "Kings only: a draw.", kw - 36, JT_FACE_BOLD);
    int tx = kx + 18, ty = OX + 14, th = jt_text_height(JT_FACE_BOLD), big = jt_scale(&win) >= 2, inner = kw - 36;
    if (!big || jt_text_draw_pct(&win, JT_FACE_BOLD, tx, ty, TEXTW, "Chess", 200) < 0) text("Chess", tx, ty, TEXTW, JT_FACE_BOLD);
    ty += th * (big ? 2 : 1) + 12;
    int w1 = jt_number(&win, tx, ty, (unsigned)(moves + 1), AMBER);   /* moves counts yours: the one you are on */
    text("move", tx + w1 + 10, ty + JT_DH - th, AMBERHI, JT_FACE_BOLD);
    ty += JT_DH + 16;
    char fit[96];
    text(jt_text_hints(JT_FACE_BOLD, msg, inner, fit), tx, ty, st == 1 && game.side ? WIN : st ? AMBERHI : TEXTW, JT_FACE_BOLD);
    ty += th + 14;
    const char *keys[4] = {fits("Arrows and Enter, or a click", "Arrows and Enter", inner, JT_FACE_BODY), fits("or type a move: e2e4", "or type e2e4", inner, JT_FACE_BODY), over ? "n plays again" : "n starts a new game", "esc closes"};
    for (int i = 0; i < 4 && ty + th < OX + kh - 8; i++) { text(jt_text_hints(JT_FACE_BODY, keys[i], inner, fit), tx, ty, i < 2 ? SUBINK : BANDDIM, JT_FACE_BODY); ty += th + 5; }
}
static void full(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    int W = (int)win.width, H = (int)win.height;
    sq = (H - 2 * OX - 2 * PADW - LBL) / 8;
    if ((W - 2 * OX - 2 * PADW - LBL - 200) / 8 < sq) sq = (W - 2 * OX - 2 * PADW - LBL - 200) / 8;
    if (sq < 16) sq = 16;
    bx = OX + PADW + LBL; by = OX + PADW;
    rect(0, 0, W, H, BAND);
    jt_rrect(&win, OX, OX, 8 * sq + 2 * PADW + LBL, 8 * sq + 2 * PADW + LBL, 12, PANEL);
    for (int i = 0; i < 64; i++) square(i);
    int lh = jt_text_height(JT_FACE_BODY);
    for (int k = 0; k < 8; k++) {
        char c[2] = {(char)('a' + k), 0}, r[2] = {(char)('8' - k), 0};
        text(c, bx + k * sq + (sq - jt_text_width(JT_FACE_BODY, c)) / 2, by + 8 * sq + 2, BANDDIM, JT_FACE_BODY);
        text(r, bx - LBL + (LBL - jt_text_width(JT_FACE_BODY, r)) / 2 - 2, by + k * sq + (sq - lh) / 2, BANDDIM, JT_FACE_BODY);
    }
    band();
}
static void log_move(const char *who, unsigned short m) {
    char line[24] = "chess: ", nm[6]; int l = 7;
    ch_name(m, nm);
    for (const char *s = who; *s; s++) line[l++] = *s;
    line[l++] = ' ';
    for (const char *s = nm; *s; s++) line[l++] = *s;
    line[l++] = '\n'; line[l] = 0;
    say(line);
}
static void play(unsigned short m) {   /* m is legal for the side to move */
    struct ch_pos q;
    ch_make(&game, m, &q); game = q;
    last_from = CH_FROM(m); last_to = CH_TO(m);
    for (int i = 0; i < 64; i++) square(i);   /* castling and en passant move a third piece; the board is cheap to repaint */
}
static void finish(void) {
    int st = ch_status(&game);
    if (st) {
        over = 1;
        say(st == 1 ? (game.side ? "chess: checkmate, you win\n" : "chess: checkmate, tree wins\n") : st == 2 ? "chess: stalemate\n" : "chess: bare kings\n");
    }
    band();
}
static void reply(void) {   /* the computer's move, Black */
    copy(said, "Thinking..."); band();
    { struct jt_event ev; jt_window_poll(&ev, JT_POLL_PRESENT); }   /* show it before the search; a key pressed now is dropped */
    unsigned short m = 0;
    for (int d = 2; d <= 4; d++) { m = ch_best(&game, d); if (ch_nodes > 40000) break; }
    char nm[6]; ch_name(m, nm);
    copy(said, "The computer played "); { int l = 0; while (said[l]) l++; copy(said + l, nm); }
    log_move("tree", m);
    play(m);
}
static void try_move(int from, int to) {
    unsigned short *ms = ch_moves[CH_MAXPLY];
    int n = ch_legal(&game, ms);
    for (int i = 0; i < n; i++) {
        if (CH_FROM(ms[i]) != from || CH_TO(ms[i]) != to || (CH_PROMO(ms[i]) && CH_PROMO(ms[i]) != CH_Q)) continue;
        unsigned short m = ms[i];
        sel = -1; moves++;
        log_move("you", m);
        play(m);
        if (!ch_status(&game)) reply();
        finish();
        return;
    }
    copy(said, "That piece cannot go there."); band();
}
static void pick(int i) {   /* Enter or a click on square i */
    int was = sel;
    if (sel < 0 || (game.b[i] && !CH_SIDE(game.b[i]) && i != sel)) {
        sel = game.b[i] && !CH_SIDE(game.b[i]) ? i : -1;
        if (was >= 0) square(was);
        square(i); said[0] = 0; band();
        return;
    }
    if (i == sel) { sel = -1; square(i); return; }
    try_move(sel, i);
    if (was >= 0) square(was);
}
static void new_game(void) {
    ch_start(&game);
    cur = 12; sel = last_from = last_to = -1; over = moves = 0; typed[0] = said[0] = 0;
    full();
    say("chess: new game\n");
}
static void key_typed(int k) {   /* "e2e4" a letter or digit at a time */
    int l = 0; while (typed[l]) l++;
    int want_file = l == 0 || l == 2;
    if (want_file ? (k < 'a' || k > 'h') : (k < '1' || k > '8')) return;
    typed[l] = (char)k; typed[l + 1] = 0;
    if (l == 3) {
        int from = (typed[1] - '1') * 8 + (typed[0] - 'a'), to = (typed[3] - '1') * 8 + (typed[2] - 'a');
        typed[0] = 0;
        if (sel >= 0) { int s = sel; sel = -1; square(s); }
        try_move(from, to);
    } else band();
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("chess: no window\n"); jt_exit(1); }
    say("chess: ring-3 window\n");
    new_game();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { full(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a, was = cur;
                if (k == '`') { say("chess: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                if (k == 'n') { new_game(); flags = JT_POLL_PRESENT; continue; }
                if (over) { flags = JT_POLL_PRESENT; continue; }
                if (k == JT_KEY_LEFT && (cur & 7) > 0) cur--;
                else if (k == JT_KEY_RIGHT && (cur & 7) < 7) cur++;
                else if (k == JT_KEY_UP && cur < 56) cur += 8;
                else if (k == JT_KEY_DOWN && cur > 7) cur -= 8;
                else if (k == JT_KEY_ENTER || k == '\n' || k == ' ') pick(cur);
                else if (k == 8 && typed[0]) { typed[0] = 0; band(); }   /* backspace clears a half-typed move */
                else key_typed(k);
                if (cur != was) { square(was); square(cur); }
            } else if (ev.kind == JT_EV_CLICK && !over && sq) {
                int f = (ev.a - bx) / sq, r = 7 - (ev.b - by) / sq;
                if (ev.a >= bx && ev.b >= by && f < 8 && r >= 0) { int was = cur; cur = r * 8 + f; square(was); pick(cur); }
            }
            flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
#if !defined(__i386__)
        if (jt_dark() != dark) { jt_write(1, dark ? "chess: theme light\n" : "chess: theme dark\n", dark ? 19 : 18); full(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
        jt_sched_yield();
    }
    say("chess: closed\n");
    jt_exit(0);
}
