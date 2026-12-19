/* depths: Depths, a first-person maze shooter in the spirit of Doom, as a ring-3 program. All of it is ours: the
 * raycaster, the two levels, the creatures, the textures and the colours.
 *
 * A grid raycaster in fixed point (positions in 1/65536 of a tile, a 256-step circle, a quarter sine table), one ray
 * per two logical columns. 26.16.0: walls are textured (brick on the first level, mossy stone on the second, panelled
 * exit doors, banded locked doors), drawn 16 texels a column and shaded by distance and face; the ceiling and floor
 * are lit from where you stand and fall off toward the horizon. Creatures, pickups and bolts are billboards drawn
 * after the walls against a depth buffer, so a wall hides them. Three kinds of creature: grubs (one shot, bite),
 * spitters (two shots, keep their distance and spit bolts you can see coming) and brutes (three shots, fast, bite
 * hard); the dead leave a stain. Health packs, ammo boxes and a gold key lie about; the key opens the banded door
 * before each level's pale exit. A minimap (m) shows what you have seen. Level 1 leads to level 2; death and the way
 * out each get a screen with the time and the count. Up and Down (or w and s) walk, Left and Right (or a and d) turn,
 * space fires. Space after an end plays again, esc closes.
 *
 * 26.21.0: a shot now plays out. The gun kicks up and settles over 280 ms with a pump and a spent shell thrown out,
 * the muzzle flash holds about 120 ms, and a puff of dust and sparks shows where it landed (a spray on a creature).
 * A creature that survives flinches. One that dies reels to a side, sags, throws a few bits and settles into its
 * stain over half a second; while it does it cannot bite, spit or be shot, and a wall still hides it. The clocks
 * (kick, puff, a creature's hit and die) run before the idle check in tick(), so it all plays before you move.
 *
 * Same clock as user/paddle.c: one step per kernel tick from SYS_TASKS. A frame is rendered only when something
 * changed, at most every third tick.
 *
 * tools/checks/ring3-depths-check.py fires at the creature ahead of you at the start and expects "depths: hit 1",
 * checks the textures and the lit floor, and plays both levels through the keys and locked doors to the way out.
 * tools/checks/depths-host-check.sh builds this file on the host and holds the rules to cases.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/arcade.h"

#define CEIL  0x002A2724
#define FLOOR 0x005A534B
#define WALL  0x009C4A2E
#define STONE 0x00707A66
#define DOOR  0x00FAF8F4
#define BODY  0x006B4423
#define HURT  0x00FAF8F4
#define EYES  0x00F4D35E
#define GOLD  0x00D9A62B
#define INK   0x001C1C1E
/* 26.17.0: JT_SYS_HELD's bits past the four in jtsys.h, from arch/arm64/boot.c's held_codes. Kept here, Depths' alone:
   jtsys.h is in every landing tile's source hash. */
#ifndef JT_HELD_SL
#define JT_HELD_SL  16   /* q, strafe left */
#define JT_HELD_SR  32   /* e, strafe right */
#define JT_HELD_RUN 64   /* either Shift */
#endif
#define HINT  0x00B3ADA0
#define HUD   0x00141311
#define GREEN 0x0097C9A0
#define BLOOD 0x008E1B12

#define MW 16
#define MH 16
#define ONE 65536
#define K 10813          /* the camera plane, 0.66 in Q14: about a 66 degree view */
#define RW 2             /* device pixels a ray: one ray per logical column at scale 2, per two at scale 1 */
#define TS 64            /* texels a side */
#define LIT 0x01000000u  /* a texel or art colour that is its own light: a flame, an eye, a bolt */
#define HUDH 30
#define NAVY    0x000E1C44   /* 26.21.7: the HUD and its cards, in the games' navy */
#define TEXTW   0x00F2F6FF
#define BANDDIM 0x00A9B9E2
#define MAXE 10
#define MAXI 8
#define MAXB 6
#define MAXCOL 4096   /* the widest view in logical pixels (26.16.2: was 1024, which left a full-screen 1080p window's right strip undrawn); its buffers are on the heap */
#define NLEVEL 2

/* # wall, t a wall with a torch on it, P start, E the pale way out, L a locked door (the k key opens it), M grub, S spitter, B brute, h health,
   a ammo. tools/checks/ring3-depths-check.py reads these maps to plan its walk. */
static const char LEVELS[NLEVEL][MH][MW + 1] = {{
    "###t#######t####",
    "#P...M.#.......#",
    "#.####.#.#####.#",
    "#.#....#..a..#.#",
    "#.#.####.###.#.#",
    "#...#..M...#...#",
    "###.#.####.#.###",
    "#..h#.tk.#.#...t",
    "#.###.#..#.###.#",
    "t.....#.M#.....#",
    "#.#####..#####.#",
    "#.#....M....S#.#",
    "#.#.##t..###.###",
    "#...#......#.LE#",
    "#.....#.M.h...##",
    "############t###",
}, {
    "##t#####t#######",
    "#P..#.....a....#",
    "#.#.#.###.####.#",
    "#.#...#h#....#.#",
    "#.###.#.####.#.#",
    "#...#.S....B.#.#",
    "###.#.######.#.#",
    "tk..#......#...#",
    "###.#.t###.#####",
    "#...h.#..M.....t",
    "#.###.#.####.#.#",
    "#.#a..S.#..h.#.#",
    "#.#.###t#.####.#",
    "#.M..B.......###",
    "#.##########.LE#",
    "############t###",
}};
static const short SIN[64] = {
    0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756, 5139, 5520, 5897,
    6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102, 9434, 9760, 10080, 10394, 10702, 11003, 11297,
    11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
    15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
};
/* a torch flame's half width, row by row from its tip */
static const unsigned char FL[21] = {1, 1, 1, 2, 2, 2, 3, 3, 4, 4, 5, 5, 5, 6, 6, 6, 5, 5, 4, 3, 2};
/* Pixel art, row by row ('.' is clear); tools: the colours are PAL below. */
static const char GRUB0[] =   /* 16 x 12 */
    "....aaaaaaaa...."
    "..aabbbbbbbbaa.."
    ".abbbccbbccbbba."
    ".abeebbbbbbeeba."
    "abbeebbbbbbeebba"
    "abdbbbbccbbbbdba"
    "abdbbcccccbbbdba"
    "abdbbccaaccbbdba"
    ".abfbbaaaabbfba."
    ".abffbbddbbffba."
    "..aaffaaaaffaa.."
    "..g..g....g..g..";
#define GRUB0_W 16
#define GRUB0_H 12
static const char GRUB1[] =   /* 16 x 12 */
    "....aaaaaaaa...."
    "..aabbbbbbbbaa.."
    ".abbbccbbccbbba."
    ".abeebbbbbbeeba."
    "abbeebbbbbbeebba"
    "abdbbbbccbbbbdba"
    "abdbbcccccbbbdba"
    "abdbbccaaccbbdba"
    ".abfbbaaaabbfba."
    ".abffbbddbbffba."
    "..aaffaaaaffaa.."
    ".g..g......g..g.";
#define GRUB1_W 16
#define GRUB1_H 12
static const char SPIT0[] =   /* 12 x 20 */
    "....hhhh...."
    "...hiijih..."
    "..hiijjjih.."
    "..hieiieih.."
    "..hiiiiiih.."
    "..hkmmmmkh.."
    "..hkmnnmkh.."
    "..hkmmmmkh.."
    "...hiiiih..."
    "..hiijjiih.."
    ".hiijiijiih."
    "hiijiiiijiih"
    "hiiiiiiiiiih"
    "hkiijiijiikh"
    ".hkiiiiiikh."
    "..hkiiiikh.."
    "...hk..kh..."
    "...hk..kh..."
    "..hkk..kkh.."
    "..hh....hh..";
#define SPIT0_W 12
#define SPIT0_H 20
static const char SPIT1[] =   /* 12 x 20 */
    "....hhhh...."
    "...hiijih..."
    "..hiijjjih.."
    "..hieiieih.."
    "..hiiiiiih.."
    "..hkmmmmkh.."
    "..hkmnnmkh.."
    "..hkmmmmkh.."
    "...hiiiih..."
    "..hiijjiih.."
    ".hiijiijiih."
    "hiijiiiijiih"
    "hiiiiiiiiiih"
    "hkiijiijiikh"
    ".hkiiiiiikh."
    "..hkiiiikh.."
    "..hk....kh.."
    "..hk....kh.."
    ".hkk....kkh."
    ".hh......hh.";
#define SPIT1_W 12
#define SPIT1_H 20
static const char BRUTE0[] =   /* 20 x 22 */
    "f..................f"
    "ff................ff"
    ".ff....oooooo....ff."
    "..ffoopppppppppoff.."
    "...oppppppppppppo..."
    "..oppsspppppsspppo.."
    "..opppsspppsspppro.."
    "..oqppppppppppppro.."
    "..oqpprrrrrrrppppo.."
    "...opprnfnfnrpppo..."
    "....opprrrrrrppo...."
    ".ooooppppppppppoooo."
    "oqqqpqqppppppqqpqqqo"
    "oqppoqppppppppqopppo"
    "oqppoqppuuuuppqoppro"
    "oppro.oppuuuppo.ppro"
    "orrro.opppppppo.orro"
    ".ooo..opprrpppo..oo."
    "......oppo.oppo....."
    "......oppo.oppo....."
    ".....orrro.orrro...."
    ".....ooooo.ooooo....";
