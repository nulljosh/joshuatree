/* vice: Vancouver Vice in 3D, as a ring-3 program (top down in 19.10.0, third person since 27's run-up).
 *
 * The Godot game (nulljosh/vancouvervice) cannot run here: no libc, no Linux, no GPU for apps. So this is its city, its
 * people and cars and eight of its story missions on a 3D engine of our own: user/vice3d.h draws, user/vice_city.h builds
 * the streets, user/vice_art.bin holds the game's own models thinned down (tools/gen/gen-vice-art.py), user/vice_story.h
 * the missions, the GPS and the hand that can play them, user/vice_view.h the camera, the scene and the HUD.
 *
 * The map is a letter a block (260 units a side, 9.1 to a metre): W water, P Stanley Park, R a bridge, Y a beach, B the city,
 * the other letters landmarks. A block has a road on its north and west: parking, two lanes, parking, and a sidewalk round
 * the lot. Rules run on whole numbers at the kernel's 100 Hz: positions are sixteenths of a unit, headings 64 steps in Q8.
 * A fixed xorshift seed, so the checks know the city they get.
 *
 * Traffic keeps right, stops at red, behind each other and for people; walkers keep to the sidewalks and crossings. Cars
 * knock each other about and wreck. Stars bring cruisers; out of their sight the stars go. Shots and crashes cost health.
 * Money and shops (26.10.0): a walker who goes down drops cash. In Gastown Guns' door ring 1 buys 30 rounds ($50) and 2 an SMG
 * ($300, every shot hits twice). Sit a second in the respray bay and $100 buys new paint, a fixed car and no stars, unless a
 * cruiser within 300 units saw you go in. Day, night and rain (26.11.0): a day is four minutes; rain halves the grip.
 * Traffic lights (26.12.0): a 14-second cycle; through a red at speed by a cruiser is a star. Corner stores (26.13.0): e in a
 * 24/7's ring is a hold-up, $200 over 8 seconds while you stay, two stars after.
 *
 * Keys: the arrows or w a s d; e gets in or out of a car; space shoots, or the handbrake; r runs; tab swaps hero; 1 and 2 buy; m the
 * big map; p pauses; esc closes. The serial lines ("vice: ...") are what the checks read; tools/fuzz-host/vice_host.c builds
 * this file on the host, holds the shops to their rules and plays the story to its end. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

#define BLOCK 260
#define ROAD  80
#define A1    84            /* the asphalt runs from 2 to 84 of a block, parking at each side; the sidewalk to the lot at 100, and 246 to 262 */
#define LOT0  100
#define LOT1  246
#define COLS  16
#define ROWS  18
#define Q     16            /* positions are sixteenths of a world unit */
#define TURN  (64 << 8)     /* a whole turn in Q8 heading steps */
#define MAXC  44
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
#define GUN_Y (5 * BLOCK + 92)   /* on the start's own sidewalk: a walk east goes through the ring */
#define BAY_X (9 * BLOCK + 72)    /* the respray bay, on the street north east of it */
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
#define GLASS_  0x0022303C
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
    "WWWWWRBBBBBBBBBB",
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
static const short KL[4] = {40, 40, 80, 38}, KW[4] = {17, 17, 24, 17}, KTOP[4] = {320, 310, 210, 400};
static const unsigned PAINT[6] = {0x00D64541, 0x00F2C230, 0x00F08A2E, 0x0040A85A, 0x00EDEDED, 0x00E87BB0};
static const unsigned PEDC[5] = {0x00805A3C, 0x00C8372D, 0x002F6FD0, 0x00202020, 0x003E9A4C};
static const int DX[4] = {1, 0, -1, 0}, DY[4] = {0, 1, 0, -1};

struct car { int x, y, a, v; unsigned color; unsigned char cop, ai, kind, hp, dir, nx, in, dent; short jam, hit; };   /* dir: the way it means to go (0 east, 1 south, 2 west, 3 north), nx the next */
struct ped { int x, y; unsigned char dir, tone; short wait; int step; };
struct drop { int x, y, cash; };   /* Q4 position, dollars */

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct car cars[MAXC] JT_DATA = {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}};
static struct ped peds[MAXP] JT_DATA = {{0, 0, 0, 0, 0, 0}};
static int ncar JT_DATA = 0, nped JT_DATA = 0;
static int px JT_DATA = 0, py JT_DATA = 0, pa JT_DATA = 0;   /* the hero: Q4 position, Q8 heading */
static int driving JT_DATA = -1, wanted JT_DATA = 0, score JT_DATA = 0, ammo JT_DATA = 60, flash JT_DATA = 0;
static int paused JT_DATA = 0, running JT_DATA = 0, hero JT_DATA = 0, walked JT_DATA = 0, drawn JT_DATA = 0, frame_n JT_DATA = 0;
static int hx[2] JT_DATA = {0, 0}, hy[2] JT_DATA = {0, 0}, ha[2] JT_DATA = {0, 0}, hdrv[2] JT_DATA = {-1, -1}, hammo[2] JT_DATA = {60, 60};
static int tx JT_DATA = 0, ty JT_DATA = 0;                   /* the beacon, world units */
static int hold[4] JT_DATA = {0, 0, 0, 0};                    /* up, down, left, right: ticks left */
static int camx JT_DATA = 0, camy JT_DATA = 0;
static char msg[64] JT_DATA = {0};   /* the hint line; cat() stops at 62 characters */
static int msg_t JT_DATA = 0;
static unsigned seed JT_DATA = 0x5EED1234u;
static struct drop drops[MAXD] JT_DATA = {{0, 0, 0}};
static int daytick JT_DATA = DAY * 9 / 24, raining JT_DATA = 0, dim JT_DATA = 256;   /* dim: 256 is full light, for the world only */
static const int STX[NSTORE] = { 6 * BLOCK + 150, 10 * BLOCK + 92, 4 * BLOCK + 150 }, STY[NSTORE] = { 5 * BLOCK + 92, 6 * BLOCK + 150, 10 * BLOCK + 92 };
static int rob JT_DATA = -1, rob_t JT_DATA = 0, rob_cash JT_DATA = 0, vt JT_DATA = 0, cool[NSTORE] JT_DATA = {0, 0, 0};
static int ndrop JT_DATA = 0, smg JT_DATA = 0, at_counter JT_DATA = 0, bay_t JT_DATA = 0, bay_done JT_DATA = 0;

