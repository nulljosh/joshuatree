/* vice: Vancouver Vice, top-down, as a ring-3 program (19.10.0).
 *
 * A C port of the top-down Vancouver Vice (nulljosh/vancouvervice, apps/topdown/main.swift): the same hand-drawn
 * Vancouver, one character per 260-unit block (W water, P Stanley Park, R a bridge deck, Y a beach, B the city, C S E L
 * the landmarks), an 80-unit road on each block's north and west edge, walking, jacking and driving cars, traffic, people
 * on the sidewalks, a gun, a wanted level, cops that chase, deliveries to the landmarks, and a second hero in Victoria.
 * The Swift game draws it first person in SceneKit; here it is drawn from above, the way GTA 1 was. The 3D Godot game
 * cannot run here (no libc, no Linux, no GPU API for apps), so this is how Vancouver Vice ships on Joshua Tree.
 *
 * No floats: positions are sixteenths of a world unit, headings 64 steps in Q8, and a sine table in Q12. The clock is
 * the kernel's 100 Hz tick, as in user/paddle.c; a held key keeps moving through jt_held() on the Pi and through the
 * key repeat elsewhere. A fixed xorshift seed, so tools/checks/arm64-vice-check.py knows the city it gets.
 *
 * Money and shops (26.10.0, from the Godot game's 4.0 shops.gd): a walker who goes down drops a little cash where they
 * fell, and the hero picks it up by walking or driving over it. Gastown Guns stands a block east of the start: in its
 * door ring on foot, 1 buys 30 rounds ($50) and 2 an SMG ($300, every shot hits twice). The respray is a paint bay on
 * a street nearby: sit still in it in a car for a second and $100 buys new paint, a fixed car and no stars, unless a
 * cruiser was within 300 units to watch you go in. One respray a visit: drive out to use it again. Vancouver only.
 *
 * Day, night and rain (26.11.0, as the Godot game's sky): a day is 24000 ticks (four minutes), starting at 9:00. The
 * city darkens from 19:00 to 21:00 and lightens from 5:00 to 7:00, never below 40 percent; car headlights show at
 * night. Rain comes and goes on the hour (a fixed xorshift draw), streaks the picture and dims it a little more, and
 * cars grip less: they take longer to slow. The HUD shows the hour and the rain; the HUD and map are never dimmed.
 *
 * Traffic lights (26.12.0): every junction of the city's grid (a city block's north west corner, where its two roads
 * meet) has lights on one 14-second cycle: east-west green 6 s, amber 1 s, north-south green 6 s, amber 1 s. Traffic
 * waits at red and amber before it enters; cruisers do not. Driving into a junction on red at speed with a cruiser
 * within 400 units is a star ("vice: ran a red").
 *
 * Corner stores (26.13.0): three 24/7s, each a green door ring on the sidewalk. e in the ring on foot is a hold-up:
 * the alarm is a star, the till pays $5 every 0.2 s for 8 s ($200) while you stay in the door, and walking off early
 * keeps what you had; two stars after. A store robbed is cleaned out for the next 18 s. Busted mid hold-up, you keep
 * nothing.
 *
 * Keys: the arrows or w a s d walk, drive and steer; e gets in or out of a car; space shoots; r runs; tab swaps hero;
 * 1 and 2 buy at the gun store; p pauses; esc closes. The serial lines ("vice: ...") are what the checks read, and
 * tools/fuzz-host/vice_host.c builds this file on the host to drive the shops and a long random play under ASan.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

#define BLOCK 260
#define ROAD  80
#define COLS  16
#define ROWS  18
#define Q     16            /* positions are sixteenths of a world unit */
#define TURN  (64 << 8)     /* a whole turn in Q8 heading steps */
#define MAXC  40
#define MAXP  60
#define HOLD  20            /* ticks one key press keeps a direction going (the repeat or jt_held keeps it after) */
#define DRAW_EVERY 2        /* ticks between frames: 50 a second */
#define DAY   24000         /* ticks in a game day: four minutes */
#define RAINC  0x009FB4C8
#define NSTORE 3
#define ROB_T  800           /* ticks a till takes to empty */
#define CYCLE  1400          /* ticks in a traffic-light cycle */
#define GO     0x0034C759
#define AMBER  0x00FF9F0A
#define MAXD  16            /* cash drops on the ground at once */
#define GUN_X (8 * BLOCK + 150)   /* the gun store's door ring, world units: on the road a block east of the start */
#define GUN_Y (5 * BLOCK + 44)   /* on the start's own line: a walk east goes through the ring */
#define BAY_X (9 * BLOCK + 40)    /* the respray bay, on the street north east of it */
#define BAY_Y (4 * BLOCK + 170)
#define AMMO_PRICE 50
#define SMG_PRICE  300
#define SPRAY      100
#define BAYC   0x002F6FD0

#define WATER  0x001F5F8B
#define WAVE   0x003A7FAE
#define PARK   0x002E6B33
#define TREE   0x001E4D24
#define TREE2  0x00356F3B
#define SAND   0x00D9C79B
#define ASPH   0x003B3D40
#define DECK   0x0052565B
#define LANE   0x00E6C34A
#define WALK   0x00A9A9A6
#define GLASS  0x0022303C
#define SKIN   0x00D9A57F
#define SHIRT  0x00C0281E
#define COPC   0x00203A80
#define BUS    0x005A7FB5
#define BEAM   0x00FFD23F
#define BAND   0x00121418
#define INK    0x00F5F5F7
#define DIMINK 0x00AEAEB2
#define RED    0x00FF453A
#define BLUE   0x000A84FF
#define WHITE  0x00F2F2F2
#define BLACK  0x00101010

static const char MAP[ROWS][COLS + 1] = {
    "WWRWWWWWWWWWWWWW",
    "WPRPWWWWWWWWWWWW",
    "PPPPPWWWWCWWWWWW",
    "PPPPBBBBBBHBGWWW",
    "WPPBBBBBBBBBBBBW",
    "WYBBBBBBABBBBBBB",
    "WWYBBBBBBBBBBBBB",
    "WWWWBBBBBBBSOBBB",
    "WWWWWWBBBBBBBBBB",
    "WWWWWRWIRWWWWWEW",
    "BBYYBBBBBBBBBBBB",
    "BBBBBBBBBBBBBBBB",
    "WWWWWRWWWWWWWWWW",
    "WWWWWRWWWWWWWWWW",
    "WWWBBBBBWWWWWWWW",
    "WWWBBLBBWWWWWWWW",
    "WWWBBBBBWWWWWWWW",
    "WWWWWWWWWWWWWWWW",
};
static const char *const AVES[12] = {"", "", "", "W Hastings", "W Pender", "W Georgia", "Robson", "Smithe", "Pacific", "False Creek", "W 2nd", "W 4th"};
static const char *const STREETS[16] = {"Chilco", "Denman", "Bidwell", "Nicola", "Bute", "Thurlow", "Burrard", "Hornby",
                                        "Granville", "Seymour", "Richards", "Homer", "Cambie", "Beatty", "Quebec", "Main"};
