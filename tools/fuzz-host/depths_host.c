/* Depths on the host (26.16.0): user/depths.c built whole for this Mac or a Linux runner, its few system calls stubbed
   (a window in memory, a log for its serial lines, a tick counter), under -fsanitize=address,undefined. Run by
   tools/checks/depths-host-check.sh.

   Each rule set up by hand and held to what the game must do: the first shot downs the grub ahead; walls are textured
   (many colours down one column, brick and stone apart) and the floor and ceiling are lit near and dark far; a locked
   door holds without the key, says so once, and opens with it; the pale door of level 1 clears it and space starts
   level 2, whose pale door is the way out; a health pack heals 25 to at most 100 and is left lying at full health,
   shells add 10, the key is carried; a brute takes three shots and a spitter two; no shells, no shot; a spitter in
   sight spits a bolt that flies to you and hurts 8, a bolt dies on a wall; death tints the view red and says so; the
   minimap shows you and what you have seen and m hides it; a hit reddens the view's edges. Then a long random play,
   at two window sizes, that must never fault and must keep every count in range. */
static int WW = 800, WH = 540;
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JTSYS_H
#define LIBJT_TEXT_H
#define LIBJT_HIRES_H
#define JT_DATA
#define section(x) unused   /* the app's __attribute__((section(".text.start"))) has no meaning (or Mach-O form) here */
#define JT_HELD_UP 1
#define JT_HELD_DOWN 2
#define JT_HELD_LEFT 4
#define JT_HELD_RIGHT 8
#define JT_HELD_SL 16
#define JT_HELD_SR 32
#define JT_HELD_RUN 64
#define JT_POLL_PRESENT 1
#define JT_EV_KEY 1
#define JT_KEY_SLEFT 311
#define JT_KEY_SRIGHT 312
#define JT_KEY_SUP 313
#define JT_KEY_SDOWN 314
#define JT_KEY_UP 256
#define JT_KEY_DOWN 257
#define JT_KEY_ESC 259
#define JT_KEY_LEFT 261
#define JT_KEY_RIGHT 262
enum { JT_FACE_BODY = 0, JT_FACE_BOLD = 1, JT_FACE_DISPLAY = 2 };
struct jt_window_info { unsigned int width, height, pitch; unsigned int *pixels; };
struct jt_event { unsigned int kind; int a, b; };
struct jt_tasks { unsigned int ticks, free_kb, total_kb, current, used; };

static char out[1 << 16]; static unsigned outn;
static int jt_write(int fd, const void *b, unsigned n) {
    (void)fd;
    if (outn + n >= sizeof out) outn = 0;   /* a long play: keep the newest lines */
    memcpy(out + outn, b, n); outn += n; out[outn] = 0; return (int)n;
}
static void jt_exit(int code) { exit(code); }
static int jt_held(void) { return 0; }
static int jt_sched_yield(void) { return 0; }
static unsigned fake_ticks;
static int jt_tasks(struct jt_tasks *t, int kill) { (void)kill; t->ticks = fake_ticks; return 0; }
static int jt_window_poll(struct jt_event *e, unsigned f) { (void)e; (void)f; return -1; }
static int jt_window_resized(struct jt_event *e, struct jt_window_info *w) { (void)e; (void)w; return 0; }
static unsigned pix[1100 * 700];
static int jt_window_open_hires(struct jt_window_info *w) { w->width = WW; w->height = WH; w->pitch = WW * 4; w->pixels = pix; return 0; }
static void jt_fill(struct jt_window_info *w, int x, int y, int cw, int ch, unsigned c) {
    for (int yy = y < 0 ? 0 : y; yy < y + ch && yy < (int)w->height; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + cw && xx < (int)w->width; xx++) w->pixels[yy * (int)w->width + xx] = c;
}
static int jt_text_width(int face, const char *s) { (void)face; return 7 * (int)strlen(s); }
static int spans[64][3], nspans;   /* the text drawn since the last reset: x0, x1, y; for the HUD overlap case */
static int display_letters;   /* 26.17.0: the display face has digits, minus and degree only; anything else draws blank */
static int jt_text_draw(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s) {
    if (face == 2) for (const char *c = s; *c; c++) if (!((*c >= '0' && *c <= '9') || *c == '-' || *c == ' ' || (unsigned char)*c == 0xB0)) { display_letters++; break; }
    if (nspans < 64) { spans[nspans][0] = x; spans[nspans][1] = x + jt_text_width(face, s); spans[nspans][2] = y; nspans++; }
    jt_fill(w, x, y, jt_text_width(face, s), 10, rgb); return x + jt_text_width(face, s);
}
static const char *jt_text_hints(int face, const char *s, int room, char buf[96]) {   /* libjt/text.h's, as is */
    int n = 0;
    while (s[n] && n < 95) { buf[n] = s[n]; n++; }
    buf[n] = 0;
    while (jt_text_width(face, buf) > room) {
        int i = n - 3;
        while (i > 0 && !(buf[i] == ' ' && buf[i + 1] == ' ' && buf[i + 2] == ' ')) i--;
        if (i <= 0) break;
        buf[n = i] = 0;
    }
    return buf;
}