static int hp JT_DATA = 100, hurt_t JT_DATA = 0, bust_t JT_DATA = 0, tcar JT_DATA = -1, panic JT_DATA = 0, gait JT_DATA = 0, aim_t JT_DATA = 0, shake JT_DATA = 0, title JT_DATA = 0, evade JT_DATA = 0, idle_t JT_DATA = 0, scare_x JT_DATA = 0, scare_y JT_DATA = 0;
static const char *const HERO_NAME[2] = {"Joshua", "Ben"};
#define SPAWN_X ((8 * BLOCK + 92) * Q)
#define SPAWN_Y ((5 * BLOCK + 92) * Q)
#define ALEX_X  ((9 * BLOCK + 132) * Q)   /* Ben lives in Yaletown */
#define ALEX_Y  ((7 * BLOCK + 92) * Q)

#include "vice3d.h"
#ifdef __clang__
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)   /* the drawing above is built for speed; the rules, the story and the HUD small (30.17.0) */
#endif
#include "vice_city.h"
static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static int cat(char *d, int l, const char *s) { while (*s && l < 62) d[l++] = *s++; d[l] = 0; return l; }
static void say_n(const char *pfx, int v) { char line[80]; int l = cat(line, 0, pfx); l += utoa10((unsigned)v, line + l); line[l++] = '\n'; line[l] = 0; say(line); }
static void set_msg(const char *s) { cat(msg, 0, s); msg_t = 300; }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int iabs(int v) { return v < 0 ? -v : v; }
static int sn(int a) { int s = SIN[(a >> 8) & 63], t = SIN[((a >> 8) + 1) & 63]; return s + (t - s) * (a & 255) / 256; }
static int cs(int a) { return sn(a + (16 << 8)); }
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
    if (k == 'P' || k == 'Y') return 0;
    if (k == 'R') return xw % BLOCK > 84;   /* a bridge is its road */
    return xw % BLOCK > LOT0 - 4 && yw % BLOCK > LOT0 - 4 && xw % BLOCK < LOT1 + 4 && yw % BLOCK < LOT1 + 4;
}
static int sq(int x, int y) { return x < 0 || y < 0 ? 1 : solid(x / Q, y / Q); }   /* solid, at a Q4 point */
static void street_name(int x, int y, char *out) {
    int xw = x / Q, yw = y / Q, c = xw / BLOCK, r = yw / BLOCK, l = 0;
    char k = at(xw, yw);
    out[0] = 0;
    if (k == 'P') { cat(out, 0, "Stanley Park"); return; }
    if (k == 'Y') { cat(out, 0, r < 8 ? "English Bay" : "Kits Beach"); return; }
    if (k == 'R') { cat(out, 0, r >= 12 ? "Ferry Causeway" : c == 5 ? "Burrard Bridge" : "Granville Bridge"); return; }
    if (r >= 14) { cat(out, 0, VICTORIA[(r - 14) % 3]); return; }
    int ix = xw % BLOCK, iy = yw % BLOCK;
    const char *ave = r < 12 ? AVES[r] : "", *st = c < 16 ? STREETS[c] : "";
    if (ix <= ROAD && iy <= ROAD && ave[0]) { l = cat(out, 0, st); l = cat(out, l, " & "); l = cat(out, l, ave); }
    else l = cat(out, 0, ix <= ROAD || !ave[0] ? st : ave);
    (void)l;
}
static int paved(int c, int r) { if (c < 0 || r < 0 || c >= COLS || r >= ROWS) return 0; char k = MAP[r][c]; return k != 'W' && k != 'P' && k != 'Y'; }   /* a block with a road */
static int road_ok(int c, int r, int d) {   /* from the junction at a block's corner, is there road to drive that way */
    if (d == 0) return paved(c, r) && MAP[r][c] != 'R' && paved(c + 1, r);
    if (d == 1) return paved(c, r) && paved(c, r + 1);
    if (d == 2) return paved(c - 1, r) && MAP[r][c - 1] != 'R';
    return paved(c, r - 1);
}
static int lane(int d) { return d == 0 || d == 3 ? 55 : 31; }   /* keep right: where the lane is across its road */
static int near_any(int x, int y, long r) { for (int i = 0; i < ncar; i++) if (d2(cars[i].x, cars[i].y, x * Q, y * Q) < r * r) return 1; return 0; }
static void place_car(struct car *c, int lo, int hi) {   /* onto a lane, or to the kerb when nobody drives it, lo to hi units from the hero */
    for (int tries = 0; tries < 60; tries++) {
        int b = (int)(rnd() % COLS), r = (int)(rnd() % ROWS), d = (int)(rnd() % 4), t = 112 + (int)(rnd() % 120), o = c->ai || c->cop ? lane(d) : d == 0 || d == 3 ? 74 : 12;
        if (!paved(b, r) || (MAP[r][b] == 'R' && (!(d & 1) || !(c->ai || c->cop)))) continue;
        int x = b * BLOCK + (d & 1 ? o : t), y = r * BLOCK + (d & 1 ? t : o); long D = d2(x * Q, y * Q, px, py);
        if (tries < 50 && (D < (long)lo * lo || D > (long)hi * hi)) continue;
        c->x = -99999; if (near_any(x, y, 60) || d2(x * Q, y * Q, BAY_X * Q, BAY_Y * Q) < 100L * 100L) continue;
        c->x = x * Q; c->y = y * Q; c->dir = c->nx = (unsigned char)d; c->a = d * 16 << 8; c->v = 0; c->jam = 0; c->in = 0; return;
    }
    c->x = (9 * BLOCK + 180) * Q; c->y = (7 * BLOCK + lane(0)) * Q; c->dir = c->nx = 0; c->a = 0; c->v = 0;
}
static void sidewalk_ped(struct ped *p) {   /* a walker on a sidewalk near the hero, walking along it */
    int hcx = px / Q / BLOCK, hcy = py / Q / BLOCK;
    for (int tries = 0; tries < 40; tries++) {
        int b = hcx - 2 + (int)(rnd() % 5), r = hcy - 2 + (int)(rnd() % 5), dir = (int)(rnd() % 4), e = (rnd() & 1) ? 92 : 254, t = 88 + (int)(rnd() % 170);
        if (!paved(b, r) || MAP[r][b] == 'R') continue;
        int x = b * BLOCK + (dir & 1 ? e : t), y = r * BLOCK + (dir & 1 ? t : e); if (tries < 30 && frame_n && d2(x * Q, y * Q, px, py) < 350L * 350L) continue;
        p->x = x * Q; p->y = y * Q; p->dir = (unsigned char)dir; p->tone = (unsigned char)(rnd() % 6); p->step = (int)(rnd() % 600); p->wait = 0; return;
    }
    p->x = (8 * BLOCK + 200) * Q; p->y = (5 * BLOCK + 92) * Q; p->dir = 0; p->tone = 0; p->step = 0; p->wait = 0;
}
static void remove_car(int j) {
    for (int i = j; i < ncar - 1; i++) cars[i] = cars[i + 1];
    ncar--;
    if (driving > j) driving--; else if (driving == j) driving = -1;
    if (tcar > j) tcar--; else if (tcar == j) tcar = -1;
    for (int h = 0; h < 2; h++) if (hdrv[h] > j) hdrv[h]--; else if (hdrv[h] == j) hdrv[h] = -1;
}
static void set_wanted(int w) { if (w > 5) w = 5; if (w < 0) w = 0; if (w != wanted) { wanted = w; say_n("vice: wanted ", w); } }