static const char *const VICTORIA[3] = {"Belleville St", "Government St", "Douglas St"};
static const short SIN[64] = {0, 401, 799, 1189, 1567, 1931, 2276, 2598, 2896, 3166, 3406, 3612, 3784, 3920, 4017, 4076,
    4096, 4076, 4017, 3920, 3784, 3612, 3406, 3166, 2896, 2598, 2276, 1931, 1567, 1189, 799, 401, 0, -401, -799, -1189,
    -1567, -1931, -2276, -2598, -2896, -3166, -3406, -3612, -3784, -3920, -4017, -4076, -4096, -4076, -4017, -3920, -3784,
    -3612, -3406, -3166, -2896, -2598, -2276, -1931, -1567, -1189, -799, -401};
/* kinds: 0 sedan, 1 taxi, 2 bus, 3 sports: length, width, top speed (world units, units a second) */
static const short KL[4] = {40, 40, 80, 38}, KW[4] = {20, 20, 24, 18}, KTOP[4] = {420, 400, 260, 600};
static const unsigned PAINT[6] = {0x00D64541, 0x00F2C230, 0x00F08A2E, 0x0040A85A, 0x00EDEDED, 0x00E87BB0};
static const unsigned PEDC[5] = {0x00805A3C, 0x00C8372D, 0x002F6FD0, 0x00202020, 0x003E9A4C};
static const int DX[4] = {1, 0, -1, 0}, DY[4] = {0, 1, 0, -1};

struct car { int x, y, a, v; unsigned color; unsigned char cop, ai, kind, hp; };
struct ped { int x, y; unsigned char dir, tone, step, pad; };
struct drop { int x, y, cash; };   /* Q4 position, dollars */

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct car cars[MAXC] JT_DATA = {{0, 0, 0, 0, 0, 0, 0, 0, 0}};
static struct ped peds[MAXP] JT_DATA = {{0, 0, 0, 0, 0, 0}};
static int ncar JT_DATA = 0, nped JT_DATA = 0;
static int px JT_DATA = 0, py JT_DATA = 0, pa JT_DATA = 0;   /* the hero: Q4 position, Q8 heading */
static int driving JT_DATA = -1, wanted JT_DATA = 0, score JT_DATA = 0, ammo JT_DATA = 60, flash JT_DATA = 0;
static int paused JT_DATA = 0, running JT_DATA = 0, hero JT_DATA = 0, walked JT_DATA = 0, drawn JT_DATA = 0, frame_n JT_DATA = 0;
static int hx[2] JT_DATA = {0, 0}, hy[2] JT_DATA = {0, 0}, ha[2] JT_DATA = {0, 0}, hdrv[2] JT_DATA = {-1, -1}, hammo[2] JT_DATA = {60, 60};
static int tx JT_DATA = 0, ty JT_DATA = 0;                   /* the beacon, world units */
static int hold[4] JT_DATA = {0, 0, 0, 0};                    /* up, down, left, right: ticks left */
static int camx JT_DATA = 0, camy JT_DATA = 0;
static char msg[64] JT_DATA = {0};   /* the hint line; cat() stops at 46 characters, so hints stay shorter */
static int msg_t JT_DATA = 0;
static unsigned seed JT_DATA = 0x5EED1234u;
static struct drop drops[MAXD] JT_DATA = {{0, 0, 0}};
static int daytick JT_DATA = DAY * 9 / 24, raining JT_DATA = 0, dim JT_DATA = 256;   /* dim: 256 is full light, for the world only */
static const int STX[NSTORE] = { 6 * BLOCK + 150, 10 * BLOCK + 44, 4 * BLOCK + 150 }, STY[NSTORE] = { 5 * BLOCK + 44, 6 * BLOCK + 150, 10 * BLOCK + 44 };
static int rob JT_DATA = -1, rob_t JT_DATA = 0, rob_cash JT_DATA = 0, vt JT_DATA = 0, cool[NSTORE] JT_DATA = {0, 0, 0};
static int ndrop JT_DATA = 0, smg JT_DATA = 0, at_counter JT_DATA = 0, bay_t JT_DATA = 0, bay_done JT_DATA = 0;

static const char *const HERO_NAME[2] = {"Joshua", "Alexandre"};
#define SPAWN_X ((8 * BLOCK + 40) * Q)
#define SPAWN_Y ((5 * BLOCK + 40) * Q)
#define ALEX_X  ((5 * BLOCK + 40) * Q)
#define ALEX_Y  ((15 * BLOCK + 40) * Q)

static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static int cat(char *d, int l, const char *s) { while (*s && l < 46) d[l++] = *s++; d[l] = 0; return l; }
static void say_n(const char *pfx, int v) { char line[48]; int l = cat(line, 0, pfx); l += utoa10((unsigned)v, line + l); line[l++] = '\n'; line[l] = 0; say(line); }
static void set_msg(const char *s) { cat(msg, 0, s); msg_t = 300; }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int iabs(int v) { return v < 0 ? -v : v; }
static int sn(int a) { return SIN[(a >> 8) & 63]; }
static int cs(int a) { return SIN[((a >> 8) + 16) & 63]; }
static int wrap(int a) { a %= TURN; return a < 0 ? a + TURN : a; }
static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static long d2(int ax, int ay, int bx, int by) { long x = (ax - bx) / Q, y = (ay - by) / Q; return x * x + y * y; }   /* squared world units */