static int jt_scale(const struct jt_window_info *w) { (void)w; return 1; }
/* 26.21.7: what libjt/arcade.h and the HUD draw with: a disc, a device-pixel fill (one to one here), no big text */
static void jt_disc(struct jt_window_info *w, int cx, int cy, int r, unsigned c) {
    for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) if (dx * dx + dy * dy <= r * r) jt_fill(w, cx + dx, cy + dy, 1, 1, c);
}
static void jt_fill_dev(struct jt_window_info *w, int x, int y, int cw, int ch, unsigned c) { jt_fill(w, x, y, cw, ch, c); }
static int jt_text_draw_pct(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s, int pct) {
    (void)w; (void)face; (void)x; (void)y; (void)rgb; (void)s; (void)pct; return -1;
}
#define DEPTHS_GRAB(n) calloc(1, (n))
#define _start depths_start
#include "../../user/depths.c"

static int fails;
#define FAIL(...) do { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } while (0)
static unsigned mark(void) { return outn; }
static int said(unsigned from, const char *s) { return from <= outn && strstr(out + from, s) != 0; }
static int count(unsigned from, const char *s) { int n = 0; const char *p = out + from; while ((p = strstr(p, s))) { n++; p++; } return n; }
static void ticks(int n) { while (n--) tick(); }
static void place(int tx, int ty, int a) { px = tx * ONE + ONE / 2; py = ty * ONE + ONE / 2; ang = a; }
static int lum(unsigned c) { return (int)((c >> 16) & 255) + (int)((c >> 8) & 255) + (int)(c & 255); }
static unsigned P(int x, int y) { return pix[y * (int)win.width + x]; }
static int foe_at(int tx, int ty) { for (int i = 0; i < nfoes; i++) if (foes[i].x >> 16 == tx && foes[i].y >> 16 == ty) return i; return -1; }
static int item_at(int tx, int ty) { for (int i = 0; i < nitems; i++) if (items[i].x >> 16 == tx && items[i].y >> 16 == ty) return i; return -1; }