#define BRUTE0_W 20
#define BRUTE0_H 22
static const char BRUTE1[] =   /* 20 x 22 */
    "f..................f"
    "ff................ff"
    ".ff....oooooo....ff."
    "..ffoopppppppppoff.."
    "...oppppppppppppo..."
    "..oppsspppppsspppo.."
    "..opppsspppsspppro.."
    "..oqppppppppppppro.."
    "..oqpprrrrrrrppppo.."
    "...opprnfnfnrpppo..."
    "....opprrrrrrppo...."
    ".ooooppppppppppoooo."
    "oqqqpqqppppppqqpqqqo"
    "oqppoqppppppppqopppo"
    "oqppoqppuuuuppqoppro"
    "oppro.oppuuuppo.ppro"
    "orrro.opppppppo.orro"
    ".ooo..opprrpppo..oo."
    ".....oppo...oppo...."
    ".....oppo...oppo...."
    "....orrro...orrro..."
    "....ooooo...ooooo...";
#define BRUTE1_W 20
#define BRUTE1_H 22
static const char HEALTH[] =   /* 12 x 10 */
    "...xxxxxx..."
    "..x......x.."
    "wwwwwwwwwwww"
    "wwwwwyywwwww"
    "wwwwwyywwwww"
    "wwwyyyyyywww"
    "wwwyyyyyywww"
    "wwwwwyywwwww"
    "wwwwwyywwwww"
    "xxxxxxxxxxxx";
#define HEALTH_W 12
#define HEALTH_H 10
static const char SHELLS[] =   /* 12 x 8 */
    ".KK.KK.KK.KK"
    ".KK.KK.KK.KK"
    ".zz.zz.zz.zz"
    "ZZZZZZZZZZZZ"
    "ZzzzzzzzzzzZ"
    "ZzZZZZZZZZzZ"
    "ZzzzzzzzzzzZ"
    "ZZZZZZZZZZZZ";
#define SHELLS_W 12
#define SHELLS_H 8
static const char KEY[] =   /* 12 x 5 */
    ".GGG........"
    "GH.GGGGGGGGG"
    "G..GHHHHHHHG"
    "GH.G...G.G.G"
    ".GGG...G.G..";
#define KEY_W 12
#define KEY_H 5
static const char CORPSE[] =   /* 16 x 5 */
    "....SSSRSS......"
    "..SSRRRRRSSSS..."
    ".SRRRRSRRRRRSS.."
    "SSRRRRRRRRRRRSSS"
    ".SSSSSSSSSSSSSS.";
#define CORPSE_W 16
#define CORPSE_H 5
static const char BOLT[] =   /* 6 x 6 */
    ".BBBB."
    "BBCCBB"
    "BCCCCB"
    "BCCCCB"
    "BBCCBB"
    ".BBBB.";
#define BOLT_W 6
#define BOLT_H 6
static const char GUN[] =   /* 26 x 18 */
    "..........LL..LL.........."
    "..........IJ..IJ.........."
    "..........IJ..IJ.........."
    ".........IIJLIIJL........."
    ".........IJJLIJJL........."
    ".........IJJLIJJL........."
    "........IIJJLIJJLL........"
    "........WXXXXXXXXW........"
    "........WXXXXXXXWW........"
    ".......YWWXXXXXWWWY......."
    ".......YWWWWWWWWWWY......."
    "......NNYWWWWWWWWYNN......"
    ".....NNNNYWWWWWWYNNNN....."
    "....NNNNPYWWWWWWYPNNNN...."
    "...NNNNPP.YWWWWY.PPNNNN..."
    "..NNNNPP..YWWWWY..PPNNNN.."
    ".NNNNPP...YWWWWY...PPNNNN."
    "NNNNPP....YYWWYY....PPNNNN";
#define GUN_W 26
#define GUN_H 18
static const char FLASH[] =   /* 12 x 7 */
    "....F..F...."
    ".F..OFFO..F."
    "..OFFEEFFO.."
    "FOFEEEEEEFOF"
    "..OFFEEFFO.."
    ".F..OFFO..F."
    "....F..F....";
#define FLASH_W 12
#define FLASH_H 7


enum { GRUB, SPITTER, BRUTE };
enum { T_WALL, T_TORCH0, T_TORCH1, T_EXIT, T_LOCK, T_FLOOR, T_CEIL, NTEX };
struct foe { int x, y, kind, hp, flash, bite, cool, die, hit, dir; };   /* die: ticks left of its death, hit: of its flinch, dir: the side it reels to (+1 or -1) */
struct item { int x, y, kind, taken; };
struct bolt { int x, y, dx, dy, live; };
static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct foe foes[MAXE] JT_DATA = {{0, 0, 0, 0, 0, 0, 0, 0, 0, 1}};
static struct item items[MAXI] JT_DATA = {{0, 0, 0, 0}};
static struct bolt bolts[MAXB] JT_DATA = {{0, 0, 0, 0, 0}};
static char map[MH][MW] JT_DATA = {{0}};
static unsigned char seen[MH][MW] JT_DATA = {{0}};
static unsigned *tex JT_DATA = 0;                    /* NTEX textures of TS x TS, made for each level, on the heap */
struct lightwork { int acc[MH + 1][MW + 1], mark[MH + 1][MW + 1], step[MH][MW], q[MW * MH]; };
static struct lightwork *lw JT_DATA = 0;              /* light_up()'s 4.4 KB of scratch: on the heap, since the i386 user stack is one 4 KB page */
static int *zbuf JT_DATA = 0;                        /* per ray: the depth of its wall */
static short *wtop JT_DATA = 0, *wbot JT_DATA = 0;   /* per ray: the device rows its wall covers */
static unsigned char lv[MH + 1][MW + 1] JT_DATA = {{0}};   /* torch light at each tile corner */
static int bob JT_DATA = 0, flick JT_DATA = 232, torch_seen JT_DATA = 0, ready JT_DATA = 0;   /* how far you have walked (the gun sways), the flames' flicker */
static int nfoes JT_DATA = 0, nitems JT_DATA = 0, px JT_DATA = 0, py JT_DATA = 0, ang JT_DATA = 0, health JT_DATA = 0;
static int kills JT_DATA = 0, total JT_DATA = 0, level JT_DATA = 1, ammo JT_DATA = 0, haskey JT_DATA = 0, mapon JT_DATA = 1;
#define DIE 50   /* a death lasts half a second */
#define PUFFT 20   /* a puff lasts 200 ms */
#define KICKT 28   /* a shot's recoil lasts 280 ms */
static int kick JT_DATA = 0, puff JT_DATA = 0, pfx JT_DATA = 0, pfy JT_DATA = 0, pfh JT_DATA = 50;   /* the gun's recoil clock, the puff where a shot landed (world spot, height in % of a wall, ticks left) */
static char pfc JT_DATA = 'x';   /* the puff's colour */
static const signed char KICK[KICKT] = {-12,-14,-13,-11,-9,-7,-5,-4,-3,-2,-1,0,0,2,4,6,7,7,6,4,3,2,1,0,0,0,0,0};   /* gun height: up, then settling, then the pump (in 1/100 of the gun) */
static int over JT_DATA = 0, flash JT_DATA = 0, hurt JT_DATA = 0, dirty JT_DATA = 1, awake JT_DATA = 0;   /* awake: you walked, turned or fired */
static int played JT_DATA = 0, note_t JT_DATA = 0;   /* ticks played; how long the note shows */
static const char *note JT_DATA = 0;
/* over: 0 playing, 1 out, 2 dead, 3 a level cleared */

static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static int utoa10(unsigned v, char *buf) {
    char tmp[12]; int tn = 0, n = 0;
    do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (tn) buf[n++] = tmp[--tn];
    buf[n] = 0;
    return n;
}
static void say_n(const char *pfx, int v) {
    char line[48]; int l = 0;
    while (*pfx) line[l++] = *pfx++;
    l += utoa10((unsigned)v, line + l); line[l++] = '\n'; line[l] = 0;
    say(line);
}
static int cat(char *b, int n, const char *s) { while (*s && n < 94) b[n++] = *s++; b[n] = 0; return n; }
static int catn(char *b, int n, int v) { char t[12]; utoa10((unsigned)(v < 0 ? 0 : v), t); return cat(b, n, t); }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int iabs(int v) { return v < 0 ? -v : v; }
static int s64(int i) { return i >= 64 ? 16384 : SIN[i]; }
static int sinq(int a) { a &= 255; return a < 64 ? s64(a) : a < 128 ? s64(128 - a) : a < 192 ? -s64(a - 128) : -s64(256 - a); }
static int cosq(int a) { return sinq(a + 64); }
static char at(int x, int y) { return (x < 0 || y < 0 || x >= MW || y >= MH) ? '#' : map[y][x]; }
static int solid(int x, int y) { char c = at(x, y); return c == '#' || c == 't' || c == 'E' || c == 'L'; }
static int isqrt(int v) { int r = 0; for (int b = 1 << 14; b; b >>= 1) if ((r + b) * (r + b) <= v) r += b; return r; }

static int vw(void) { return (int)win.width > MAXCOL ? MAXCOL : (int)win.width; }
static int vh(void) { int h = (int)win.height - HUDH; return h < 1 ? 1 : h; }   /* never under a row, so the projection stays defined in a window shrunk below the HUD */
static void rect(int x, int y, int w, int h, unsigned c) { if (w > 0 && h > 0) jt_fill(&win, x, y, w, h, c); }
static int text(const char *s, int x, int y, unsigned fg, int face) { return jt_text_draw(&win, face, x, y, fg, s); }
static unsigned tweak(unsigned c, int d) {   /* each channel moved by d, clamped */
    unsigned o = 0;
    for (int sh = 0; sh <= 16; sh += 8) { int v = (int)((c >> sh) & 255) + d; o |= (unsigned)(v < 0 ? 0 : v > 255 ? 255 : v) << sh; }
    return o;
}
static unsigned hash(unsigned a) { a ^= a >> 7; a *= 0x2C1B3C6Du; a ^= a >> 12; a *= 0x297A2D39u; return a ^ (a >> 15); }
static void tell(const char *s) { note = s; note_t = 220; dirty = 1; }

