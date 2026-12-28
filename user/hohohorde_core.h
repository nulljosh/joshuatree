/* Ho Ho Horde, the rules, the menus and the sound: nulljosh/hohohorde at 1d3edfa. Made by its tools/jt.sh: change the game there, never here. */
/* The whole game as one file to compile. See hohohorde.h. */
/* Ho Ho Horde: the whole game behind eight calls. No libc, no floats, no allocation.
 *
 * The core keeps its own picture (RGBA, any size up to HH_MAXW by HH_MAXH art pixels) and its own sound.
 * A shell does four things: sends input, calls hh_tick 60 times a second, shows hh_frame, plays hh_sound.
 * The same seed and the same input give the same game on every machine.
 */
#ifndef HOHOHORDE_H
#define HOHOHORDE_H

#define HH_VERSION "0.1.0"

enum { HH_UP = 1, HH_DOWN = 2, HH_LEFT = 4, HH_RIGHT = 8, HH_A = 16, HH_B = 32, HH_1 = 64, HH_2 = 128, HH_3 = 256, HH_MUTE = 512 };
/* hh_look: what a shell or a check may ask. */
enum { HH_SCENE, HH_TICKS, HH_HP, HH_LIT, HH_LEVEL, HH_KILLS, HH_ENEMIES, HH_TIME, HH_FOUND, HH_CAUGHT, HH_WON, HH_BOSS_HP, HH_HERO, HH_MUSIC_ON, HH_SAVE_DIRTY, HH_SHAKE };
enum { HH_TITLE, HH_PICK, HH_PLAY, HH_CARDS, HH_DOOR, HH_PAUSE, HH_LOST, HH_DAWN, HH_GAME };

void hh_boot(unsigned seed);
void hh_size(int w, int h);                 /* the picture, in art pixels */
void hh_safe(int top, int bottom, int left, int right); /* art pixels a notch or a home bar covers; none unless a phone says so */
void hh_keys(unsigned held);                /* which buttons are down now */
void hh_stick(int x, int y);                /* a game pad, -256 to 256 each way */
void hh_touch(int x, int y, int down);      /* a finger or the mouse, in art pixels */
void hh_tick(void);                         /* one sixtieth of a second */
const unsigned char *hh_frame(void);        /* draws; returns w * h * 4 bytes, R G B A */
void hh_sound(short *out, int n, int rate); /* n mono samples at this rate */
int hh_look(int what);
int hh_save(unsigned char *out);            /* up to 64 bytes: best nights, settings */
void hh_load(const unsigned char *in, int n);
void hh_bot(int on);                        /* the game plays itself: checks, films, the page's attract mode */
unsigned hh_hash(void);                     /* of the picture as last drawn */

#endif
/* base.h: types, sums without floats, and everything the game remembers, in one struct. */

#ifndef HH_DATA
#define HH_DATA
#endif
#ifndef HH_MAXW
#define HH_MAXW 640
#define HH_MAXH 480
#endif

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define FX 256                 /* positions are 256ths of an art pixel */
#define WW 2048                /* the town, in art pixels. It wraps both ways, like Toroid's board */
#define WH 1024
#define WWF (WW * FX)
#define WHF (WH * FX)
#define HZ 60
#define PXS(v) ((v) * FX / HZ) /* pixels a second, as 256ths a tick */

#define MAXE 300
#define MAXS 160
#define MAXG 360
#define MAXP 220
#define MAXPOP 40
#define MAXB 8
#define MAXF 10
#define MAXR 12
#define MAXPROP 230
#define NHOUSE 12
#define NPAL 8
#define TRAIL 128
#define CELL 32
#define GW (WW / CELL)
#define GH (WH / CELL)
#define FROST 8
#define FW (WW / FROST)
#define FH (WH / FROST)
#define MIDNIGHT (9 * 60 * HZ)

enum { I_SNOWBALL, I_HOLLY, I_HEARTH, I_SPARKLER, I_CANE, I_CHESTNUT, I_BELL, I_STAFF, I_WEAPONS,
       I_MITTENS = I_WEAPONS, I_COCOA, I_BOOTS, I_SCARF, I_MISTLETOE, I_TINSEL, I_COAT, I_STOCKING, I_N };
enum { K_FLURRY, K_SNOWLING, K_COAL, K_GINGER, K_PUDDING, K_NUT, K_DRIFT, K_FRUITCAKE, K_WREATH, K_SNUFFER, K_N };
enum { P_SPARK, P_STAR, P_COMET, P_COCOA, P_MISTLETOE, P_CRACKER, P_GIFT, P_SLED, P_BAUBLE, P_PRESENT, P_BELL };
enum { M_BRICKS, M_SNAKE, M_TOROID, M_HAMURAPI, M_JOSHEMON, M_MIRAGE, M_RINGTAILS, M_VICE, M_KEYRATE, M_CODA, M_PATOIS, M_GASTOWN };      /* the game behind each door */
enum { E_FEAST, E_MIGHT, E_HASTE, E_SPEED, E_GUARD, E_REACH, E_LEARN, E_REVIVE, E_LAMPS, E_WARM, E_PALS, E_CHOIR, E_SLEDS, E_SHUTTER, E_COCOA, E_N };
enum { Z_HIT, Z_KILL, Z_GEM, Z_LEVEL, Z_HURT, Z_LIT, Z_BELL, Z_THROW, Z_BOOM, Z_PICK, Z_BOSS, Z_STEAM, Z_LOST, Z_WIN, Z_SNUFF, Z_UI, Z_SLED, Z_N };
enum { SH_SNOW, SH_FIRE, SH_GLOW, SH_NOTE, SH_ZAP };
enum { B_IN, B_WALK, B_SNUFF, B_FROST, B_WARN, B_CHARGE, B_CALL, B_DEAD };

struct enemy { int x, y, kx, ky, hp, dx, dy; short flash, bite, daze, cd, cd2, t; u8 kind, on, face, big; };
struct shot { int x, y, vx, vy; short dmg, life, last; u8 kind, pierce, on, spin; };
struct gem { int x, y; short worth, t; u8 kind, on, pull, slot; };
struct part { int x, y, vx, vy; u8 life, max, col, kind; };
struct pop { int x, y; short n, t; u8 col, on; };
struct cane { int x, y, vx, vy; short t, dmg; u8 on, back; };
struct nut { int x, y, sx, sy; short t, r, dmg; u8 on; };
struct ring { int x, y; short r, max, dmg; u8 col, on, thick, kind; };
struct house { int x, y; short prog, cd, glow, t; u8 art, lit, task, on, snuffed, tries, hard; };
struct mini { int id, state, won, clock, t, total, n, need, hp, was, last, sel, show, ans, used, oops, yes, x, y, bx, by, vx, vy, a, b, c, dir, next, len; short opt[3], list[40]; u8 board[160]; };
struct pal { int x, y; short cd; u8 kind, found, face, order; };
struct prop { short x, y; u8 kind, owner; };

static struct game {
    int scene, tick, t, bot, dirty, by_touch;
    u32 seed, held, was, pressed;
    int stick_x, stick_y, touch_x, touch_y, touch_on, touch_was, touch_ox, touch_oy, tap, tap_x, tap_y;
    int vw, vh, it, ib, il, ir;             /* the picture, and what a notch or a home bar covers of it */
    /* the one you play */
    int hx, hy, hvx, hvy, aim, hero, hp, maxhp, hurt, walk, flip, sled, safe, revive;
    int level, xp, pending, kills, glow_got;
    u8 lv[I_N];
    int cd[I_WEAPONS], spin, sweep, sweep_a;
    /* everyone else */
    struct enemy e[MAXE];
    short cell[GW * GH], next[MAXE];
    int crowd;
    struct shot s[MAXS];
    struct gem g[MAXG];
    struct part p[MAXP];
    struct pop pops[MAXPOP];
    struct cane c[MAXB];
    struct nut f[MAXF];
    struct ring r[MAXR];
    struct house h[NHOUSE];
    struct pal pals[NPAL];
    int lit, doing, found, order;
    int trail[TRAIL][2], trail_at;
    int fam[3], nfam, fam_a, fam_cd[3];
    /* the night */
    int spawn_cd, flock_cd, pickup_cd, sled_cd, elites, calm;
    int boss, boss_state, boss_t, boss_max, boss_goal, boss_vx, boss_vy, boss_plan, late;
    u8 frost[FH][FW];
    int frost_cd, frost_n, chill;
    struct mini m; int lit_at;
    /* choices */
    u8 offer[3];
    int offers, sel, door, card_t;
    u8 perk[E_N];
    /* how it feels */
    int camx, camy, shake, hold, slow, flash, dark;
    char toast[44], task[44], street[20];
    int toast_t, street_t, street_id, hint;
    int fade, end_t, pop_at, bot_way, stood, npop;
    /* kept between nights */
    int best, wins, nights, sound_off, seen;
} G HH_DATA;

static u32 SFX HH_DATA;      /* sounds asked for since the synth last looked, one bit each */
static void sfx(int z) { SFX |= 1u << z; }

static const short SINQ[65] = {0,101,201,301,401,501,601,700,799,897,995,1092,1189,1285,1380,1474,1567,1660,1751,1842,1931,2019,2106,2191,2276,2359,2440,2520,2598,2675,2751,2824,2896,2967,3035,3102,3166,3229,3290,3349,3406,3461,3513,3564,3612,3659,3703,3745,3784,3822,3857,3889,3920,3948,3973,3996,4017,4036,4052,4065,4076,4085,4091,4095,4096};
static const u8 ATAN[33] = {0,1,3,4,5,6,8,9,10,11,12,13,15,16,17,18,19,20,21,22,23,24,25,25,26,27,28,29,29,30,31,31,32};