static void first_shot(void) {
    start(); render();
    unsigned m = mark();
    key(' ');
    if (!said(m, "depths: hit 1") || total != 1 || ammo != 19) FAIL("the first shot did not down the grub ahead (total %d, ammo %d)", total, ammo);
    if (nfoes != 6 || nitems != 4) FAIL("level 1 has %d creatures and %d pickups, not 6 and 4", nfoes, nitems);
}
static void textures_and_light(void) {
    start(); render();
    int H = vh(), x = vw() / 4, n = 0, lh = (H << 16) / zbuf[x / RW], top = H / 2 - lh / 2 + 1, bot = top + lh - 2;
    unsigned seen_c[64];
    for (int y = top < 0 ? 0 : top; y < (bot > H ? H : bot) && n < 64; y++) {   /* the colours down one wall column, the wall alone */
        unsigned c = P(x, y); int k = 0;
        while (k < n && seen_c[k] != c) k++;
        if (k == n) seen_c[n++] = c;
    }
    if (n < 5) FAIL("one wall column of the first view has %d colours; a textured wall has 5 or more", n);
    int brick = 0, stone = 0, flame = 0;
    for (int i = 0; i < TS * TS; i++) { unsigned c = tex[T_WALL * TS * TS + i]; brick += (int)(c >> 16 & 255) > (int)(c & 255) + 40; flame += (tex[T_TORCH0 * TS * TS + i] & LIT) != 0; }
    load(2);
    for (int i = 0; i < TS * TS; i++) { unsigned c = tex[T_WALL * TS * TS + i]; stone += (c >> 8 & 255) > (c >> 16 & 255); }
    if (brick < 2000 || stone < 2000) FAIL("level 1's walls are not brick or level 2's not green-grey stone (%d, %d of 4096)", brick, stone);
    if (flame < 60) FAIL("the torch texture has %d flame texels that give their own light", flame);
    load(1);
    /* an empty room, a far wall: the floor underfoot and the ceiling overhead are lit, the horizon dark */
    for (int y = 0; y < MH; y++) for (int xx = 0; xx < MW; xx++) map[y][xx] = y && xx && y < MH - 1 && xx < MW - 1 ? '.' : '#';
    light_up(); nfoes = nitems = 0; level = 1; place(1, 8, 0); render();
    int fl_near = lum(P(10, H - 2)), fl_far = lum(P(10, H / 2 + H / 7)), ce_near = lum(P(10, 1)), ce_far = lum(P(10, H / 2 - H / 7));
    if (fl_near <= fl_far + 60 || ce_near <= ce_far + 30) FAIL("the floor (%d near, %d far) or ceiling (%d near, %d far) is not lit near and dark far", fl_near, fl_far, ce_near, ce_far);
}
static int has(unsigned c) { for (int i = 0; i < (int)(win.width * (unsigned)vh()); i++) if (pix[i] == c) return 1; return 0; }
static void art_and_light(void) {
    start(); render();
    if (!has(EYES)) FAIL("the grub ahead at the start does not show its glowing eyes");
    int dark = 0; for (int y = 0; y <= MH; y++) for (int x = 0; x <= MW; x++) dark += lv[y][x] == 0;
    if (lv[1][3] < 100 || lv[1][4] < 100 || dark < 20) FAIL("torch light: %d and %d under the torch over the first hall, %d corners unlit; want bright, bright, 20 or more", lv[1][3], lv[1][4], dark);
    /* 26.16.1: the torch over the first hall lights it; the hall below, through a wall, stays dark (it glowed before) */
    if (lightat(3 * ONE + ONE / 2, 1 * ONE + ONE / 2) < 60 || lightat(3 * ONE + ONE / 2, 3 * ONE + ONE / 2) != 0)
        FAIL("torchlight shows through a wall: %d under the torch, %d in the hall below it", lightat(3 * ONE + ONE / 2, 1 * ONE + ONE / 2), lightat(3 * ONE + ONE / 2, 3 * ONE + ONE / 2));
    place(3, 1, 192); render();   /* under the first torch, looking at it */
    if (!has(0x00FFC84A)) FAIL("a torch on the wall ahead shows no flame");
    int bx = 0, by = 0, dx = 0, dy = 0, bl = -1, dl = 1 << 20;   /* the most and the least torchlit open tiles that face east down a hall */
    for (int y = 1; y < MH - 1; y++) for (int x = 1; x < MW - 2; x++) if (map[y][x] == '.' && map[y][x + 1] == '.' && map[y][x + 2] == '.') {
        int l = lightat(x * ONE + ONE / 2, y * ONE + ONE / 2);
        if (l > bl) { bl = l; bx = x; by = y; }
        if (l < dl) { dl = l; dx = x; dy = y; }
    }
    place(bx, by, 0); render(); unsigned floor_lit = P(4, vh() - 3);
    place(dx, dy, 0); render(); unsigned floor_dark = P(4, vh() - 3);
    if (lum(floor_lit) <= lum(floor_dark) + 40 || (floor_lit >> 16 & 255) * 10 <= (floor_lit & 255) * 12) FAIL("the floor in torchlight (%06x at %d,%d) is not brighter and warmer than in the dark (%06x at %d,%d)", floor_lit, bx, by, floor_dark, dx, dy);
    start(); render(); key(' '); render();
    if (!has(0x00FFF6D0)) FAIL("a shot shows no muzzle flash");
    int b0 = bob; awake = 1; place(1, 1, 0); for (int i = 0; i < 4; i++) walk(ONE / 5);
    if (bob == b0) FAIL("walking does not sway the gun");
    bob = 0xFFFF0; walk(ONE / 5);
    if (bob < 0 || bob > 0xFFFFF) FAIL("the sway counter ran out of its range (%d)", bob);
}
static void doors_and_levels(void) {
    start(); awake = 1; place(12, 13, 0); haskey = 0;
    unsigned m = mark();
    for (int i = 0; i < 6; i++) walk(ONE / 5);
    if (px >> 16 != 12 || map[13][13] != 'L') FAIL("the locked door let you through without the key");
    if (count(m, "depths: locked") != 1) FAIL("the locked door said so %d times in six bumps, not once", count(m, "depths: locked"));
    haskey = 1; m = mark(); walk(ONE / 5);
    if (map[13][13] != '.' || !said(m, "depths: door opened")) FAIL("the key did not open the locked door");
    for (int i = 0; i < 12 && !over; i++) walk(ONE / 5);
    if (over != 3 || !said(m, "depths: cleared 1")) FAIL("the pale door of level 1 did not clear it (over %d)", over);
    int hp = health; m = mark(); key(JT_KEY_UP); key(' ');
    if (over || level != 2 || !said(m, "depths: level 2") || health != hp || haskey) FAIL("space after level 1 did not start level 2 with your health and no key (level %d, over %d)", level, over);
    if (foe_at(11, 5) < 0 || foes[foe_at(11, 5)].kind != BRUTE || foe_at(6, 5) < 0 || foes[foe_at(6, 5)].kind != SPITTER) FAIL("level 2 lacks its brute and spitter");
    place(12, 14, 0); haskey = 1; m = mark();
    for (int i = 0; i < 20 && !over; i++) walk(ONE / 5);
    if (over != 1 || !said(m, "depths: escaped")) FAIL("level 2's pale door is not the way out (over %d)", over);
    key(' ');
    if (over || level != 1 || total || health != 100) FAIL("space after the way out did not play again from level 1");
}
static void pickups(void) {
    start(); awake = 1;
    int h = item_at(3, 7), a = item_at(10, 3), k = item_at(7, 7), h2 = item_at(10, 14);
    if (h < 0 || a < 0 || k < 0 || h2 < 0) { FAIL("level 1's pickups are not where the map puts them"); return; }
    health = 90; place(3, 7, 0); pick();
    if (health != 100 || !items[h].taken) FAIL("a health pack at 90 gave %d, not 100 (25, capped)", health);
    place(10, 14, 0); pick();
    if (items[h2].taken) FAIL("a health pack was used up at full health");
    health = 50; pick();
    if (health != 75) FAIL("a health pack at 50 gave %d, not 75", health);
    ammo = 3; place(10, 3, 0); pick();
    if (ammo != 13) FAIL("a box of shells gave %d, not 10", ammo - 3);
    place(7, 7, 0); unsigned m = mark(); pick();
    if (!haskey || !said(m, "depths: got key")) FAIL("standing on the key did not pick it up");
    ammo = 50; items[a].taken = 0; place(10, 3, 0); pick();
    if (items[a].taken) FAIL("a box of shells was used up at a full 50");   /* 26.16.3: it waits, like a health pack */
    ammo = 48; items[a].taken = 0; place(10, 3, 0); pick();
    if (ammo != 50) FAIL("shells went to %d, past the 50 a player can carry", ammo);
}
static void shots(void) {
    start(); load(2); awake = 0; place(8, 5, 0); render();
    int b = foe_at(11, 5); unsigned m = mark(); int was = total;
    key(' '); key(' ');
    if (foes[b].hp != 1 || count(m, "depths: wounded") != 2) FAIL("two shots left the brute at %d hp, not 1", foes[b].hp);
    key(' ');
    if (foes[b].hp > 0 || total != was + 1) FAIL("three shots did not down the brute");
    if (ammo != 17) FAIL("three shots cost %d shells, not 3", 20 - ammo);
    int s = foe_at(6, 5); place(9, 5, 128); render(); key(' ');
    if (foes[s].hp != 1) FAIL("a spitter's first shot left it at %d, not 1", foes[s].hp);
    ammo = 0; m = mark(); key(' ');
    if (foes[s].hp != 1 || !said(m, "depths: click")) FAIL("with no shells a shot still landed");
}
static void spitting(void) {
    start(); load(2); awake = 1;
    for (int i = 0; i < nfoes; i++) if (foes[i].kind != SPITTER || foes[i].y >> 16 != 5) foes[i].hp = 0;
    int s = foe_at(6, 5); foes[s].cool = 5;
    place(10, 5, 128); unsigned m = mark();
    int t = 0; while (t < 300 && health == 100) { tick(); t++; }
    if (!said(m, "depths: spit") || health != 92) FAIL("a spitter in sight did not hurt you with a bolt for 8 (health %d after %d ticks)", health, t);
    health = 1000; ticks(800);   /* long enough to close in: it stops about three tiles off */
    if (px - foes[s].x < ONE * 29 / 10 || px - foes[s].x > ONE * 31 / 10) FAIL("the spitter stood %d/100 tiles off, not about 3; it keeps its distance", (px - foes[s].x) * 100 / ONE);
    for (int i = 0; i < nfoes; i++) foes[i].hp = 0;
    bolts[0].x = 9 * ONE + ONE / 2; bolts[0].y = 5 * ONE + ONE / 2; bolts[0].dx = 0; bolts[0].dy = -ONE / 30; bolts[0].live = 1;
    health = 100; ticks(60);
    if (bolts[0].live || health != 100) FAIL("a bolt flying into a wall did not die on it");
}
static void death_and_hud(void) {
    start(); awake = 1; render();
    int H = vh();
    long r0 = 0, l0 = 0;
    for (int y = 0; y < H; y += 4) for (int x = 0; x < (int)win.width; x += 4) { r0 += P(x, y) >> 16 & 255; l0 += lum(P(x, y)); }
    hit_you(10); render();
    if (P(1, H / 2) != BLOOD) FAIL("a hit did not redden the view's edge");
    unsigned m = mark(); hit_you(95);
    if (over != 2 || !said(m, "depths: down")) FAIL("health at 0 did not end it");
    render();
    long r = 0, l = 0;
    for (int y = 0; y < H; y += 4) for (int x = 0; x < (int)win.width; x += 4) { r += P(x, y) >> 16 & 255; l += lum(P(x, y)); }
    if (r * l0 * 10 < r0 * l * 12) FAIL("the death screen is not the view dimmed and tinted red (light %ld of %ld, red share %ld/%ld before %ld/%ld)", l, l0, r, l, r0, l0);
    start(); mapon = 1; render();
    int c = 4, x0 = vw() - MW * c - 10, y0 = 10, mx, my; mappos(px, py, x0, y0, c, &mx, &my);   /* 26.17.0: rows drawn with y up */
    int seen_n = 0; for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) seen_n += seen[y][x];
    if (P(mx, my) != GREEN || seen_n < 8 || seen[14][1] || P(x0 + 1 * c + 1, y0 + (MH - 1 - 14) * c + 1) != 0x000A1536)   /* 26.21.7: the map card's navy */ FAIL("the minimap does not show you and only what you have seen (%d tiles seen)", seen_n);
    key('m'); render();
    if (P(mx, my) == GREEN) FAIL("m did not hide the minimap");
}
/* A plain player, held to the levels being winnable: the shortest way to each key and on to the way out, a quarter
   turn at a time, firing at whatever is in the sights after each tile and turning round only when something close
   can see you. Keys are spaced 80 ms apart, as a player's taps are. */