static void story_start(void), story_begin(void), key(int k); static int in_mission(void);
static void start(void) {
    ncar = 0; nped = 0; tcar = -1; hp = 100; bust_t = panic = aim_t = shake = 0; frame_n = 0;
    px = SPAWN_X; py = SPAWN_Y; pa = 0; driving = -1;
    hx[0] = SPAWN_X; hy[0] = SPAWN_Y; hx[1] = ALEX_X; hy[1] = ALEX_Y; ha[0] = ha[1] = 0; hdrv[0] = hdrv[1] = -1;
    for (int i = 0; i < 36; i++) {
        struct car *c = &cars[ncar]; c->cop = 0; c->hp = 3; c->dent = 0; c->hit = 0; c->color = PAINT[i % 6]; c->ai = i % 3 != 0;
        c->kind = (unsigned char)(c->ai && i % 10 == 1 ? 2 : i % 5 == 2 ? 1 : i % 7 == 3 ? 3 : 0); place_car(c, i == 0 ? 60 : 120, i == 0 ? 300 : 1700); ncar++;
    }
    cars[0].x = (8 * BLOCK + 160) * Q; cars[0].y = (5 * BLOCK + 74) * Q; cars[0].a = 0; cars[0].kind = 0; cars[0].color = PAINT[3];   /* one at the kerb to start with */
    for (int i = 0; i < 50; i++) sidewalk_ped(&peds[nped++]);
    say("vice: gun store and respray open\n");
    story_start();
}