/* A circle is 256 steps. 0 is east, 64 is south. Results are out of 4096. */
static int isin(int a) {
    int q = a & 63;
    switch ((a >> 6) & 3) {
    case 0: return SINQ[q];
    case 1: return SINQ[64 - q];
    case 2: return -SINQ[q];
    default: return -SINQ[64 - q];
    }
}
static int icos(int a) { return isin(a + 64); }
static int iabs(int v) { return v < 0 ? -v : v; }
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static u32 isqrt(u32 v) {
    u32 r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return r;
}
static int iatan2(int y, int x) {
    int ax = iabs(x), ay = iabs(y), a;
    if (!ax && !ay) return 0;
    while (ax > 60000 || ay > 60000) { ax >>= 1; ay >>= 1; }
    a = ax >= ay ? ATAN[ay * 32 / ax] : 64 - ATAN[ax * 32 / ay];
    if (x < 0) a = 128 - a;
    if (y < 0) a = 256 - a;
    return a & 255;
}
/* The short way from b to a round the town. */
static int wdx(int a, int b) { int d = (a - b) & (WWF - 1); return d >= WWF / 2 ? d - WWF : d; }
static int wdy(int a, int b) { int d = (a - b) & (WHF - 1); return d >= WHF / 2 ? d - WHF : d; }
static int far(int ax, int ay, int bx, int by) {   /* art pixels apart */
    int x = wdx(ax, bx) / FX, y = wdy(ay, by) / FX;
    return (int)isqrt((u32)(x * x + y * y));
}
static u32 rnd(void) { G.seed ^= G.seed << 13; G.seed ^= G.seed >> 17; G.seed ^= G.seed << 5; return G.seed; }
static int rnd_n(int n) { return n > 0 ? (int)(rnd() % (u32)n) : 0; }
static u32 hash2(int x, int y) { u32 h = (u32)x * 374761393u + (u32)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
static void zero(void *p, u32 n) { volatile u8 *b = (volatile u8 *)p; while (n--) *b++ = 0; }
static int put_str(char *d, int at, int cap, const char *s) { while (*s && at < cap - 1) d[at++] = *s++; d[at] = 0; return at; }
static int put_num(char *d, int at, int cap, int v) {
    char t[12]; int n = 0;
    if (v < 0) { if (at < cap - 1) d[at++] = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n && at < cap - 1) d[at++] = t[--n];
    d[at] = 0;
    return at;
}
static void say(const char *s) { put_str(G.toast, 0, (int)sizeof G.toast, s); G.toast_t = 210; }
#include "hohohorde_art.h"
/* rules.h: the tables. Words are capitals because the letters are. */

struct kind { short hp, speed, dmg, r, worth, art, shadow; };
static const struct kind KIND[K_N] = {
    {8, 32, 5, 5, 1, S_flurry, S_shadow_s},        {18, 20, 8, 6, 1, S_snowling, S_shadow_m},
    {24, 38, 8, 5, 1, S_coal, S_shadow_s},         {32, 27, 10, 6, 2, S_ginger, S_shadow_s},
    {80, 17, 14, 8, 4, S_pudding, S_shadow_m},     {110, 21, 18, 8, 6, S_nutcracker, S_shadow_m},
    {620, 25, 24, 16, 30, S_drift, S_shadow_l},    {760, 23, 26, 17, 40, S_fruitcake, S_shadow_l},
    {860, 31, 26, 16, 50, S_wreath, S_shadow_l},   {5200, 27, 30, 15, 0, S_snuffer, S_shadow_xl},
};
static const char *const ELITE[3] = {"OLD DRIFT", "THE FRUITCAKE", "THE WREATH"};

struct item { const char *name, *what, *best, *how; short art; };
static const struct item ITEM[I_N] = {
    {"SNOWBALL", "THROWN AT THE NEAREST", "BLIZZARD", "FIVE AT A TIME, STRAIGHT THROUGH", S_icon_snowball},
    {"HOLLY", "SPINS ROUND YOU", "EVERGREEN", "A WHOLE HEDGE OF IT", S_icon_holly},
    {"HEARTH", "BURNS WHAT COMES CLOSE", "YULE LOG", "TWICE THE FIRE", S_icon_hearth},
    {"SPARKLER", "SPARKS EVERY WAY", "NEW YEAR'S EVE", "TWENTY FOUR AT ONCE", S_icon_sparkler},
    {"CANDY CANE", "GOES OUT AND COMES BACK", "PEPPERMINT TWIST", "THREE AT A TIME", S_icon_cane},
    {"CHESTNUTS", "ROAST, THEN BURST", "OPEN FIRE", "THE BURSTS ARE HUGE", S_icon_chestnut},
    {"HANDBELL", "RINGS THEM ALL BACK", "MIDNIGHT MASS", "STOPS THEM WHERE THEY STAND", S_icon_bell},
    {"WALKING STICK", "SWINGS WHERE YOU FACE", "LONG WALK HOME", "SWINGS ALL THE WAY ROUND", S_icon_staff},
    {"MITTENS", "WEAPONS 8% FASTER", "", "", S_icon_mittens},
    {"COCOA", "+20 HEALTH, HEALS SLOWLY", "", "", S_icon_cocoa},
    {"BOOTS", "WALK 8% FASTER", "", "", S_icon_boots},
    {"SCARF", "HITS HURT 8% LESS", "", "", S_icon_scarf},
    {"MISTLETOE", "LIGHT COMES FROM FURTHER", "", "", S_icon_mistletoe},
    {"TINSEL", "HIT 15% HARDER", "", "", S_icon_tinsel},
    {"BIG COAT", "WEAPONS REACH 10% WIDER", "", "", S_icon_coat},
    {"STOCKING", "15% MORE LIGHT", "", "", S_icon_stocking},
};

struct hero { const char *name, *line; short art; u8 weapon; short hp, speed; };
#define NHERO 5
static const struct hero HERO[NHERO] = {
    {"LAMPLIGHTER", "BEGINS WITH SNOWBALLS", S_lamplighter, I_SNOWBALL, 100, 100},
    {"WREN", "BEGINS WITH A WALKING STICK", S_wren, I_STAFF, 120, 97},
    {"RACCOON", "BEGINS WITH A SPARKLER", S_raccoon, I_SPARKLER, 85, 112},
    {"HOLLY WITCH", "BEGINS WITH HOLLY", S_witch, I_HOLLY, 95, 103},
    {"JACK", "BEGINS WITH CHESTNUTS", S_jack, I_CHESTNUT, 110, 98},
};

struct door { const char *name, *line, *a, *b; u8 ea, eb, folk; };
static const struct door DOOR[NHOUSE] = {
    {"THE BAKERY", "THE OVENS ARE LIT AGAIN.", "EAT: +20 HEALTH, AND FULL", "SHARE: MORE COCOA IN THE SNOW", E_FEAST, E_COCOA, 6},
    {"THE CLOCKMAKER", "EVERY CLOCK STARTS AT ONCE.", "A WATCH: WEAPONS 10% FASTER", "WIND THE LAMPS: WINDOWS FIRE FASTER", E_HASTE, E_LAMPS, 3},
    {"THE SALOON", "SOMEBODY FINDS THE PIANO.", "A STIFF ONE: HIT 12% HARDER", "A CHORUS: CAROLLERS SING LOUDER", E_MIGHT, E_PALS, 14},
    {"THE CHANDLER", "FORTY CANDLES, ALL FOR YOU.", "KEEP ONE: LIGHT FROM FURTHER", "GIVE THEM: WINDOWS REACH FURTHER", E_REACH, E_WARM, 4},
    {"THE CANNERY", "THE NIGHT SHIFT IS THAWING OUT.", "OILSKINS: HITS HURT 10% LESS", "A WHISTLE: CAROLLERS SING FASTER", E_GUARD, E_CHOIR, 18},
    {"THE SAWMILL", "THEY HAVE BEEN BURNING CHAIRS.", "AN AXE: HIT 12% HARDER", "PLANKS: SLEDS COME MORE OFTEN", E_MIGHT, E_SLEDS, 11},
    {"THE SCHOOLHOUSE", "THE CHILDREN KNOW ALL THE WORDS.", "A LESSON: ONE LEVEL, NOW", "A CHOIR: CAROLLERS SING FASTER", E_LEARN, E_CHOIR, 21},
    {"THE STABLE", "ONE HORSE. IT IS PLEASED.", "NEW SHOES: WALK 8% FASTER", "RUNNERS: SLEDS COME MORE OFTEN", E_SPEED, E_SLEDS, 2},
    {"THE PRINTER", "TOMORROW'S PAPER HAS YOU IN IT.", "READ IT: ONE LEVEL, NOW", "POST IT: CAROLLERS SING LOUDER", E_LEARN, E_PALS, 5},
    {"THE BLACKSMITH", "THE FORGE NEVER QUITE WENT OUT.", "STEEL TOES: HITS HURT 10% LESS", "SHUTTERS: HARDER TO SNUFF OUT", E_GUARD, E_SHUTTER, 4},
    {"THE LAMPLIGHTERS' HALL", "HIS COAT PEG IS STILL EMPTY.", "A SPARE LAMP: GET UP ONCE MORE", "NEW WICKS: WINDOWS FIRE FASTER", E_REVIVE, E_LAMPS, 9},
    {"WIDOW PINA'S", "SHE KEPT SOUP ON, JUST IN CASE.", "SOUP: +20 HEALTH, AND FULL", "THE POT: WINDOWS REACH FURTHER", E_FEAST, E_WARM, 1},
};
static const short PALS[NPAL] = {S_c_raccoon, S_c_penguin, S_c_duck, S_c_bear, S_c_cat, S_c_fox, S_c_frog, S_c_rabbit};
static const char *const PALNAME[NPAL] = {"RACCOON", "PENGUIN", "DUCK", "BEAR", "CAT", "FOX", "FROG", "RABBIT"};
static const char *const AVENUE[4] = {"CARRALL ST", "ABBOTT ST", "CAMBIE ST", "COLUMBIA ST"};
static const char *const ROAD[3] = {"WATER ST", "CORDOVA ST", "HASTINGS ST"};
static const short ROADY[3] = {170, 512, 853};
static const short HASTE[6] = {256, 236, 217, 199, 183, 169};   /* 0.92 to the n, of 256 */
/* sim.h: the night. Every random number is drawn here, so a seed is a whole run. */

static int area(int r) { return r * (100 + 10 * G.lv[I_COAT]) / 100; }
static int secs(void) { return G.t / HZ; }

static void bit(int x, int y, int n, int col, int speed) {
    for (int i = 0; i < MAXP && n; i++) if (!G.p[i].life) {
        int a = rnd_n(256), v = PXS(speed / 2 + rnd_n(speed));
        struct part *p = &G.p[i];
        p->x = x; p->y = y; p->vx = icos(a) * v / 4096; p->vy = isin(a) * v / 4096;
        p->life = p->max = (u8)(14 + rnd_n(18)); p->col = (u8)col; p->kind = 0; n--;
    }
}
static void number(int x, int y, int n, int col) {
    int busy = 0;
    for (int i = 0; i < MAXPOP; i++) busy += G.pops[i].on;
    if (busy > 9 && col != C_y) return;            /* in a crowd only the big ones are worth reading */
    struct pop *p = &G.pops[G.pop_at++ % MAXPOP];
    p->x = x + rnd_n(8 * FX) - 4 * FX; p->y = y - 8 * FX; p->n = (short)n; p->t = 34; p->col = (u8)col; p->on = 1;
}
static void ripple(int x, int y, int max, int col, int kind, int dmg) {
    for (int i = 0; i < MAXR; i++) if (!G.r[i].on) {
        struct ring *r = &G.r[i];
        r->x = x; r->y = y; r->r = 2; r->max = (short)max; r->col = (u8)col; r->kind = (u8)kind; r->dmg = (short)dmg; r->on = 1; r->thick = kind ? 3 : 2;
        return;
    }
}
static void drop(int x, int y, int kind, int worth) {
    int s = -1, cap = kind <= P_COMET ? 150 : MAXG;          /* past 150 on the ground, light joins light */
    for (int i = 0; i < cap; i++) if (!G.g[i].on) { s = i; break; }
    if (s < 0) {                              /* full: the light goes into one that is already down */
        if (kind <= P_COMET) { s = rnd_n(cap); if (G.g[s].kind <= P_COMET) { G.g[s].worth += (short)worth; return; } }
        s = 0;
    }
    struct gem *g = &G.g[s];
    g->x = x & (WWF - 1); g->y = y & (WHF - 1); g->kind = (u8)kind; g->worth = (short)worth; g->t = 0; g->on = 1; g->pull = 0;
}

/* --- The crowd --- */

/* How hard the night is. Time does it, and so does every house you light: rush, and it catches up with you. */
static int heat(void) { return imax(secs(), secs() / 2 + G.lit * 38); }
static int hp_now(int hp) { int t = heat(); return hp + hp * t / 150 + hp * (t * t / 100) / 900; }
static void edge_of_view(int *x, int *y) {
    int w = G.vw / 2 + 22, h = G.vh / 2 + 26, s = rnd_n(2 * (w + h));
    if (s < 2 * w) { *x = s - w; *y = (rnd() & 1) ? h : -h; }
    else { *x = (rnd() & 1) ? w : -w; *y = s - 2 * w - h; if (*y > h) *y = h; }
    *x = (G.hx + *x * FX) & (WWF - 1); *y = (G.hy + *y * FX) & (WHF - 1);
}
static int add(int kind, int x, int y) {
    for (int i = 0; i < MAXE; i++) if (!G.e[i].on) {
        struct enemy *e = &G.e[i];
        zero(e, sizeof *e);
        e->x = x & (WWF - 1); e->y = y & (WHF - 1); e->kind = (u8)kind; e->on = 1; e->hp = hp_now(KIND[kind].hp); e->t = (short)rnd_n(256);
        G.crowd++;
        return i;
    }
    return -1;
}
static void index_crowd(void) {
    for (int i = 0; i < GW * GH; i++) G.cell[i] = -1;
    for (int i = 0; i < MAXE; i++) if (G.e[i].on) {
        int c = (G.e[i].y / FX / CELL) * GW + G.e[i].x / FX / CELL;
        G.next[i] = G.cell[c]; G.cell[c] = (short)i;
    }
}
/* Calls for every enemy whose cell touches a box of r pixels round x, y. */
#define NEAR(i, px, py, rad) \
    for (int cy_ = ((py) / FX - (rad)) >> 5, cy1_ = ((py) / FX + (rad)) >> 5; cy_ <= cy1_; cy_++) \
        for (int cx_ = ((px) / FX - (rad)) >> 5, cx1_ = ((px) / FX + (rad)) >> 5; cx_ <= cx1_; cx_++) \
            for (int i = G.cell[(cy_ & (GH - 1)) * GW + (cx_ & (GW - 1))], n_; i >= 0 && (n_ = G.next[i], 1); i = n_)

static void kill(int i) {
    struct enemy *e = &G.e[i];
    const struct kind *k = &KIND[e->kind];
    e->on = 0; G.crowd--; G.kills++;
    bit(e->x, e->y, e->kind >= K_DRIFT ? 30 : 5, e->kind == K_COAL ? C_s : e->kind == K_GINGER ? C_t : e->kind == K_NUT ? C_r : C_i, 40);
    sfx(Z_KILL);
    if (e->kind == K_SNUFFER) {
        G.boss = 0; G.boss_state = B_DEAD; G.end_t = 1; G.shake = 40; G.flash = 20; G.hold = 20; sfx(Z_WIN);
        zero(G.frost, sizeof G.frost);
        for (int j = 0; j < MAXE; j++) if (G.e[j].on) { bit(G.e[j].x, G.e[j].y, 2, C_i, 30); G.e[j].on = 0; }
        G.crowd = 0;
        for (int r = 1; r <= 3; r++) ripple(e->x, e->y, 90 * r, r & 1 ? C_y : C_c, 0, 0);
        return;
    }
    if (e->kind >= K_DRIFT) {
        G.shake = 24; G.hold = 8; sfx(Z_BOOM);
        drop(e->x, e->y, P_BAUBLE, e->kind - K_DRIFT);
        for (int j = 0; j < 8; j++) drop(e->x + icos(j * 32) * 16 / 16, e->y + isin(j * 32) * 16 / 16, P_STAR, k->worth / 4);
        ripple(e->x, e->y, 60, C_c, 0, 0);
        return;
    }
    if (G.crowd > 60 && k->worth == 1 && rnd_n(4) == 0) return;
    drop(e->x, e->y, k->worth >= 4 ? P_STAR : P_SPARK, k->worth);
}
static void hit(int i, int dmg, int dx, int dy, int push) {   /* dx, dy out of 4096 */
    struct enemy *e = &G.e[i];
    if (!e->on) return;
    dmg = dmg * (100 + 15 * G.lv[I_TINSEL] + 12 * G.perk[E_MIGHT]) / 100;
    int big = rnd_n(100) < 7;
    if (big) dmg *= 2;
    if (dmg < 1) dmg = 1;
    e->hp -= dmg;
    if (e->kind < K_DRIFT) e->flash = 5; else if (!e->flash) e->flash = 14;      /* big ones blink, or they would be white all night */
    if (e->kind >= K_DRIFT) push /= e->kind == K_SNUFFER ? 12 : 5;
    e->kx += dx * push / 4096; e->ky += dy * push / 4096;
    number(e->x, e->y - KIND[e->kind].r * FX, dmg, big ? C_y : C_i);
    if (e->hp <= 0) kill(i); else sfx(Z_HIT);
}
static void blast(int x, int y, int r, int dmg, int push) {
    NEAR(i, x, y, r + 16) {
        int dx = wdx(G.e[i].x, x) / FX, dy = wdy(G.e[i].y, y) / FX, rr = r + KIND[G.e[i].kind].r, d2 = dx * dx + dy * dy;
        if (d2 < rr * rr) { int a = iatan2(dy, dx); hit(i, dmg, icos(a), isin(a), push); }
    }
}

/* --- You --- */

static void hurt(int dmg) {
    if (G.hurt || G.safe || G.sled || G.end_t) return;
    dmg = dmg * HASTE[G.lv[I_SCARF]] / 256 * 10 / (10 + G.perk[E_GUARD]);
    G.hp -= imax(1, dmg); G.hurt = 28; G.shake = imax(G.shake, 8); sfx(Z_HURT);
    bit(G.hx, G.hy, 6, C_r, 40);
    if (G.hp > 0) return;
    if (G.revive) {
        G.revive--; G.hp = G.maxhp / 2; G.safe = 150; say("THE SPARE LAMP CATCHES!"); G.flash = 14;
        ripple(G.hx, G.hy, 130, C_y, 2, 60);
        return;
    }
    if (!G.stood) {                                /* once a night, the last hit does not land */
        G.stood = 1; G.hp = imax(12, G.maxhp / 8); G.safe = 110; G.hold = 6; G.flash = 8; say("NOT YET.");
        ripple(G.hx, G.hy, 90, C_i, 2, 30); sfx(Z_BOOM);
        return;
    }
    G.hp = 0; G.end_t = 1; sfx(Z_LOST); G.shake = 30; G.hold = 18;
}
static void heal(int n) { G.hp = imin(G.maxhp, G.hp + n); }
static int xp_need(void) { return 5 + (G.level - 1) * 9; }
static void gain(int n) {
    G.glow_got += n; G.xp += n * (100 + 15 * G.lv[I_STOCKING]);
    while (G.xp >= xp_need() * 100) { G.xp -= xp_need() * 100; G.level++; G.pending++; }
}
static void shoot(int x, int y, int a, int v, int dmg, int life, int kind, int pierce) {
    for (int i = 0; i < MAXS; i++) if (!G.s[i].on) {
        struct shot *s = &G.s[i];
        s->x = x; s->y = y; s->vx = icos(a) * PXS(v) / 4096; s->vy = isin(a) * PXS(v) / 4096;
        s->dmg = (short)dmg; s->life = (short)life; s->kind = (u8)kind; s->pierce = (u8)pierce; s->last = -1; s->on = 1; s->spin = 0;
        return;
    }
}
static int nearest(int x, int y, int range, int *out, int n) {
    int got = 0, best[6];
    for (int i = 0; i < MAXE; i++) if (G.e[i].on) {
        int dx = wdx(G.e[i].x, x) / FX, dy = wdy(G.e[i].y, y) / FX, d = dx * dx + dy * dy, j;
        if (d > range * range || (got == n && d >= best[n - 1])) continue;
        if (got < n) got++;
        for (j = got - 1; j > 0 && best[j - 1] > d; j--) { best[j] = best[j - 1]; out[j] = out[j - 1]; }
        best[j] = d; out[j] = i;
    }
    return got;
}
static int angle_to(int i, int x, int y) { return iatan2(wdy(G.e[i].y, y) / 16, wdx(G.e[i].x, x) / 16); }
static int blades(void) { return G.lv[I_HOLLY] > 5 ? 9 : G.lv[I_HOLLY] + 1; }
static int blade_r(void) { return area(G.lv[I_HOLLY] > 5 ? 38 : 28); }
static int hearth_r(void) { return area(20 + 4 * G.lv[I_HEARTH] + (G.lv[I_HEARTH] > 5 ? 8 : 0)); }

static void weapons(void) {
    int near[6], n;
    for (int w = 0; w < I_WEAPONS; w++) {
        int l = G.lv[w], cd = 60;
        if (!l) continue;
        if (w == I_HOLLY) {
            int k = blades(), r = blade_r();
            G.spin += l > 5 ? 5 : 3;
            for (int b = 0; b < k; b++) {
                int a = (G.spin + b * 256 / k) & 255, x = G.hx + icos(a) * r / 16, y = G.hy + isin(a) * r / 16;
                NEAR(i, x, y, 20) {
                    struct enemy *e = &G.e[i];
                    int dx = wdx(e->x, x) / FX, dy = wdy(e->y, y) / FX, rr = 5 + KIND[e->kind].r;
                    if (!e->cd && dx * dx + dy * dy < rr * rr) { e->cd = 21; hit(i, 8 + 4 * l, icos(a), isin(a), 300); }
                }
            }
            continue;
        }
        if (G.cd[w]-- > 0) continue;
        switch (w) {
        case I_SNOWBALL:
            n = nearest(G.hx, G.hy, 190, near, l > 5 ? 5 : (l + 1) / 2);
            if (!n) { G.cd[w] = 6; continue; }
            for (int i = 0; i < n; i++) shoot(G.hx, G.hy - 5 * FX, angle_to(near[i], G.hx, G.hy - 5 * FX), 165, 9 + 4 * l, 80, SH_SNOW, l > 5 ? 6 : l / 2);
            cd = 45; sfx(Z_THROW); break;
        case I_HEARTH: blast(G.hx, G.hy, hearth_r(), (2 + 2 * l) * (l > 5 ? 2 : 1), 40); cd = 24; break;
        case I_SPARKLER:
            n = l > 5 ? 24 : 6 + 2 * l;
            for (int i = 0; i < n; i++) shoot(G.hx, G.hy - 5 * FX, i * 256 / n + G.tick, 105, 8 + 4 * l, 62, SH_FIRE, l > 5 ? 3 : 1);
            cd = 140; sfx(Z_THROW); break;
        case I_CANE: {
            int a = nearest(G.hx, G.hy, 150, near, 1) ? angle_to(near[0], G.hx, G.hy) : G.aim, k = l > 5 ? 3 : l > 3 ? 2 : 1;
            for (int j = 0; j < k; j++) for (int i = 0; i < MAXB; i++) if (!G.c[i].on) {
                int b = a + (j * 2 - (k - 1)) * 14;
                G.c[i].on = 1; G.c[i].back = 0; G.c[i].t = 0; G.c[i].dmg = (short)(12 + 6 * l); G.c[i].x = G.hx; G.c[i].y = G.hy - 5 * FX;
                G.c[i].vx = icos(b) * PXS(150) / 4096; G.c[i].vy = isin(b) * PXS(150) / 4096;
                break;
            }
            cd = 100; sfx(Z_THROW); break; }
        case I_CHESTNUT:
            n = nearest(G.hx, G.hy, 130, near, imin(6, l > 5 ? 5 : (l + 1) / 2 + 1));
            if (!n) { G.cd[w] = 6; continue; }
            for (int j = 0; j < n; j++) for (int i = 0; i < MAXF; i++) if (!G.f[i].on) {
                struct nut *f = &G.f[i]; struct enemy *e = &G.e[near[n - 1 - j]];
                f->on = 1; f->sx = G.hx; f->sy = G.hy; f->x = e->x + rnd_n(9 * FX) - 4 * FX; f->y = e->y + rnd_n(9 * FX) - 4 * FX;
                f->t = 0; f->r = (short)area(18 + 2 * l + (l > 5 ? 12 : 0)); f->dmg = (short)(16 + 8 * l);
                break;
            }
            cd = 110; sfx(Z_THROW); break;
        case I_BELL: ripple(G.hx, G.hy, area(46 + 8 * l), C_y, l > 5 ? 3 : 1, 8 + 6 * l); cd = 190; sfx(Z_BELL); break;
        case I_STAFF: {
            int r = area(32 + 3 * l);
            if (l < 6 && nearest(G.hx, G.hy, r + 14, near, 1)) G.sweep_a = angle_to(near[0], G.hx, G.hy); else G.sweep_a = G.aim;
            G.sweep = 14;
            NEAR(i, G.hx, G.hy, r + 16) {
                int dx = wdx(G.e[i].x, G.hx) / FX, dy = wdy(G.e[i].y, G.hy) / FX, rr = r + KIND[G.e[i].kind].r, a = iatan2(dy, dx);
                int off = (a - G.sweep_a) & 255; if (off > 128) off = 256 - off;
                if (dx * dx + dy * dy < rr * rr && (l > 5 || off < 44)) hit(i, 14 + 7 * l, icos(a), isin(a), 520);
            }
            cd = 62; sfx(Z_THROW); break; }
        }
        G.cd[w] = cd * HASTE[G.lv[I_MITTENS]] / 256 * 10 / (10 + G.perk[E_HASTE]);
    }
}

static void missiles(void) {
    for (int i = 0; i < MAXS; i++) if (G.s[i].on) {
        struct shot *s = &G.s[i];
        s->x = (s->x + s->vx) & (WWF - 1); s->y = (s->y + s->vy) & (WHF - 1); s->spin++;
        if (--s->life <= 0) { s->on = 0; continue; }
        if (s->kind == SH_ZAP) {
            if (far(s->x, s->y, G.hx, G.hy - 4 * FX) < 6) { hurt(s->dmg); s->on = 0; }
            continue;
        }
        NEAR(j, s->x, s->y, 20) {
            struct enemy *e = &G.e[j];
            int dx = wdx(e->x, s->x) / FX, dy = wdy(e->y - 4 * FX, s->y) / FX, rr = KIND[e->kind].r + 3;
            if (j == s->last || dx * dx + dy * dy >= rr * rr) continue;
            hit(j, s->dmg, s->vx * 4, s->vy * 4, 260); s->last = (short)j;
            bit(s->x, s->y, 2, s->kind == SH_SNOW ? C_i : C_y, 26);
            if (s->pierce) s->pierce--; else s->on = 0;
            break;
        }
    }
    for (int i = 0; i < MAXB; i++) if (G.c[i].on) {
        struct cane *c = &G.c[i];
        c->t++;
        if (c->t > 30) {
            int a = iatan2(wdy(G.hy - 5 * FX, c->y) / 16, wdx(G.hx, c->x) / 16), v = PXS(imin(220, 40 + c->t * 3));
            c->vx = icos(a) * v / 4096; c->vy = isin(a) * v / 4096;
            if (far(c->x, c->y, G.hx, G.hy) < 9 || c->t > 260) { c->on = 0; continue; }
        }
        c->x = (c->x + c->vx) & (WWF - 1); c->y = (c->y + c->vy) & (WHF - 1);
        NEAR(j, c->x, c->y, 24) {
            struct enemy *e = &G.e[j];
            int dx = wdx(e->x, c->x) / FX, dy = wdy(e->y, c->y) / FX, rr = area(8) + KIND[e->kind].r;
            if (!e->cd2 && dx * dx + dy * dy < rr * rr) { e->cd2 = 18; hit(j, c->dmg, c->vx * 4, c->vy * 4, 240); }
        }
    }
    for (int i = 0; i < MAXF; i++) if (G.f[i].on && ++G.f[i].t >= 34) {
        G.f[i].on = 0; blast(G.f[i].x, G.f[i].y, G.f[i].r, G.f[i].dmg, 420); ripple(G.f[i].x, G.f[i].y, G.f[i].r, C_a, 0, 0);
        bit(G.f[i].x, G.f[i].y, 8, C_o, 60); G.shake = imax(G.shake, 4); sfx(Z_BOOM);
    }
    for (int i = 0; i < MAXR; i++) if (G.r[i].on) {
        struct ring *r = &G.r[i];
        int was = r->r;
        r->r = (short)(r->r + (r->kind ? 3 : 2) + r->max / 60);
        if (r->kind) NEAR(j, r->x, r->y, r->r + 16) {
            int d = far(G.e[j].x, G.e[j].y, r->x, r->y);
            if (d < was || d >= r->r) continue;
            int a = angle_to(j, r->x, r->y), k = r->kind;
            hit(j, r->dmg, icos(a), isin(a), k == 2 ? 900 : 620);
            if (k == 3 && G.e[j].kind != K_SNUFFER) G.e[j].daze = 80;
        }
        if (r->r >= r->max) r->on = 0;
    }
}

/* --- The town --- */

static void shutter_out(int *x, int *y, int r) {   /* keep out of the houses */
    int col = (*x / FX) / 512, row;
    for (row = 0; row < 3; row++) {
        struct house *h = &G.h[row * 4 + col];
        int dx = wdx(*x, h->x) / FX, dy = wdy(*y, h->y) / FX, half = HH_FRAME[HH_FIRST[h->art]].w / 2 - 1 + r, deep = HH_FRAME[HH_FIRST[h->art]].h - 8;
        if (dx <= -half || dx >= half || dy <= -deep - r || dy >= -5) continue;
        int out = half - iabs(dx), down = -5 - dy, up = dy + deep + r;
        if (down <= out && down <= up) *y += down * FX; else if (up < out) *y -= up * FX; else *x += dx < 0 ? -out * FX : out * FX;
        *x &= WWF - 1; *y &= WHF - 1;
    }
}
static void build_town(void) {
    u8 order[NHOUSE];
    for (int i = 0; i < NHOUSE; i++) order[i] = (u8)i;
    for (int i = NHOUSE - 1; i > 0; i--) { int j = rnd_n(i + 1); u8 t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int i = 0; i < NHOUSE; i++) {
        struct house *h = &G.h[i];
        h->x = (256 + (i % 4) * 512 + rnd_n(161) - 80) * FX; h->y = (ROADY[i / 4] - 22) * FX;
        h->on = order[i]; h->art = (u8)(S_house_a + (order[i] + order[i] / 4) % 4); 
    }
    for (int i = NHOUSE - 1; i >= 0; i--) order[i] = (u8)i;
    for (int i = NHOUSE - 1; i > 0; i--) { int j = rnd_n(i + 1); u8 t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int i = 0; i < NHOUSE; i++) G.h[i].task = order[i];
    for (int i = 0; i < NPAL; i++) G.pals[i].kind = (u8)i;
    for (int i = NPAL - 1; i > 0; i--) { int j = rnd_n(i + 1); u8 t = G.pals[i].kind; G.pals[i].kind = G.pals[j].kind; G.pals[j].kind = t; }
}
static void light(int i) {
    struct house *h = &G.h[i];
    int again = h->snuffed;
    h->lit = 1; h->snuffed = 0; h->glow = 0; h->prog = 0; G.lit++; G.lit_at = G.t;
    ripple(h->x, h->y - 10 * FX, 150, C_y, 2, 30 + secs() / 6); ripple(h->x, h->y - 10 * FX, 110, C_c, 0, 0);
    bit(h->x, h->y - 14 * FX, 24, C_y, 60); G.shake = imax(G.shake, 10); G.flash = 8; sfx(Z_LIT);
    G.hold = 6; G.calm = 200;                      /* the jackpot: every light in view, and room to breathe */
    for (int j = 0; j < MAXG; j++) if (G.g[j].on && G.g[j].kind <= P_COMET && iabs(wdx(G.g[j].x, G.hx)) < 260 * FX && iabs(wdy(G.g[j].y, G.hy)) < 180 * FX) G.g[j].pull = 1;
    if (again) { say("LIT AGAIN!"); return; }
    heal(12);
    if (G.found < NPAL) {
        struct pal *p = &G.pals[G.found++];
        p->found = 1; p->x = h->x; p->y = h->y; p->cd = (short)(40 + G.found * 13); G.order++;
    }
    G.scene = HH_DOOR; G.door = i; G.sel = 0; G.card_t = 0;
}
static void knock(int door);          /* doors.h */
static void houses(void) {
    G.task[0] = 0; G.doing = -1;
    for (int i = 0; i < NHOUSE; i++) {
        struct house *h = &G.h[i];
        int d = far(G.hx, G.hy, h->x, h->y);
        if (h->lit) {
            int near[1], range = 105 + 30 * G.perk[E_WARM];
            if (h->glow < 60) h->glow++;
            if (h->cd-- <= 0) {
                h->cd = (short)(80 * 10 / (10 + 4 * G.perk[E_LAMPS]));
                if (d < 420 && nearest(h->x, h->y - 16 * FX, range, near, 1))
                    shoot(h->x, h->y - 16 * FX, angle_to(near[0], h->x, h->y - 16 * FX), 150, 12 + secs() / 12, 60, SH_GLOW, 1);
            }
            continue;
        }
        if (h->glow) h->glow--;
        if (h->t) h->t--;
        int plain = h->snuffed || G.boss, need = plain ? 110 : 36;             /* no time for games with him in town */
        if (d < 100) { G.doing = i; put_str(G.task, 0, sizeof G.task, plain ? "STAND ON THE STEP" : h->t ? "WAIT FOR THE LATCH" : "KNOCK ON THE DOOR"); }
        if (d < 20 && !h->t) { h->prog++; if (G.tick % 6 == 0) bit(h->x, h->y, 1, C_a, 20); if (h->prog >= need) { if (plain) light(i); else { knock(i); return; } } }
        else if (h->prog && G.tick % 3 == 0) h->prog--;
    }
    if (secs() % 45 == 40 && G.t % HZ == 0) {       /* the Steam Clock lets go */
        ripple(1024 * FX, 512 * FX, 130, C_i, 2, 40 + secs() / 5);
        if (far(G.hx, G.hy, 1024 * FX, 512 * FX) < 300) { sfx(Z_STEAM); G.shake = imax(G.shake, 6); }
    }
}
static void choir(void) {
    int near[1];
    for (int i = 0; i < G.found; i++) {
        struct pal *p = &G.pals[i];
        int at = (G.trail_at - (i + 1) * 9) & (TRAIL - 1), dx = wdx(G.trail[at][0], p->x), dy = wdy(G.trail[at][1], p->y);
        p->x = (p->x + dx / 6) & (WWF - 1); p->y = (p->y + dy / 6) & (WHF - 1);
        if (iabs(dx) > 40) p->face = dx < 0;
        if (p->cd-- > 0) continue;
        p->cd = (short)(110 * 10 / (10 + 4 * G.perk[E_CHOIR]));
        if (nearest(p->x, p->y, 95, near, 1)) shoot(p->x, p->y - 8 * FX, angle_to(near[0], p->x, p->y - 8 * FX), 120, (9 + secs() / 16) * (10 + 5 * G.perk[E_PALS]) / 10, 50, SH_NOTE, 0);
    }
    G.fam_a += 2;
    for (int i = 0; i < G.nfam; i++) {
        int a = (G.fam_a + i * 256 / G.nfam) & 255, x = G.hx + icos(a) * 46 / 16, y = G.hy + isin(a) * 34 / 16;
        if (G.fam_cd[i]-- > 0) continue;
        NEAR(j, x, y, 26) {
            struct enemy *e = &G.e[j];
            int dx = wdx(e->x, x) / FX, dy = wdy(e->y, y) / FX, rr = 12 + KIND[e->kind].r;
            if (dx * dx + dy * dy >= rr * rr) continue;
            blast(x, y, 20, 24 + secs() / 8, 500); ripple(x, y, 20, C_q, 0, 0); G.fam_cd[i] = 40; break;
        }
    }
}

static void collect(void) {
    int reach = 24 * (10 + 4 * G.lv[I_MISTLETOE] + 4 * G.perk[E_REACH]) / 10;
    for (int i = 0; i < MAXG; i++) if (G.g[i].on) {
        struct gem *g = &G.g[i];
        g->t++;
        int dx = wdx(G.hx, g->x), dy = wdy(G.hy - 4 * FX, g->y);
        if (iabs(dx) > 400 * FX) { if (g->t > 3600 && g->kind <= P_COMET) g->on = 0; if (!g->pull) continue; }
        int d = (int)isqrt((u32)((dx / FX) * (dx / FX) + (dy / FX) * (dy / FX)));
        if (g->kind <= P_COMET && !g->pull && d < reach) g->pull = 1;
        if (g->pull) {
            int a = iatan2(dy / 16, dx / 16), v = PXS(imin(300, 60 + g->pull * 8));
            if (g->pull < 60) g->pull++;
            g->x = (g->x + icos(a) * v / 4096) & (WWF - 1); g->y = (g->y + isin(a) * v / 4096) & (WHF - 1);
        }
        if (d >= (g->pull ? 8 : 12)) continue;
        g->on = 0;
        if (g->kind <= P_COMET) { gain(g->worth); sfx(Z_GEM); continue; }
        sfx(Z_PICK); ripple(G.hx, G.hy, 30, C_c, 0, 0);
        switch (g->kind) {
        case P_COCOA: heal(30); say("COCOA"); break;
        case P_MISTLETOE: for (int j = 0; j < MAXG; j++) if (G.g[j].on && G.g[j].kind <= P_COMET) G.g[j].pull = 1; say("EVERY LIGHT COMES TO YOU"); break;
        case P_CRACKER: blast(G.hx, G.hy, 190, 60 + secs() / 2, 900); ripple(G.hx, G.hy, 190, C_y, 0, 0); G.flash = 12; G.shake = 26; sfx(Z_BOOM); say("BANG! EVERYBODY GETS A HAT"); break;
        case P_GIFT: G.pending++; say("A PRESENT, FOR YOU"); break;
        case P_SLED: G.sled = 6 * HZ; sfx(Z_SLED); say("HOLD ON!"); break;
        case P_BAUBLE: if (G.nfam < 3) { G.fam[G.nfam++] = g->worth; say("CAUGHT! IT IS ON YOUR SIDE NOW"); } break;
        }
    }
}

/* --- The Snuffer --- */

static int life_cell(int x, int y) { return G.frost[y & (FH - 1)][x & (FW - 1)] & 1; }
static void frost_step(void) {              /* Conway's rules, on a town that wraps */
    int n = 0;
    if (!G.frost_n) return;
    for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) {
        int c = life_cell(x - 1, y - 1) + life_cell(x, y - 1) + life_cell(x + 1, y - 1) + life_cell(x - 1, y) + life_cell(x + 1, y)
              + life_cell(x - 1, y + 1) + life_cell(x, y + 1) + life_cell(x + 1, y + 1);
        if (c == 3 || (c == 2 && (G.frost[y][x] & 1))) G.frost[y][x] |= 2;
    }
    for (int i = 0; i < NHOUSE; i++) if (G.h[i].lit) {        /* lit houses melt it */
        int hx = G.h[i].x / FX / FROST, hy = G.h[i].y / FX / FROST;
        for (int y = -10; y <= 10; y++) for (int x = -10; x <= 10; x++) if (x * x + y * y < 100) G.frost[(hy + y) & (FH - 1)][(hx + x) & (FW - 1)] = 0;
    }
    for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) { G.frost[y][x] = (u8)((G.frost[y][x] >> 1) & 1); n += G.frost[y][x]; }
    G.frost_n = n;
}
static void glider(int x, int y, int dx, int dy) {
    static const u8 P[5][2] = {{1, 0}, {2, 1}, {0, 2}, {1, 2}, {2, 2}};
    int cx = x / FX / FROST, cy = y / FX / FROST;
    for (int i = 0; i < 5; i++) G.frost[(cy + (dy < 0 ? -P[i][1] : P[i][1])) & (FH - 1)][(cx + (dx < 0 ? -P[i][0] : P[i][0])) & (FW - 1)] = 1;
    G.frost_n += 5;
}
static void boss_arrives(void) {
    int i, x, y;
    for (i = 0; i < MAXE; i++) if (G.e[i].on && G.e[i].kind < K_DRIFT) { G.e[i].on = 0; G.crowd--; bit(G.e[i].x, G.e[i].y, 1, C_i, 20); }
    edge_of_view(&x, &y);
    i = add(K_SNUFFER, x, G.hy - G.vh / 5 * FX);
    if (i < 0) return;
    G.e[i].x = G.hx; G.e[i].hp = G.boss_max = 9000 + 420 * G.level + 500 * (NHOUSE - G.lit); G.boss = i + 1; G.boss_state = B_IN; G.boss_t = 0;
    G.shake = 40; G.dark = 60; say("THE SNUFFER"); sfx(Z_BOSS);
}
static void boss_step(void) {
    struct enemy *e = &G.e[G.boss - 1];
    int d = far(e->x, e->y, G.hx, G.hy), a = iatan2(wdy(G.hy, e->y) / 16, wdx(G.hx, e->x) / 16), v = 0, angry = e->hp < G.boss_max / 2;
    G.boss_t++;
    e->face = wdx(G.hx, e->x) < 0;
    switch (G.boss_state) {
    case B_IN: if (G.boss_t > 110) { G.boss_state = B_WALK; G.boss_t = 0; } break;
    case B_WALK:
        v = angry ? 34 : 27;
        if (d > 330) { int x, y; edge_of_view(&x, &y); e->x = x; e->y = y; }
        if (G.boss_t < (angry ? 110 : 170)) break;
        G.boss_t = 0; G.boss_plan++;
        switch (G.boss_plan & 3) {
        case 0: G.boss_state = B_CALL; break;
        case 1: G.boss_state = B_FROST; break;
        case 2: G.boss_state = B_WARN; break;
        default: {
            int best = -1, bd = 1 << 20;
            for (int i = 0; i < NHOUSE; i++) if (G.h[i].lit) { int q = far(e->x, e->y, G.h[i].x, G.h[i].y); if (q < bd) { bd = q; best = i; } }
            if (best < 0) { G.boss_state = B_WARN; break; }
            G.boss_state = B_SNUFF; G.boss_goal = best;
            int n = put_str(G.toast, 0, sizeof G.toast, "HE IS GOING FOR "); put_str(G.toast, n, sizeof G.toast, DOOR[G.h[best].on].name); G.toast_t = 210;
        } }
        break;
    case B_SNUFF: {
        struct house *h = &G.h[G.boss_goal];
        if (!h->lit || G.boss_t > 900) { G.boss_state = B_WALK; G.boss_t = 0; break; }
        if (far(e->x, e->y, h->x, h->y) > 16) { v = 58; a = iatan2(wdy(h->y, e->y) / 16, wdx(h->x, e->x) / 16); break; }
        if (h->hard++ < (u8)(120 + 40 * imin(3, G.perk[E_SHUTTER]))) break;
        h->hard = 0; h->lit = 0; h->snuffed = 1; h->prog = 0; G.lit--; G.dark = 40; sfx(Z_SNUFF); say("SNUFFED OUT. LIGHT IT AGAIN!");
        e->hp = imin(G.boss_max, e->hp + G.boss_max / 16); G.boss_state = B_WALK; G.boss_t = 0;
        break; }
    case B_FROST:
        if (G.boss_t == 30) {
            int n = angry ? 6 : 4;
            for (int i = 0; i < n; i++) { int b = a + (i - n / 2) * 24; glider(e->x + icos(b) * 3, e->y + isin(b) * 3, icos(b), isin(b)); }
            for (int i = 0; i < (angry ? 14 : 9); i++) shoot(e->x, e->y - 20 * FX, i * 256 / (angry ? 14 : 9) + G.boss_plan * 7, 62, 14, 190, SH_ZAP, 0);
            sfx(Z_STEAM);
        }
        if (G.boss_t > 70) { G.boss_state = B_WALK; G.boss_t = 0; }
        break;
    case B_WARN:
        if (G.boss_t == 1) { G.boss_vx = icos(a) * PXS(175) / 4096; G.boss_vy = isin(a) * PXS(175) / 4096; sfx(Z_BELL); }
        if (G.boss_t > 42) { G.boss_state = B_CHARGE; G.boss_t = 0; G.shake = 10; }
        break;
    case B_CHARGE:
        e->x = (e->x + G.boss_vx) & (WWF - 1); e->y = (e->y + G.boss_vy) & (WHF - 1);
        if (G.boss_t % 4 == 0) bit(e->x, e->y, 2, C_i, 30);
        if (G.boss_t > 56) { G.boss_state = B_WALK; G.boss_t = 0; }
        break;
    case B_CALL:
        if (G.boss_t == 20) {
            int n = angry ? 22 : 14;
            for (int i = 0; i < n; i++) add(i % 5 == 0 ? K_NUT : i & 1 ? K_COAL : K_FLURRY, e->x + icos(i * 256 / n) * 4, e->y + isin(i * 256 / n) * 4);
            sfx(Z_BOSS); G.shake = 10;
        }
        if (G.boss_t > 60) { G.boss_state = B_WALK; G.boss_t = 0; }
        break;
    }
    e->x = (e->x + icos(a) * PXS(v) / 4096) & (WWF - 1); e->y = (e->y + isin(a) * PXS(v) / 4096) & (WHF - 1);
}