/* the city */
static char at(int xw, int yw) {
    if (xw < 0 || yw < 0) return 'W';
    int c = xw / BLOCK, r = yw / BLOCK;
    return c >= COLS || r >= ROWS ? 'W' : MAP[r][c];
}
static int solid(int xw, int yw) {
    char k = at(xw, yw);
    if (k == 'W') return 1;
    if (k == 'P' || k == 'R' || k == 'Y') return 0;
    return xw % BLOCK > ROAD && yw % BLOCK > ROAD;
}
static int sq(int x, int y) { return x < 0 || y < 0 ? 1 : solid(x / Q, y / Q); }   /* solid, at a Q4 point */
static void street_name(int x, int y, char *out) {
    int xw = x / Q, yw = y / Q, c = xw / BLOCK, r = yw / BLOCK, l = 0;
    char k = at(xw, yw);
    out[0] = 0;
    if (k == 'P') { cat(out, 0, "Stanley Park"); return; }
    if (k == 'R') { cat(out, 0, r >= 12 ? "Ferry Causeway" : c == 5 ? "Burrard Bridge" : "Granville Bridge"); return; }
    if (r >= 14) { l = cat(out, 0, VICTORIA[(r - 14) % 3]); cat(out, l, ", Victoria"); return; }
    int ix = xw % BLOCK, iy = yw % BLOCK;
    const char *ave = r < 12 ? AVES[r] : "", *st = c < 16 ? STREETS[c] : "";
    if (ix <= ROAD && iy <= ROAD && ave[0]) { l = cat(out, 0, st); l = cat(out, l, " & "); l = cat(out, l, ave); }
    else l = cat(out, 0, ix <= ROAD || !ave[0] ? st : ave);
    cat(out, l, ", Vancouver");
}
static void road_point(int *x, int *y) {
    for (;;) {
        int xw = 10 + (int)(rnd() % (COLS * BLOCK - 20)), yw = 10 + (int)(rnd() % (ROWS * BLOCK - 20));
        if (!solid(xw, yw)) { *x = xw * Q; *y = yw * Q; return; }
    }
}
static void sidewalk_ped(struct ped *p) {   /* a walker snapped to a road's edge, so it walks down the street, not across it */
    int x, y; road_point(&x, &y);
    int dir = (int)(rnd() % 4), edge = (rnd() & 1) ? 6 : ROAD - 6, xw = x / Q, yw = y / Q;
    if (dir & 1) xw = xw / BLOCK * BLOCK + edge; else yw = yw / BLOCK * BLOCK + edge;
    if (!solid(xw, yw)) { x = xw * Q; y = yw * Q; }
    p->x = x; p->y = y; p->dir = (unsigned char)dir; p->tone = (unsigned char)(rnd() % 5); p->step = 0;
}
static void new_target(void) {   /* a landmark (C S E L) at least 600 units away */
    for (int tries = 0; tries < 64; tries++) {
        int n = (int)(rnd() % (ROWS * COLS)), r = n / COLS, c = n % COLS;
        char k = MAP[r][c];
        if (k != 'C' && k != 'S' && k != 'E' && k != 'L') continue;
        int x = c * BLOCK + 40, y = r * BLOCK + 40;
        if (d2(x * Q, y * Q, px, py) < 600L * 600L) continue;
        tx = x; ty = y; return;
    }
}
static void remove_car(int j) {
    for (int i = j; i < ncar - 1; i++) cars[i] = cars[i + 1];
    ncar--;
    if (driving > j) driving--;
    for (int h = 0; h < 2; h++) if (hdrv[h] > j) hdrv[h]--; else if (hdrv[h] == j) hdrv[h] = -1;
}
static void set_wanted(int w) { if (w > 5) w = 5; if (w < 0) w = 0; if (w != wanted) { wanted = w; say_n("vice: wanted ", w); } }

static void start(void) {
    ncar = 0; nped = 0;
    for (int i = 0; i < 25; i++) {
        struct car *c = &cars[ncar++];
        road_point(&c->x, &c->y);
        c->a = (i % 4) * 16 << 8; c->v = 0; c->cop = 0; c->hp = 3;
        c->color = i % 5 == 1 ? PAINT[1] : PAINT[i % 6];
        c->ai = i % 3 != 0;
        c->kind = (unsigned char)(i % 7 == 0 ? 2 : i % 5 == 1 ? 1 : i % 6 == 0 ? 3 : 0);
    }
    for (int i = 0; i < MAXP; i++) sidewalk_ped(&peds[nped++]);
    px = SPAWN_X; py = SPAWN_Y; pa = 0; driving = -1;
    hx[0] = SPAWN_X; hy[0] = SPAWN_Y; hx[1] = ALEX_X; hy[1] = ALEX_Y; ha[0] = ha[1] = 0; hdrv[0] = hdrv[1] = -1;
    tx = 9 * BLOCK + 170; ty = 2 * BLOCK + 40;   /* Canada Place first */
    set_msg("Take a car with e, drive it to the beacon.");
    say("vice: gun store and respray open\n");
}