/* the rules */
static int angle_to(int dx, int dy) { return wrap((int)fat((float)dy, (float)dx)); }   /* the heading of a direction */
static int turn_to(int a, int b) { return wrap(b - a + TURN / 2) - TURN / 2; }   /* the short way round from a to b */
static int los(int ax, int ay, int bx, int by) {   /* nothing solid between two places */
    int dx = bx - ax, dy = by - ay, n = (iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy)) / (12 * Q) + 1; if (n > 200) return 0;
    for (int i = 1; i < n; i++) if (sq(ax + dx * i / n, ay + dy * i / n)) return 0;
    return 1;
}
/* things that last a moment: smoke, fire, sparks, money lifting off, the dead and the wrecked */
#define MAXFX 96
static struct fx { float x, y, z, vx, vy, vz, r; short life, max; unsigned char kind; } fx[MAXFX] JT_DATA = {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}; static int fx_at JT_DATA = 0;   /* kind 0 smoke, 1 fire, 2 spark, 3 steam */
static struct body { int x, y, a, t, tone; } bodies[8] JT_DATA = {{0, 0, 0, 0, 0}}; static int body_at JT_DATA = 0;
static struct hulk { int x, y, a, t, kind; } hulks[6] JT_DATA = {{0, 0, 0, 0, 0}}; static int hulk_at JT_DATA = 0;
static unsigned fxs JT_DATA = 77; static float frnd(void) { fxs = fxs * 1103515245u + 12345u; return (float)(fxs >> 16 & 1023) * (1.f / 512) - 1; }   /* its own dice: the looks never change the game */
static void puff(int kind, float x, float y, float z, float v, float rad, int life) {
    struct fx *f = &fx[fx_at]; fx_at = (fx_at + 1) % MAXFX; f->x = x; f->y = y; f->z = z; f->vx = frnd() * v; f->vy = (kind == 2 ? .5f : .25f) * v * (frnd() + 1.4f); f->vz = frnd() * v; f->r = rad; f->life = f->max = (short)life; f->kind = (unsigned char)kind;
}
static void boom(int x, int y, int a, int kind) {
    float X = (float)x / Q, Z = (float)y / Q; for (int i = 0; i < 16; i++) puff(1, X, 7, Z, .55f, 13, 40 + i * 2); for (int i = 0; i < 14; i++) puff(0, X, 10, Z, .25f, 16, 160 + i * 14); for (int i = 0; i < 18; i++) puff(2, X, 8, Z, 1.6f, 1.6f, 50 + i);
    struct hulk *h = &hulks[hulk_at]; hulk_at = (hulk_at + 1) % 6; h->x = x; h->y = y; h->a = a; h->kind = kind; h->t = 1500; if (d2(x, y, px, py) < 300L * 300L) shake = 60;
}
static void fall(int x, int y, int a, int tone) { struct body *b = &bodies[body_at]; body_at = (body_at + 1) % 8; b->x = x; b->y = y; b->a = a; b->tone = tone; b->t = 900; }
static void fx_tick(void) {
    for (int i = 0; i < MAXFX; i++) if (fx[i].life > 0) { struct fx *f = &fx[i]; f->life--; f->x += f->vx; f->y += f->vy; f->z += f->vz; if (f->kind == 2) { f->vy -= .04f; if (f->y < .5f) { f->y = .5f; f->vy *= -.4f; } } else { f->vx *= .97f; f->vz *= .97f; } }
    for (int i = 0; i < 8; i++) if (bodies[i].t > 0) bodies[i].t--;
    for (int i = 0; i < 6; i++) if (hulks[i].t > 0 && hulks[i].t-- % 14 == 0 && hulks[i].t > 700) puff(0, (float)hulks[i].x / Q, 11, (float)hulks[i].y / Q, .12f, 9, 120);
    if (shake) shake--;
    if (hurt_t) hurt_t--;
}
static void wreck(int i) {   /* a car blown up, whoever did it */
    int x = cars[i].x, y = cars[i].y, a = cars[i].a, k = cars[i].kind, mine = i == driving; if (cars[i].cop) score += 100;
    remove_car(i); boom(x, y, a, k); say("vice: wrecked a car\n");
    if (mine) { hp -= 45; px = x; py = y; pa = a; for (int t = 0; t < 8; t++) { int nx = x + DX[t & 3] * (26 + t * 6) * Q, ny = y + DY[t & 3] * (26 + t * 6) * Q; if (!sq(nx, ny)) { px = nx; py = ny; break; } } }
}
static void car_move(struct car *c) {   /* a step the way it points; a wall stops it, and turns it along the wall */
    int nx = c->x + cs(c->a) * c->v / 25600, ny = c->y + sn(c->a) * c->v / 25600, nose = c->v < 0 ? -15 * Q : 15 * Q, fx_ = nx + cs(c->a) * nose / 4096, fy = ny + sn(c->a) * nose / 4096;   /* Q12 times units a second over 100 ticks, in Q4 */
    if (!sq(nx, ny) && !sq(fx_, fy)) { c->x = nx; c->y = ny; return; }
    int hitv = iabs(c->v);
    if (!sq(nx, c->y) && !sq(fx_, c->y + sn(c->a) * nose / 8192)) c->x = nx; else if (!sq(c->x, ny) && !sq(c->x + cs(c->a) * nose / 8192, fy)) c->y = ny;
    if (hitv > 60) { int want = (c->a + (8 << 8)) / (16 << 8) * (16 << 8), t = turn_to(c->a, want); c->a = wrap(c->a + t / 8); }
    if (c->hit == 0 && hitv > 110) { c->hit = 40; c->dent = (unsigned char)(c->dent + hitv / 12 > 250 ? 250 : c->dent + hitv / 12); for (int i = 0; i < 5; i++) puff(2, (float)fx_ / Q, 6, (float)fy / Q, .7f, 1.2f, 30); if (driving >= 0 && c == &cars[driving]) { shake = hitv / 8; if (hitv > 220) hp -= (hitv - 200) / 12; } c->v = -c->v / 5; }
    else c->v = c->v * 24 / 25;
}
static void bump(int i) {   /* a moving car against the others: two round ends each, pushed apart */
    struct car *c = &cars[i];
    for (int j = 0; j < ncar; j++) {
        if (j == i) continue;
        struct car *o = &cars[j]; if (iabs(o->x - c->x) > 46 * Q || iabs(o->y - c->y) > 46 * Q) continue;
        for (int k = 0; k < 4; k++) {
            int e = k & 1 ? 11 : -11, f = k & 2 ? 11 : -11, ax = c->x + cs(c->a) * e * Q / 4096, ay = c->y + sn(c->a) * e * Q / 4096, bx = o->x + cs(o->a) * f * Q / 4096, by = o->y + sn(o->a) * f * Q / 4096;
            float dx = (float)(bx - ax) / Q, dy = (float)(by - ay) / Q, d = fsq(dx * dx + dy * dy), r_ = 18; if (d >= r_) continue; if (d < .1f) { dx = 1; dy = 0; d = 1; }
            float push = (r_ - d) * .5f * Q / d; int mx = (int)(dx * push), my = (int)(dy * push);
            if (!sq(o->x + mx, o->y + my)) { o->x += mx; o->y += my; } if (!sq(c->x - mx, c->y - my)) { c->x -= mx; c->y -= my; }
            int rv = (int)(((float)(cs(c->a) * c->v - cs(o->a) * o->v) * dx + (float)(sn(c->a) * c->v - sn(o->a) * o->v) * dy) / d / 4096);   /* how fast they close */
            if (rv > 60 && !c->hit) {
                c->hit = o->hit = 30; int mine = i == driving || j == driving, hurt = rv / (mine ? 6 : 14); if (mine) { o->dent = (unsigned char)(o->dent + (j == driving ? hurt / 3 : hurt) > 250 ? 250 : o->dent + (j == driving ? hurt / 3 : hurt)); c->dent = (unsigned char)(c->dent + (i == driving ? hurt / 3 : hurt) > 250 ? 250 : c->dent + (i == driving ? hurt / 3 : hurt)); shake = rv / 8; }
                for (int n = 0; n < 6; n++) puff(2, (float)(ax + bx) / (2 * Q), 6, (float)(ay + by) / (2 * Q), .8f, 1.2f, 30);
                o->v = o->v * 3 / 5 + (o->ai || o->cop || j == driving ? 0 : 0); c->v = c->v * 3 / 5; o->a = wrap(o->a + (k & 2 ? 1 : -1) * (int)(dx * (float)sn(c->a) - dy * (float)cs(c->a)) * rv / 40000);
            }
            if (iabs(c->v) > 40) c->v = c->v * 15 / 16;
            break;
        }
    }
}
static void story_fail(const char *why);
static void home(void) { driving = -1; px = hero ? ALEX_X : SPAWN_X; py = hero ? ALEX_Y : SPAWN_Y; pa = 0; hp = 100; hurt_t = bust_t = 0; }
static void busted(void) {
    say("vice: busted\n");
    if (rob >= 0) { rob = -1; rob_cash = 0; }   /* 26.13.0: busted mid hold-up keeps nothing */
    for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) remove_car(i);
    ammo = 60; set_wanted(0); score = score > 50 ? score - 50 : 0; home(); story_fail("BUSTED");
}
static void wasted(void) {
    say("vice: wasted\n"); rob = -1; rob_cash = 0; for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) remove_car(i);
    set_wanted(0); score = score > 100 ? score - 100 : 0; if (ammo < 30) ammo = 30; home(); story_fail("WASTED");
}
static int near_car(void) {   /* the nearest plain car within reach of the hero on foot, or -1 */
    int best = -1; long bd = 42L * 42L;
    for (int i = 0; i < ncar; i++) if (!cars[i].cop) { long d = d2(cars[i].x, cars[i].y, px, py); if (d < bd) { bd = d; best = i; } }
    return best;
}
static void toggle_car(void) {
    if (driving >= 0) {
        struct car *c = &cars[driving];
        if (iabs(c->v) > 90) { set_msg("Slow down first."); return; }
        int nx = c->x + sn(c->a) * 19 * Q / 4096, ny = c->y - cs(c->a) * 19 * Q / 4096;   /* the driver's door, on the left */
        if (sq(nx, ny)) { nx = c->x - sn(c->a) * 19 * Q / 4096; ny = c->y + cs(c->a) * 19 * Q / 4096; }
        if (sq(nx, ny)) { nx = c->x; ny = c->y; }
        px = nx; py = ny; pa = c->a; c->v = 0; driving = -1;
        say("vice: out of the car\n");
        return;
    }
    int best = near_car();
    if (best < 0) return;
    driving = best; int taken = cars[best].ai; cars[best].ai = 0; cars[best].v = 0;
    if (taken && wanted < 1) set_wanted(1);   /* someone was in it */
    say("vice: in a car\n");
}
static void swap_hero(void) {
    hx[hero] = px; hy[hero] = py; ha[hero] = pa; hdrv[hero] = driving; hammo[hero] = ammo;
    hero ^= 1;
    px = hx[hero]; py = hy[hero]; pa = ha[hero]; ammo = hammo[hero];
    driving = hdrv[hero] >= 0 && hdrv[hero] < ncar && !cars[hdrv[hero]].cop ? hdrv[hero] : -1;
    if (driving >= 0) cars[driving].v = 0;
    char m[40]; int l = cat(m, 0, "Now playing "); cat(m, l, HERO_NAME[hero]); set_msg(m);
    say(hero ? "vice: hero Ben\n" : "vice: hero Joshua\n");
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
#include "vice_story.h"
static int along(int x, int y, int dx, int dy) {   /* how far down the gun's line a point is, or -1 when it is off the line */
    int vx = (x - px) / Q, vy = (y - py) / Q, t = (vx * dx + vy * dy) >> 12, lat = (vx * dy - vy * dx) >> 12;
    return t > 0 && t < 600 && iabs(lat) < 14 ? t : -1;
}
static void frighten(void) { panic = 500; scare_x = px; scare_y = py; }
static void shoot(void) {
    if (driving >= 0 || ammo <= 0) return;
    {   int b = -1; long bd = 420L * 420L;   /* the nearest guard within a third of a turn and in sight takes the aim */
        for (int i = 0; i < nfoe; i++) { long d = d2(foes[i].x, foes[i].y, px, py); int off = turn_to(pa, angle_to(foes[i].x - px, foes[i].y - py)); if (d < bd && iabs(off) < 12 << 8 && los(px, py, foes[i].x, foes[i].y)) { bd = d; b = i; } }
        if (b >= 0) pa = angle_to(foes[b].x - px, foes[b].y - py);
    }
    ammo--; flash = 8; aim_t = 90; frighten();
    int dx = cs(pa), dy = sn(pa), pi = -1, pt = 1 << 30, ci = -1, ct = 1 << 30, fi = -1, ft = 1 << 30;
    for (int i = 0; i < nped; i++) { int t = along(peds[i].x, peds[i].y, dx, dy); if (t >= 0 && t < pt) { pt = t; pi = i; } }
    for (int i = 0; i < ncar; i++) { int t = along(cars[i].x, cars[i].y, dx, dy); if (t >= 0 && t < ct) { ct = t; ci = i; } }
    for (int i = 0; i < nfoe; i++) { int t = along(foes[i].x, foes[i].y, dx, dy); if (t >= 0 && t < ft) { ft = t; fi = i; } }
    if (fi >= 0 && ft < ct + 13 && ft < pt) { puff(2, (float)foes[fi].x / Q, 12, (float)foes[fi].y / Q, .4f, 1, 20); foes[fi].hp -= smg ? 2 : 1; if (foes[fi].hp <= 0) foe_down(fi); return; }
    if (pi >= 0 && pt < ct) { drop_cash(peds[pi].x, peds[pi].y); fall(peds[pi].x, peds[pi].y, pa, peds[pi].tone); peds[pi] = peds[--nped]; set_wanted(wanted + 1); say("vice: shot a walker\n"); }
    else if (ci >= 0) {
        int hits = smg ? 2 : 1;   /* 26.10.0: the SMG hits twice */
        puff(2, (float)cars[ci].x / Q, 8, (float)cars[ci].y / Q, .6f, 1, 24);
        cars[ci].hp = (unsigned char)(cars[ci].hp > hits ? cars[ci].hp - hits : 0);
        if (!cars[ci].hp) { int quest = ci == tcar; wreck(ci); if (!quest) set_wanted(wanted + 1); }
    }
}
static void steer(struct car *c, int want, int most) { int d = turn_to(c->a, want), m = iabs(c->v) * 13 / 10 + 10; if (m > most) m = most; c->a = wrap(c->a + (d > m ? m : d < -m ? -m : d)); }
static void drive_ai(int i, int fast, int lights, int goal, int gx, int gy) {   /* along the lanes: keeps right, stops for what is in front, turns at junctions (towards gx, gy when it has a goal) */
    struct car *c = &cars[i]; int X = c->x / Q, Y = c->y / Q, d = c->dir & 3, bc = fdiv(X + 86, BLOCK), br = fdiv(Y + 86, BLOCK), in = X - bc * BLOCK < 90 && Y - br * BLOCK < 90 && X - bc * BLOCK > -4 && Y - br * BLOCK > -4;
    if (X - bc * BLOCK < -60) bc--; if (Y - br * BLOCK < -60) br--;
    if (in && !c->in) {   /* choose at the mouth of the junction */
        int ok[4], n = 0; long bd = 1L << 60; c->nx = (unsigned char)((d + 2) & 3);
        for (int k = 0; k < 3; k++) { int e = (d + (k == 0 ? 0 : k == 1 ? 1 : 3)) & 3; if (!road_ok(bc, br, e)) continue; ok[n++] = e; if (!k && !goal) ok[n++] = e; if (goal) { long q = d2((bc * BLOCK + DX[e] * BLOCK) * Q, (br * BLOCK + DY[e] * BLOCK) * Q, gx, gy); if (q < bd) { bd = q; c->nx = (unsigned char)e; } } }
        if (n && !goal) c->nx = (unsigned char)ok[rnd() % (unsigned)n];
    }
    c->in = (unsigned char)in;
    if (in && c->nx != d) {   /* turn when the new lane is a car's nose away */
        int L = (c->nx & 1 ? bc : br) * BLOCK + lane(c->nx), at_ = d & 1 ? Y : X, left = d < 2 ? L - at_ : at_ - L; if (left <= 15) { d = c->nx; c->dir = (unsigned char)d; }
    }
    int off = (d & 1 ? bc * BLOCK : br * BLOCK) + lane(d), tx_ = d & 1 ? off : X + DX[d] * 36, ty_ = d & 1 ? Y + DY[d] * 36 : off;
    if (c->jam < 0) { c->jam++; if (d & 1) tx_ += lane(d) == 31 ? 24 : -24; else ty_ += lane(d) == 31 ? 24 : -24; }   /* round whatever stopped it */
    int want = angle_to(tx_ * Q - c->x, ty_ * Q - c->y), diff = iabs(turn_to(c->a, want)), v = fast, dx = cs(c->a), dy = sn(c->a), red = 0;
    if (diff > 1200 && v > 95) v = 95;
    if (lights) {
        int ax = c->x + DX[d] * 45 * Q, ay = c->y + DY[d] * 45 * Q;
        if (!in && !junction(X, Y) && junction(ax / Q, ay / Q) && lamp(d & 1) < 2) { red = 1; v = 0; }   /* 26.12.0: wait at red */
    }
    if (c->jam >= 0) {
        int gap = 0, room = 46 + c->v / 5 + (c->kind == 2 ? 22 : 0);
        for (int j = 0; j < ncar; j++) { if (j == i) continue; int vx = (cars[j].x - c->x) / Q, vy = (cars[j].y - c->y) / Q; if (iabs(vx) > 110 || iabs(vy) > 110) continue; int t = (vx * dx + vy * dy) >> 12, l = iabs((vx * dy - vy * dx) >> 12); if (t > 0 && t < room && l < 15) { gap = 1; if (v > cars[j].v || t < 44) v = t < 44 ? 0 : cars[j].v > 0 ? cars[j].v : 0; } }
        if (lights) for (int j = -1; j < nped; j++) { int ox = j < 0 ? px : peds[j].x, oy = j < 0 ? py : peds[j].y; if (j < 0 && driving >= 0) continue; int vx = (ox - c->x) / Q, vy = (oy - c->y) / Q; if (iabs(vx) > 80 || iabs(vy) > 80) continue; int t = (vx * dx + vy * dy) >> 12, l = iabs((vx * dy - vy * dx) >> 12); if (t > 0 && t < room && l < 12) { v = 0; gap = 1; } }
        if (gap && !red && c->v < 8) { if (++c->jam > 350) c->jam = -160; } else if (!gap) c->jam = 0;
    }
    c->v += c->v < v ? (v - c->v < 3 ? v - c->v : 3) : c->v - v > 8 ? -8 : v - c->v; if (red && c->v < 12) c->v = 0;
    steer(c, want, 230); int ox = c->x, oy = c->y; car_move(c);
    if (c->v > 0 && c->x == ox && c->y == oy && c->v > 20) { c->dir = c->nx = (unsigned char)((d + 2) & 3); c->a = wrap(c->a + 2048); }
    if (sq(c->x, c->y)) place_car(c, 600, 2200);
}
static void walker(struct ped *p) {
    int scared = panic > 0 && d2(p->x, p->y, scare_x, scare_y) < 420L * 420L, sp = scared ? 12 : 2 + (p->tone & 1), X = p->x / Q, Y = p->y / Q, ix = X % BLOCK, iy = Y % BLOCK;
    if (p->wait > 0 && !scared) { p->wait--; return; }
    int cx = iabs(ix - 92) < 2 || iabs(ix - 254) < 2, cy = iabs(iy - 92) < 2 || iabs(iy - 254) < 2, d = p->dir & 3;
    if (cx && cy && !(p->step & 1024)) {   /* a corner: on over the road when the light says so, or round it */
        p->step |= 1024; unsigned q = rnd() % 8; int into = d == 0 ? ix > 200 : d == 2 ? ix < 120 : d == 1 ? iy > 200 : iy < 120;
        if (scared) d = iabs(X - scare_x / Q) > iabs(Y - scare_y / Q) ? (X > scare_x / Q ? 0 : 2) : (Y > scare_y / Q ? 1 : 3); else if (q < 2) d = (d + 1) & 3; else if (q < 4) d = (d + 3) & 3; else if (into && lamp(d & 1) < 2) { p->step &= ~1024; p->wait = 40; return; }
        p->dir = (unsigned char)d;
    } else if (!(cx && cy)) p->step &= ~1024;
    int nx = p->x + DX[d] * sp, ny = p->y + DY[d] * sp; p->step = (p->step & 1024) | ((p->step + sp) & 1023);
    if (sq(nx, ny) || at(nx / Q, ny / Q) == 'R') { p->dir = (unsigned char)((d + 2) & 3); p->step &= ~1024; } else { p->x = nx; p->y = ny; }
}
static int wheel JT_DATA = 0;   /* where the wheel is, -256 to 256: full lock takes a third of a second in a car and half that on foot, so a tap is a nudge and a held key a turn */
static void tick(void) {
    int fwd = hold[0] > 0, back = hold[1] > 0, turn = (hold[3] > 0) - (hold[2] > 0);
    if (title) { daytick = DAY * 1940 / 2400; title++; }
    { int to = turn * 256 - wheel, by = bot ? 512 : turn * wheel < 0 || !turn ? 48 : driving >= 0 ? 8 : 16; wheel += to > by ? by : to < -by ? -by : to; }   /* back to the middle quicker still. 30.22.1, Joshua: "the driving is a little sensitive": 8 a tick in a car, so a tap changes lane and no more */
    if (driving >= 0) {
        struct car *c = &cars[driving]; gait = 0;
        c->v += (fwd ? c->v < 0 ? 9 : 5 - c->v / (KTOP[c->kind] / 3) : 0) - (back ? c->v > 0 ? 9 : 3 : 0);
        {   int dr = c->v / (raining ? 160 : 80);   /* 26.11.0: wet roads, half the drag */
            if (!dr && c->v && !fwd && !back) dr = c->v > 0 ? 1 : -1;   /* at least a step, or a car let go below 80 (160 wet) rolled forever */
            c->v -= dr;
        }
        if (c->v > KTOP[c->kind]) c->v = KTOP[c->kind];
        if (c->v < -110) c->v = -110;
        {   int s = iabs(c->v), rate = bot ? s < 120 ? s * 12 / 10 : 144 - (s - 120) * 2 / 10 : s < 100 ? s * 70 / 100 : 70 - (s - 100) * 36 / 220; c->a = wrap(c->a + (c->v < 0 ? -1 : 1) * rate * wheel / 256); }   /* 30.17.1: 144 a tick was 280 degrees a second; a person gets 150 in a slow corner and 75 flat out, and a wheel that takes a moment to come round. The game's own hand (b) keeps the quick one: its corners are planned for it */
        int was_in = junction(c->x / Q, c->y / Q);
        car_move(c); bump(driving); if (driving >= 0) { c = &cars[driving]; px = c->x; py = c->y; pa = c->a; }
        if (!was_in && junction(px / Q, py / Q) && iabs(c->v) > 100 && !lamp(axis_ns(c->a)) && !wanted && cop_within(400)) {
            set_wanted(wanted + 1); say("vice: ran a red\n");
        }
        if (c->dent > 70 && vt % 12 == 0) puff(0, (float)(px + cs(pa) * 14 * Q / 4096) / Q, 9, (float)(py + sn(pa) * 14 * Q / 4096) / Q, .1f, 4.f + (float)c->dent * .03f, 60);
    } else {
        pa = wrap(pa + (bot ? aim_t > 0 ? 70 : 95 : aim_t > 0 ? 45 : 62) * wheel / 256);   /* on foot: 135 degrees a second, 100 with the gun up */
        int s = (fwd ? (running ? 84 : 50) : 0) - (back ? 24 : 0), nx = px + cs(pa) * s / 25600, ny = py + sn(pa) * s / 25600;
        if (!sq(nx, ny)) { px = nx; py = ny; } else if (!sq(nx, py)) px = nx; else if (!sq(px, ny)) py = ny;
        gait = s; if (s) idle_t = 0; else idle_t++;
        for (int i = 0; i < ncar; i++) if (d2(cars[i].x, cars[i].y, px, py) < 26L * 26L) {   /* a car is solid, and hurts at speed */
            int vx = (px - cars[i].x) / Q, vy = (py - cars[i].y) / Q, co = cs(cars[i].a), si = sn(cars[i].a), u = (vx * co + vy * si) >> 12, w = (vy * co - vx * si) >> 12, half = KL[cars[i].kind] / 2 + 3; if (iabs(u) > half || iabs(w) > 13) continue;
            int out = w >= 0 ? 14 - w : -14 - w, ox = px - si * out * Q / 4096, oy = py + co * out * Q / 4096; if (!sq(ox, oy)) { px = ox; py = oy; }
            if (iabs(cars[i].v) > 110 && !hurt_t) { hp -= iabs(cars[i].v) / 9; hurt_t = 60; shake = 20; }
        }
        if (!walked && d2(px, py, SPAWN_X, SPAWN_Y) > 30L * 30L) { walked = 1; say("vice: walked\n"); }
    }
    if (aim_t > 0) aim_t--;
    if (panic > 0) panic--;
    for (int i = 0; i < nped; i++) walker(&peds[i]);
    for (int i = 0; i < ncar; i++) { if (cars[i].hit > 0) cars[i].hit--; if (i == driving || cars[i].cop) continue; if (i == tcar) drive_ai(i, d2(cars[i].x, cars[i].y, px, py) > 600L * 600L ? 120 : 215, 0, 0, 0, 0); else if (cars[i].ai) drive_ai(i, cars[i].kind == 2 ? 80 : 105, 1, 0, 0, 0); else if (cars[i].v) { cars[i].v -= cars[i].v > 0 ? (cars[i].v > 3 ? 3 : cars[i].v) : -1; car_move(&cars[i]); } }
    if (driving >= 0 && iabs(cars[driving].v) > 80)
        for (int i = nped - 1; i >= 0; i--) {
            int vx = (peds[i].x - px) / Q, vy = (peds[i].y - py) / Q; if (iabs(vx) > 30 || iabs(vy) > 30) continue;
            int u = (vx * cs(pa) + vy * sn(pa)) >> 12, w = (vy * cs(pa) - vx * sn(pa)) >> 12; if (iabs(u) > 24 || iabs(w) > 12) continue;
            drop_cash(peds[i].x, peds[i].y); fall(peds[i].x, peds[i].y, pa, peds[i].tone); peds[i] = peds[--nped]; set_wanted(wanted + 1); frighten(); say("vice: ran down a walker\n");
        }
    if (nped < 50) sidewalk_ped(&peds[nped++]);
    if (nped) { struct ped *p = &peds[vt % nped]; if (d2(p->x, p->y, px, py) > 780L * 780L) sidewalk_ped(p); }   /* the streets round the hero stay busy */
    if (ncar) { int i = vt % ncar; struct car *c = &cars[i]; if (i != driving && i != tcar && i != hdrv[hero ^ 1] && !c->cop && vt % 7 == 0 && d2(c->x, c->y, px, py) > 1600L * 1600L) { c->hp = 3; c->dent = 0; place_car(c, 700, 1500); } }
    int cops = 0;
    for (int i = 0; i < ncar; i++) cops += cars[i].cop;
    if (cops < wanted && ncar < MAXC && vt % 100 == 0) {
        struct car *c = &cars[ncar]; c->color = COPC; c->cop = 1; c->ai = 0; c->kind = 0; c->hp = 3; c->dent = 0; c->hit = 0; c->x = -99999; c->y = 0; ncar++; place_car(c, 450, 1300);
        say("vice: a cop is coming\n");
    }
    int close = 0, seen_ = 0;
    for (int i = 0; i < ncar; i++) {
        struct car *c = &cars[i];
        if (!c->cop) continue;
        long D = d2(c->x, c->y, px, py); int sight = D < 480L * 480L && los(c->x, c->y, px, py); seen_ |= sight;
        if (sight) {   /* straight at the hero, easing off to stop beside them */
            int stop = driving < 0 || iabs(cars[driving].v) < 60, top = stop && D < 120L * 120L ? 60 : 205 + wanted * 8; if (D < 34L * 34L) top = 0;
            c->v += c->v < top ? 3 : c->v > top + 8 ? -8 : 0; if (c->v > top + 100) c->v = top + 100; steer(c, angle_to(px - c->x, py - c->y), 150); car_move(c); bump(i); c = &cars[i];
            c->dir = c->nx = (unsigned char)((((c->a >> 8) + 8) / 16) & 3); c->in = 0;
            if (D < 44L * 44L && stop) close = 1;
            if (wanted >= 2 && driving < 0 && D < 300L * 300L && vt % 70 == i % 70) { hp -= 5; hurt_t = 20; puff(2, (float)px / Q, 10, (float)py / Q, .3f, .8f, 16); }
        } else { drive_ai(i, 205, 0, 1, px, py); if (D > 1900L * 1900L) place_car(c, 600, 1300); }
        if (cars[i].dent > 120) { wreck(i); i--; }
    }
    for (int i = 0; i < ncar; i++) if (cars[i].dent > (i == driving ? 200 : i == tcar ? 60 : 110) && !cars[i].cop) { wreck(i); break; }
    bust_t = close ? bust_t + 1 : bust_t > 0 ? bust_t - 1 : 0;
    if (bust_t > 150) { busted(); return; }
    evade = wanted > 0 && !seen_; static int cold JT_DATA = 0; cold = evade ? cold + 1 : cold > 0 ? cold - 1 : 0;   /* a star goes after four seconds out of sight at most, or by luck before */
    if (wanted > 0 && (rnd() % (evade ? 300u : 4000u) == 0 || cold > 400)) {
        cold = 0;
        set_wanted(wanted - 1);
        for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) { remove_car(i); break; }
    }
    shops_tick(); sky_tick(); rob_tick(); fx_tick(); foes_tick(); story_tick();
    if (hp <= 0) { wasted(); return; }
    if (hp < 100 && !hurt_t && vt % 30 == 0) hp++;
    if (flash > 0) flash--;
    if (msg_t > 0 && --msg_t == 0) msg[0] = 0;
}