static void crowd(void) {
    for (int i = 0; i < MAXE; i++) if (G.e[i].on) {
        struct enemy *e = &G.e[i];
        const struct kind *k = &KIND[e->kind];
        if (e->flash) e->flash--;
        if (e->bite) e->bite--;
        if (e->cd) e->cd--;
        if (e->cd2) e->cd2--;
        e->t++;
        if (e->kx || e->ky) { e->x += e->kx; e->y += e->ky; e->kx = e->kx * 13 / 16; e->ky = e->ky * 13 / 16; }
        int dx = wdx(G.hx, e->x), dy = wdy(G.hy, e->y);
        if (e->kind != K_SNUFFER) {
            if (iabs(dx) > (G.vw / 2 + 90) * FX || iabs(dy) > (G.vh / 2 + 90) * FX) {
                int x, y; edge_of_view(&x, &y); e->x = x; e->y = y; continue;
            }
            if (e->daze) e->daze--;
            else {
                if (((i ^ G.tick) & 3) == 0) {
                    int a = iatan2(dy / 16, dx / 16), v = PXS(k->speed);
                    if (e->kind == K_FLURRY) a += isin(e->t * 3) * 34 / 4096;
                    if (e->kind == K_WREATH || e->kind == K_DRIFT) v = v * (e->t % 240 < 60 ? 26 : 8) / 10;
                    if (e->kind == K_FRUITCAKE) v = e->t % 90 < 45 ? v * 2 : 0;
                    if (e->kind == K_COAL) v = (e->t & 31) < 18 ? v * 3 / 2 : 0;
                    e->dx = icos(a) * v / 4096; e->dy = isin(a) * v / 4096; e->face = dx < 0;
                }
                e->x += e->dx; e->y += e->dy;
            }
            for (int j = G.next[i], n = 0; j >= 0 && n < 5; j = G.next[j], n++) if (G.e[j].on) {   /* elbow room */
                int ax = wdx(e->x, G.e[j].x), ay = wdy(e->y, G.e[j].y), rr = (k->r + KIND[G.e[j].kind].r) * FX * 3 / 4;
                if (iabs(ax) + iabs(ay) >= rr) continue;
                int px = ax < 0 ? -50 : 50, py = ay < 0 ? -50 : 50;
                e->x += px; e->y += py; if (G.e[j].kind != K_SNUFFER) { G.e[j].x = (G.e[j].x - px) & (WWF - 1); G.e[j].y = (G.e[j].y - py) & (WHF - 1); }
            }
            e->x &= WWF - 1; e->y &= WHF - 1;
            if (e->kind != K_FLURRY) shutter_out(&e->x, &e->y, 0);
        }
        e->x &= WWF - 1; e->y &= WHF - 1;
        dx /= FX; dy /= FX;
        int rr = k->r + (G.sled ? 14 : 5);
        if (dx * dx + dy * dy >= rr * rr || (G.boss && i == G.boss - 1 && G.boss_state == B_IN)) continue;
        if (G.sled) { if (!e->cd2) { e->cd2 = 20; hit(i, 60 + secs() / 2, -dx * 200, -dy * 200, 900); G.shake = imax(G.shake, 3); } }
        else if (!e->bite && !e->daze) { e->bite = 40; hurt(k->dmg + k->dmg * heat() / 700); }
    }
}
static void spawns(void) {
    int t = heat(), want = imin(MAXE - 40, 12 + t * 46 / 100 + G.lit * 3);
    if (G.boss) want = 60;
    if (G.calm > 0 && (--G.calm & 3)) return;
    if (G.elites < 3 && G.lit >= 3 * (G.elites + 1) && secs() >= 95 + 100 * G.elites && !G.boss) {     /* one for every three houses */
        int x, y; edge_of_view(&x, &y);
        if (add(K_DRIFT + G.elites, x, y) >= 0) { say(ELITE[G.elites]); G.elites++; sfx(Z_BOSS); G.shake = 20; }
    }
    if (--G.spawn_cd <= 0) {
        G.spawn_cd = 18;
        for (int n = 2 + t / 45; n > 0 && G.crowd < want; n--) {
            int x, y, r = rnd_n(100), k = K_SNOWLING;
            if (t > 25 && r < 22) k = K_FLURRY;
            else if (t > 60 && r < 42) k = K_COAL;
            else if (t > 110 && r < 68) k = K_GINGER;
            else if (t > 190 && r < 80) k = K_PUDDING;
            else if (t > 280 && r < 92) k = K_NUT;
            edge_of_view(&x, &y); add(k, x, y);
        }
    }
    if (--G.flock_cd <= 0 && !G.boss) {
        int x, y; edge_of_view(&x, &y); G.flock_cd = 35 * HZ;
        for (int n = 12 + t / 25; n > 0; n--) { int fx = x + rnd_n(50 * FX) - 25 * FX, fy = y + rnd_n(50 * FX) - 25 * FX; add(K_FLURRY, fx, fy); }
    }
    if (--G.pickup_cd <= 0) {
        int a = rnd_n(256), r = rnd_n(10), k = r < 4 + 2 * G.perk[E_COCOA] ? P_COCOA : r < 8 ? P_MISTLETOE : P_CRACKER;
        drop(G.hx + icos(a) * 7, G.hy + isin(a) * 5, k, 0); G.pickup_cd = 20 * HZ;
    }
    if (--G.sled_cd <= 0) { int a = rnd_n(256); drop(G.hx + icos(a) * 9, G.hy + isin(a) * 6, P_SLED, 0); G.sled_cd = 75 * HZ * 10 / (10 + 6 * G.perk[E_SLEDS]); }
}