#ifdef DEPTHS_GRAB
#define grab(n) DEPTHS_GRAB(n)
#else
static void *grab(unsigned n) {   /* n bytes off the task heap (SYS_BRK), kept for good; the ARM kernel keeps the heap under 2 GiB, so the top fits an int */
    int top = jt_brk(0);
    if (top == 0 || (top < 0 && top > -4096)) return 0;
    if (jt_brk((unsigned)top + n) != (int)((unsigned)top + n)) return 0;
    return (void *)(unsigned long)(unsigned)top;
}
#endif
static int buffers(void) {
    tex = (unsigned *)grab(NTEX * TS * TS * 4);
    zbuf = (int *)grab(MAXCOL * 4 + 16);
    wtop = (short *)grab(MAXCOL * 2 + 8);
    wbot = (short *)grab(MAXCOL * 2 + 8);
    lw = (struct lightwork *)grab(sizeof *lw);
    return tex && zbuf && wtop && wbot && lw;
}
static int H2(int x, int y, unsigned seed) { return (int)(hash((unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ seed) & 255); }
static int vnoise(int x, int y, int s, unsigned seed) {   /* smooth value noise, 0..255, in cells of s texels, tiling across TS */
    int n = TS / s, gx = x / s, gy = y / s, fx = x % s * 256 / s, fy = y % s * 256 / s;
    int a = H2(gx, gy, seed), b = H2((gx + 1) % n, gy, seed), c = H2(gx, (gy + 1) % n, seed), d = H2((gx + 1) % n, (gy + 1) % n, seed);
    int t = a + (b - a) * fx / 256, u = c + (d - c) * fx / 256;
    return t + (u - t) * fy / 256;
}
static unsigned mix(unsigned a, unsigned b, int f) {   /* a toward b by f of 256 */
    unsigned o = 0;
    if (f > 256) f = 256;
    for (int sh = 0; sh <= 16; sh += 8) { int x = (int)((a >> sh) & 255), y = (int)((b >> sh) & 255); o |= (unsigned)(x + (y - x) * f / 256) << sh; }
    return o;
}
/* The level's textures, from noise and rules, no pictures stored: its wall (brick, or mossy stone), the wall with a
   torch in two flame shapes, the pale way out, the locked door, the floor and the ceiling. */
static void make_textures(void) {
    unsigned seed = (unsigned)level * 977u;
    unsigned *W = tex + T_WALL * TS * TS, *E = tex + T_EXIT * TS * TS, *Lk = tex + T_LOCK * TS * TS, *F = tex + T_FLOOR * TS * TS, *C = tex + T_CEIL * TS * TS;
    for (int y = 0; y < TS; y++) for (int x = 0; x < TS; x++) {
        int i = y * TS + x, n4 = vnoise(x, y, 4, seed) - 128, n16 = vnoise(x, y, 16, seed + 1) - 128;
        unsigned c;
        if (level == 1) {   /* brick, 16 by 8, every other row offset half a brick, each bevelled, the odd one chipped */
            int row = y / 8, bx = (x + (row & 1) * 8) % TS, lx = bx % 16, ly = y % 8;
            if (lx == 15 || ly == 7) c = tweak(0x00524840, n4 / 10);
            else {
                c = tweak(WALL, (int)(hash((unsigned)(row * 4 + bx / 16) + seed) % 37) - 18 + n4 / 9 + n16 / 10);
                if (ly == 0) c = tweak(c, 24); else if (ly == 6) c = tweak(c, -22);
                if (lx == 0) c = tweak(c, 12); else if (lx == 14) c = tweak(c, -14);
                if (H2(x * 7, y * 13, seed) < 3) c = tweak(c, -40);
            }
        } else {   /* stone, 32 by 16, offset, bevelled, moss creeping out of the joints */
            int row = y / 16, bx = (x + (row & 1) * 16) % TS, lx = bx % 32, ly = y % 16, moss = vnoise(x, y, 8, seed + 2);
            if (lx >= 30 || ly >= 14) c = moss > 140 ? tweak(0x004F6B3A, n4 / 8) : tweak(0x00363B33, n4 / 10);
            else {
                c = tweak(STONE, (int)(hash((unsigned)(row * 2 + bx / 32) + seed) % 41) - 20 + n4 / 7 + n16 / 6);
                if (ly == 0 || lx == 0) c = tweak(c, 18); else if (ly == 13 || lx == 29) c = tweak(c, -20);
                if (moss > 185 && ly > 8) c = mix(c, 0x00557A3A, (moss - 185) * 3);
            }
        }
        W[i] = c;
        {   /* the pale way out: birch planks in a dark frame, two iron bands with rivets, a ring to pull */
            int lx = x % 16, rx = x - 41, ry = y - 33, r2 = rx * rx + ry * ry;
            c = tweak(0x00E6DECB, (int)(hash((unsigned)(x / 16) * 31u + seed) % 21) - 10 + (H2(x, y / 16, seed + 3) - 128) / 14 + n4 / 16);
            if (lx == 0) c = tweak(c, -46); else if (lx == 1) c = tweak(c, 14);
            if (x == 31 || x == 32) c = 0x004A4034;
            if ((y >= 10 && y <= 13) || (y >= 50 && y <= 53)) c = (x % 8 == 4 && (y == 11 || y == 51)) ? 0x009A9CA3 : (y == 10 || y == 50) ? 0x005A5C62 : 0x003A3B40;
            if (r2 >= 9 && r2 <= 20) c = ry < 0 ? 0x007A7C84 : 0x002E2E32;
            if (x < 3 || x > 60 || y < 3) c = tweak(0x006E5A44, n4 / 8);
            E[i] = c;
        }
        {   /* the locked door: dark iron in three plates, two gold bands with rivets, a keyhole plate */
            c = tweak(0x004A5560, n4 / 6 + n16 / 10);
            if (x == 21 || x == 42) c = 0x00262C33; else if (x == 22 || x == 43) c = tweak(c, 16);
            if ((y >= 8 && y <= 13) || (y >= 50 && y <= 55)) { int t = y % 42 - 8; c = t == 0 ? 0x00F4D35E : t == 5 ? 0x008A6A1C : GOLD; if (x % 8 == 3 && (t == 2 || t == 3)) c = 0x00FFF0B0; }
            if (x >= 25 && x <= 38 && y >= 24 && y <= 42) {
                int kx = 2 * x - 63, ky = y - 30;
                c = x == 25 || y == 24 ? 0x00F4D35E : x == 38 || y == 42 ? 0x008A6A1C : GOLD;
                if (kx * kx + 4 * ky * ky <= 24 || (y >= 31 && y <= 38 && (x == 31 || x == 32))) c = 0x00080808;
            }
            Lk[i] = c;
        }
        {   /* the floor: flagstones two by two a tile; on level 2 wet, mossy in the joints, the odd puddle catching the light */
            int lx = x % 32, ly = y % 32, slab = (y / 32) * 2 + x / 32;
            if (level == 1) {
                c = lx == 31 || ly == 31 ? tweak(0x00403A33, n4 / 10) : tweak(0x006C655C, (int)(hash((unsigned)slab + seed + 5) % 27) - 13 + n4 / 9 + n16 / 8);
                if (lx == 0 || ly == 0) c = tweak(c, 12); else if (lx == 30 || ly == 30) c = tweak(c, -12);
            } else {
                int moss = vnoise(x, y, 8, seed + 6), wet = vnoise(x, y, 16, seed + 7);
                c = lx == 31 || ly == 31 ? (moss > 120 ? 0x00435E35 : 0x00303428) : tweak(0x004E5249, (int)(hash((unsigned)slab + seed + 5) % 23) - 11 + n4 / 9);
                if (wet > 185 && lx != 31 && ly != 31) c = mix(c, 0x00384451, (wet - 185) * 5);
                if (wet > 212 && H2(x, y, seed + 8) < 40) c = 0x007E8C96;
            }
            F[i] = c;
        }
        if (level == 1) {   /* the ceiling: planks on dark beams */
            int ly = y % 16;
            c = tweak(0x005E4A34, (int)(hash((unsigned)(y / 16) + seed + 9) % 19) - 9 + (H2(x / 8, y, seed + 10) - 128) / 12 + n4 / 14);
            if (ly == 15) c = 0x00281E16; else if (ly == 0) c = tweak(c, 10);
            if (x < 6) c = tweak(0x003C2E20, n4 / 12 + (x == 5 ? -10 : 0));
        } else c = tweak(0x00403F3A, n16 / 4 + n4 / 8 + (vnoise(x, y, 2, seed + 11) - 128) / 14);   /* bare rock */
        C[i] = c;
    }
    for (int f = 0; f < 2; f++) {   /* a torch: the wall warmed round a sconce, the stick, the bracket, a flame in two shapes that take turns */
        unsigned *T = tex + (T_TORCH0 + f) * TS * TS;
        for (int y = 0; y < TS; y++) for (int x = 0; x < TS; x++) {
            int i = y * TS + x, dx = x - 32, dy = y - 16, d2 = dx * dx + dy * dy, r = y - (f ? 5 : 3);
            unsigned c = W[i];
            if (d2 < 420) c = mix(c, 0x00FFB060, (420 - d2) / 5);
            if (y >= 22 && y <= 40 && x >= 30 && x <= 33) c = x == 33 ? 0x004A321C : x == 30 ? 0x008C6640 : 0x006B4A2B;
            if (y >= 36 && y <= 44 && x >= 26 && x <= 37) c = y == 36 ? 0x0060626A : ((x == 26 || x == 37) && (y == 38 || y == 42)) ? 0x009A9CA3 : 0x002B2B2E;
            if (r >= 0 && r < 21) {
                int cx = 32 + (r < 9 ? (f ? 1 : -1) : 0), ax = x < cx ? cx - 1 - x : x - cx, hw = FL[r];
                if (ax < hw) c = LIT | (r > 7 && ax <= hw / 3 ? 0x00FFF6C8 : ax <= hw * 2 / 3 ? 0x00FFC84A : 0x00F07A1E);
            }
            T[i] = c;
        }
    }
}
/* Each tile corner's torch light. A torch lights only the open tiles it can reach in five steps from the hall its
   face looks into, so it never glows through a wall into the next hall; within those, it falls off with the square
   of the distance and is gone by four and a half tiles. */
static void light_up(void) {
    int (*acc)[MW + 1] = lw->acc, (*mark)[MW + 1] = lw->mark, (*step)[MW] = lw->step, *q = lw->q;
    for (int y = 0; y <= MH; y++) for (int x = 0; x <= MW; x++) { acc[y][x] = 0; mark[y][x] = -1; }
    for (int ty = 0; ty < MH; ty++) for (int tx = 0; tx < MW; tx++) if (map[ty][tx] == 't') {
        int id = ty * MW + tx, qh = 0, qt = 0;
        for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) step[y][x] = -1;
        static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int d = 0; d < 4; d++) { int x = tx + D[d][0], y = ty + D[d][1]; if (!solid(x, y) && step[y][x] < 0) { step[y][x] = 0; q[qt++] = y * MW + x; } }
        while (qh < qt) {
            int c = q[qh++], x = c % MW, y = c / MW;
            for (int vy = y; vy <= y + 1; vy++) for (int vx = x; vx <= x + 1; vx++) {   /* this tile's corners, once a torch */
                if (mark[vy][vx] == id) continue;
                mark[vy][vx] = id;
                int dx = 2 * vx - 2 * tx - 1, dy = 2 * vy - 2 * ty - 1, d2 = dx * dx + dy * dy;   /* doubled, so the torch sits at its tile's centre */
                if (d2 < 81) { int k = 256 - d2 * 256 / 81; acc[vy][vx] += k * k >> 8; }
            }
            if (step[y][x] >= 5) continue;
            for (int d = 0; d < 4; d++) { int nx = x + D[d][0], ny = y + D[d][1]; if (!solid(nx, ny) && step[ny][nx] < 0) { step[ny][nx] = step[y][x] + 1; q[qt++] = ny * MW + nx; } }
        }
    }
    for (int y = 0; y <= MH; y++) for (int x = 0; x <= MW; x++) lv[y][x] = (unsigned char)((acc[y][x] > 255 ? 255 : acc[y][x]) * 5 / 8);   /* at most 160: warm, not blown out */
}
static int lightat(int x, int y) {   /* the torch light at a point, between its tile's four corners */
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > MW * ONE - 1) x = MW * ONE - 1;
    if (y > MH * ONE - 1) y = MH * ONE - 1;
    int ix = x >> 16, iy = y >> 16, fx = (x >> 8) & 255, fy = (y >> 8) & 255;
    int a = lv[iy][ix] * (256 - fx) + lv[iy][ix + 1] * fx, b = lv[iy + 1][ix] * (256 - fx) + lv[iy + 1][ix + 1] * fx;
    return ((a >> 8) * (256 - fy) + (b >> 8) * fy) >> 8;
}
static int amb(int d) {   /* the lantern you carry: bright at hand, gone by six tiles; a shot lights everything for a moment */
    int a = 212 - (int)((unsigned)d * 30u >> 16);
    return (a < 34 ? 34 : a) + (flash > 3 ? 46 : 0);
}
struct lf { int r, g, b; };
static struct lf mklf(int a, int t) {   /* torchlight is warm; nothing lit past 1.3 times its own colour */
    struct lf f = {a + t, a + t * 3 / 4, a + t * 2 / 5};
    if (f.r > 330) f.r = 330;
    if (f.g > 330) f.g = 330;
    return f;
}
static unsigned lit(unsigned c, struct lf f) {
    if (c & LIT) return c & 0x00FFFFFF;
    int r = (int)((c >> 16) & 255) * f.r >> 8, g = (int)((c >> 8) & 255) * f.g >> 8, b = (int)(c & 255) * f.b >> 8;
    return (unsigned)(r > 255 ? 255 : r) << 16 | (unsigned)(g > 255 ? 255 : g) << 8 | (unsigned)(b > 255 ? 255 : b);
}