static int route[2 * MW * MH][2], nroute;
static void plan(void) {
    const char (*m)[MW + 1] = LEVELS[level - 1];
    int px0 = 0, py0 = 0, kx = 0, ky = 0;
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) { if (m[y][x] == 'P') { px0 = x; py0 = y; } if (m[y][x] == 'k') { kx = x; ky = y; } }
    nroute = 0;
    for (int leg = 0; leg < 2; leg++) {
        int prev[MH][MW], q[MW * MH], qh = 0, qt = 0, sx = leg ? kx : px0, sy = leg ? ky : py0;
        for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) prev[y][x] = -1;
        prev[sy][sx] = sy * MW + sx; q[qt++] = sy * MW + sx;
        int goal = -1;
        while (qh < qt) {
            int c = q[qh++], x = c % MW, y = c / MW;
            if ((leg == 0 && m[y][x] == 'k') || (leg == 1 && m[y][x] == 'E')) { goal = c; break; }
            static const int D[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
            for (int d = 0; d < 4; d++) {
                int nx = x + D[d][0], ny = y + D[d][1]; char ch = m[ny][nx];
                if (prev[ny][nx] >= 0 || ch == '#' || ch == 't' || (ch == 'L' && !leg)) continue;
                prev[ny][nx] = c; q[qt++] = ny * MW + nx;
            }
        }
        if (goal < 0) { FAIL("level %d: no way from %s", level, leg ? "the key to the way out" : "the start to the key"); return; }
        int back[MW * MH], nb = 0;
        for (int c = goal; ; c = prev[c / MW][c % MW]) { back[nb++] = c; if (c == sy * MW + sx) break; }
        for (int i = nb - 1 - (leg && nroute ? 1 : 0); i >= 0; i--) { route[nroute][0] = back[i] % MW; route[nroute][1] = back[i] / MW; nroute++; }
    }
}
static void press(int kc) { key(kc); ticks(8); cast(); }
static int threat(void) {
    for (int i = 0; i < nfoes; i++) if (foes[i].hp > 0 && iabs(foes[i].x - px) < ONE * 7 / 2 && iabs(foes[i].y - py) < ONE * 7 / 2 && sees_from(foes[i].x, foes[i].y)) return 1;
    return 0;
}
static void autoplay(void) {
    start(); cast();
    unsigned m = mark();
    for (int lvl = 1; lvl <= NLEVEL && !fails; lvl++) {
        plan();
        int facing = 0;
        for (int i = 0; i + 1 < nroute && !over; i++) {
            int dx = route[i + 1][0] - route[i][0], dy = route[i + 1][1] - route[i][1];
            int need = dx == 1 ? 0 : dy == 1 ? 1 : dx == -1 ? 2 : 3, turn = (need - facing + 4) % 4;
            for (int t = 0; t < 8 * (turn < 3 ? turn : 1); t++) press(turn < 3 ? JT_KEY_LEFT : JT_KEY_RIGHT);
            facing = need;
            for (int u = 0; u < 5 && !over; u++) press(JT_KEY_UP);
            int turned = 0;
            for (int qn = 0; qn < 4 && !over; qn++) {
                while (!over && ammo > 0 && aim() >= 0) press(' ');
                if (!threat()) break;
                for (int t = 0; t < 8; t++) press(JT_KEY_LEFT);
                turned++;
            }
            while (!over && turned % 4) { for (int t = 0; t < 8; t++) press(JT_KEY_LEFT); turned++; }
        }
        if (over != (lvl < NLEVEL ? 3 : 1)) { FAIL("a plain player did not get through level %d (over %d, health %d, shells %d, down %d of %d)", lvl, over, health, ammo, kills, nfoes); return; }
        if (lvl < NLEVEL) key(' ');
    }
    if (!fails) printf("autoplay: both levels done with health %d, %d shells left, %d creatures down, %d keys, %d doors opened, %d s\n", health, ammo, total, count(m, "depths: got key"), count(m, "depths: door opened"), played / 100);
}
static unsigned rng = 0x1234567u;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
/* 26.17.0: q and e (or , and .) step sideways along the camera plane, the view held still; Shift's capitals step half again as far;
   a strafe into a wall stops short of it, as a walk does. */