/* the rules */
static void car_move(struct car *c) {
    int nx = c->x + cs(c->a) * c->v / 25600, ny = c->y + sn(c->a) * c->v / 25600;   /* Q12 times units a second over 100 ticks, in Q4 */
    if (sq(nx, ny)) c->v = -c->v * 3 / 10; else { c->x = nx; c->y = ny; }
}
static int angle_to(int dx, int dy) {   /* the heading (Q8) nearest the direction dx, dy */
    long best = -0x7FFFFFFFL; int bi = 0;
    for (int i = 0; i < 64; i++) { long d = (long)dx * SIN[(i + 16) & 63] + (long)dy * SIN[i]; if (d > best) { best = d; bi = i; } }
    return bi << 8;
}
static void busted(void) {
    set_msg("BUSTED"); say("vice: busted\n");
    if (rob >= 0) { rob = -1; rob_cash = 0; }   /* 26.13.0: busted mid hold-up keeps nothing */
    for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) remove_car(i);
    ammo = 60; set_wanted(0); score = score > 50 ? score - 50 : 0; driving = -1; px = SPAWN_X; py = SPAWN_Y;
}
static int near_car(void) {   /* the nearest plain car within reach of the hero on foot, or -1 */
    int best = -1; long bd = 45L * 45L;
    for (int i = 0; i < ncar; i++) if (!cars[i].cop) { long d = d2(cars[i].x, cars[i].y, px, py); if (d < bd) { bd = d; best = i; } }
    return best;
}
static void toggle_car(void) {
    if (driving >= 0) {
        struct car *c = &cars[driving];
        int nx = c->x - sn(c->a) * 30 * Q / 4096, ny = c->y + cs(c->a) * 30 * Q / 4096;
        if (sq(nx, ny)) { nx = c->x; ny = c->y; }
        px = nx; py = ny; pa = c->a; c->v = 0; driving = -1;
        say("vice: out of the car\n");
        return;
    }
    int best = near_car();
    if (best < 0) return;
    driving = best; cars[best].ai = 0;
    if (wanted < 1) set_wanted(1);
    say("vice: in a car\n");
}
static void swap_hero(void) {
    hx[hero] = px; hy[hero] = py; ha[hero] = pa; hdrv[hero] = driving; hammo[hero] = ammo;
    hero ^= 1;
    px = hx[hero]; py = hy[hero]; pa = ha[hero]; ammo = hammo[hero];
    driving = hdrv[hero] >= 0 && hdrv[hero] < ncar && !cars[hdrv[hero]].cop ? hdrv[hero] : -1;
    if (driving >= 0) cars[driving].v = 0;
    char m[40]; int l = cat(m, 0, "Now playing "); cat(m, l, HERO_NAME[hero]); set_msg(m);
    say(hero ? "vice: hero Alexandre\n" : "vice: hero Joshua\n");
}
static int junction(int xw, int yw) {   /* a lit junction: a city block's north west corner square */
    if (xw < 0 || yw < 0 || xw % BLOCK >= ROAD || yw % BLOCK >= ROAD) return 0;
    char k = at(xw, yw);
    return k != 'W' && k != 'P' && k != 'R' && k != 'Y';
}
static int lamp(int ns) {   /* this axis's light now: 2 green, 1 amber, 0 red */
    int ph = daytick % CYCLE / 100;   /* 0..13 */
    if (ns) ph = (ph + 7) % 14;
    return ph < 6 ? 2 : ph == 6 ? 1 : 0;
}
static int axis_ns(int a) { int i = (a >> 8) & 63; return (i + 8) % 32 >= 16; }   /* the heading is nearer north-south than east-west */
static int light(void) {   /* 256 at day, 102 (40 percent) at night, ramps at dusk and dawn; rain takes 15 percent more */
    int m = daytick * 1440 / DAY, l;   /* minutes since midnight */
    if (m >= 7 * 60 && m < 19 * 60) l = 256;
    else if (m >= 21 * 60 || m < 5 * 60) l = 102;
    else if (m >= 19 * 60) l = 256 - (m - 19 * 60) * 154 / 120;
    else l = 102 + (m - 5 * 60) * 154 / 120;
    return raining ? l * 85 / 100 : l;
}
static void sky_tick(void) {   /* the clock, night and morning, and the rain on the hour */
    int was = daytick * 24 / DAY;
    daytick = (daytick + 1) % DAY;
    int h = daytick * 24 / DAY;
    if (h == was) return;
    if (h == 21) say("vice: night falls\n");
    if (h == 6) say("vice: morning\n");
    int r = (int)(rnd() % 6);   /* on the hour: one in six starts rain, one in three stops it */
    if (!raining && r == 0) { raining = 1; say("vice: rain starts\n"); }
    else if (raining && r < 2) { raining = 0; say("vice: rain stops\n"); }
}
static void drop_cash(int x, int y) {   /* 26.10.0: where a walker fell, $10 to $40; the oldest goes when the ground is full */
    if (ndrop == MAXD) { for (int i = 1; i < MAXD; i++) drops[i - 1] = drops[i]; ndrop--; }
    drops[ndrop].x = x; drops[ndrop].y = y; drops[ndrop].cash = 10 + (int)(rnd() % 31); ndrop++;
}
static int cop_within(long r) { for (int i = 0; i < ncar; i++) if (cars[i].cop && d2(cars[i].x, cars[i].y, px, py) < r * r) return 1; return 0; }
static void shops_tick(void) {   /* 26.10.0: pick up cash, open the counter, run the respray */
    for (int i = ndrop - 1; i >= 0; i--) if (d2(drops[i].x, drops[i].y, px, py) < 22L * 22L) {
        score += drops[i].cash; say_n("vice: picked up $", drops[i].cash);
        drops[i] = drops[--ndrop];
    }
    int in = hero == 0 && driving < 0 && d2(px, py, GUN_X * Q, GUN_Y * Q) < 24L * 24L;
    if (in && !at_counter) { set_msg("Gastown Guns: 1 ammo $50, 2 SMG $300"); say("vice: at the gun store\n"); }
    at_counter = in;
    long bd = hero == 0 ? d2(px, py, BAY_X * Q, BAY_Y * Q) : 1L << 40;
    if (bd > 70L * 70L) { bay_t = 0; bay_done = 0; return; }
    if (driving < 0 || bay_done || bd > 40L * 40L || iabs(cars[driving].v) > 40) { bay_t = 0; return; }
    if (bay_t == 0 && cop_within(300)) { bay_done = 1; set_msg("A cop saw you go in."); say("vice: respray seen\n"); return; }
    if (++bay_t < 100) return;
    bay_done = 1;
    if (score < SPRAY) { set_msg("A respray is $100."); say("vice: respray too poor\n"); return; }
    struct car *c = &cars[driving];
    int k = 0; while (k < 6 && PAINT[k] != c->color) k++;
    score -= SPRAY; c->color = PAINT[(k + 1) % 6]; c->hp = 3;
    for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) remove_car(i);   /* driving's index follows in remove_car */
    set_wanted(0); set_msg("Resprayed. -$100"); say("vice: resprayed\n");
}
static int store_at(void) {   /* the corner store whose door ring the hero stands in on foot, or -1 */
    if (hero || driving >= 0) return -1;
    for (int i = 0; i < NSTORE; i++) if (d2(px, py, STX[i] * Q, STY[i] * Q) < 24L * 24L) return i;
    return -1;
}
static void rob_end(void) {   /* 26.13.0: the till's take, two stars */
    score += rob_cash; say_n("vice: hold-up over $", rob_cash);
    char line[48]; int l = cat(line, 0, "Got $"); l += utoa10((unsigned)rob_cash, line + l); set_msg(line);
    rob = -1; if (wanted < 2) set_wanted(2);
}
static int hold_up(void) {   /* e in a store's door: 1 when it was taken as a hold-up (or a cleaned-out till) */
    int i = store_at();
    if (i < 0 || rob >= 0) return 0;
    if (vt < cool[i]) {   /* 26.13.2: a car at the curb still takes the e */
        if (near_car() >= 0) return 0;
        set_msg("Cleaned out. Come back later."); say("vice: cleaned out\n"); return 1;
    }
    rob = i; rob_t = 0; rob_cash = 0; cool[i] = vt + ROB_T + 1800;
    if (wanted < 1) set_wanted(1);
    set_msg("Hold-up! Stay in the door."); say("vice: hold-up\n");
    return 1;
}
static void rob_tick(void) {
    vt++;
    if (rob < 0) return;
    if (store_at() != rob) { rob_end(); return; }   /* walked off early: keep what you have */
    if (++rob_t % 20 == 0) rob_cash += 5;
    if (rob_t >= ROB_T) rob_end();
}
static int shop_key(int k) {   /* 1 or 2 at the counter; 1 when it was a purchase key there */
    if (!at_counter || driving >= 0 || (k != '1' && k != '2')) return 0;
    int price = k == '1' ? AMMO_PRICE : SMG_PRICE;
    if (k == '2' && smg) { set_msg("You have the SMG."); return 1; }
    if (score < price) { set_msg(k == '1' ? "Ammo is $50." : "The SMG is $300."); say("vice: too poor\n"); return 1; }
    score -= price;
    if (k == '1') { ammo = ammo + 30 > 999 ? 999 : ammo + 30; set_msg("30 rounds. -$50"); say("vice: bought ammo\n"); }
    else { smg = 1; set_msg("SMG: every shot hits twice. -$300"); say("vice: bought the smg\n"); }
    return 1;
}
static int along(int x, int y, int dx, int dy) {   /* how far down the gun's line a point is, or -1 when it is off the line */
    int vx = (x - px) / Q, vy = (y - py) / Q, t = (vx * dx + vy * dy) >> 12, lat = (vx * dy - vy * dx) >> 12;
    return t > 0 && t < 600 && iabs(lat) < 14 ? t : -1;
}
static void shoot(void) {
    if (driving >= 0 || ammo <= 0) return;
    ammo--; flash = 8;
    int dx = cs(pa), dy = sn(pa), pi = -1, pt = 1 << 30, ci = -1, ct = 1 << 30;
    for (int i = 0; i < nped; i++) { int t = along(peds[i].x, peds[i].y, dx, dy); if (t >= 0 && t < pt) { pt = t; pi = i; } }
    for (int i = 0; i < ncar; i++) { int t = along(cars[i].x, cars[i].y, dx, dy); if (t >= 0 && t < ct) { ct = t; ci = i; } }
    if (pi >= 0 && pt < ct) { drop_cash(peds[pi].x, peds[pi].y); peds[pi] = peds[--nped]; set_wanted(wanted + 1); say("vice: shot a walker\n"); }
    else if (ci >= 0) {
        int hits = smg ? 2 : 1;   /* 26.10.0: the SMG hits twice */
        cars[ci].hp = (unsigned char)(cars[ci].hp > hits ? cars[ci].hp - hits : 0);
        if (!cars[ci].hp) { if (cars[ci].cop) score += 100; remove_car(ci); set_wanted(wanted + 1); say("vice: wrecked a car\n"); }
    }
}
static void tick(void) {
    int fwd = hold[0] > 0, back = hold[1] > 0, turn = (hold[3] > 0) - (hold[2] > 0);
    if (driving >= 0) {
        struct car *c = &cars[driving];
        c->v += (fwd ? 5 : 0) - (back ? 4 : 0);
        {   int dr = c->v / (raining ? 160 : 80);   /* 26.11.0: wet roads, half the drag */
            if (!dr && c->v && !fwd && !back) dr = c->v > 0 ? 1 : -1;   /* at least a step, or a car let go below 80 (160 wet) rolled forever */
            c->v -= dr;
        }
        if (c->v > KTOP[c->kind]) c->v = KTOP[c->kind];
        if (c->v < -150) c->v = -150;
        c->a = wrap(c->a + turn * 73 * c->v / 300);
        int was_in = junction(c->x / Q, c->y / Q);
        car_move(c); px = c->x; py = c->y;
        if (!was_in && junction(c->x / Q, c->y / Q) && iabs(c->v) > 100 && !lamp(axis_ns(c->a)) && wanted < 5 && cop_within(400)) {
            set_wanted(wanted + 1); say("vice: ran a red\n");
        }
    } else {
        pa = wrap(pa + turn * 78);
        int s = (fwd ? (running ? 270 : 140) : 0) - (back ? 80 : 0);
        int nx = px + cs(pa) * s / 25600, ny = py + sn(pa) * s / 25600;
        if (!sq(nx, ny)) { px = nx; py = ny; }
        if (!walked && d2(px, py, SPAWN_X, SPAWN_Y) > 30L * 30L) { walked = 1; say("vice: walked\n"); }
    }
    for (int i = 0; i < nped; i++) {
        struct ped *p = &peds[i];
        int nx = p->x + DX[p->dir] * 5, ny = p->y + DY[p->dir] * 5;
        p->step++;
        if (sq(nx, ny)) {
            int ok[4], n = 0;
            for (int d = 0; d < 4; d++) if (!sq(p->x + DX[d] * 8 * Q, p->y + DY[d] * 8 * Q)) ok[n++] = d;
            p->dir = (unsigned char)(n ? ok[rnd() % (unsigned)n] : (p->dir + 2) & 3);
        } else { p->x = nx; p->y = ny; }
    }
    for (int i = 0; i < ncar; i++) {   /* traffic: cruise, and turn to a free way when blocked */
        struct car *c = &cars[i];
        if (!c->ai || c->cop || i == driving) continue;
        c->v = 150;
        int ax = c->x + cs(c->a) * 45 * Q / 4096, ay = c->y + sn(c->a) * 45 * Q / 4096, blocked = sq(ax, ay);
        if (!blocked && !junction(c->x / Q, c->y / Q) && junction(ax / Q, ay / Q) && lamp(axis_ns(c->a)) < 2) { c->v = 0; continue; }   /* 26.12.0: wait at red */
        for (int j = 0; j < ncar && !blocked; j++) if (j != i && d2(cars[j].x, cars[j].y, ax, ay) < 25L * 25L) blocked = 1;
        if (blocked) {
            int ok[4], n = 0;
            for (int d = 0; d < 4; d++) if (!sq(c->x + DX[d] * 45 * Q, c->y + DY[d] * 45 * Q)) ok[n++] = d;
            c->a = n ? ok[rnd() % (unsigned)n] * 16 << 8 : wrap(c->a + TURN / 2);
            c->v = 0;
        }
        car_move(c);
    }
    if (driving >= 0 && iabs(cars[driving].v) > 120)
        for (int i = nped - 1; i >= 0; i--)
            if (d2(peds[i].x, peds[i].y, px, py) < 20L * 20L) { drop_cash(peds[i].x, peds[i].y); peds[i] = peds[--nped]; set_wanted(wanted + 1); say("vice: ran down a walker\n"); }
    if (nped < 50) sidewalk_ped(&peds[nped++]);
    int cops = 0;
    for (int i = 0; i < ncar; i++) cops += cars[i].cop;
    if (cops < wanted && ncar < MAXC) {
        struct car *c = &cars[ncar];
        int tries = 0;
        do road_point(&c->x, &c->y); while (d2(c->x, c->y, px, py) < 500L * 500L && ++tries < 50);
        c->a = 0; c->v = 0; c->color = COPC; c->cop = 1; c->ai = 0; c->kind = 0; c->hp = 3; ncar++;
        say("vice: a cop is coming\n");
    }
    for (int i = 0; i < ncar; i++) {
        struct car *c = &cars[i];
        if (!c->cop) continue;
        int diff = wrap(angle_to((px - c->x) / Q, (py - c->y) / Q) - c->a + TURN / 2) - TURN / 2;
        if (diff > 78) diff = 78;
        if (diff < -78) diff = -78;
        c->a = wrap(c->a + diff);
        c->v = c->v + 3 > 330 ? 330 : c->v + 3;
        car_move(c);
        if (d2(c->x, c->y, px, py) < 30L * 30L && (driving < 0 || iabs(cars[driving].v) < 60)) { busted(); return; }
    }
    if (wanted > 0 && rnd() % 2000 == 0) {
        set_wanted(wanted - 1);
        for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) { remove_car(i); break; }
    }
    shops_tick(); sky_tick(); rob_tick();
    if (driving >= 0 && d2(px, py, tx * Q, ty * Q) < 120L * 120L) {
        score += 250; set_msg("Delivered! +$250"); say("vice: delivered\n"); new_target();
    }
    if (flash > 0) flash--;
    if (msg_t > 0 && --msg_t == 0) msg[0] = 0;
}