static void load(int lv) {
    level = lv; nfoes = 0; nitems = 0; kills = 0; ang = 0; haskey = 0;
    for (int i = 0; i < MAXB; i++) bolts[i].live = 0;
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) {
        char c = LEVELS[lv - 1][y][x];
        int cx = x * ONE + ONE / 2, cy = y * ONE + ONE / 2;
        seen[y][x] = 0;
        map[y][x] = c == '#' || c == 't' || c == 'E' || c == 'L' ? c : '.';
        if (c == 'P') { px = cx; py = cy; }
        if ((c == 'M' || c == 'S' || c == 'B') && nfoes < MAXE) {
            struct foe *f = &foes[nfoes];
            f->x = cx; f->y = cy; f->kind = c == 'M' ? GRUB : c == 'S' ? SPITTER : BRUTE;
            f->hp = f->kind + 1; f->die = 0; f->hit = 0; f->dir = 1; f->flash = 0; f->bite = 0; f->cool = 90 + 37 * nfoes++;
        }
        if ((c == 'h' || c == 'a' || c == 'k') && nitems < MAXI) { struct item *it = &items[nitems++]; it->x = cx; it->y = cy; it->kind = c; it->taken = 0; }
    }
    make_textures(); light_up();
    dirty = 1;
}
static void start(void) {
    total = 0; health = 100; ammo = 20; over = 0; flash = 0; kick = 0; puff = 0; hurt = 0; awake = 0; played = 0; note_t = 0;
    load(1);
}

/* The camera: dir is the way you face, plane the screen's half-width, both Q14. */
static int dirx(void) { return cosq(ang); }
static int diry(void) { return sinq(ang); }
static int planex(void) { return sinq(ang) * K >> 14; }
static int planey(void) { return -cosq(ang) * K >> 14; }

static int nrays(void) { return vw() * jt_scale(&win) / RW; }
/* The view: one ray per two device pixels, walls 64 texels high drawn at full device resolution, each lit by the
   lantern you carry and the torches near where the ray met it; then the floor and ceiling cast a row at a time (a
   logical row: two device rows at scale 2) where no wall covers them, textured and lit the same way. */