static void strafing(void) {
    start(); awake = 1;
    for (int t = 0; t < 4; t++) {   /* the four ways to face; right is the camera plane, (sin, -cos) */
        int a = t * 64, ok = 0;
        for (int y = 1; y < MH - 1 && !ok; y++) for (int x = 1; x < MW - 1 && !ok; x++) {
            if (solid(x, y) || at(x, y) != '.') continue;
            int rx = x + (t == 0 ? 0 : t == 1 ? 1 : t == 2 ? 0 : -1), ry = y + (t == 0 ? -1 : t == 1 ? 0 : t == 2 ? 1 : 0);
            if (at(rx, ry) != '.' || at(2 * x - rx, 2 * y - ry) != '.') continue;
            ok = 1; place(x, y, a);
            int x0 = px, y0 = py; key('e');
            int mx = px - x0, my = py - y0, want = ONE / 5;
            if (iabs(mx - (rx - x) * want) > 64 || iabs(my - (ry - y) * want) > 64 || ang != a)
                FAIL("e facing %d moved (%d,%d), not one fifth of a tile to the right (%d,%d)", a, mx, my, (rx - x) * want, (ry - y) * want);
            key('q'); if (iabs(px - x0) > 64 || iabs(py - y0) > 64) FAIL("q facing %d did not step back left", a);
            key(','); key('.'); if (iabs(px - x0) > 64 || iabs(py - y0) > 64) FAIL(", and . facing %d are not a left and right step", a);
            key('E'); int bx = px - x0, by = py - y0; key('Q');
            if (iabs(bx - mx * 3 / 2) > 64 || iabs(by - my * 3 / 2) > 64 || iabs(px - x0) > 64 || iabs(py - y0) > 64)
                FAIL("E and Q (Shift) facing %d moved (%d,%d) and back, not half again a step", a, bx, by);
        }
        if (!ok) FAIL("no open tile with open tiles both sides facing %d", a);
    }
    place(1, 1, 0);
    for (int i = 0; i < 40; i++) { key(i < 20 ? 'q' : 'e'); if (solid(px >> 16, py >> 16)) FAIL("a strafe went into a wall at %d,%d", px >> 16, py >> 16); }
}
static void running(void) {   /* 26.17.0: W walks half again as far as w (Shift down: the run on a PC) */
    start(); awake = 1;
    for (int y = 1; y < MH - 1; y++) for (int x = 1; x < MW - 3; x++) {
        if (at(x, y) != '.' || at(x + 1, y) != '.' || at(x + 2, y) != '.') continue;
        place(x, y, 0); int x0 = px; key('w'); int w1 = px - x0; key('W'); int w2 = px - x0 - w1;
        if (w1 != ONE / 5 || w2 != ONE * 3 / 10 || py != y * ONE + ONE / 2) FAIL("w stepped %d and W %d, not %d and %d", w1, w2, ONE / 5, ONE * 3 / 10);
        return;
    }
    FAIL("no three open tiles in a row");
}
/* 26.17.0, from a review: the minimap turned the other way from the view; the end titles drew blank; Shift with an arrow,
   comma or period did nothing; at an odd width the last column kept whatever was there (a hit's red edge). */