/* --- Cards --- */

static int full(int from, int to) { int n = 0; for (int i = from; i < to; i++) n += G.lv[i] > 0; return n >= 4; }
static int can(int i) {
    if (i < I_WEAPONS) return G.lv[i] ? G.lv[i] < 5 || (G.lv[i] == 5 && G.lv[i + 8]) : !full(0, I_WEAPONS);
    return G.lv[i] ? G.lv[i] < 5 : !full(I_WEAPONS, I_N);
}
static void deal(void) {
    G.offers = 0;
    for (int i = 0; i < I_WEAPONS && G.offers < 3; i++) if (G.lv[i] == 5 && G.lv[i + 8]) G.offer[G.offers++] = (u8)i;
    for (int tries = 0; tries < 90 && G.offers < 3; tries++) {
        int i = rnd_n(I_N), dup = 0;
        for (int j = 0; j < G.offers; j++) dup |= G.offer[j] == i;
        if (!dup && can(i)) G.offer[G.offers++] = (u8)i;
    }
    if (!G.offers) G.offer[G.offers++] = I_N;             /* nothing left to learn: cocoa */
    G.scene = HH_CARDS; G.sel = 0; G.card_t = 0; sfx(Z_LEVEL);
}
static void take(int n) {
    int i = G.offer[n];
    G.pending--; G.scene = HH_PLAY; G.safe = imax(G.safe, 60);
    if (i >= I_N) { heal(30); return; }
    G.lv[i]++;
    if (i < I_WEAPONS && G.lv[i] == 6) { say(ITEM[i].best); G.flash = 14; ripple(G.hx, G.hy, 120, C_y, 2, 60); sfx(Z_LIT); }
    if (i == I_COCOA) { G.maxhp += 20; heal(20); }
}
static void open_door(int side) {
    const struct door *d = &DOOR[G.h[G.door].on];
    int e = side ? d->eb : d->ea;
    G.perk[e]++; G.scene = HH_PLAY; G.safe = 60;
    if (e == E_FEAST) { G.maxhp += 20; G.hp = G.maxhp; }
    if (e == E_LEARN) G.pending++;
    if (e == E_REVIVE) G.revive++;
    if (G.lit >= NHOUSE && !G.late) { G.late = 1; say("EVERY WINDOW IS LIT"); }
}