/* the picture */
static int stepping JT_DATA = 0;   /* paused, and moved on by hand: one frame a press, no PAUSED over it */
static volatile int shown_at JT_DATA = -1;   /* the tick of the last frame the screen has, all of it: the film waits for it */
#include "vice_view.h"
static void draw(void) { if (!ready) { if (!view_init()) { say("vice: no memory\n"); jt_exit(1); } ready = 1; cyaw = (float)pa; } render(); if (!drawn) { drawn = 1; say_n("vice: city drawn, shapes ", npoly); } }

static int press JT_DATA = HOLD;
static void play(int n) {   /* n ticks of the city; a key still down counts for every one of them */
    int h = jt_held(); static const int BIT[4] = {JT_HELD_UP, JT_HELD_DOWN, JT_HELD_LEFT, JT_HELD_RIGHT};
    if (h) press = 13;   /* this machine says what is down, from 120 ms on (JT_SYS_HELD): a press need only last until then, not HOLD (30.17.1) */
    for (int d = 0; d < 4; d++) if (h & BIT[d]) hold[d] = n + 1;
    while (n--) { tick(); for (int d = 0; d < 4; d++) if (hold[d] > 0) hold[d]--; }
}
static void key(int k) {   /* a key press (not Esc or the crash key) */
    if ((paused || title) && (k == '.' || k == ',')) { paused = 0; play(k == '.' ? 5 : 25); paused = stepping = 1; half = 0; return; }   /* for filming: 5 or 25 ticks on, and the loop draws one frame at full size. Not paused while they are played: the game's own hand presses keys too. On the title it pauses as well, and the story starts paused */
    stepping = 0;
    if (title) { story_begin(); if (k == 'b') bot = 1; return; }   /* any key starts the story */
    if (k == 'b') { bot = !bot; say(bot ? "vice: the game plays itself\n" : "vice: you play\n"); return; }
    if (paused && k != 'p') return;   /* 26.13.2: paused, the city takes no shots, cars or buys */
    if (shop_key(k)) return;
    if (k == JT_KEY_UP || k == 'w') hold[0] = press;
    else if (k == JT_KEY_DOWN || k == 's') hold[1] = press;
    else if (k == JT_KEY_LEFT || k == 'a') hold[2] = press;
    else if (k == JT_KEY_RIGHT || k == 'd') hold[3] = press;
    else if (k == 'e') { if (!hold_up()) toggle_car(); }
    else if (k == ' ') shoot();
    else if (k == 'r') running = !running;
    else if (k == '\t') { if (in_mission()) set_msg("Finish the mission first."); else swap_hero(); }
    else if (k == 'p') { paused = !paused; say(paused ? "vice: paused\n" : "vice: playing\n"); }
}