static void review_fixes(void) {
    for (int a = 0; a < 256; a += 32) {   /* the map: the view's left (minus the camera plane) is the arrow's left on screen */
        ang = a; int pxs, pys, fxs, fys, lxs, lys;
        mappos(8 << 16, 5 << 16, 0, 0, 64, &pxs, &pys);
        mappos((8 << 16) + dirx() * 4, (5 << 16) + diry() * 4, 0, 0, 64, &fxs, &fys);
        mappos((8 << 16) - planex() * 4 * 16384 / K, (5 << 16) - planey() * 4 * 16384 / K, 0, 0, 64, &lxs, &lys);
        int fx = fxs - pxs, fy = fys - pys, lx = lxs - pxs, ly = lys - pys;
        if (iabs(lx - fy) > 2 || iabs(ly + fx) > 2) FAIL("facing %d the map's left (%d,%d) is not a quarter turn left of ahead (%d,%d)", a, lx, ly, fx, fy);
    }
    start(); awake = 1; display_letters = 0;
    for (over = 1; over <= 3; over++) render();
    over = 0; if (display_letters) FAIL("an end title asked the digits-only display face for letters");
    int ok = 0;
    for (int y = 1; y < MH - 1 && !ok; y++) for (int x = 1; x < MW - 3 && !ok; x++) {
        if (at(x, y) != '.' || at(x + 1, y) != '.' || at(x + 2, y) != '.') continue;
        ok = 1; place(x, y, 0); int x0 = px; key(JT_KEY_SUP);
        if (px - x0 != ONE * 3 / 10) FAIL("Shift+Up stepped %d, not %d", px - x0, ONE * 3 / 10);
        int a0 = ang; key(JT_KEY_SLEFT); if (ang != ((a0 + 8) & 255)) FAIL("Shift+Left did not turn");
        key(JT_KEY_SRIGHT); key(JT_KEY_SDOWN); if (px != x0 || ang != a0) FAIL("Shift+Right and Shift+Down did not undo it");
    }
    place(3, 1, 0);
    for (int t = 0; t < 4; t++) {
        ang = t * 64; int x0 = px, y0 = py; key('>'); int dx = px - x0, dy = py - y0; key('<');
        if (iabs(dx) + iabs(dy) == 0 && !solid((x0 + (diry() >> 14) * ONE) >> 16, (y0 - (dirx() >> 14) * ONE) >> 16)) FAIL("Shift+. (>) facing %d did not strafe", ang);
    }
    WW = 801; WH = 540; jt_window_open_hires(&win);
    for (int i = 0; i < WW * WH; i++) pix[i] = 0x00FF00FF;
    start(); render(); int stale = 0;
    for (int y = 0; y < vh(); y++) if (pix[y * WW + WW - 1] == 0x00FF00FF) stale++;
    if (stale) FAIL("at 801 wide the last column of the view was never drawn (%d rows)", stale);
    WW = 800; WH = 540; jt_window_open_hires(&win);
}
static void random_play(void) {
    static const int keys[] = {JT_KEY_UP, JT_KEY_UP, JT_KEY_UP, JT_KEY_DOWN, JT_KEY_LEFT, JT_KEY_RIGHT, ' ', ' ', 'm', 'w', 'a', 'q', 'e', 'E', ',', '>', JT_KEY_SUP, JT_KEY_SLEFT};
    start();
    for (int step = 0; step < 60000; step++) {
        if (step == 30000) { WW = 261; WH = 200; jt_window_open_hires(&win); }
        unsigned r = rnd() % 10;
        if (r < 4) key(keys[rnd() % (sizeof keys / sizeof *keys)]);
        else ticks(1 + (int)(rnd() % 6));
        if (over && rnd() % 4 == 0) key(' ');
        if (step % 40 == 0) render();
        if (health > 100 || ammo < 0 || ammo > 50 || kills > nfoes || level < 1 || level > NLEVEL || px < ONE || py < ONE || px >= (MW - 1) * ONE || py >= (MH - 1) * ONE) {
            FAIL("random play step %d broke a count: health %d ammo %d kills %d/%d level %d at %d,%d", step, health, ammo, kills, nfoes, level, px >> 16, py >> 16); return;
        }
    }
}

/* 26.16.2: a window wider than 1024 (full screen at 1080p) is drawn to its right edge; the cap was 1024 columns */
static void wide_window(void) {
    WW = 1100; WH = 600; jt_window_open_hires(&win);
    load(1); place(3, 1, 0);
    for (int i = 0; i < 1100 * 700; i++) pix[i] = 0x00FF00FF;
    render();
    int stale = 0, from = -1;
    for (int y = 0; y < vh(); y++) for (int x = 0; x < WW; x++) if (pix[y * WW + x] == 0x00FF00FF) { stale++; if (from < 0 || x < from) from = x; }
    if (stale) FAIL("a 1100-wide window left %d view pixels undrawn, from column %d", stale, from);
    WW = 800; WH = 540; jt_window_open_hires(&win);
}