static void cast(void) {
    int k = jt_scale(&win), Wd = vw() * k, Hd = vh() * k, DW = (int)win.width * k, rays = Wd / RW, tf = (played / 9) & 1;
    int dx = dirx(), dy = diry(), plx = planex(), ply = planey();
    unsigned *P = win.pixels;
    seen[py >> 16][px >> 16] = 1;
    torch_seen = 0;
    for (int r = 0; r < rays; r++) {
        int cam = (2 * r * RW + RW - Wd) * 16384 / Wd;
        int rdx = dx + (plx * cam >> 14), rdy = dy + (ply * cam >> 14);
        int mx = px >> 16, my = py >> 16, stx, sty, side = 0;
        int ddx = rdx ? iabs((1 << 30) / rdx) : 0, ddy = rdy ? iabs((1 << 30) / rdy) : 0;
        int sdx, sdy;
        if (!rdx) { sdx = 0x7FFFFFFF; stx = 0; }
        else if (rdx < 0) { stx = -1; sdx = (int)((long long)(px - (mx << 16)) * ddx >> 16); }
        else { stx = 1; sdx = (int)((long long)(((mx + 1) << 16) - px) * ddx >> 16); }
        if (!rdy) { sdy = 0x7FFFFFFF; sty = 0; }
        else if (rdy < 0) { sty = -1; sdy = (int)((long long)(py - (my << 16)) * ddy >> 16); }
        else { sty = 1; sdy = (int)((long long)(((my + 1) << 16) - py) * ddy >> 16); }
        for (int i = 0; i < 64; i++) {
            if (sdx < sdy) { sdx += ddx; mx += stx; side = 0; } else { sdy += ddy; my += sty; side = 1; }
            if (mx >= 0 && my >= 0 && mx < MW && my < MH) seen[my][mx] = 1;
            if (solid(mx, my)) break;
        }
        int perp = side == 0 ? sdx - ddx : sdy - ddy;
        if (perp < 4096) perp = 4096;
        zbuf[r] = perp;
        int hit = side == 0 ? py + (int)((long long)perp * rdy >> 14) : px + (int)((long long)perp * rdx >> 14);
        int u = (hit >> 10) & (TS - 1);
        if ((side == 0 && rdx < 0) || (side == 1 && rdy > 0)) u = TS - 1 - u;
        int lh = (Hd << 16) / perp;
        if (lh > Hd * 8) lh = Hd * 8;
        if (lh < 1) lh = 1;
        int y0 = Hd / 2 - lh / 2, ys = y0 < 0 ? 0 : y0, ye = y0 + lh > Hd ? Hd : y0 + lh;
        wtop[r] = (short)ys; wbot[r] = (short)ye;
        char c = at(mx, my);
        if (c == 't') torch_seen = 1;
        const unsigned *T = tex + (c == 'E' ? T_EXIT : c == 'L' ? T_LOCK : c == 't' ? T_TORCH0 + tf : T_WALL) * TS * TS + u;
        int wx = side == 0 ? (stx > 0 ? mx << 16 : (mx + 1) << 16) : hit, wy = side == 0 ? hit : (sty > 0 ? my << 16 : (my + 1) << 16);
        int a = amb(perp), t = lightat(wx, wy) * flick >> 8;
        if (side) { a = a * 3 / 4; t = t * 3 / 4; }
        struct lf f = mklf(a, t);
        int vstep = (TS << 16) / lh, v = (ys - y0) * vstep;
        unsigned last = 0xFFFFFFFFu, col = 0, *p = P + ys * DW + r * RW;
        for (int y = ys; y < ye; y++, v += vstep, p += DW) {
            unsigned tx = T[((v >> 16) & (TS - 1)) * TS];
            if (tx != last) { last = tx; col = lit(tx, f); }
            p[0] = col; p[1] = col;
        }
    }
    const unsigned *Fl = tex + T_FLOOR * TS * TS, *Ce = tex + T_CEIL * TS * TS;
    int rd0x = dx - plx, rd0y = dy - ply, rd1x = dx + plx, rd1y = dy + ply;
    for (int y = Hd / 2; y < Hd; y += k) {
        int rd = (Hd << 16) / (2 * y + k + 1 - Hd);   /* how far away this row of floor lies, Q16 tiles */
        if (rd > (24 << 16)) rd = 24 << 16;
        int a = amb(rd);
        int fx = px + (int)((long long)rd * rd0x >> 14), fy = py + (int)((long long)rd * rd0y >> 14);
        int sx = (int)(((long long)rd * (rd1x - rd0x)) >> 6) / Wd, sy = (int)(((long long)rd * (rd1y - rd0y)) >> 6) / Wd;   /* Q24 a device pixel */
        int X = fx * 256 + sx, Y = fy * 256 + sy;
        for (int r = 0; r < rays; r++, X += sx * RW, Y += sy * RW) {
            int fl = y + k > wbot[r], ce = Hd - y - k < wtop[r];
            if (!fl && !ce) continue;
            int qx = X >> 8, qy = Y >> 8, ti = ((qy >> 10) & (TS - 1)) * TS + ((qx >> 10) & (TS - 1));
            int t = lightat(qx, qy) * flick >> 8;
            unsigned cf = lit(Fl[ti], mklf(a, t)), cc = lit(Ce[ti], mklf(a * 7 / 8, t * 3 / 4));
            for (int j = 0; j < k && y + j < Hd; j++) {
                int yy = y + j, cy = Hd - 1 - yy;
                if (yy >= wbot[r]) { unsigned *p = P + yy * DW + r * RW; p[0] = cf; p[1] = cf; }
                if (cy >= 0 && cy < wtop[r]) { unsigned *p = P + cy * DW + r * RW; p[0] = cc; p[1] = cc; }
            }
        }
    }
    if ((Wd & 1) && Wd > 1) for (int y = 0; y < Hd; y++) P[y * DW + Wd - 1] = P[y * DW + Wd - 2];   /* 26.17.0: an odd width at scale 1 has one column past the last ray; it copies its neighbour, or a hit's red edge stayed there */
}

/* Where a thing falls on screen, in device pixels: its x, its depth (Q16) and the height of a tile there; 0 when it is behind you. */
static int project(int wx, int wy, int *sx, int *ty, int *sh) {
    int k = jt_scale(&win), W = vw() * k, H = vh() * k, spx = wx - px, spy = wy - py;
    int tx = (int)(((long long)diry() * spx - (long long)dirx() * spy) >> 14) / 1000 * 1515;
    int t = (int)(((long long)(-planey()) * spx + (long long)planex() * spy) >> 14) / 1000 * 1515;
    if (t < 8192) return 0;
    int r = tx / (t >> 12);   /* Q12, -4096..4096 across the screen */
    if (iabs(r) > 8192) return 0;
    *sx = W / 2 + (W / 2 * r >> 12); *ty = t; *sh = (H << 16) / t;
    return 1;
}
static unsigned pal(char ch) {   /* the pixel art's colours */
    switch (ch) {
    case 'a': return 0x002A1A10; case 'b': return 0x007A4E2A; case 'c': return 0x00A8784A; case 'd': return 0x00553418;
    case 'e': return LIT | EYES; case 'f': return 0x00D8CFC0; case 'g': return 0x003A2414;
    case 'h': return 0x001E2A16; case 'i': return 0x004E6B3A; case 'j': return 0x007FA05A; case 'k': return 0x0034482A;
    case 'm': return ready ? LIT | 0x009BE15D : 0x00203018; case 'n': return 0x00E8E0C8;
    case 'o': return 0x0015171C; case 'p': return 0x003B3F4A; case 'q': return 0x005C6270; case 'r': return 0x002A2D35;
    case 's': return LIT | 0x00FF9F1C; case 'u': return 0x005A3A22;
    case 'w': return 0x00ECECEC; case 'x': return 0x009A9A9A; case 'y': return 0x003FA34D;
    case 'z': return 0x00C9A227; case 'Z': return 0x006A5416; case 'K': return 0x00B03A2E; case 'G': return GOLD; case 'H': return 0x00F4D35E;
    case 'R': return 0x005A1810; case 'S': return 0x003A2616; case 'B': return LIT | 0x009BE15D; case 'C': return LIT | 0x00E8FFD0;
    case 'I': return 0x002A2B2F; case 'J': return 0x004A4C52; case 'L': return 0x007A7D85;
    case 'W': return 0x006B4A2B; case 'X': return 0x008C6640; case 'Y': return 0x0046301B; case 'N': return 0x00C08A62; case 'P': return 0x008E5E40;
    case 'F': return LIT | 0x00FFD25A; case 'E': return LIT | 0x00FFF6D0; case 'O': return LIT | 0x00FF8A1E;
    }
    return 0x00FF00FF;
}
/* Pixel art w x h scaled into the device box left, top, width, height; behind any wall nearer than depth ty (0: in
   front of everything, the gun); lit by f; white while it flashes from a hit. */
static void art(const char *a, int w, int h, int left, int top, int width, int height, int ty, struct lf f, int white) {
    int k = jt_scale(&win), Wd = nrays() * RW, Hd = vh() * k, DW = (int)win.width * k;
    if (width < 1 || height < 1) return;
    int us = (w << 16) / width, vs = (h << 16) / height;
    int x0 = left < 0 ? 0 : left, x1 = left + width > Wd ? Wd : left + width, y0 = top < 0 ? 0 : top, y1 = top + height > Hd ? Hd : top + height;
    for (int x = x0; x < x1; x++) {
        if (ty && ty >= zbuf[x / RW]) continue;
        const char *col = a + (((x - left) * us) >> 16);
        unsigned *p = win.pixels + y0 * DW + x, cc = 0;
        char lc = 0;
        for (int y = y0; y < y1; y++, p += DW) {
            char ch = col[(((y - top) * vs) >> 16) * w];
            if (ch == '.') continue;
            if (ch != lc) { unsigned c = pal(ch); lc = ch; cc = white && !(c & LIT) ? HURT : lit(c, f); }
            *p = cc;
        }
    }
}
static void flinch(const struct foe *e, int w, int *fx, int *fy) {   /* a wounded creature jerks away from the shot and squats, then recovers */
    if (e->hit <= 0) return;
    *fx = e->dir * w * e->hit / 70; *fy = w * e->hit / 90;
}
/* A creature dying: t counts 0..DIE. It is knocked off to one side (white at first), sags and shrinks into the
   stain's box, throws a few bits, then the stain settles in. Bigger kinds sag later and throw more. */