/* --- One tick --- */

static void begin(int hero) {
    int keep[] = {G.best, G.wins, G.nights, G.sound_off, G.seen, G.vw, G.vh, G.bot, G.tick, G.it, G.ib, G.il, G.ir, G.by_touch};
    u32 seed = G.seed, held = G.held;
    zero(&G, sizeof G);
    G.best = keep[0]; G.wins = keep[1]; G.nights = keep[2] + 1; G.sound_off = keep[3]; G.seen = keep[4]; G.vw = keep[5]; G.vh = keep[6]; G.bot = keep[7]; G.tick = keep[8]; G.it = keep[9]; G.ib = keep[10]; G.il = keep[11]; G.ir = keep[12]; G.by_touch = keep[13];
    G.seed = seed; G.held = G.was = held; G.dirty = 1;
    G.hero = hero; G.hx = 1140 * FX; G.hy = 520 * FX; G.maxhp = G.hp = HERO[hero].hp; G.level = 1; G.aim = 64; G.lv[HERO[hero].weapon] = 1;
    G.camx = G.hx; G.camy = G.hy; G.flock_cd = 45 * HZ; G.pickup_cd = 14 * HZ; G.sled_cd = 50 * HZ; G.calm = 90; G.safe = 90; G.doing = -1; G.street_id = -1;
    for (int i = 0; i < TRAIL; i++) { G.trail[i][0] = G.hx; G.trail[i][1] = G.hy; }
    for (int i = 0; i < 3; i++) G.fam_cd[i] = i * 12;
    build_town();
G.h[6].x = 1236 * FX;
    for (int i = 0; i < NHOUSE; i++) if (G.h[i].task == M_BRICKS) { G.h[i].task = G.h[6].task; G.h[6].task = M_BRICKS; break; }      /* the first door is close, and everybody knows Bricks */
    for (int i = 0; i < 12; i++) { int j = add(K_SNOWLING, G.hx - (90 + i % 4 * 14) * FX, G.hy + (i / 4 * 22 - 22 + i % 2 * 8) * FX); if (j >= 0) G.e[j].hp = 5; }
    G.scene = HH_PLAY; say("LIGHT TWELVE HOUSES");
}
static void walk(void) {
    int mx = G.stick_x, my = G.stick_y, l;
    if (G.held & HH_LEFT) mx = -256;
    if (G.held & HH_RIGHT) mx = 256;
    if (G.held & HH_UP) my = -256;
    if (G.held & HH_DOWN) my = 256;
    if (G.touch_on) { mx = (G.touch_x - G.touch_ox) * 12; my = (G.touch_y - G.touch_oy) * 12; }
    l = (int)isqrt((u32)(mx * mx + my * my));
    if (l < 40) mx = my = 0; else if (l > 256) { mx = mx * 256 / l; my = my * 256 / l; }
    int v = PXS(55) * HERO[G.hero].speed / 100 * (100 + 8 * G.lv[I_BOOTS] + 8 * G.perk[E_SPEED]) / 100, soft = G.sled ? 10 : 3;
    if (G.sled) { v = PXS(130); G.sled--; if (!G.sled) G.safe = 45; if (!mx && !my) { mx = icos(G.aim) / 16; my = isin(G.aim) / 16; } }
    if (G.frost[(G.hy / FX / FROST) & (FH - 1)][(G.hx / FX / FROST) & (FW - 1)] & 1) { v = v * 6 / 10; if (++G.chill % 30 == 0) hurt(6); }
    G.hvx += (mx * v / 256 - G.hvx) / soft; G.hvy += (my * v / 256 - G.hvy) / soft;
    if (!mx && iabs(G.hvx) < 8) G.hvx = 0;
    if (!my && iabs(G.hvy) < 8) G.hvy = 0;
    G.hx = (G.hx + G.hvx) & (WWF - 1); G.hy = (G.hy + G.hvy) & (WHF - 1);
    shutter_out(&G.hx, &G.hy, 4);
    if (mx || my) {
        G.aim = iatan2(my, mx); G.walk++; if (iabs(mx) > 40) G.flip = mx < 0;
        if (G.tick % 2 == 0) { G.trail_at = (G.trail_at + 1) & (TRAIL - 1); G.trail[G.trail_at][0] = G.hx; G.trail[G.trail_at][1] = G.hy; }
    } else G.walk = 0;
    for (int i = 0, id = -1; i < 4; i++) {                 /* which street is this? */
        if (iabs(wdx(G.hx, i * 512 * FX)) < 30 * FX) id = i;
        if (i < 3 && iabs(wdy(G.hy, ROADY[i] * FX)) < 30 * FX && id < 0) id = 4 + i;
        if (i == 3 && id >= 0 && id != G.street_id) { G.street_id = id; G.street_t = 150; put_str(G.street, 0, sizeof G.street, id < 4 ? AVENUE[id] : ROAD[id - 4]); }
    }
}
static void night(void) {
    if (G.hold) { G.hold--; return; }
    if (G.end_t) {
        if (++G.end_t == 100) {
            int won = G.boss_state == B_DEAD, score = G.lit * 100 + G.kills / 10 + won * 500;
            G.scene = won ? HH_DAWN : HH_LOST; G.card_t = 0; G.sel = 0; G.dirty = 1;
            if (score > G.best) G.best = score;
            if (won) G.wins++;
        }
    } else {
        G.t++;
        walk();
        if (G.hurt) G.hurt--;
        if (G.safe) G.safe--;
        if (G.lv[I_COCOA] && G.t % (300 / G.lv[I_COCOA]) == 0) heal(1);
    }
    index_crowd();
    if (!G.end_t) { weapons(); choir(); houses(); }
    missiles();
    if (G.boss) boss_step();
    crowd();
    if (!G.end_t) { spawns(); collect(); }
    if (G.sweep) G.sweep--;
    if (G.frost_n && ++G.frost_cd >= 11) { G.frost_cd = 0; frost_step(); }
    if (!G.boss && G.boss_state == B_IN && G.scene == HH_PLAY && !G.end_t && (G.t >= MIDNIGHT || (G.late && ++G.late > 240))) boss_arrives();
    for (int i = 0; i < MAXP; i++) if (G.p[i].life) {
        struct part *p = &G.p[i];
        p->life--; p->x = (p->x + p->vx) & (WWF - 1); p->y = (p->y + p->vy) & (WHF - 1); p->vx = p->vx * 15 / 16; p->vy = p->vy * 15 / 16;
    }
    for (int i = 0; i < MAXPOP; i++) if (G.pops[i].on) { G.pops[i].y -= 70; if (--G.pops[i].t <= 0) G.pops[i].on = 0; }
    G.camx = (G.camx + (wdx(G.hx, G.camx) + G.hvx * 14) / 10) & (WWF - 1); G.camy = (G.camy + (wdy(G.hy, G.camy) + G.hvy * 14) / 10) & (WHF - 1);
    if (G.scene == HH_PLAY && G.pending && !G.end_t) deal();
}
/* bot.h: plays the whole game, through the same stick and buttons as you. It must not touch the random numbers. */

static int bot_worth(int i) {
    if (i >= I_N) return 0;
    if (i < I_WEAPONS) return G.lv[i] == 5 ? 100 : G.lv[i] ? 60 + G.lv[i] * 4 : 50;
    int w = i - 8;
    if (!G.lv[i] && G.lv[w]) return 72;
    return i == I_TINSEL || i == I_MITTENS ? 52 : i == I_COCOA || i == I_BOOTS ? 48 : 40;
}
static int bot_danger(int x, int y) {
    int sum = 0, nerve = G.hp * 2 > G.maxhp ? 19 : G.hp * 4 > G.maxhp ? 26 : 34;
    NEAR(i, x, y, 40) {
        struct enemy *e = &G.e[i];
        int d = far(e->x, e->y, x, y) - KIND[e->kind].r;
        if (d < nerve) sum += (nerve - imax(0, d)) * (nerve - imax(0, d)) * (e->kind >= K_DRIFT ? 4 : 1);
    }
    for (int i = 0; i < MAXS; i++) if (G.s[i].on && G.s[i].kind == SH_ZAP) { int d = far(G.s[i].x, G.s[i].y, x, y); if (d < 16) sum += (16 - d) * 90; }
    if (life_cell(x / FX / FROST, y / FX / FROST)) sum += 700;
    return sum;
}
static void bot_play(void) {
    G.stick_x = G.stick_y = 0; G.held = 0; G.touch_on = 0;
    if (G.scene == HH_GAME) return;             /* doors.h plays those */
    if (G.scene != HH_PLAY) {
        int pick = 0;
        if (G.card_t < 40 || (G.tick & 15)) return;
        if (G.scene == HH_CARDS) { for (int i = 1; i < G.offers; i++) if (bot_worth(G.offer[i]) > bot_worth(G.offer[pick])) pick = i; }
        else if (G.scene == HH_DOOR) pick = G.lit & 1;
        else if (G.scene == HH_PICK) { G.sel = G.nights % NHERO; G.held = HH_A; return; }
        else { G.held = G.card_t > 200 || G.scene == HH_TITLE ? HH_A : 0; return; }
        G.held = HH_1 << pick;
        return;
    }
    if (G.tick % 6) { G.stick_x = icos(G.bot_way) / 16; G.stick_y = isin(G.bot_way) / 16; if (G.bot_way < 0) G.stick_x = G.stick_y = 0; return; }
    int gx = G.hx, gy = G.hy, best = -1, bd = 1 << 20, stay = 0;
    for (int i = 0; i < NHOUSE; i++) if (!G.h[i].lit) {
        int d = far(G.hx, G.hy, G.h[i].x, G.h[i].y) - G.h[i].prog;
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0) {
        struct house *h = &G.h[best];
        gx = h->x; gy = h->y;
stay = bd < 14;
        int away = wdy(G.hy, h->y) / FX, side = wdx(G.hx, h->x) / FX;                /* the door is round the front */
        if (away < -6 && away > -90 && iabs(side) < 46 && iabs(wdx(gx, h->x)) < 40 * FX) { gx = h->x + (side < 0 ? -60 : 60) * FX; gy = away < -50 ? G.hy : h->y; }
    } else if (G.boss) { gx = G.e[G.boss - 1].x; gy = G.e[G.boss - 1].y; stay = far(gx, gy, G.hx, G.hy) < 80; }
    int kd = 1 << 20, bold = G.t - G.lit_at > 25 * HZ && G.hp * 2 > G.maxhp;      /* light and presents on the way */
    for (int i = 0; i < MAXG; i++) if (G.g[i].on && !G.g[i].pull) {
        int d = far(G.g[i].x, G.g[i].y, G.hx, G.hy), w = G.g[i].kind > P_COMET ? 150 : 40;
        if (G.g[i].kind == P_COCOA && G.hp * 2 < G.maxhp) w = 320;
        if (!bold && d < w && d < kd && !(stay && d > 24)) { kd = d; gx = G.g[i].x; gy = G.g[i].y; }
    }
    if (kd < 1 << 20) stay = 0;
    int pull = bold ? 14 : 5, goal = iatan2(wdy(gy, G.hy) / 16, wdx(gx, G.hx) / 16), low = bot_danger(G.hx, G.hy) * 2 + (stay ? 0 : 128 * pull), fear = G.hp * 3 < G.maxhp ? 3 : 1;
    int pick = -1;
    low *= fear;
    for (int k = 0; k < 16; k++) {
        int a = k * 16, off = (a - goal) & 255, cost;
        if (off > 128) off = 256 - off;
        cost = (bot_danger(G.hx + icos(a), G.hy + isin(a)) + bot_danger(G.hx + icos(a) * 2, G.hy + isin(a) * 2)) * fear + off * (stay ? 1 : pull) + (stay ? 60 : 0);
        if (cost < low) { low = cost; pick = a; }
    }
    G.bot_way = pick;
    G.stick_x = pick < 0 ? 0 : icos(pick) / 16; G.stick_y = pick < 0 ? 0 : isin(pick) / 16;
}
/* doors.h: behind each door is one of our other games, fifteen seconds of it. Win and the house lights.
 * While you play, the clock runs at half speed and the crowd comes up the path. Random numbers are allowed here.
 */