/* the picture */
static unsigned shade(unsigned c) {   /* the world's colour at this light; a little blue left in the dark */
    if (dim >= 256) return c;
    unsigned r = (c >> 16 & 255) * (unsigned)dim >> 8, g = (c >> 8 & 255) * (unsigned)dim >> 8, b = (c & 255) * (unsigned)(dim + 20 > 256 ? 256 : dim + 20) >> 8;
    return r << 16 | g << 8 | b;
}
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, shade(c)); }
static void dot(int x, int y, unsigned c) { if (x >= 0 && y >= 0 && x < (int)win.width && y < (int)win.height) jt_fill(&win, x, y, 1, 1, shade(c)); }
static void disc(int cx, int cy, int r, unsigned c) {
    for (int y = -r; y <= r; y++) { int w = 0; while ((w + 1) * (w + 1) + y * y <= r * r) w++; rect(cx - w, cy + y, 2 * w + 1, 1, c); }
}
static int text(const char *s, int x, int y, unsigned c, int face) { return jt_text_draw(&win, face, x, y, shade(c), s); }
static void draw_block(int bx, int by, int sx, int sy) {
    char k = bx < 0 || by < 0 || bx >= COLS || by >= ROWS ? 'W' : MAP[by][bx];
    if (k == 'W') {
        rect(sx, sy, BLOCK, BLOCK, WATER);
        for (int i = 0; i < 7; i++) rect(sx + 10 + (i * 53 + bx * 17) % 220, sy + 10 + (i * 97 + by * 31) % 236, 18, 2, WAVE);
        return;
    }
    if (k == 'P') {
        rect(sx, sy, BLOCK, BLOCK, PARK);
        for (int t = 0; t < 11; t++) {
            int x = sx + 10 + (t * 41 + bx * 13) % 220, y = sy + 10 + (t * 67 + by * 7) % 220;
            disc(x + 9, y + 9, 10, TREE); disc(x + 7, y + 7, 5, TREE2);
        }
        return;
    }
    if (k == 'Y') { rect(sx, sy, BLOCK, BLOCK, SAND); return; }
    rect(sx, sy, BLOCK, BLOCK, k == 'R' ? DECK : ASPH);
    for (int i = 0; i < BLOCK; i += 32) { rect(sx + i, sy + ROAD / 2 - 1, 16, 2, LANE); rect(sx + ROAD / 2 - 1, sy + i, 2, 16, LANE); }
    if (k == 'R') return;
    rect(sx + ROAD, sy + ROAD, BLOCK - ROAD, BLOCK - ROAD, WALK);
    if (junction(bx * BLOCK, by * BLOCK)) {   /* 26.12.0: the junction's lights on this block's corner: east-west, then north-south */
        static const unsigned LC[3] = { RED, AMBER, GO };
        rect(sx + ROAD + 2, sy + ROAD - 12, 10, 10, BLACK); rect(sx + ROAD + 4, sy + ROAD - 10, 6, 6, LC[lamp(0)]);
        rect(sx + ROAD - 12, sy + ROAD + 2, 10, 10, BLACK); rect(sx + ROAD - 10, sy + ROAD + 4, 6, 6, LC[lamp(1)]);
    }
    int lx = sx + ROAD + 10, ly = sy + ROAD + 10, lw = BLOCK - ROAD - 20;
    unsigned tone;
    const char *label = 0;
    if (k == 'C') { tone = 0x00F4F4F2; label = "Canada Place"; }
    else if (k == 'S') { tone = 0x00D9D9D9; label = "BC Place"; }
    else if (k == 'E') { tone = 0x00C7C7E6; label = "Science World"; }
    else if (k == 'L') { tone = 0x00CCBF99; label = "Legislature"; }
    else { static const unsigned TONES[5] = {0x006C7480, 0x00808892, 0x00596370, 0x00949AA3, 0x00737B70}; tone = TONES[(bx * 7 + by) % 5]; }
    rect(lx, ly, lw, lw, tone);
    if (!label) {   /* a roof: a lighter deck and its plant */
        unsigned roof = tone + 0x00101010;
        rect(lx + 18, ly + 18, lw - 36, lw - 36, roof);
        rect(lx + 30, ly + 30, 22, 16, tone - 0x00101010); rect(lx + lw - 60, ly + lw - 50, 26, 20, tone - 0x00101010);
        return;
    }
    if (k == 'E') disc(lx + lw / 2, ly + lw / 2, lw / 2 - 8, 0x00E3E3F2);
    if (k == 'S') { disc(lx + lw / 2, ly + lw / 2, lw / 2 - 6, 0x00EFEFEF); disc(lx + lw / 2, ly + lw / 2, lw / 4, 0x003E8E47); }
    if (k == 'L') disc(lx + lw / 2, ly + lw / 2, 20, 0x00669980);
    if (k == 'C') for (int i = 0; i < 5; i++) { int x = lx + 20 + i * 28; rect(x, ly + 40, 18, 50 - i % 2 * 12, WHITE); rect(x + 6, ly + 30, 6, 10, WHITE); }
    text(label, lx + (lw - jt_text_width(JT_FACE_BODY, label)) / 2, ly + lw - 26, BLACK, JT_FACE_BODY);
}
static void draw_car(const struct car *c) {
    int L = KL[c->kind], Wd = KW[c->kind], sx = c->x / Q - camx, sy = c->y / Q - camy, r = (L + Wd) / 2 + 1;
    if (sx + r < 0 || sy + r < 0 || sx - r > (int)win.width || sy - r > (int)win.height) return;
    int co = cs(c->a), si = sn(c->a), lit = (frame_n / 10) & 1;
    unsigned body = c->cop ? COPC : c->kind == 2 ? BUS : c->color;
    for (int yy = -r; yy <= r; yy++) for (int xx = -r; xx <= r; xx++) {
        int u = (xx * co + yy * si) >> 12, w = (yy * co - xx * si) >> 12;   /* along the car, across it */
        if (u < -L / 2 || u > L / 2 || w < -Wd / 2 || w > Wd / 2) continue;
        unsigned col = body;
        if (u > L / 2 - 14 && u < L / 2 - 6 && iabs(w) < Wd / 2 - 1) col = GLASS;   /* the windscreen */
        else if (c->kind != 2 && u < -L / 2 + 7 && u > -L / 2 + 2 && iabs(w) < Wd / 2 - 1) col = GLASS;
        if (c->cop && u >= -3 && u <= 1) col = (w < 0) ^ lit ? RED : BLUE;   /* the light bar */
        if (c->kind == 1 && u >= -3 && u <= 1 && iabs(w) <= 3) col = WHITE;   /* the taxi's sign */
        dot(sx + xx, sy + yy, col);
    }
}
static void draw_hud(void) {
    int W = (int)win.width, H = (int)win.height;
    char line[64]; int l;
    rect(0, 0, W, 86, BAND);
    l = cat(line, 0, HERO_NAME[hero]); l = cat(line, l, "   $"); l += utoa10((unsigned)score, line + l);
    text(line, 12, 8, INK, JT_FACE_BOLD);
    for (int i = 0; i < 5; i++) { int x = 230 + i * 18; rect(x, 12, 12, 12, i < wanted ? BEAM : 0x00303236); }
    street_name(px, py, line); text(line, 12, 32, DIMINK, JT_FACE_BODY);
    if (driving >= 0) { l = utoa10((unsigned)(iabs(cars[driving].v) / 4), line); cat(line, l, " km/h"); }
    else { l = cat(line, 0, "Ammo "); l += utoa10((unsigned)ammo, line + l); if (running) cat(line, l, "   running"); }
    {   char ck[24]; int m = daytick * 1440 / DAY, c = utoa10((unsigned)(m / 60), ck); ck[c++] = ':'; ck[c++] = (char)('0' + m % 60 / 10); ck[c++] = (char)('0' + m % 10); ck[c] = 0;
        if (raining) cat(ck, c, "  rain");
        text(ck, 340, 12, INK, JT_FACE_BODY);
    }
    text(line, 12, 56, INK, JT_FACE_BODY);
    if (msg[0]) text(msg, 160, 56, BEAM, JT_FACE_BODY);
    if (paused) text("PAUSED   p plays", W / 2 - 60, H / 2 - 8, INK, JT_FACE_BOLD);
    rect(0, H - 26, W, 26, BAND);
    {   /* 26.13.4: cut to the window, whole hints from the end; at scale 1 (800x600) the window is 560 wide and the line ran past it */
        char hb[96];
        text(jt_text_hints(JT_FACE_BODY, "wasd move   e car/rob   space shoot   r run   tab swap   1 2 buy   p pause   esc close", W - 24, hb),
             12, H - 22, DIMINK, JT_FACE_BODY);
    }
    int s = 5, mx = W - COLS * s - 10, my = 96;   /* the map */
    if (mx < 300) return;
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        char k = MAP[r][c];
        rect(mx + c * s, my + r * s, s, s, k == 'W' ? WATER : k == 'P' ? PARK : k == 'Y' ? SAND : 0x00777B82);
    }
    for (int i = 0; i < ncar; i++) if (cars[i].cop) rect(mx + cars[i].x / Q * s / BLOCK - 1, my + cars[i].y / Q * s / BLOCK - 1, 3, 3, RED);
    for (int i = 0; i < NSTORE; i++) rect(mx + STX[i] * s / BLOCK - 1, my + STY[i] * s / BLOCK - 1, 3, 3, GO);
    rect(mx + GUN_X * s / BLOCK - 1, my + GUN_Y * s / BLOCK - 1, 3, 3, WHITE); rect(mx + BAY_X * s / BLOCK - 1, my + BAY_Y * s / BLOCK - 1, 3, 3, BAYC);
    rect(mx + tx * s / BLOCK - 2, my + ty * s / BLOCK - 2, 5, 5, BEAM);
    rect(mx + px / Q * s / BLOCK - 2, my + py / Q * s / BLOCK - 2, 4, 4, WHITE);
}
static void draw(void) {
    int W = (int)win.width, H = (int)win.height;
    camx = px / Q - W / 2; camy = py / Q - (H + 60) / 2;
    dim = light();
    int bx0 = fdiv(camx, BLOCK), by0 = fdiv(camy, BLOCK), bx1 = fdiv(camx + W, BLOCK), by1 = fdiv(camy + H, BLOCK), blocks = 0;
    for (int by = by0; by <= by1; by++) for (int bx = bx0; bx <= bx1; bx++) { draw_block(bx, by, bx * BLOCK - camx, by * BLOCK - camy); blocks++; }
    {   int bx = tx - camx, by = ty - camy;   /* the beacon: a ring, or a marker on the edge pointing at it */
        if (bx > -30 && by > -30 && bx < W + 30 && by < H + 30) {
            int r = 30 + (frame_n / 5) % 8;
            rect(bx - r, by - r, 2 * r, 4, BEAM); rect(bx - r, by + r - 4, 2 * r, 4, BEAM);
            rect(bx - r, by - r, 4, 2 * r, BEAM); rect(bx + r - 4, by - r, 4, 2 * r, BEAM);
        } else {
            int ex = bx < 8 ? 8 : bx > W - 18 ? W - 18 : bx, ey = by < 94 ? 94 : by > H - 36 ? H - 36 : by;
            rect(ex, ey, 10, 10, BEAM);
        }
    }
    {   int gx = GUN_X - camx, gy = GUN_Y - camy, bx = BAY_X - camx, by = BAY_Y - camy;   /* 26.10.0: the shops */
        if (gx > -80 && gy > -60 && gx < W + 80 && gy < H + 120) {
            rect(gx - 50, gy + 40, 100, 56, 0x002A2C30); rect(gx - 46, gy + 44, 92, 18, BEAM);   /* the shopfront in its block, its sign */
            text("GUNS", gx - 18, gy + 45, BLACK, JT_FACE_BOLD);
            rect(gx - 22, gy - 22, 44, 3, WHITE); rect(gx - 22, gy + 19, 44, 3, WHITE); rect(gx - 22, gy - 22, 3, 44, WHITE); rect(gx + 19, gy - 22, 3, 44, WHITE);
        }
        if (bx > -60 && by > -60 && bx < W + 60 && by < H + 60) {
            rect(bx - 36, by - 36, 72, 72, BAYC); rect(bx - 40, by - 40, 8, 80, 0x00303236); rect(bx + 32, by - 40, 8, 80, 0x00303236);
            text("RESPRAY", bx - 30, by - 8, WHITE, JT_FACE_BOLD);
        }
        for (int i = 0; i < NSTORE; i++) {   /* 26.13.0: the 24/7s, a green front and door ring */
            int x = STX[i] - camx, y = STY[i] - camy, vert = STY[i] % BLOCK > ROAD;   /* on a west road, the front faces it from the east */
            if (x < -80 || y < -80 || x > W + 80 || y > H + 80) continue;
            if (vert) { rect(x + 40, y - 40, 56, 80, 0x002A2C30); rect(x + 44, y - 36, 48, 16, GO); text("24/7", x + 48, y - 36, BLACK, JT_FACE_BOLD); }
            else { rect(x - 40, y + 40, 80, 56, 0x002A2C30); rect(x - 36, y + 44, 72, 16, GO); text("24/7", x - 16, y + 44, BLACK, JT_FACE_BOLD); }
            unsigned ring = i == rob ? AMBER : GO;
            rect(x - 22, y - 22, 44, 3, ring); rect(x - 22, y + 19, 44, 3, ring); rect(x - 22, y - 22, 3, 44, ring); rect(x + 19, y - 22, 3, 44, ring);
        }
        for (int i = 0; i < ndrop; i++) {
            int sx = drops[i].x / Q - camx, sy = drops[i].y / Q - camy;
            if (sx < -10 || sy < -10 || sx > W + 10 || sy > H + 10) continue;
            rect(sx - 5, sy - 4, 11, 9, 0x003E9A4C); text("$", sx - 3, sy - 7, WHITE, JT_FACE_BOLD);
        }
    }
    for (int i = 0; i < nped; i++) {
        int sx = peds[i].x / Q - camx, sy = peds[i].y / Q - camy;
        if (sx < -8 || sy < -8 || sx > W + 8 || sy > H + 8) continue;
        int swing = (peds[i].step / 12) & 1;
        rect(sx - 3, sy - 3, 7, 7, PEDC[peds[i].tone]); rect(sx - 1, sy - 1, 3, 3, SKIN);
        rect(sx - 3 + swing * 5, sy + 4, 2, 2, BLACK);
    }
    for (int i = 0; i < ncar; i++) draw_car(&cars[i]);
    if (dim < 200) for (int i = 0; i < ncar; i++) {   /* 26.11.0: headlights, drawn at full light */
        int sx = cars[i].x / Q - camx, sy = cars[i].y / Q - camy, f = KL[cars[i].kind] / 2 + 6, co = cs(cars[i].a), si = sn(cars[i].a);
        if (sx < -40 || sy < -40 || sx > W + 40 || sy > H + 40) continue;
        int save = dim; dim = 256;
        for (int t = f; t < f + 18; t += 3) dot(sx + (co * t >> 12), sy + (si * t >> 12), BEAM);
        dim = save;
    }
    if (driving < 0) {   /* the hero: a red jacket, a head, the gun pointing the way they face */
        int sx = px / Q - camx, sy = py / Q - camy, co = cs(pa), si = sn(pa);
        disc(sx, sy, 7, SHIRT); disc(sx, sy, 3, SKIN);
        for (int t = 5; t < 13; t++) { dot(sx + (co * t >> 12), sy + (si * t >> 12), BLACK); dot(sx + (co * t >> 12) + 1, sy + (si * t >> 12), BLACK); }
        if (flash > 0) disc(sx + (co * 16 >> 12), sy + (si * 16 >> 12), 4, BEAM);
    }
    if (raining) {   /* streaks where this frame puts them: a fixed pattern that falls with frame_n */
        int save = dim; dim = 256;
        for (int i = 0; i < 160; i++) {
            unsigned h = (unsigned)i * 2654435761u;
            int x = (int)(h % (unsigned)(W > 0 ? W : 1)), y = (int)((h >> 12) % (unsigned)(H > 0 ? H : 1) + (unsigned)frame_n * 9) % (H > 0 ? H : 1);
            rect(x, y, 1, 7, RAINC);
        }
        dim = save;
    }
    dim = 256;   /* the HUD and the map at full light */
    draw_hud();
    if (!drawn) { drawn = 1; say_n("vice: city drawn, blocks ", blocks); }
}