static unsigned micros(void) {   /* a clock finer than the tick, for timing a frame */
#if defined(__aarch64__) && defined(__ELF__)
    unsigned long c, f; __asm__ volatile ("mrs %0, cntvct_el0\n mrs %1, cntfrq_el0" : "=r"(c), "=r"(f)); return (unsigned)(c * 1000 / (f / 1000));
#else
    return now() * 10000;
#endif
}
#define SLOW_US 40000   /* four ticks: a full size frame slower than this, on average, is drawn at half size from then on */
#define FAST_US 9000    /* a half size one this quick leaves room for four times the pixels */
static int avg_us JT_DATA = 0, timed JT_DATA = 0, too_slow JT_DATA = 0;
static void size_up(void) { half = jt_scale(&win) == 2; avg_us = timed = too_slow = 0; }   /* a new window: full size, or half of a sharp one, until the clock says otherwise */
static void draw_pace(int us) {   /* after each frame: the size this machine can draw at 25 a second or better */
    avg_us = timed ? avg_us + (us - avg_us) / 8 : us; if (++timed < 24) return;
    if (timed == 24) { say(half ? "vice: half size, " : "vice: full size, "); say_n("us a frame ", avg_us); }
    if (!half && avg_us > SLOW_US) { half = 1; too_slow = 1; timed = 0; } else if (half && !too_slow && avg_us < FAST_US) { half = 0; timed = 0; }
}
static void frame(void) {
#ifdef VICE_TIMES
    unsigned long c0 = ctr(), f_; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f_)); f_ /= 1000000; job_n = 0; frame_n++; draw(); unsigned long c1 = ctr(); int f = job_n - 2, s = job_n - 1;
    if (frame_n % 8 == 0) { say_n("T shapes ", npoly); say_n("T scene ", (int)((job_at[f - 1] - c0) / f_)); say_n("T fill ", (int)((job_end[f] - job_at[f]) / f_)); say_n("T show ", (int)((job_end[s] - job_at[s]) / f_)); say_n("T hud ", (int)((c1 - job_end[s]) / f_)); say_n("T half ", half); say_n("T cores ", cores); say_n("T shape ", (int)((job_end[f - 1] - job_at[f - 1]) / f_)); }
    draw_pace((int)((c1 - c0) / f_)); return;