static void dying(const struct foe *e, int sx, int floor, int sh, int ty, struct lf f) {
    int t = DIE - e->die, ch = sh * 9 / 100, cw = ch * CORPSE_W / CORPSE_H, h, w, ph, delay = e->kind == BRUTE ? 10 : e->kind == SPITTER ? 6 : 3, n = e->kind == BRUTE ? 7 : e->kind == SPITTER ? 5 : 3;
    const char *a; int aw, ah, fr = ((e->x + e->y) >> 14) & 1;
    char bc = e->kind == GRUB ? 'j' : e->kind == SPITTER ? 'L' : 'N', bd = e->kind == GRUB ? 'C' : e->kind == SPITTER ? 'w' : 'O';   /* a bit's two colours */
    if (e->kind == GRUB) { a = fr ? GRUB1 : GRUB0; aw = GRUB0_W; ah = GRUB0_H; ph = 38; }
    else if (e->kind == SPITTER) { a = fr ? SPIT1 : SPIT0; aw = SPIT0_W; ah = SPIT0_H; ph = 72; }
    else { a = fr ? BRUTE1 : BRUTE0; aw = BRUTE0_W; ah = BRUTE0_H; ph = 95; }
    h = sh * ph / 100; w = h * aw / ah;
    int body = t < 40;
    if (body) {
        int u = t <= delay ? 0 : (t - delay) * 256 / (40 - delay);   /* 0..256 */
        u = u * u >> 8;   /* slow to start: it staggers, then drops */
        int bh = h + (ch - h) * u / 256, bw = w + (cw - w) * u / 256;
        int off = (t <= 16 ? t : (40 - t) * 16 / 24) * w * e->dir / 64;
        art(a, aw, ah, sx - bw / 2 + off, floor - bh, bw, bh, ty, f, t < 8);
    } else {
        int pop = t < 44 ? 100 + (44 - t) * 4 : 100;   /* the stain settles: a little wide, then flat */
        int sw = cw * pop / 100;
        art(CORPSE, CORPSE_W, CORPSE_H, sx - sw / 2, floor - ch, sw, ch, ty, f, 0);
    }
    for (int i = 0; i < n && t < 36; i++) {   /* bits fly out and fall; they are gone before the stain is done */
        int vx = (int)(hash((unsigned)i * 31u + (unsigned)e->kind) % 15u) - 7, vy = 4 + (int)(hash((unsigned)i * 17u + 5u) % 6u);
        int bx = sx + vx * t * sh / 800, by = floor - h / 2 - vy * t * sh / 800 + t * t * sh / 2500, bs = sh * (e->kind == BRUTE ? 7 : 6) / 100 + 2;
        if (by > floor - bs) by = floor - bs;
        char one[2] = { (i & 1) ? bc : bd, 0 };
        art(one, 1, 1, bx - bs / 2, by - bs / 2, bs, bs, ty, f, 0);
    }
}
static void sprites(void) {
    enum { N = MAXE + MAXI + MAXB };
    int order[N], depth[N], n = 0, Hd = vh() * jt_scale(&win);
    for (int i = 0; i < nfoes + nitems + MAXB; i++) {
        int sx, ty, sh, wx, wy;
        if (i < nfoes) { wx = foes[i].x; wy = foes[i].y; }
        else if (i < nfoes + nitems) { const struct item *it = &items[i - nfoes]; if (it->taken) continue; wx = it->x; wy = it->y; }
        else { const struct bolt *b = &bolts[i - nfoes - nitems]; if (!b->live) continue; wx = b->x; wy = b->y; }
        if (project(wx, wy, &sx, &ty, &sh)) { order[n] = i; depth[n] = ty; n++; }
    }
    for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) if (depth[b] > depth[a]) {   /* far first */
        int t = depth[a]; depth[a] = depth[b]; depth[b] = t; t = order[a]; order[a] = order[b]; order[b] = t;
    }
    for (int q = 0; q < n; q++) {
        int i = order[q], sx, ty, sh, wx, wy;
        if (i < nfoes) { wx = foes[i].x; wy = foes[i].y; }
        else if (i < nfoes + nitems) { wx = items[i - nfoes].x; wy = items[i - nfoes].y; }
        else { wx = bolts[i - nfoes - nitems].x; wy = bolts[i - nfoes - nitems].y; }
        project(wx, wy, &sx, &ty, &sh);
        struct lf f = mklf(amb(ty), lightat(wx, wy) * flick >> 8);
        int floor = Hd / 2 + sh / 2, h, w;
        if (i < nfoes) {
            const struct foe *e = &foes[i];
            int fr = ((e->x + e->y) >> 14) & 1;   /* a step every quarter tile walked */
            if (e->hp <= 0) { dying(e, sx, floor, sh, ty, f); continue; }
            ready = e->kind == SPITTER && e->cool < 30;
            int fx = 0, fy = 0;   /* a flinch: it jerks to one side and squats */
            if (e->kind == GRUB) { h = sh * 38 / 100; w = h * GRUB0_W / GRUB0_H; flinch(e, w, &fx, &fy); art(fr ? GRUB1 : GRUB0, GRUB0_W, GRUB0_H, sx - w / 2 + fx, floor - h + fy, w, h, ty, f, e->flash > 0); }
            else if (e->kind == SPITTER) { h = sh * 72 / 100; w = h * SPIT0_W / SPIT0_H; flinch(e, w, &fx, &fy); art(fr ? SPIT1 : SPIT0, SPIT0_W, SPIT0_H, sx - w / 2 + fx, floor - h + fy, w, h, ty, f, e->flash > 0); }
            else { h = sh * 95 / 100; w = h * BRUTE0_W / BRUTE0_H; flinch(e, w, &fx, &fy); art(fr ? BRUTE1 : BRUTE0, BRUTE0_W, BRUTE0_H, sx - w / 2 + fx, floor - h + fy, w, h, ty, f, e->flash > 0); }
        } else if (i < nfoes + nitems) {
            int kind = items[i - nfoes].kind;
            if (kind == 'h') { h = sh * 15 / 100; w = h * HEALTH_W / HEALTH_H; art(HEALTH, HEALTH_W, HEALTH_H, sx - w / 2, floor - h, w, h, ty, f, 0); }
            else if (kind == 'a') { h = sh * 13 / 100; w = h * SHELLS_W / SHELLS_H; art(SHELLS, SHELLS_W, SHELLS_H, sx - w / 2, floor - h, w, h, ty, f, 0); }
            else { h = sh * 8 / 100; w = h * KEY_W / KEY_H; art(KEY, KEY_W, KEY_H, sx - w / 2, floor - h - sh / 40, w, h, ty, mklf(256, 80), 0); }   /* the key catches the light */
        } else { h = sh * 16 / 100; art(BOLT, BOLT_W, BOLT_H, sx - h / 2, Hd / 2 - h / 2, h, h, ty, f, 0); }
    }
    if (puff > 0) {   /* where the shot landed: sparks and a cloud on a wall, a spray on a creature */
        int sx, ty, sh;
        if (project(pfx, pfy, &sx, &ty, &sh)) {
            /* a far, dark wall still shows it: never dimmer than 190 of 256, never sized for a wall under 40% of the view */
            int al = amb(ty), big = sh < Hd * 2 / 5 ? Hd * 2 / 5 : sh;
            struct lf f = mklf(al < 190 ? 190 : al, lightat(pfx, pfy) * flick >> 8);
            int a = PUFFT - puff, cy = Hd / 2 + sh / 2 - sh * pfh / 100, r = big * (a + 3) / 110 + 1, bs = big * (PUFFT - a) / 520 + 2;
            for (int i = 0; i < 10; i++) {
                int ang = (int)(hash((unsigned)i * 977u) & 255), rr = r * (i < 4 ? 1 : 2) / 2 + 1;
                char one[2] = { i < 4 && a < 10 ? 'F' : pfc, 0 };
                art(one, 1, 1, sx + (cosq(ang) * rr >> 14) - bs / 2, cy + (sinq(ang) * rr >> 14) + a * big / 500 - bs / 2, bs, bs, ty, f, 0);
            }
        }
    }
}
static void gun(void) {   /* the shotgun in your hands: it sways as you walk, kicks and flashes when it fires */
    int k = jt_scale(&win), Wd = nrays() * RW, Hd = vh() * k, s = sinq(bob >> 9);
    int gh = Hd * 40 / 100, gw = gh * GUN_W / GUN_H, sway = s * 7 * k >> 14;
    int gx = Wd / 2 - gw / 2 + sway, gy = Hd - gh + gh / 12 + (iabs(s) * 5 * k >> 14) + (kick > 0 ? KICK[KICKT - kick] * gh / 100 : 0);
    struct lf f = mklf(amb(0), lightat(px, py) * flick >> 8);
    if (kick > 16) { int fh = gh * 28 / 100 * (kick - 14) / 14, fw = fh * FLASH_W / FLASH_H; art(FLASH, FLASH_W, FLASH_H, Wd / 2 - fw / 2 + sway, gy - fh * 2 / 3, fw, fh, 0, f, 0); }
    art(GUN, GUN_W, GUN_H, gx, gy, gw, gh, 0, f, 0);
    if (kick > 5 && kick <= 17) {   /* the pump throws the spent shell up and out */
        int dt = 17 - kick, ss = gh / 14 + 1;
        art("z", 1, 1, Wd / 2 + gw / 8 + sway + dt * gw / 40, gy + gh / 5 - dt * (12 - dt) * gh / 300, ss, ss, 0, f, 0);
    }
}

/* 26.17.0: the map is drawn with the world's y up, as the view sees it (the camera's right is -y), so a turn left
   turns the arrow left and a passage on your left is on the arrow's left; it was a mirror image. */
static void mappos(int wx, int wy, int x0, int y0, int c, int *sx, int *sy) {
    *sx = x0 + (int)((long long)wx * c >> 16); *sy = y0 + (int)((long long)((MH << 16) - wy) * c >> 16);
}
static void minimap(void) {   /* what you have seen, top right: walls, doors, you and the way you face */
    if (!mapon) return;
    int c = 4, x0 = vw() - MW * c - 10, y0 = 10;
    jt_rrect(&win, x0 - 6, y0 - 6, MW * c + 12, MH * c + 12, 7, 0x002C5BC4);   /* 26.21.7: a navy card with a lit rim */
    jt_rrect(&win, x0 - 5, y0 - 5, MW * c + 10, MH * c + 10, 6, 0x000A1536);
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) {
        if (!seen[y][x]) continue;
        char m = map[y][x];
        unsigned col = m == '#' ? (level == 2 ? 0x007A8574 : 0x009A6A50) : m == 't' ? 0x00FF9F3A : m == 'E' ? DOOR : m == 'L' ? GOLD : 0x00332F2A;
        rect(x0 + x * c, y0 + (MH - 1 - y) * c, c, c, col);
    }
    for (int i = 0; i < nitems; i++)
        if (!items[i].taken && items[i].kind == 'k' && seen[items[i].y >> 16][items[i].x >> 16]) rect(x0 + (items[i].x >> 16) * c + 1, y0 + (MH - 1 - (items[i].y >> 16)) * c + 1, 2, 2, GOLD);
    int mx, my; mappos(px, py, x0, y0, c, &mx, &my);
    rect(mx - 1, my - 1, 3, 3, GREEN);
    rect(mx + (dirx() * 4 >> 14), my - (diry() * 4 >> 14), 1, 1, GREEN);
}