#define MW 176                  /* the little screen, in art pixels */
#define MH 112
#define SC 16                   /* the boards of Snake and Toroid */
#define SR 10

static const struct mini_of { const char *name, *how; short secs; u8 need, hearts; } MINI[NHOUSE] = {
    [M_BRICKS]   = {"BRICKS", "LEFT AND RIGHT. BREAK EIGHT", 30, 8, 2},
    [M_SNAKE]    = {"SNAKE", "STEER THE CAROL TO FIVE NOTES", 30, 5, 1},
    [M_TOROID]   = {"TOROID", "KEEP OFF THE PALE SQUARES", 13, 0, 1},
    [M_HAMURAPI] = {"HAMURAPI", "FEED EVERYBODY, WASTE NOTHING", 24, 3, 2},
    [M_JOSHEMON] = {"JOSHEMON", "PICK WHAT BEATS IT, THEN CATCH IT", 28, 3, 2},
    [M_MIRAGE]   = {"MIRAGE", "UP TO JUMP THE GAPS", 13, 0, 2},
    [M_RINGTAILS]= {"RINGTAILS", "THE FLOOR CRUMBLES. KEEP MOVING", 11, 0, 1},
    [M_VICE]     = {"VANCOUVER VICE", "LEFT AND RIGHT. LOSE THE COPS", 13, 0, 2},
    [M_KEYRATE]  = {"KEYRATE", "TYPE THE ARROWS, FAST", 14, 10, 0},
    [M_CODA]     = {"CODA", "NAME THE CAROL", 24, 2, 2},
    [M_PATOIS]   = {"PATOIS", "WHO SAYS MERRY CHRISTMAS LIKE THIS?", 24, 2, 2},
    [M_GASTOWN]  = {"GASTOWN", "PRESS IN THE GREEN, THREE TIMES", 20, 3, 3},
};
static const char *const CAROL[10][2] = {
    {"DASHING THROUGH THE SNOW", "JINGLE BELLS"}, {"ALL IS CALM, ALL IS BRIGHT", "SILENT NIGHT"}, {"FA LA LA LA LA", "DECK THE HALLS"},
    {"LET EARTH RECEIVE HER KING", "JOY TO THE WORLD"}, {"BRIGHTLY SHONE THE MOON THAT NIGHT", "GOOD KING WENCESLAS"}, {"O TIDINGS OF COMFORT AND JOY", "GOD REST YE MERRY"},
    {"THE RUNNING OF THE DEER", "THE HOLLY AND THE IVY"}, {"NOW BRING US SOME FIGGY PUDDING", "WE WISH YOU A MERRY XMAS"}, {"FIVE GOLD RINGS", "THE TWELVE DAYS"}, {"O COME LET US ADORE HIM", "O COME ALL YE FAITHFUL"},
};
static const char *const TONGUE[10][2] = {
    {"JOYEUX NOEL", "FRENCH"}, {"FELIZ NAVIDAD", "SPANISH"}, {"FROHE WEIHNACHTEN", "GERMAN"}, {"BUON NATALE", "ITALIAN"}, {"GOD JUL", "SWEDISH"},
    {"MELE KALIKIMAKA", "HAWAIIAN"}, {"NADOLIG LLAWEN", "WELSH"}, {"HYVAA JOULUA", "FINNISH"}, {"VROLIJK KERSTFEEST", "DUTCH"}, {"FELIZ NATAL", "PORTUGUESE"},
};
static const char *const KINDS[3] = {"SNOW", "SPARK", "HOLLY"};      /* snow puts out sparks, sparks burn holly, holly holds back snow */

static int cell_at(int x, int y) { return ((y + SR) % SR) * SC + (x + SC) % SC; }
static int alive_next(int i) {
    int x = i % SC, y = i / SC, n = 0;
    for (int b = -1; b <= 1; b++) for (int a = -1; a <= 1; a++) if (a || b) n += G.m.board[cell_at(x + a, y + b)];
    return n == 3 || (n == 2 && G.m.board[i]);
}
static int roof_gap(int k) { return k > 3 && k % 3 == 1 && k % 7 != 2; }        /* roofs are 30 wide; is this one missing? */
static void ask(void) {                     /* a question with three answers, for Hamurapi, Coda and Patois */
    struct mini *m = &G.m;
    m->sel = 0; m->show = 0; m->ans = rnd_n(3);
    if (m->id == M_HAMURAPI) {
        m->a = 11 + rnd_n(20); m->b = 2 + (m->n > 1); m->c = m->a * m->b + 12 + rnd_n(30);     /* guests, puddings each, puddings */
        int v[3] = {m->a * m->b, m->a * m->b - 4 - rnd_n(8), m->c};
        for (int i = 0; i < 3; i++) m->opt[(m->ans + i) % 3] = (short)v[i];
        return;
    }
    int q; do q = rnd_n(10); while (m->used >> q & 1);
    m->used |= 1 << q; m->a = q;
    m->opt[m->ans] = (short)q;
    m->opt[(m->ans + 1) % 3] = (short)((q + 1 + rnd_n(4)) % 10); m->opt[(m->ans + 2) % 3] = (short)((q + 5 + rnd_n(4)) % 10);
}
static void snake_food(void) { struct mini *m = &G.m; for (int ok = 0; !ok;) { m->a = rnd_n(SC); m->b = rnd_n(SR); ok = 1; for (int i = 0; i < m->len; i++) ok &= m->list[i] != m->b * SC + m->a; } }
static void ball_up(void) { struct mini *m = &G.m; m->bx = m->x; m->by = 88 * FX; m->vx = (rnd_n(2) ? 1 : -1) * PXS(50); m->vy = -PXS(105); }
static void wild(void) { G.m.a = rnd_n(3); G.m.ans = (G.m.a + 2) % 3; G.m.sel = 0; G.m.show = 0; }

static void knock(int door) {
    struct mini *m = &G.m;
    int easier = imin(3, G.h[door].tries);
    zero(m, sizeof *m);
    m->id = G.h[door].task; m->hp = MINI[m->id].hearts + (easier > 1); m->need = imax(1, MINI[m->id].need - easier);
    m->total = m->t = MINI[m->id].secs * HZ - (MINI[m->id].need ? 0 : easier * 2 * HZ);
    G.scene = HH_GAME; G.door = door; G.card_t = 0; sfx(Z_BELL);
    m->was = 0xffff;
    switch (m->id) {
    case M_BRICKS: m->x = MW / 2 * FX; for (int i = 0; i < 24; i++) m->board[i] = (u8)(1 + i / 8); ball_up(); break;
    case M_SNAKE: m->len = 3; m->dir = 0; for (int i = 0; i < 3; i++) m->list[i] = (short)(5 * SC + 5 - i); snake_food(); break;
    case M_TOROID: m->x = 8; m->y = 5; for (int i = 0; i < SC * SR; i++) m->board[i] = rnd_n(100) < 30; for (int b = -2; b < 3; b++) for (int a = -2; a < 3; a++) m->board[cell_at(8 + a, 5 + b)] = 0; break;
    case M_JOSHEMON: wild(); break;
    case M_MIRAGE: m->y = 0; break;
    case M_RINGTAILS: m->x = 88 * FX; m->y = 50 * FX; for (int i = 0; i < 2; i++) { m->list[i * 3] = (short)(30 + i * 116); m->list[i * 3 + 1] = (short)(30 + i * 40); } break;
    case M_VICE: m->x = 1; m->bx = 88 * FX; for (int i = 0; i < 6; i++) m->list[i * 2 + 1] = 999; break;
    case M_KEYRATE: for (int i = 0; i < 12; i++) { m->list[i] = (short)rnd_n(4); if (i && m->list[i] == m->list[i - 1]) m->list[i] = (short)((m->list[i] + 1 + rnd_n(3)) & 3); } break;
    case M_GASTOWN: m->a = 60 + rnd_n(50); break;
    default: ask();
    }
}
static int slip(void) { sfx(Z_HURT); G.m.oops = 24; return --G.m.hp <= 0 ? -1 : 0; }      /* one heart gone; -1 when that was the last */
static int score(void) { sfx(Z_GEM); G.m.yes = 16; return ++G.m.n >= G.m.need; }
static int answer(int in) {              /* up, down and A, or 1 2 3, or a finger; -1 while nobody has chosen */
    struct mini *m = &G.m;
    if (in & (HH_UP | HH_LEFT)) { m->sel = (m->sel + 2) % 3; sfx(Z_UI); }
    if (in & (HH_DOWN | HH_RIGHT)) { m->sel = (m->sel + 1) % 3; sfx(Z_UI); }
    for (int i = 0; i < 3; i++) if (in & (HH_1 << i)) { m->sel = i; return i; }
    if (G.tap) { int y = G.tap_y - (G.vh - MH) / 2 - 56; if (y >= 0 && y < 54) return m->sel = y / 18; return -1; }
    return in & HH_A ? m->sel : -1;
}

/* One tick of whichever game it is: 1 won, -1 lost, 0 go on. `held` is down now, `in` was just pressed. */
static int mini_play(int held, int in) {
    struct mini *m = &G.m;
    int side = !!(held & HH_RIGHT) - !!(held & HH_LEFT), down = !!(held & HH_DOWN) - !!(held & HH_UP), got;
    m->clock++;
    switch (m->id) {
    case M_BRICKS:
        m->x = iclamp(m->x + side * PXS(150), 18 * FX, (MW - 18) * FX);
        m->bx += m->vx; m->by += m->vy;
        if (m->bx < 3 * FX || m->bx > (MW - 3) * FX) { m->vx = m->bx < 3 * FX ? iabs(m->vx) : -iabs(m->vx); sfx(Z_UI); }
        if (m->by < 3 * FX) m->vy = iabs(m->vy);
        if (m->vy > 0 && m->by > 98 * FX && m->by < 106 * FX && iabs(m->bx - m->x) < 21 * FX) { m->vy = -iabs(m->vy); m->vx = (m->bx - m->x) / 13; sfx(Z_THROW); }
        if (m->by > MH * FX) { if (slip()) return -1; ball_up(); }
        if (m->by > 10 * FX && m->by < 37 * FX) {
            int i = (m->by / FX - 10) / 9 * 8 + iclamp(m->bx / FX / 22, 0, 7);
            if (m->board[i]) { m->board[i] = 0; m->vy = -m->vy; sfx(Z_HIT); return score(); }
        }
        return 0;
    case M_SNAKE:
        for (int d = 0; d < 4; d++) if (in & (int[]){HH_RIGHT, HH_DOWN, HH_LEFT, HH_UP}[d] && (d ^ m->dir) != 2) m->next = d + 1;
        if (m->clock % 9) return 0;
        if (m->next) m->dir = m->next - 1;
        {
            int x = m->list[0] % SC + (m->dir == 0) - (m->dir == 2), y = m->list[0] / SC + (m->dir == 1) - (m->dir == 3), to = y * SC + x, ate = x == m->a && y == m->b;
            m->next = 0;
            if (x < 0 || y < 0 || x >= SC || y >= SR) return slip();
            for (int i = 0; i < m->len - 1; i++) if (m->list[i] == to) return slip();
            if (ate) m->len++;
            for (int i = m->len - 1; i > 0; i--) m->list[i] = m->list[i - 1];
            m->list[0] = (short)to;
            if (ate) { snake_food(); return score(); }
        }
        return 0;
    case M_TOROID: {
        int x = m->x, y = m->y;
        if (in & HH_LEFT) x--; else if (in & HH_RIGHT) x++; else if (in & HH_UP) y--; else if (in & HH_DOWN) y++;
        if (!m->board[cell_at(x, y)]) { m->x = (x + SC) % SC; m->y = (y + SR) % SR; }
        if (m->clock % 44 == 0) {
            u8 to[SC * SR]; int n = 0;
            for (int i = 0; i < SC * SR; i++) n += to[i] = (u8)alive_next(i);
            for (int i = 0; i < SC * SR; i++) m->board[i] = to[i];
            sfx(Z_UI);
            if (m->board[cell_at(m->x, m->y)]) return slip();
            if (m->clock % 88 == 0) for (int k = -1; k < 2; k++) m->board[cell_at(m->x + k, m->y + (m->clock / 88 & 1 ? 1 : -1))] = 1;      /* three in a row: one will be born on you. Move! */
            if (n < 26) { int gx = m->x + 5 + rnd_n(6), gy = m->y + 3 + rnd_n(4); for (int k = 0; k < 5; k++) m->board[cell_at(gx + "\1\2\0\1\2"[k], gy + "\0\1\2\2\2"[k])] = 1; }     /* another glider */
        }
        return 0; }
    case M_HAMURAPI: case M_CODA: case M_PATOIS:
        if (m->show) { if (--m->show == 0) { if (m->n >= m->need) return 1; if (m->hp <= 0) return -1; ask(); } m->t++; return 0; }
        if ((got = answer(in)) < 0) return 0;
        m->show = 50;
        if (got == m->ans) score(); else slip();
        return 0;
    case M_JOSHEMON:
        if (m->show) { if (--m->show == 0) wild(); m->t++; return 0; }
        if (m->n < m->need - 1) {
            if ((got = answer(in)) < 0) return 0;
            m->show = 40;
            if (got == m->ans) { score(); return 0; }
            return slip();
        }
        m->b = 40 - m->clock % 60 * 40 / 60;              /* the ring closes on it, over and over */
        if (!(in & HH_A) && !G.tap) return 0;
        if (m->b > 8 && m->b < 20) { sfx(Z_BOOM); return score(); }
        return slip();
    case M_MIRAGE: {
        int at = m->clock * 80 / HZ + 44, over = roof_gap(at / 30);
        if ((in & (HH_UP | HH_A) || (G.touch_on && !m->c)) && !m->y && !m->vy) { m->vy = PXS(150); sfx(Z_THROW); }
        m->c = G.touch_on;
        m->y += m->vy;
        if (m->y > 0 || over || m->y < 0) m->vy -= PXS(430) / HZ; 
        if (m->y <= 0 && m->y > -4 * FX && !over && m->vy <= 0) { m->y = 0; m->vy = 0; }
        if (m->y < -40 * FX) { m->y = 46 * FX; m->vy = 0; return slip(); }
        return 0; }
    case M_RINGTAILS: {
        m->x = iclamp(m->x + side * PXS(62), 9 * FX, (MW - 9) * FX); m->y = iclamp(m->y + down * PXS(62), 7 * FX, (MH - 7) * FX);
        if (side) m->dir = side < 0;
        for (int i = 0; i < 40; i++) if (m->board[i]) { m->board[i] += m->board[i] > 42 ? 3 : 1; if (m->board[i] > 200) m->board[i] = 0; }      /* cracks, falls, and is nailed back */
        for (int i = 0; i < 3; i++) {                     /* the other two wander, and break the floor as they go */
            int x = m->x / FX, y = m->y / FX, k;
            if (i) { short *r = &m->list[(i - 1) * 3]; if (r[2] > 3) continue; if (m->clock % 50 == i * 20) r[2] = (short)rnd_n(4); if (m->clock & 1) { r[0] = (short)iclamp(r[0] + (r[2] == 0) - (r[2] == 1), 10, MW - 10); r[1] = (short)iclamp(r[1] + (r[2] == 2) - (r[2] == 3), 8, MH - 8); } x = r[0]; y = r[1]; }
            k = iclamp(y * 5 / MH, 0, 4) * 8 + iclamp(x / 22, 0, 7);
            if (!m->board[k]) m->board[k] = 1;
            if (m->board[k] > 42) { if (!i) return slip(); m->list[(i - 1) * 3 + 2] = 9; sfx(Z_KILL); }        /* down they go */
        }
        return 0; }
    case M_VICE:
        if (in & HH_LEFT) m->x = imax(0, m->x - 1);
        if (in & HH_RIGHT) m->x = imin(2, m->x + 1);
        m->bx += ((48 + m->x * 40) * FX - m->bx) / 5;
        if (m->oops) return 0;
        if (m->clock % 46 == 1) {                          /* one or two cars a row, never three */
            int free = rnd_n(3);
            for (int l = 0, k = 0; l < 3; l++) if (l != free && (rnd_n(3) || l == m->x)) { while (k < 6 && m->list[k * 2 + 1] < MH + 20) k++; if (k < 6) { m->list[k * 2] = (short)l; m->list[k * 2 + 1] = -16; } }
        }
        for (int k = 0; k < 6; k++) if (m->list[k * 2 + 1] < MH + 20) {
            m->list[k * 2 + 1] += 1 + (m->clock & 1);
            if (iabs((48 + m->list[k * 2] * 40) - m->bx / FX) < 17 && iabs(m->list[k * 2 + 1] - 84) < 19) { m->list[k * 2 + 1] = 999; sfx(Z_BOOM); return slip(); }
        }
        return 0;
    case M_KEYRATE:
        for (int d = 0; d < 4; d++) if (in & (int[]){HH_RIGHT, HH_DOWN, HH_LEFT, HH_UP}[d]) { if (m->list[m->n] == d) return score(); m->t = imax(1, m->t - HZ); m->oops = 16; sfx(Z_HURT); }
        return 0;
    case M_GASTOWN:
        m->b = 80 + isin(m->clock * (5 + m->n) / 4) * 76 / 4096;           /* the needle */
        if (!(in & HH_A) && !G.tap) return 0;
        if (iabs(m->b - m->a) > 14 - m->n * 2) return slip();
        sfx(Z_STEAM); m->a = 24 + rnd_n(112);
        return score();
    }
    return 0;
}