/* 26.16.2: a window shrunk below the HUD (1 x 1 up) plays and draws with nothing outside its own buffer; its view
   height went negative before, and the projection shifted a negative number */
static void tiny_windows(void) {
    static const int SZ[][2] = {{1, 1}, {8, 8}, {40, 30}, {120, 80}, {200, 60}, {300, 45}};
    for (unsigned s = 0; s < sizeof SZ / sizeof SZ[0]; s++) {
        WW = SZ[s][0]; WH = SZ[s][1]; jt_window_open_hires(&win);
        win.pixels = malloc((size_t)WW * WH * 4);   /* exactly the window, so ASan sees any stray write */
        load(1); place(3, 1, 0); mapon = 1; over = 0;
        for (int i = 0; i < 300; i++) { key("  \x80\x81\x82\x83m"[i % 7]); tick(); render(); }
        for (over = 1; over <= 3; over++) render();
        free(win.pixels);
    }
    WW = 800; WH = 540; jt_window_open_hires(&win); over = 0;
}

/* 26.16.4: at any width the HUD's counts and its hint or note never overlap (filmed at about 512 wide, the hint ran
   over "Down 0 of 6"); a note with no room beside the counts still shows, above them */
static int overlaps(void) {
    for (int i = 0; i < nspans; i++) for (int j = i + 1; j < nspans; j++)
        if (spans[i][2] == spans[j][2] && spans[i][0] < spans[j][1] && spans[j][0] < spans[i][1]) return 1;
    return 0;
}
static void hud_fits(void) {
    for (int w = 200; w <= 900; w += 20) {
        WW = w; WH = 400; jt_window_open_hires(&win);
        start(); place(3, 1, 0); haskey = 1; kills = 6; render(); nspans = 0; hud();
        if (overlaps()) { FAIL("at %d wide the HUD's texts overlap", w); break; }
        note = LOCKED; note_t = 100; nspans = 0; hud();
        if (overlaps()) { FAIL("at %d wide the note overlaps the HUD's counts", w); break; }
        int shown = 0; for (int i = 0; i < nspans; i++) if (spans[i][1] - spans[i][0] == jt_text_width(0, LOCKED)) shown = 1;
        if (w >= 300 && !shown) { FAIL("at %d wide the Locked note is not shown", w); break; }
        note_t = 0;
    }
    WW = 800; WH = 540; jt_window_open_hires(&win);
}

/* 26.19.1: a shot and a death play out over time. The gun is drawn in several places over one shot; a killed creature
   looks unlike both the living one and the stain partway, ends as the stain, and cannot bite or be shot while it dies. */