static void hud(void) {
    int W = (int)win.width, H = vh();
    char b[96]; int n;
    gun();
    rect(W / 2 - 6, H / 2, 5, 1, DOOR); rect(W / 2 + 2, H / 2, 5, 1, DOOR); rect(W / 2, H / 2 - 6, 1, 5, DOOR); rect(W / 2, H / 2 + 2, 1, 5, DOOR);   /* the crosshair, open in the middle */
    if (hurt) {   /* bitten or hit: the edges of the view go red */
        int t = hurt > 4 ? 6 : 3;
        rect(0, 0, W, t, BLOOD); rect(0, H - t, W, t, BLOOD); rect(0, 0, t, H, BLOOD); rect(W - t, 0, t, H, BLOOD);
    }
    minimap();
    /* 26.21.7: the HUD in the games' arcade look: a navy strip, a health bar that goes from mint to amber to orange, the
       shells as shells, the key as a key, and the counts in bold */
    rect(0, H, W, HUDH, NAVY); rect(0, H, W, 1, 0x002C5BC4);
    int cy = H + HUDH / 2, hp = health < 0 ? 0 : health > 100 ? 100 : health, x = 12;
    unsigned hc = hp > 60 ? 0x0034D399u : hp > 30 ? 0x00FFB020u : 0x00FB923Cu;
    rect(x + 3, cy - 6, 3, 12, hc); rect(x, cy - 2 + 1 - 1, 9, 3, hc); x += 14;   /* a cross */
    jt_rrect(&win, x, cy - 5, 84, 10, 5, 0x000A1536);
    if (hp) jt_rrect(&win, x, cy - 5, 10 + hp * 74 / 100, 10, 5, hc);
    x += 92;
    utoa10((unsigned)hp, b); x = text(b, x, H + 7, TEXTW, JT_FACE_BOLD) + 18;
    for (int i = 0; i < 3; i++) { jt_rrect(&win, x + i * 6, cy - 6, 4, 12, 2, ammo > i ? 0x00FFB020u : 0x003A4E84u); rect(x + i * 6, cy + 3, 4, 2, 0x00C9873Au); }
    x += 22;
    utoa10((unsigned)ammo, b); x = text(b, x, H + 7, ammo ? 0x00FFD474u : 0x00FB923Cu, JT_FACE_BOLD) + 18;
    if (haskey) {   /* a gold key: a ring and a toothed shaft */
        jt_disc(&win, x + 4, cy, 4, GOLD); jt_disc(&win, x + 4, cy, 2, NAVY);
        rect(x + 8, cy - 1, 10, 3, GOLD); rect(x + 14, cy + 2, 2, 3, GOLD); rect(x + 17, cy + 2, 2, 2, GOLD);
        x += 30;
    }
    x = text("Level ", x, H + 7, BANDDIM, JT_FACE_BODY);
    utoa10((unsigned)level, b); x = text(b, x, H + 7, TEXTW, JT_FACE_BOLD);
    x = text("   Down ", x, H + 7, BANDDIM, JT_FACE_BODY);
    utoa10((unsigned)kills, b); x = text(b, x, H + 7, TEXTW, JT_FACE_BOLD);
    x = text(" of ", x, H + 7, BANDDIM, JT_FACE_BODY); utoa10((unsigned)nfoes, b); x = text(b, x, H + 7, TEXTW, JT_FACE_BOLD);
    (void)n;
    char fit[96];
    const char *msg = note_t && note ? note : "find the key, then the pale door   space fires   arrows walk and turn   q e strafe   shift runs   m map";
    int room = W - 14 - x - 20, mw;
    msg = jt_text_hints(JT_FACE_BODY, msg, room, fit);   /* clear of the counts */
    mw = jt_text_width(JT_FACE_BODY, msg);
    if (mw <= room) text(msg, W - 14 - mw, H + 7, note_t ? EYES : BANDDIM, JT_FACE_BODY);
    else if (note_t && note) {   /* 26.16.4: a note with no room beside the counts goes in a band above them, never over them */
        jt_rrect(&win, W / 2 - mw / 2 - 10, H - 26, mw + 20, 24, 8, NAVY);
        text(note, W / 2 - mw / 2, H - 20, EYES, JT_FACE_BODY);
    }   /* and hints that do not fit are left out */
}

/* The end of a level, of you, or of the game: the view dimmed and tinted, a title, the count and the time. */
static void ending(void) {
    int k = jt_scale(&win);
    unsigned W = win.width * (unsigned)k, tint = over == 2 ? 0x00480606 : over == 1 ? 0x00082A12 : 0x000C1430;
    for (unsigned i = 0, nn = W * (unsigned)(vh() * k); i < nn; i++) win.pixels[i] = ((win.pixels[i] >> 2) & 0x003F3F3F) + tint;
    const char *title = over == 2 ? "You died" : over == 1 ? "You got out" : "Level cleared";
    int cx = (int)win.width / 2, y = vh() / 2 - 40;
    jt_rrect(&win, cx - 170, y - 22, 340, 126, 14, 0x000A1536);   /* 26.21.7: on a navy card, as the other games say it */
    if (k < 2 || jt_text_draw_pct(&win, JT_FACE_BOLD, cx - jt_text_width(JT_FACE_BOLD, title), y - 8, over == 2 ? 0x00FB923C : over == 1 ? 0x0034D399 : 0x00FFD474, title, 200) < 0)
        text(title, cx - jt_text_width(JT_FACE_BOLD, title) / 2, y, over == 2 ? 0x00FB923C : over == 1 ? 0x0034D399 : 0x00FFD474, JT_FACE_BOLD);   /* 26.17.0: the display face is digits only */
    char b[96]; int n = cat(b, 0, "Level "); n = catn(b, n, level); n = cat(b, n, "   Down "); n = catn(b, n, total);
    n = cat(b, n, "   Time "); n = catn(b, n, played / 6000); n = cat(b, n, played / 100 % 60 < 10 ? ":0" : ":"); catn(b, n, played / 100 % 60);
    text(b, cx - jt_text_width(JT_FACE_BODY, b) / 2, y + 44, BANDDIM, JT_FACE_BODY);
    const char *go = over == 3 ? "Space goes deeper" : "Space plays again";
    text(go, cx - jt_text_width(JT_FACE_BOLD, go) / 2, y + 68, TEXTW, JT_FACE_BOLD);
}
static void render(void) { cast(); sprites(); hud(); if (over) ending(); dirty = 0; }