/* What a good player would press. The checks and the films use it. It looks and never rolls. */
static int mini_bot(void) {
    struct mini *m = &G.m;
    static const int DIR[4] = {HH_RIGHT, HH_DOWN, HH_LEFT, HH_UP};
    int beat = m->clock % 16 == 0;
    switch (m->id) {
    case M_BRICKS: { int to = m->bx + ((m->clock >> 6 & 1) ? 7 : -7) * FX; return m->x < to - 3 * FX ? HH_RIGHT : m->x > to + 3 * FX ? HH_LEFT : 0; }
    case M_SNAKE: {
        int best = -1, bd = 1 << 20, hx = m->list[0] % SC, hy = m->list[0] / SC;
        for (int d = 0; d < 4; d++) if ((d ^ m->dir) != 2) {
            int x = hx + (d == 0) - (d == 2), y = hy + (d == 1) - (d == 3), c = iabs(x - m->a) + iabs(y - m->b) + (d != m->dir);
            if (x < 0 || y < 0 || x >= SC || y >= SR) continue;
            for (int i = 0; i < m->len; i++) if (m->list[i] == y * SC + x) c += 900;
            if (c < bd) { bd = c; best = d; }
        }
        return best >= 0 && best != m->dir && (m->clock & 1) ? DIR[best] : 0; }
    case M_TOROID: {
        if (m->clock % 11 || !alive_next(cell_at(m->x, m->y))) return 0;
        for (int d = 0; d < 4; d++) { int i = cell_at(m->x + (d == 0) - (d == 2), m->y + (d == 1) - (d == 3)); if (!m->board[i] && !alive_next(i)) return DIR[d]; }
        for (int d = 0; d < 4; d++) if (!m->board[cell_at(m->x + (d == 0) - (d == 2), m->y + (d == 1) - (d == 3))]) return DIR[d];
        return 0; }
    case M_HAMURAPI: case M_CODA: case M_PATOIS: return !m->show && m->clock % 90 > 86 ? HH_1 << m->ans : 0;
    case M_JOSHEMON: return m->show ? 0 : m->n < m->need - 1 ? (m->clock % 70 > 66 ? HH_1 << m->ans : 0) : m->b > 11 && m->b < 17 && m->clock > 60 ? HH_A : 0;
    case M_MIRAGE: return roof_gap((m->clock * 80 / HZ + 49) / 30) && !m->y ? HH_UP : 0;
    case M_RINGTAILS: {
        int x0 = m->x / FX, y0 = m->y / FX, cx = x0 / 22, cy = iclamp(y0 * 5 / MH, 0, 4), best = m->used - 1, top = -1;     /* used: the tile it is heading for */
        int tx = best % 8 * 22 + 11 - x0, ty = best / 8 * 22 + 12 - y0;
        if (best < 0 || (iabs(tx) < 3 && iabs(ty) < 3) || (m->board[best] && best != cy * 8 + cx)) {
            for (int d = 0; d < 4; d++) {
                int x = cx + (d == 0) - (d == 2), y = cy + (d == 1) - (d == 3), v = 0;
                if (x < 0 || y < 0 || x > 7 || y > 4 || m->board[y * 8 + x] > 8) continue;
                if (!m->board[y * 8 + x]) v = 3;
                for (int k = 0; k < 4; k++) { int a = x + (k == 0) - (k == 2), b = y + (k == 1) - (k == 3); if (a >= 0 && b >= 0 && a < 8 && b < 5 && !m->board[b * 8 + a]) v += 2; }
                if (v > top) { top = v; best = y * 8 + x; }
            }
            if (top < 0) best = cy * 8 + cx;
            m->used = best + 1; tx = best % 8 * 22 + 11 - x0; ty = best / 8 * 22 + 12 - y0;
        }
        return (tx > 1 ? HH_RIGHT : tx < -1 ? HH_LEFT : 0) | (ty > 1 ? HH_DOWN : ty < -1 ? HH_UP : 0); }
    case M_VICE: {
        int near[3] = {-99, -99, -99}, want = m->x;
        for (int k = 0; k < 6; k++) if (m->list[k * 2 + 1] < 104) near[m->list[k * 2]] = imax(near[m->list[k * 2]], m->list[k * 2 + 1]);
        for (int l = 0; l < 3; l++) if (near[l] < near[want] && !(iabs(l - m->x) == 2 && near[1] > 50)) want = l;
        return m->clock % 6 < 2 && want != m->x ? want < m->x ? HH_LEFT : HH_RIGHT : 0; }
    case M_KEYRATE: return beat ? DIR[m->list[m->n]] : 0;
    case M_GASTOWN: return iabs(m->b - m->a) < 6 && m->clock > 40 && m->clock % 6 < 3 ? HH_A : 0;
    }
    return 0;
}
static void siege(void) {                /* the crowd comes up the path; you are safe inside */
    G.safe = 60; G.hvx = G.hvy = 0;
    if (G.tick & 1) G.t++;
    index_crowd(); missiles(); crowd();
    if (G.crowd < MAXE - 60) spawns();
    if (G.scene != HH_GAME) G.scene = HH_GAME;
}
static void behind_the_door(void) {
    struct mini *m = &G.m;
    int in, held = (int)G.held, end = 0;
    if (G.stick_x > 130) held |= HH_RIGHT;
    if (G.stick_x < -130) held |= HH_LEFT;
    if (G.stick_y > 130) held |= HH_DOWN;
    if (G.stick_y < -130) held |= HH_UP;
    if (G.touch_on) { int dx = G.touch_x - G.touch_ox, dy = G.touch_y - G.touch_oy; if (iabs(dx) > 9 && iabs(dx) > iabs(dy)) held |= dx < 0 ? HH_LEFT : HH_RIGHT; else if (iabs(dy) > 9) held |= dy < 0 ? HH_UP : HH_DOWN; }
    if (G.bot) held = m->state == 1 ? mini_bot() : 0;
    in = held & ~m->was; m->was = held;
    siege();
    if (m->oops) m->oops--;
    if (m->yes) m->yes--;
    if (m->state == 0) {                  /* the name of the game, and how */
        if (G.card_t > 110 || (G.card_t > 20 && ((in & HH_A) || G.tap))) { m->state = 1; m->was = 0xffff; }
        return;
    }
    if (m->state == 1) {
        end = mini_play(held, in);
        if (!end && --m->t <= 0) end = MINI[m->id].need ? -1 : 1;           /* time up: lost, unless lasting was the point */
        if (end) { m->state = 2; m->won = end > 0; m->show = 0; G.card_t = 0; sfx(m->won ? Z_LEVEL : Z_LOST); }
        return;
    }
    if (G.card_t < 46) return;
    G.scene = HH_PLAY; G.safe = 90; G.touch_on = 0;
    if (m->won) { light(G.door); return; }
    G.h[G.door].tries++; G.h[G.door].prog = 0; G.h[G.door].t = 3 * HZ; say("THE DOOR SHUTS. KNOCK AGAIN");
}
/* menu.h: the screens round the night, and the calls a shell makes. */

static void town_again(void);          /* draw.h: lay the trees out again */
static int tall(void) { return G.vw < 330; }
/* Where choice i of n sits, so a finger and the drawing agree. */
static void slot(int i, int n, int *x, int *y, int *w, int *h) {
    if (tall()) { *w = imin(190, G.vw - 16); *h = 52; *x = (G.vw - *w) / 2; *y = G.vh / 2 - n * 28 + 16 + i * 56; }
    else { *w = imin(118, (G.vw - 24) / n - 6); *h = 104; *x = G.vw / 2 - (n * (*w + 8) - 8) / 2 + i * (*w + 8); *y = G.vh / 2 - 40; }
}
static void door_slot(int i, int *x, int *y, int *w, int *h) { *w = imin(250, G.vw - 16); *h = 32; *x = (G.vw - *w) / 2; *y = G.vh / 2 + 6 + i * 38; }
static void hero_slot(int i, int *x, int *y, int *w, int *h) {
    *w = tall() ? (G.vw - 12) / 3 - 4 : imin(70, (G.vw - 16) / NHERO - 6); *h = 58;
    if (tall()) { *x = 6 + (i % 3) * (*w + 5); *y = G.vh / 2 - 50 + i / 3 * 64; }
    else { *x = G.vw / 2 - (NHERO * (*w + 6) - 6) / 2 + i * (*w + 6); *y = G.vh / 2 - 28; }
}
static int over(int n, int what) {
    for (int i = 0; i < n; i++) {
        int x, y, w, h;
        if (what == HH_CARDS) slot(i, n, &x, &y, &w, &h); else if (what == HH_DOOR) door_slot(i, &x, &y, &w, &h); else hero_slot(i, &x, &y, &w, &h);
        if (G.tap_x >= x && G.tap_x < x + w && G.tap_y >= y && G.tap_y < y + h) return i;
    }
    return -1;
}
static void choose(int n) {                     /* three ways to choose: arrows and A, a number, a finger */
    int go = -1, was = G.sel;
    if (G.pressed & (HH_LEFT | HH_UP)) G.sel = (G.sel + n - 1) % n;
    if (G.pressed & (HH_RIGHT | HH_DOWN)) G.sel = (G.sel + 1) % n;
    if (was != G.sel) sfx(Z_UI);
    if (G.card_t < 24) return;
    if (G.pressed & HH_A) go = G.sel;
    for (int i = 0; i < imin(3, n); i++) if (G.pressed & (HH_1 << i)) go = i;
    if (G.tap && over(n, G.scene) >= 0) go = over(n, G.scene);
    if (go < 0) return;
    sfx(Z_UI);
    if (G.scene == HH_CARDS) take(go); else if (G.scene == HH_DOOR) open_door(go); else { begin(go); town_again(); }
}

void hh_boot(unsigned seed) { zero(&G, sizeof G); G.seed = seed ? seed : 1; G.vw = 480; G.vh = 270; G.camx = 1024 * FX; G.camy = 500 * FX; for (int i = 0; i < 8; i++) rnd(); build_town(); town_again(); }
void hh_size(int w, int h) { G.vw = iclamp(w, 120, HH_MAXW); G.vh = iclamp(h, 120, HH_MAXH); }
void hh_safe(int t, int b, int l, int r) { G.it = iclamp(t, 0, 60); G.ib = iclamp(b, 0, 60); G.il = iclamp(l, 0, 60); G.ir = iclamp(r, 0, 60); }
void hh_keys(unsigned held) { if (held & ~HH_B) G.by_touch = 0; G.held = held; }   /* B alone is also how a phone pauses when you leave */
void hh_stick(int x, int y) { G.stick_x = iclamp(x, -256, 256); G.stick_y = iclamp(y, -256, 256); }
void hh_touch(int x, int y, int down) {
    if (down) G.by_touch = 1;
    if (down && !G.touch_on) { G.touch_ox = x; G.touch_oy = y; }
    if (!down && G.touch_on) { G.tap = 1; G.tap_x = x; G.tap_y = y; }
    G.touch_x = x; G.touch_y = y; G.touch_on = down != 0;
}
void hh_bot(int on) { G.bot = on; }
void hh_tick(void) {
    G.tick++;
    if (G.bot) bot_play();
    G.pressed = G.held & ~G.was; G.was = G.held;
    G.card_t++;
    if (G.pressed & HH_MUTE) { G.sound_off = !G.sound_off; G.dirty = 1; }
    if (G.shake) G.shake--;
    if (G.flash) G.flash--;
    if (G.dark) G.dark--;
    if (G.toast_t) G.toast_t--;
    if (G.street_t) G.street_t--;
    switch (G.scene) {
    case HH_TITLE: if ((G.pressed & HH_A) || G.tap) { G.scene = HH_PICK; G.card_t = 0; sfx(Z_UI); } break;
    case HH_PICK: choose(NHERO); break;
    case HH_PLAY: if ((G.pressed & HH_B) || (G.tap && G.tap_x > G.vw - G.ir - 26 && G.tap_y < G.it + 28)) { G.scene = HH_PAUSE; G.card_t = 0; break; } night(); break;
    case HH_GAME: behind_the_door(); break;
    case HH_CARDS: choose(G.offers); break;
    case HH_DOOR: choose(2); break;
    case HH_PAUSE: if ((G.pressed & (HH_A | HH_B)) || G.tap) G.scene = HH_PLAY; break;
    default: if (G.card_t > 40 && ((G.pressed & HH_A) || G.tap)) { G.sel = G.hero; G.scene = HH_PICK; G.card_t = 0; } break;
    }
    G.tap = 0;
}
int hh_look(int what) {
    switch (what) {
    case HH_SCENE: return G.scene;
    case HH_TICKS: return G.tick;
    case HH_HP: return G.hp;
    case HH_LIT: return G.lit;
    case HH_LEVEL: return G.level;
    case HH_KILLS: return G.kills;
    case HH_ENEMIES: return G.crowd;
    case HH_TIME: return G.t;
    case HH_FOUND: return G.found;
    case HH_CAUGHT: return G.nfam;
    case HH_WON: return G.boss_state == B_DEAD;
    case HH_BOSS_HP: return G.boss ? G.e[G.boss - 1].hp : 0;
    case HH_HERO: return G.hero;
    case HH_MUSIC_ON: return !G.sound_off;
    case HH_SAVE_DIRTY: { int d = G.dirty; G.dirty = 0; return d; }
    case HH_SHAKE: return G.shake;
    }
    return 0;
}
int hh_save(unsigned char *o) {
    int v[4] = {G.best, G.wins, G.nights, G.sound_off};
    o[0] = 'H'; o[1] = 1;
    for (int i = 0; i < 16; i++) o[2 + i] = (u8)((u32)v[i / 4] >> (i % 4 * 8));
    return 18;
}
void hh_load(const unsigned char *in, int n) {
    int v[4] = {0, 0, 0, 0};
    if (n < 18 || in[0] != 'H' || in[1] != 1) return;
    for (int i = 0; i < 16; i++) v[i / 4] = (int)((u32)v[i / 4] | (u32)in[2 + i] << (i % 4 * 8));
    G.best = imax(0, v[0]); G.wins = imax(0, v[1]); G.nights = imax(0, v[2]); G.sound_off = v[3] == 1;
}
#include "hohohorde_view.h"
/* synth.h: the music box. Old carols, all long out of copyright, set for four voices that join as the town lights up. */