static unsigned view_hash(int x0, int x1) {
    unsigned h = 2166136261u;
    for (int y = 0; y < vh(); y++) for (int x = x0; x < x1; x++) h = (h ^ pix[y * WW + x]) * 16777619u;
    return h;
}
static void dump(const char *name) {   /* DEPTHS_FRAMES=dir writes the frames out as PPM to look at */
    const char *dir = getenv("DEPTHS_FRAMES");
    if (!dir) return;
    char path[300]; snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", WW, vh());
    for (int y = 0; y < vh(); y++) for (int x = 0; x < WW; x++) { unsigned c = pix[y * WW + x]; fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f); }
    fclose(f);
}
static int distinct(unsigned *v, int n) { int d = 0; for (int i = 0; i < n; i++) { int s = 0; for (int j = 0; j < i; j++) if (v[j] == v[i]) s = 1; d += !s; } return d; }
static int setup_kind(int kind) {   /* the one creature of that kind in view, alone; returns its index */
    start(); if (kind != GRUB) load(2);
    awake = 0; flick = 232;
    if (kind == SPITTER) place(9, 5, 128); else if (kind == BRUTE) place(8, 5, 0);
    render();
    int e = aim();
    for (int i = 0; i < nfoes; i++) if (i != e) { foes[i].hp = 0; foes[i].die = 0; }
    if (e >= 0 && foes[e].kind != kind) return -1;
    return e;
}
static void calm(void) { kick = 0; puff = 0; flash = 0; }   /* the shot's own effects off, so a frame shows the creature alone */
static void shot_and_death(void) {
    static const char *KN[] = {"grub", "spitter", "brute"};
    start(); awake = 0; render(); key(' ');
    unsigned gh[32]; int flashes = 0;
    for (int t = 0; t < 32; t++) {
        render(); gh[t] = view_hash(WW / 2 - 90, WW / 2 + 90);
        if (has(0x00FFF6D0)) flashes++;
        if (t == 0 || t == 6 || t == 12 || t == 20 || t == 27) { char n[32]; snprintf(n, sizeof n, "shot%02d", t); dump(n); }
        tick();
    }
    int nd = distinct(gh, 32);
    if (nd < 8) FAIL("the gun and the view near it took %d different looks over one shot (want 8 or more)", nd);
    if (flashes < 10) FAIL("the muzzle flash showed in %d ticks, not 10 or more", flashes);
    render();
    if (kick || puff || dirty) FAIL("a shot's animation never finished (kick %d, puff %d, dirty %d)", kick, puff, dirty);
    /* a shot at a bare wall leaves a puff on it */
    start(); awake = 0; for (int i = 0; i < nfoes; i++) foes[i].hp = 0;
    render(); fire(); calm(); render(); static unsigned bare[sizeof pix / sizeof *pix]; memcpy(bare, pix, sizeof pix);
    puff = PUFFT - 7; render(); unsigned with = view_hash(0, WW); dump("wall_puff");
    int bright = 0; for (int i = 0; i < WW * vh(); i++) bright += lum(pix[i]) > lum(bare[i]) + 150;
    if (bright < 60) FAIL("the puff on a far dark wall is %d bright pixels; want 60, or nobody sees it", bright);
    puff = 0; render();
    if (with == view_hash(0, WW)) FAIL("a shot at a wall leaves no puff");

    for (int kind = GRUB; kind <= BRUTE; kind++) {
        int e = setup_kind(kind);
        if (e < 0) { FAIL("no %s ahead to shoot", KN[kind]); continue; }
        unsigned alive = view_hash(0, WW), fr[13]; int n = 0;
        foes[e].hp = 1; unsigned m = mark(); fire();
        if (!said(m, "depths: hit 1") || foes[e].hp != 0) FAIL("the %s did not die on its last shell", KN[kind]);
        for (int t = 0; t <= DIE; t++) {
            if (t % 4 == 0 && n < 13) { calm(); render(); fr[n++] = view_hash(0, WW); char nm[40]; snprintf(nm, sizeof nm, "%s_die%02d", KN[kind], t); if (t % 8 == 0 || t == 4) dump(nm); }
            tick();
        }
        calm(); render(); unsigned end = view_hash(0, WW);
        foes[e].die = 0; render(); unsigned stain = view_hash(0, WW);
        if (end != stain || foes[e].die) FAIL("the %s's death did not end as the stain (die %d)", KN[kind], foes[e].die);
        if (fr[0] == stain) FAIL("the %s was already the stain on the frame it died", KN[kind]);
        if (distinct(fr, n) < 7) FAIL("the %s's death showed %d different frames of %d (want 7 or more)", KN[kind], distinct(fr, n), n);
        if (fr[5] == alive || fr[5] == stain) FAIL("the %s mid-death looks like the living one or the stain", KN[kind]);
        /* dying: it does not bite, spit or take a shot */
        setup_kind(kind); foes[e].hp = 1; fire(); awake = 1;
        px = foes[e].x - (dirx() >> 1); py = foes[e].y - (diry() >> 1); foes[e].cool = 0; foes[e].bite = 90;
        m = mark(); int sh = health;
        for (int t = 0; t < 30; t++) tick();
        if (health != sh || said(m, "depths: spit") || bolts[0].live) FAIL("the dying %s still bit or spat (health %d, was %d)", KN[kind], health, sh);
        int tot = total, am = ammo, die = foes[e].die; m = mark();
        key(' ');
        if (total != tot || said(m, "depths: hit") || said(m, "depths: wounded") || foes[e].hp > 0 || aim() >= 0 || ammo != am - 1 || foes[e].die != die) FAIL("a shot at the dying %s counted or did something", KN[kind]);
        awake = 0;
    }
    /* a wounded creature that survives flinches: it is drawn differently while its hit clock runs, then as before */
    int e = setup_kind(BRUTE); unsigned base = view_hash(0, WW);
    fire(); calm(); render(); unsigned fl = view_hash(0, WW); dump("brute_flinch");
    foes[e].flash = 0; foes[e].hit = 0; for (int t = 0; t < 40; t++) tick();
    calm(); render();
    if (foes[e].hp != 2 || fl == base || view_hash(0, WW) != base) FAIL("a wounded brute does not flinch and then recover (hp %d)", foes[e].hp);
}

int main(void) {
    jt_window_open_hires(&win);
    if (!buffers()) { puts("FAIL: no buffers"); return 1; }
    first_shot(); art_and_light(); autoplay(); textures_and_light(); doors_and_levels(); pickups(); shots(); spitting(); death_and_hud(); strafing(); running(); review_fixes(); shot_and_death(); wide_window(); tiny_windows(); hud_fits(); random_play();
    if (fails) { printf("FAIL: %d Depths rule(s) broke\n", fails); return 1; }
    puts("PASS: Depths on the host under ASan and UBSan: the first shot downs the grub ahead; walls are textured, brick then stone, the floor and ceiling lit near and dark far; torches flame on the walls and light the floor warm, the grub's eyes glow, a shot flashes, walking sways the gun; a shot kicks the gun through several heights and flashes long enough to see, puffs on the wall, and a creature flinches or dies over half a second (reeling, sagging, throwing bits, then the stain) without biting, spitting or taking a shot; a plain player gets through both levels; a locked door holds without the key and opens with it; level 1's pale door leads to level 2, whose pale door is the way out; health packs heal 25 to 100 and wait at full health, shells add 10 to at most 50 and wait while you carry 50, the key is carried; a brute takes three shots, a spitter two, no shells no shot; a spitter's bolt hurts 8 and dies on walls; death tints the view red; the minimap shows you and only what you have seen, m hides it; a window wider than 1024 is drawn to its edge, one as small as 1 x 1 draws nothing outside itself; the HUD's texts never overlap at any width; 60000 steps of random play at two window sizes kept every count in range");
    return 0;
}