static void key(int k) {   /* a key press (not Esc or the crash key) */
    if (paused && k != 'p') return;   /* 26.13.2: paused, the city takes no shots, cars or buys */
    if (shop_key(k)) return;
    if (k == JT_KEY_UP || k == 'w') hold[0] = HOLD;
    else if (k == JT_KEY_DOWN || k == 's') hold[1] = HOLD;
    else if (k == JT_KEY_LEFT || k == 'a') hold[2] = HOLD;
    else if (k == JT_KEY_RIGHT || k == 'd') hold[3] = HOLD;
    else if (k == 'e') { if (!hold_up()) toggle_car(); }
    else if (k == ' ') shoot();
    else if (k == 'r') running = !running;
    else if (k == '\t') swap_hero();
    else if (k == 'p') { paused = !paused; say(paused ? "vice: paused\n" : "vice: playing\n"); }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("vice: no window\n"); jt_exit(1); }
    {   char line[48]; int l = cat(line, 0, "vice: ring-3 window ");
        l += utoa10(win.width, line + l); line[l++] = 'x'; l += utoa10(win.height, line + l); line[l++] = '\n'; line[l] = 0;
        say(line);
    }
    start();
    draw();
    unsigned flags = JT_POLL_PRESENT, last = now(), last_draw = last;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a;
                if (k == '`') { say("vice: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                key(k);
                draw(); flags = JT_POLL_PRESENT;
            }
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 5) n = 5;   /* a long stall does not fast-forward the city */
            int h = jt_held();
            if (h & JT_HELD_UP) hold[0] = 2;
            if (h & JT_HELD_DOWN) hold[1] = 2;
            if (h & JT_HELD_LEFT) hold[2] = 2;
            if (h & JT_HELD_RIGHT) hold[3] = 2;
            while (n--) {
                if (!paused) tick();
                for (int d = 0; d < 4; d++) if (hold[d] > 0) hold[d]--;
            }
            last = t;
            if (t - last_draw >= DRAW_EVERY) { frame_n++; draw(); last_draw = t; flags = JT_POLL_PRESENT; }
        } else jt_sched_yield();
    }
    say("vice: closed\n");
    jt_exit(0);
}