static const u32 NOTE[12] = {66976, 70959, 75178, 79649, 84385, 89402, 94719, 100351, 106318, 112640, 119338, 126434};
/* note, length in eighths. 0 rests. */
static const u8 DECK[] = {72,3,70,1,69,2,67,2, 65,2,67,2,69,2,65,2, 67,1,69,1,70,1,67,1,69,3,67,1, 65,2,64,2,65,4, 72,3,70,1,69,2,67,2, 65,2,67,2,69,2,65,2, 67,1,69,1,70,1,67,1,69,3,67,1, 65,2,64,2,65,4,
    67,3,69,1,70,2,67,2, 69,3,70,1,72,2,67,2, 69,1,71,1,72,2,74,1,76,1,77,2, 76,2,74,2,72,4, 72,3,70,1,69,2,67,2, 65,2,67,2,69,2,65,2, 74,1,74,1,74,1,74,1,72,3,70,1, 69,2,67,2,65,4, 0,0};
static const u8 DECK_B[] = {53,53,53,53,48,53,48,53, 53,53,53,53,48,53,48,53, 48,48,53,48,53,50,55,48, 53,53,53,53,58,53,48,53};
static const u8 REST_YE[] = {64,2,71,2,71,2,69,2, 67,2,66,2,64,2,62,2, 64,2,66,2,67,2,69,2, 71,6,64,2, 64,2,71,2,71,2,69,2, 67,2,66,2,64,2,62,2, 64,2,66,2,67,2,69,2, 71,6,71,2,
    72,2,69,2,71,2,72,2, 74,2,76,2,71,2,69,2, 67,2,64,2,66,2,67,2, 69,4,67,2,69,2, 71,4,72,2,71,2, 71,2,69,2,67,2,66,2, 64,4,67,1,66,1,64,2, 69,4,67,2,69,2, 71,2,72,2,74,2,76,2, 71,2,69,2,67,2,66,2, 64,8, 0,8, 0,0};
static const u8 REST_YE_B[] = {52|128,52|128,48,50, 48,45|128,47,47, 52|128,52|128,48,50, 48,45|128,47,47, 45|128,45|128,43,43, 52|128,47|128,50,50, 43,45|128,47,47, 52|128,52|128,50,50, 43,45|128,47,47, 52|128,52|128,52|128,52|128};
static const u8 BELLS[] = {70,2,69,1,70,1,67,2, 70,2,69,1,70,1,67,2, 70,2,69,1,70,1,67,2, 70,2,69,1,70,1,67,2, 74,2,72,1,74,1,70,2, 74,2,72,1,74,1,70,2, 74,2,72,1,74,1,70,2, 74,2,72,1,74,1,70,2,
    79,2,79,1,77,1,75,1,74,1, 72,2,72,1,74,1,75,1,74,1, 72,2,70,1,72,1,67,2, 70,2,69,1,70,1,67,2, 62,1,64,1,66,1,67,1,69,1,70,1, 72,2,70,2,69,2, 70,2,69,1,70,1,67,2, 70,2,69,1,70,1,67,2, 0,0};
static const u8 BELLS_B[] = {55|128,53|128,51,50|128, 55|128,53|128,51,50|128, 48|128,48|128,51,55|128, 50,50,55|128,55|128};
static const u8 JOY[] = {74,4,73,3,71,1, 69,6,67,2, 66,4,64,4, 62,6,69,2, 71,6,71,2, 73,6,73,2, 74,6,74,2, 74,2,73,2,71,2,69,2, 69,3,67,1,66,2,74,2, 74,2,73,2,71,2,69,2, 69,3,67,1,66,2,66,2, 66,2,66,2,66,2,66,1,67,1, 69,6,67,1,66,1, 64,2,64,2,64,2,64,1,66,1, 67,6,66,1,64,1, 62,2,74,4,71,2, 69,3,67,1,66,2,67,2, 66,4,64,4, 62,8, 0,8, 0,0};
static const u8 JOY_B[] = {50,45,50,43,45,45,50,50, 43,43,45,45,50,50,50,43, 50,50,50,43,50,50,50,50, 50,50,45,45,45,45,50,43, 50,50,45,45,50,50,50,50};
struct tune { const u8 *n, *b; u8 bars, step, bpm; };       /* step: eighths under each bass note */
static const struct tune TUNE[4] = {{DECK, DECK_B, 32, 4, 150}, {REST_YE, REST_YE_B, 40, 4, 132}, {BELLS, BELLS_B, 16, 6, 176}, {JOY, JOY_B, 40, 4, 126}};

struct voice { u32 ph, inc; int slide, vol, fall, wait; u8 wave; };
static struct { int tune, at, left, eighth, unit, seed, chime, quiet; struct voice v[14]; int next, gap[Z_N]; } Y HH_DATA;
enum { V_BOX, V_SOFT, V_PULSE, V_NOISE, V_BELL };

static u32 pitch(int midi, int rate) { return ((NOTE[midi % 12] >> imax(0, 9 - midi / 12)) << 14) / (u32)rate << 14; }
static void play(int slot, u32 inc, int slide, int vol, int ms, int wave, int wait, int rate) {
    struct voice *v = &Y.v[slot < 0 ? 5 + Y.next++ % 9 : slot];
    v->ph = 0; v->inc = inc; v->slide = slide; v->vol = vol << 12; v->fall = (vol << 12) / imax(1, ms * (rate / 100) / 10); v->wave = (u8)wave; v->wait = wait * (rate / 100) / 10;
}
static void effects(int rate) {
    u32 s = SFX; SFX = 0; Y.quiet++;
    for (int z = 0; z < Z_N; z++) { if (Y.gap[z]) Y.gap[z]--; if (!(s >> z & 1) || Y.gap[z]) continue; Y.gap[z] = z < 3 ? 2 : 1;
        #define P(m) pitch(m, rate)
        static const u8 UP[14] = {72, 74, 76, 79, 81, 84, 86, 88, 91, 93, 96, 98, 100, 103};      /* one after another climbs */
        switch (z) {
        case Z_HIT: play(-1, P(50), -(int)(P(50) / 3000), 260, 40, V_NOISE, 0, rate); break;
        case Z_KILL: play(-1, P(62), -(int)(P(62) / 4000), 420, 70, V_SOFT, 0, rate); break;
        case Z_GEM: if (Y.quiet > 42) Y.chime = 0; Y.quiet = 0; play(-1, P(UP[imin(13, Y.chime++)]), 0, 420, 130, V_BOX, 0, rate); break;
        case Z_LEVEL: for (int i = 0; i < 4; i++) play(-1, P(72 + i * 4 + (i > 1) * -1 + (i > 2) * 2), 0, 1000, 420, V_BELL, i * 70, rate); break;
        case Z_HURT: play(-1, P(45), -(int)(P(45) / 6000), 1500, 170, V_PULSE, 0, rate); play(-1, P(60), 0, 900, 90, V_NOISE, 0, rate); break;
        case Z_LIT: for (int i = 0; i < 5; i++) { static const u8 C[5] = {60, 67, 72, 76, 84}; play(-1, P(C[i]), 0, 1200, 900, V_BELL, i * 55, rate); } break;
        case Z_BELL: play(-1, P(79), 0, 1100, 700, V_BELL, 0, rate); break;
        case Z_THROW: play(-1, P(70), (int)(P(70) / 9000), 160, 60, V_NOISE, 0, rate); break;
        case Z_BOOM: play(-1, P(36), -(int)(P(36) / 9000), 1500, 260, V_NOISE, 0, rate); play(-1, P(40), -(int)(P(40) / 9000), 1500, 200, V_SOFT, 0, rate); break;
        case Z_PICK: play(-1, P(76), 0, 900, 120, V_BOX, 0, rate); play(-1, P(83), 0, 900, 260, V_BOX, 70, rate); break;
        case Z_BOSS: for (int i = 0; i < 3; i++) play(-1, P(43 - i), 0, 1700, 900, V_PULSE, i * 260, rate); break;
        case Z_STEAM: for (int i = 0; i < 4; i++) { static const u8 C[4] = {76, 72, 74, 67}; play(-1, P(C[i]), 0, 1000, 520, V_SOFT, i * 210, rate); } play(-1, P(90), 0, 500, 900, V_NOISE, 0, rate); break;
        case Z_LOST: for (int i = 0; i < 4; i++) { static const u8 C[4] = {67, 63, 60, 55}; play(-1, P(C[i]), 0, 1300, 700, V_BOX, i * 230, rate); } break;
        case Z_WIN: for (int i = 0; i < 6; i++) { static const u8 C[6] = {60, 64, 67, 72, 76, 84}; play(-1, P(C[i]), 0, 1300, 1300, V_BELL, i * 90, rate); } break;
        case Z_SNUFF: play(-1, P(67), -(int)(P(67) / 26000), 1500, 600, V_PULSE, 0, rate); play(-1, P(80), 0, 900, 500, V_NOISE, 0, rate); break;
        case Z_UI: play(-1, P(84), 0, 600, 60, V_BOX, 0, rate); break;
        case Z_SLED: for (int i = 0; i < 6; i++) play(-1, P(96 + (i & 1) * 3), 0, 700, 150, V_BELL, i * 90, rate); break;
        }
    }
}
static int LOCK HH_DATA;                       /* films hold one tune through every cut: its number plus one */
static void next_eighth(int rate) {
    int want = G.scene == HH_TITLE || G.scene == HH_PICK ? 0 : G.boss_state == B_DEAD ? 3 : G.boss ? 2 : 1, joined = want == 1 ? G.lit : 12;
    if (LOCK) { want = LOCK - 1; joined = 12; }
    if (want != Y.tune) { Y.tune = want; Y.at = Y.left = Y.eighth = 0; }
    const struct tune *t = &TUNE[Y.tune];
    Y.unit = rate * 30 / t->bpm;
    if (!Y.left) {
        if (!t->n[Y.at + 1]) { Y.at = 0; Y.eighth = 0; }
        int n = t->n[Y.at], l = t->n[Y.at + 1];
        if (n) play(0, pitch(n + (Y.tune == 1 ? 0 : 0), rate), 0, 1500, 260 + l * 190, V_BOX, 0, rate);
        if (n && joined > 7) play(4, pitch(n + 12, rate), 0, 420, 200 + l * 120, V_BELL, 0, rate);
        Y.left = l; Y.at += 2;
    }
    Y.left--;
    int b = t->b[Y.eighth / t->step % t->bars], in = Y.eighth % t->step, root = b & 127, minor = b >> 7;
    if (in == 0 || (in == t->step / 2 && joined > 5)) play(1, pitch(root - (in ? 5 : 12) + (in ? 12 : 12), rate), 0, 1500, 420, V_SOFT, 0, rate);
    if (joined > 1) { static const u8 ARP[6] = {0, 2, 1, 2, 0, 1}; int k = ARP[in % 6]; play(2, pitch(root + 12 + (k == 0 ? 0 : k == 1 ? 4 - minor : 7), rate), 0, 360, 200, V_PULSE, 0, rate); }
    if (joined > 3) play(3, 0, 0, Y.eighth & 1 ? 230 : 420, Y.eighth & 1 ? 40 : 80, V_NOISE, 0, rate);      /* sleigh bells */
    Y.eighth++;
}
void hh_sound(short *out, int n, int rate) {
    static int left HH_DATA, tick HH_DATA; static u32 noise HH_DATA;
    if (!noise) noise = 1;
    for (int i = 0; i < n; i++) {
        int sum = 0;
        if (--tick <= 0) { tick = rate / 60; effects(rate); }
        if (--left <= 0) { next_eighth(rate); left = Y.unit; }
        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
        for (int k = 0; k < 14; k++) {
            struct voice *v = &Y.v[k];
            int s, vol;
            if (v->wait) { v->wait--; continue; }
            if (v->vol <= 0) continue;
            vol = v->vol >> 12; v->ph += v->inc; v->inc += (u32)v->slide;
            if ((int)v->inc < 0) v->inc = 0;
            int a = (int)(v->ph >> 24);
            switch (v->wave) {
            case V_BOX: s = isin(a) + isin(a * 4) * (vol >> 5) / 160; break;
            case V_SOFT: s = (a < 128 ? a : 255 - a) * 64 - 4096; break;
            case V_PULSE: s = a < 72 ? 2600 : -1000; break;
            case V_BELL: s = isin(a) * 3 / 4 + isin(a * 3) / 5 + isin(a * 5) / 7; break;
            default: s = (int)(noise & 8191) - 4096; break;
            }
            sum += s * vol / 1024;
            v->vol -= k < 5 || v->wave == V_BELL || v->wave == V_BOX ? imax(1, (int)(((u32)v->vol >> 11) * (u32)v->fall / (u32)imax(1, 2000))) / 2 + v->fall / 3 : v->fall;
        }
        out[i] = (short)(G.sound_off ? 0 : iclamp(sum, -30000, 30000));
    }
}