#endif
    unsigned t = micros(); frame_n++; draw(); draw_pace((int)(micros() - t)); }

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("vice: no window\n"); jt_exit(1); }
    {   char line[48]; int l = cat(line, 0, "vice: ring-3 window ");
        l += utoa10(win.width, line + l); line[l++] = 'x'; l += utoa10(win.height, line + l); line[l++] = '\n'; line[l] = 0;
        say(line);
    }
    start(); title = 1; size_up();
    draw();
    unsigned flags = JT_POLL_PRESENT, last = now(), last_draw = last;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (flags) shown_at = drawn_at;
        if (r == 1 && jt_window_resized(&ev, &win)) { size_up(); draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a;
                if (k == '`') { say("vice: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                key(k);   /* the next frame shows it: at 25 a second or more there is no need to draw twice */
                if (stepping) { frame_n++; draw(); flags = JT_POLL_PRESENT; }
            }
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 30) n = 30;   /* a slow frame's ticks are all played, so the city keeps real time down to four frames a second; a long stall does not fast-forward it */
            if (!paused) play((int)n);
            last = t;
            if (!stepping && t - last_draw >= DRAW_EVERY) { frame(); last_draw = t; flags = JT_POLL_PRESENT; }
        } else jt_sched_yield();
    }
    say("vice: closed\n");
    jt_exit(0);
}
#ifdef __clang__
#pragma clang attribute pop
#endif