static void hit_you(int dmg) {
    health -= dmg; hurt = 8; dirty = 1;
    say_n("depths: health ", health < 0 ? 0 : health);
    if (health <= 0) { over = 2; say("depths: down\n"); }
}
static void pick(void) {   /* whatever lies where you stand */
    for (int i = 0; i < nitems; i++) {
        struct item *it = &items[i];
        if (it->taken || iabs(it->x - px) > ONE * 45 / 100 || iabs(it->y - py) > ONE * 45 / 100) continue;
        if (it->kind == 'h') { if (health >= 100) continue; health = health + 25 > 100 ? 100 : health + 25; tell("A health pack. +25"); say("depths: got health\n"); }
        else if (it->kind == 'a') { if (ammo >= 50) continue; ammo = ammo + 10 > 50 ? 50 : ammo + 10; tell("A box of shells. +10"); say("depths: got ammo\n"); }
        else { haskey = 1; tell("The gold key. It opens the banded door"); say("depths: got key\n"); }
        it->taken = 1;
    }
}
static const char LOCKED[] = "Locked. Find the gold key";
/* One step along (fx, fy), a Q14 unit vector: walking is along the view, strafing (26.17.0) along the camera plane. */
static void go(int fx, int fy, int step) {
    int nx = px + (int)((long long)fx * step >> 14), ny = py + (int)((long long)fy * step >> 14);
    int m = ONE / 5, ex = nx + (nx > px ? m : -m), ey = ny + (ny > py ? m : -m);
    char cx = at(ex >> 16, py >> 16), cy = at(px >> 16, ey >> 16);
    if (cx == 'E' || cy == 'E') {
        if (level < NLEVEL) { over = 3; say_n("depths: cleared ", level); }
        else { over = 1; say("depths: escaped\n"); }
        dirty = 1; return;
    }
    if (cx == 'L' || cy == 'L') {
        int lx = cx == 'L' ? ex >> 16 : px >> 16, ly = cx == 'L' ? py >> 16 : ey >> 16;
        if (haskey) { map[ly][lx] = '.'; tell("The door swings open"); say("depths: door opened\n"); }
        else if (note != LOCKED || !note_t) { tell(LOCKED); say("depths: locked\n"); }
        else note_t = 220;
        return;
    }
    if (!solid(ex >> 16, py >> 16)) px = nx;
    if (!solid(px >> 16, ey >> 16)) py = ny;
    bob = (bob + (step < 0 ? -step : step)) & 0xFFFFF;   /* only its low bits sway the gun; kept small so it never overflows */
    pick();
}
static void walk(int step) { go(dirx(), diry(), step); }
static void strafe(int step) { go(diry(), -dirx(), step); }   /* + is to the right: the plane the rays fan across */
/* Whether a point can see you: the straight line between, sampled every quarter tile, crosses no wall. */
static int sees_from(int fx, int fy) {
    int dx = px - fx, dy = py - fy, n = (iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy)) / (ONE / 4) + 1;
    for (int i = 1; i < n; i++) if (solid((fx + dx / n * i) >> 16, (fy + dy / n * i) >> 16)) return 0;
    return 1;
}
static int aim(void);
static void fire(void) {   /* the nearest creature in front of you, inside the crosshair's cone (wider up close), that no wall hides */
    if (!ammo) { tell("Out of shells"); say("depths: click\n"); return; }
    ammo--; flash = 6; kick = KICKT; dirty = 1;
    int best = aim();
    if (best < 0) {   /* the shot hits the wall ahead: dust and sparks just in front of it */
        int wall = zbuf[nrays() / 2] - ONE / 8; if (wall < ONE / 4) wall = ONE / 4;
        pfx = px + ((dirx() >> 2) * (wall >> 4) >> 8); pfy = py + ((diry() >> 2) * (wall >> 4) >> 8); pfh = 50; pfc = 'x'; puff = PUFFT;
        return;
    }
    struct foe *f = &foes[best];
    f->flash = 8; f->hit = 12; f->dir = hash((unsigned)(f->x ^ f->y) + (unsigned)ammo) & 1 ? 1 : -1;
    pfx = f->x; pfy = f->y; pfh = f->kind == GRUB ? 20 : f->kind == SPITTER ? 40 : 50; pfc = f->kind == GRUB ? 'j' : f->kind == SPITTER ? 'L' : 'c'; puff = PUFFT;
    if (--f->hp > 0) { say("depths: wounded\n"); return; }
    f->die = DIE; f->hit = 0;
    kills++; total++;
    say_n("depths: hit ", total);
}
static int aim(void) {   /* what a shot now would hit, or -1 */
    int best = -1, bestd = 0x7FFFFFFF, wall = zbuf[nrays() / 2];
    for (int i = 0; i < nfoes; i++) {
        if (foes[i].hp <= 0) continue;
        int spx = foes[i].x - px, spy = foes[i].y - py;
        int depth = (int)(((long long)dirx() * spx + (long long)diry() * spy) >> 14);
        int lat = (int)(((long long)diry() * spx - (long long)dirx() * spy) >> 14);
        if (depth <= 0 || depth >= wall + ONE / 4 || iabs(lat) > ONE * 45 / 100 + depth / 8 || !sees_from(foes[i].x, foes[i].y)) continue;   /* a wall between: no shot */
        if (depth < bestd) { bestd = depth; best = i; }
    }
    return best;
}
static void tick(void) {
    if (flash) { flash--; dirty = 1; }
    if (kick) { kick--; dirty = 1; }
    if (puff) { puff--; dirty = 1; }
    for (int i = 0; i < nfoes; i++) {   /* flinches and deaths play on whether or not you have moved */
        if (foes[i].hit) { foes[i].hit--; dirty = 1; }
        if (foes[i].die) { foes[i].die--; dirty = 1; }
    }
    if (hurt) { hurt--; dirty = 1; }
    if (note_t && !--note_t) dirty = 1;
    if (over || !awake) return;
    played++;
    if (played % 6 == 0) {   /* the flames flicker: a new strength every 60 ms, drawn when a torch is in view or near */
        flick = 208 + (int)(hash((unsigned)played / 6u) % 48u);
        if (torch_seen || lightat(px, py) > 8) dirty = 1;
    }
    for (int i = 0; i < MAXB; i++) {   /* bolts fly straight until a wall or you */
        struct bolt *b = &bolts[i];
        if (!b->live) continue;
        b->x += b->dx; b->y += b->dy; dirty = 1;
        if (solid(b->x >> 16, b->y >> 16)) b->live = 0;
        else if (iabs(b->x - px) < ONE * 35 / 100 && iabs(b->y - py) < ONE * 35 / 100) { b->live = 0; hit_you(8); if (over) return; }
    }
    for (int i = 0; i < nfoes; i++) {
        struct foe *f = &foes[i];
        if (f->flash) { f->flash--; dirty = 1; }
        if (f->hp <= 0) continue;
        int dx = px - f->x, dy = py - f->y, ax = iabs(dx) >> 8, ay = iabs(dy) >> 8;
        int d2 = ax * ax + ay * ay;   /* Q16 squared tiles */
        if (d2 > 7 * 7 * 65536 || !sees_from(f->x, f->y)) continue;   /* out of range, or a wall between you: it waits */
        if (f->kind == SPITTER) {   /* keeps its distance and spits */
            if (f->cool > 0) { if (--f->cool == 30) dirty = 1; }
            else for (int j = 0; j < MAXB; j++) if (!bolts[j].live) {
                int d = isqrt(d2) << 4; if (d < 1) d = 1;   /* Q12 tiles: 32-bit math, no 64-bit divide on i386 */
                bolts[j].x = f->x; bolts[j].y = f->y; bolts[j].dx = (dx >> 4) * (ONE / 30) / d; bolts[j].dy = (dy >> 4) * (ONE / 30) / d;
                bolts[j].live = 1; f->cool = 200; say("depths: spit\n"); dirty = 1; break;
            }
            if (d2 < 3 * 3 * 65536) continue;
        } else if (d2 < 52000) {   /* about 0.9 of a tile: it bites */
            if (++f->bite >= (f->kind == BRUTE ? 60 : 80)) { f->bite = 0; f->flash = 8; hit_you(f->kind == BRUTE ? 20 : 10); if (over) return; }
            dirty = 1;
            continue;
        }
        int sp = f->kind == BRUTE ? ONE / 110 : f->kind == SPITTER ? ONE / 220 : ONE / 160;
        int nx = f->x + (dx > 0 ? sp : -sp), ny = f->y + (dy > 0 ? sp : -sp);
        if (iabs(dx) > ONE / 8 && !solid(nx >> 16, f->y >> 16)) f->x = nx;
        if (iabs(dy) > ONE / 8 && !solid(f->x >> 16, ny >> 16)) f->y = ny;
        dirty = 1;
    }
}

static void key(int k) {   /* one key press, after Esc and the crash key */
    /* 26.17.0: with Shift down (the run) a key comes as its shifted form; each steps half again as far, the run on a PC */
    int big = (k >= 'A' && k <= 'Z') || k == '<' || k == '>' || (k >= JT_KEY_SLEFT && k <= JT_KEY_SDOWN), st = big ? ONE * 3 / 10 : ONE / 5;
    if (k >= 'A' && k <= 'Z') k += 32;
    else if (k == '<' || k == '>') k = k == '<' ? ',' : '.';
    else if (big) k = k == JT_KEY_SUP ? JT_KEY_UP : k == JT_KEY_SDOWN ? JT_KEY_DOWN : k == JT_KEY_SLEFT ? JT_KEY_LEFT : JT_KEY_RIGHT;
    if (!over) awake = 1;
    if (over) { if (k == ' ') { if (over == 3) { over = 0; load(level + 1); say_n("depths: level ", level); } else start(); } }
    else if (k == 'm') mapon = !mapon;
    else if (k == JT_KEY_UP || k == 'w') walk(st);
    else if (k == JT_KEY_DOWN || k == 's') walk(-st);
    else if (k == JT_KEY_LEFT || k == 'a') ang = (ang + 8) & 255;
    else if (k == JT_KEY_RIGHT || k == 'd') ang = (ang - 8) & 255;
    else if (k == 'q' || k == ',') strafe(-st);
    else if (k == 'e' || k == '.') strafe(st);
    else if (k == ' ') fire();
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("depths: no window\n"); jt_exit(1); }
    {   char line[48]; int l = 0;
        const char *pfx = "depths: ring-3 window ";
        while (*pfx) line[l++] = *pfx++;
        l += utoa10(win.width, line + l); line[l++] = 'x';
        l += utoa10(win.height, line + l); line[l++] = '\n';
        jt_write(1, line, (unsigned)l);
    }
    if (!buffers()) { say("depths: no memory for the textures\n"); jt_exit(1); }
    start();
    render();
    say("depths: ready\n");
    unsigned flags = JT_POLL_PRESENT, last = now(), drawn = last;
    int was = 0;   /* 1 strafing, 2 running last tick, so each start is logged once */
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { render(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) {
                int k = ev.a;
                if (k == '`') { say("depths: crashing on purpose\n"); *(volatile unsigned *)0 = 1; }
                if (k == JT_KEY_ESC) break;
                key(k);
                dirty = 1;   /* 26.27.2: drawn with the clock below. A whole view a key press let held keys pile up faster than they drew: the clock stopped and you spun on after letting go */
            }
        } else if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 5) n = 5;
            int h = over ? 0 : jt_held();   /* 15.12.0: held keys walk and turn smoothly, both at once; about 3 tiles and 250 degrees a second */
            int st = (h & (JT_HELD_SL | JT_HELD_SR)) != 0, ru = (h & JT_HELD_RUN) && (h & (JT_HELD_UP | JT_HELD_DOWN));
            if (st && !(was & 1)) say("depths: strafing\n");
            if (ru && !(was & 2)) say("depths: running\n");   /* when a run starts, whichever key went first */
            was = st | ru << 1;
            int mv = h & (JT_HELD_UP | JT_HELD_DOWN | JT_HELD_LEFT | JT_HELD_RIGHT | JT_HELD_SL | JT_HELD_SR);   /* Shift alone moves nothing */
            for (unsigned i = 0; mv && i < n && !over; i++) {
                int sp = h & JT_HELD_RUN ? ONE / 20 : ONE / 33;   /* 26.17.0: Shift runs, about 5 tiles a second */
                if (h & (JT_HELD_UP | JT_HELD_DOWN)) walk(h & JT_HELD_UP ? sp : -sp);
                if (h & (JT_HELD_SL | JT_HELD_SR)) strafe(h & JT_HELD_SR ? sp * 4 / 5 : -sp * 4 / 5);
                if (((t - i) & 3) != 3) ang = (ang + (h & JT_HELD_LEFT ? 2 : 0) - (h & JT_HELD_RIGHT ? 2 : 0)) & 255;
                dirty = 1;
            }
            while (n--) tick();
            last = t;
            if (dirty && t - drawn >= 3) { render(); drawn = t; flags = JT_POLL_PRESENT; }
        } else if (r != 1) jt_sched_yield();
    }
    say("depths: closed\n");
    jt_exit(0);
}
