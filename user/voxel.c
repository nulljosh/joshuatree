/* voxel: Voxel, a small building game for the Pi, as a ring-3 program. An island of blocks, 32 by 32 and 16 high, made
 * from noise: walk it, dig blocks out and put blocks down. All of it is ours.
 *
 * One ray per 3 by 3 logical pixels steps through the grid from cell to cell until it meets a block, in fixed point
 * (positions in 1/65536 of a block, directions in Q14, a 256-step circle). Faces are lit by the way they point and fade
 * into the sky with distance. The block under the crosshair, if it is in reach, has a bright edge: x digs it, c puts the
 * chosen block (1 to 8) against it.
 *
 * Up and Down (or w and s) walk, Left and Right (or a and d) turn, q and e strafe, r and f look up and down, Space
 * jumps, n makes the island again, esc closes. The island is not saved: it starts new each time the app opens.
 *
 * Same clock as user/depths.c: one step per kernel tick from SYS_TASKS, a frame only when something changed.
 *
 * tools/checks/voxel-host-check.sh builds this file on the host and holds the rules to cases;
 * tools/checks/arm64-voxel-check.py plays it in QEMU.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

#define W 32
#define H 16
#define ONE 65536
#define RAY 3                    /* logical pixels a ray covers, each way */
#define FAR (40 * ONE)
#define REACH (5 * ONE)
#define EYE (ONE * 3 / 2)
#define TALL (ONE * 17 / 10)
#define HALF (ONE * 3 / 10)      /* half your width */
#define GRAV 131                 /* a tick */
#define JUMP 4700                /* a tick: clears one block, not two */
#define HUDH 30
#define SKYLO 0x00BFDDF2
#define SKYHI 0x004F8FD0
#define NAVY 0x000E1C44
#define TEXTW 0x00F2F6FF
#define DIM 0x00A9B9E2
#define HELD_SL 16               /* q and e: JT_SYS_HELD's bits past the four in jtsys.h, as in user/depths.c */
#define HELD_SR 32

enum { AIR, GRASS, DIRT, STONE, SAND, WOOD, LEAVES, BRICK, SNOW, NBLOCK };
static const unsigned COLOR[NBLOCK] = {0, 0x005FA84A, 0x008A6240, 0x008C8F94, 0x00DCCB8C, 0x007A5230, 0x003F7F3A, 0x00A8503A, 0x00F2F5F8};
static const char NAME[NBLOCK][8] = {"", "Grass", "Dirt", "Stone", "Sand", "Wood", "Leaves", "Brick", "Snow"};
static const short SIN[64] = {
    0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756, 5139, 5520, 5897,
    6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102, 9434, 9760, 10080, 10394, 10702, 11003, 11297,
    11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
    15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
};

struct hit { int c[3], axis, step, t; };   /* the block met, the face's axis and the way the ray crossed it, how far */
static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static unsigned char world[H][W][W] JT_DATA = {{{0}}};
static int px JT_DATA = 0, py JT_DATA = 0, pz JT_DATA = 0, vz JT_DATA = 0;   /* your feet, and how fast they rise */
static int ang JT_DATA = 0, pitch JT_DATA = 0, ground JT_DATA = 0, pick JT_DATA = GRASS, dirty JT_DATA = 1;

static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int s64(int i) { return i >= 64 ? 16384 : SIN[i]; }
static int sinq(int a) { a &= 255; return a < 64 ? s64(a) : a < 128 ? s64(128 - a) : a < 192 ? -s64(a - 128) : -s64(256 - a); }
static int cosq(int a) { return sinq(a + 64); }
static unsigned hash(unsigned a) { a ^= a >> 7; a *= 0x2C1B3C6Du; a ^= a >> 12; a *= 0x297A2D39u; return a ^ (a >> 15); }
static int mulq(int a, int b) { return (int)((long long)a * b >> 14); }
static unsigned mix(unsigned a, unsigned b, int f) {   /* a toward b by f of 256 */
    unsigned o = 0;
    for (int sh = 0; sh <= 16; sh += 8) { int x = (int)((a >> sh) & 255), y = (int)((b >> sh) & 255); o |= (unsigned)(x + (y - x) * f / 256) << sh; }
    return o;
}
static unsigned lit(unsigned c, int l) {   /* c times l of 256, clamped */
    unsigned o = 0;
    for (int sh = 0; sh <= 16; sh += 8) { int v = (int)((c >> sh) & 255) * l / 256; o |= (unsigned)(v > 255 ? 255 : v) << sh; }
    return o;
}

static int inside(int x, int y, int z) { return x >= 0 && y >= 0 && z >= 0 && x < W && y < W && z < H; }
static int block(int x, int y, int z) { return inside(x, y, z) ? world[z][y][x] : AIR; }
static void put(int x, int y, int z, int b) { if (inside(x, y, z)) world[z][y][x] = (unsigned char)b; }

static int noise(int x, int y, int s, unsigned seed) {   /* smooth, 0..255, in cells of s blocks */
    int gx = x / s, gy = y / s, fx = x % s, fy = y % s, v[4];
    for (int i = 0; i < 4; i++) v[i] = (int)(hash((unsigned)(gx + (i & 1)) * 73856093u ^ (unsigned)(gy + (i >> 1)) * 19349663u ^ seed) & 255);
    int a = v[0] * (s - fx) + v[1] * fx, b = v[2] * (s - fx) + v[3] * fx;
    return (a * (s - fy) + b * fy) / (s * s);
}
static int height(int x, int y) { return 3 + noise(x, y, 8, 11) * 5 / 256 + noise(x, y, 4, 29) * 3 / 256; }   /* 3 to 9 blocks */
static void make(void) {   /* the island, and you in its middle, on a flat place to start from */
    int mid = height(W / 2, W / 2);
    for (int z = 0; z < H; z++) for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) world[z][y][x] = AIR;
    for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) {
        int dx = x - W / 2, dy = y - W / 2, near = dx > -5 && dx < 5 && dy > -5 && dy < 5, h = near ? mid : height(x, y);
        for (int z = 0; z < h; z++) put(x, y, z, z < h - 3 ? STONE : z < h - 1 ? DIRT : h <= 4 ? SAND : GRASS);
    }
    for (int y = 3; y < W - 3; y++) for (int x = 3; x < W - 3; x++) {   /* trees, clear of where you start */
        int dx = x - W / 2, dy = y - W / 2, h = height(x, y);
        if ((dx > -8 && dx < 8 && dy > -8 && dy < 8) || h <= 4 || hash((unsigned)(y * W + x) + 77u) % 29u) continue;
        for (int z = h + 2; z < h + 5; z++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (z < h + 4 || !(i && j)) put(x + i, y + j, z, LEAVES);
        for (int z = h; z < h + 4; z++) put(x, y, z, WOOD);
    }
    px = py = W / 2 * ONE + ONE / 2; pz = mid * ONE; vz = 0; ang = 0; pitch = -20; ground = 1; dirty = 1;
}

/* The ray's direction for a place on the screen: across and up from the crosshair, Q14 of the view's half width (90 degrees). */
static void aim(int across, int up, int d[3]) {
    int ca = cosq(ang), sa = sinq(ang), cp = cosq(pitch), sp = sinq(pitch);
    d[0] = mulq(ca, cp) + mulq(sa, across) - mulq(mulq(ca, sp), up);
    d[1] = mulq(sa, cp) - mulq(ca, across) - mulq(mulq(sa, sp), up);
    d[2] = sp + mulq(cp, up);
}
static int cast(const int d[3], int far, struct hit *h) {   /* the first block along d from your eye, no further than far; 0 for none */
    int o[3] = {px, py, pz + EYE}, side[3], cell[3], st[3], next[3];
    for (int i = 0; i < 3; i++) {
        int frac = o[i] & (ONE - 1);
        cell[i] = o[i] >> 16; st[i] = d[i] < 0 ? -1 : 1;
        side[i] = d[i] ? (1 << 30) / (d[i] < 0 ? -d[i] : d[i]) : 0;                                                /* how far from one wall to the next */
        next[i] = d[i] ? (int)((long long)side[i] * (d[i] < 0 ? frac : ONE - frac) >> 16) : 0x7FFFFFFF;   /* how far to the first */
    }
    for (;;) {
        int a = next[0] <= next[1] ? (next[0] <= next[2] ? 0 : 2) : next[1] <= next[2] ? 1 : 2, t = next[a];
        if (t > far) return 0;   /* before the add, so it never overflows */
        next[a] += side[a]; cell[a] += st[a];
        if (st[a] < 0 ? cell[a] < 0 : cell[a] >= (a == 2 ? H : W)) return 0;   /* out of the island, going away */
        if (block(cell[0], cell[1], cell[2])) {
            for (int i = 0; i < 3; i++) h->c[i] = cell[i];
            h->axis = a; h->step = st[a]; h->t = t;
            return 1;
        }
    }
}
static unsigned sky(int dz) { return mix(SKYLO, SKYHI, dz < 0 ? 0 : dz > 12000 ? 256 : dz * 256 / 12000); }
static unsigned shade(const struct hit *h, const int d[3], int aimed) {   /* the face where the ray met it, 8 by 8 texels */
    int o[3] = {px, py, pz + EYE}, b = block(h->c[0], h->c[1], h->c[2]), u, v, l;
    for (int i = 0; i < 3; i++) o[i] += mulq(h->t, d[i]);
    u = (o[h->axis == 0 ? 1 : 0] >> 13) & 7; v = (o[h->axis == 2 ? 1 : 2] >> 13) & 7;
    unsigned c = COLOR[b];
    if (b == GRASS && (h->axis == 2 ? h->step > 0 : v < 6)) c = COLOR[DIRT];   /* grass only on top and over the edge */
    if (b == BRICK && (v % 4 == 0 || (u + v / 4 * 4) % 8 == 0)) c = 0x00C9BBA8;
    l = h->axis == 0 ? 205 : h->axis == 1 ? 170 : h->step < 0 ? 256 : 120;
    l += (int)(hash((unsigned)(u + v * 8 + h->c[0] * 64 + h->c[1] * 4096) + (unsigned)h->c[2] * 262144u) & 31) - 16;
    if (aimed && (u == 0 || u == 7 || v == 0 || v == 7)) { c = mix(c, 0x00FFFFFF, 110); l += 40; }
    int f = h->t / (FAR / 256);
    return mix(lit(c, l), SKYLO, f > 256 ? 256 : f * f / 256);
}

static int vh(void) { int h = (int)win.height - HUDH; return h < 1 ? 1 : h; }
static void view(void) {
    int rs = RAY * jt_scale(&win), DW = (int)win.width * jt_scale(&win), DH = vh() * jt_scale(&win);
    int cols = (DW + rs - 1) / rs, rows = (DH + rs - 1) / rs, d[3];
    struct hit at, h;
    aim(0, 0, d);
    int aimed = cast(d, REACH, &at);
    for (int j = 0; j < rows; j++) for (int i = 0; i < cols; i++) {
        aim((2 * i + 1 - cols) * 16384 / cols, (rows - 1 - 2 * j) * 16384 / cols, d);
        unsigned c = sky(d[2]);
        if (cast(d, FAR, &h)) c = shade(&h, d, aimed && h.c[0] == at.c[0] && h.c[1] == at.c[1] && h.c[2] == at.c[2]);
        jt_fill_dev(&win, i * rs, j * rs, rs, j * rs + rs > DH ? DH - j * rs : rs, c);
    }
}
static void render(void) {
    int cx = (int)win.width / 2, y = vh(), x = 10;
    char fit[96];
    view();
    jt_fill(&win, cx - 5, y / 2, 11, 1, TEXTW); jt_fill(&win, cx, y / 2 - 5, 1, 11, TEXTW);
    jt_fill(&win, 0, y, (int)win.width, HUDH, NAVY);
    for (int b = 1; b < NBLOCK; b++, x += 24) {
        if (b == pick) jt_fill(&win, x - 2, y + 4, 22, 22, TEXTW);
        jt_fill(&win, x, y + 6, 18, 18, COLOR[b]);
    }
    x = jt_text_draw(&win, JT_FACE_BOLD, x + 6, y + 7, TEXTW, NAME[pick]) + 20;
    int room = (int)win.width - 14 - x;
    const char *hint = jt_text_hints(JT_FACE_BODY, "x digs   c builds   1 to 8 choose   space jumps   arrows move   r f look   q e strafe   n new", room, fit);
    if (jt_text_width(JT_FACE_BODY, hint) <= room) jt_text_draw(&win, JT_FACE_BODY, x, y + 7, DIM, hint);
    dirty = 0;
}

static int solid(int x, int y, int z) { return x < 0 || y < 0 || z < 0 || x >= W || y >= W || block(x, y, z); }   /* the island's edge is a wall, the sky is open */
static int fits(int x, int y, int z) {   /* whether you can stand with your feet there */
    for (int k = z >> 16; k <= (z + TALL - 1) >> 16; k++) for (int j = (y - HALF) >> 16; j <= (y + HALF) >> 16; j++)
        for (int i = (x - HALF) >> 16; i <= (x + HALF) >> 16; i++) if (solid(i, j, k)) return 0;
    return 1;
}
static void go(int fx, int fy, int step) {   /* along (fx, fy), a Q14 unit vector, sliding along what is in the way */
    int nx = px + mulq(fx, step), ny = py + mulq(fy, step);
    if (fits(nx, py, pz)) px = nx;
    if (fits(px, ny, pz)) py = ny;
    dirty = 1;
}
static void walk(int step) { go(cosq(ang), sinq(ang), step); }
static void strafe(int step) { go(sinq(ang), -cosq(ang), step); }
static void tick(void) {   /* falling, landing and the top of a jump */
    vz -= GRAV; if (vz < -ONE / 3) vz = -ONE / 3;
    if (fits(px, py, pz + vz)) { pz += vz; ground = 0; dirty = 1; return; }
    if (vz < 0) {   /* onto the top of the block below */
        int top = (((pz + vz) >> 16) + 1) * ONE;
        if (top != pz) dirty = 1;
        pz = top; ground = 1;
    }
    vz = 0;
}
static void dig(void) {
    int d[3]; struct hit h;
    aim(0, 0, d);
    if (!cast(d, REACH, &h) || !h.c[2]) return;   /* the bottom layer stays, so you never fall out */
    put(h.c[0], h.c[1], h.c[2], AIR); dirty = 1; say("voxel: dug\n");
}
static void build(void) {
    int d[3]; struct hit h;
    aim(0, 0, d);
    if (!cast(d, REACH, &h)) return;
    h.c[h.axis] -= h.step;   /* the empty cell the ray came from */
    if (!inside(h.c[0], h.c[1], h.c[2])) return;
    put(h.c[0], h.c[1], h.c[2], pick);
    if (!fits(px, py, pz)) { put(h.c[0], h.c[1], h.c[2], AIR); return; }   /* never into yourself */
    dirty = 1; say("voxel: built\n");
}
static void look(int by) { pitch += by; pitch = pitch > 56 ? 56 : pitch < -56 ? -56 : pitch; dirty = 1; }
static void key(int k) {
    if (k >= 'A' && k <= 'Z') k += 32;
    if (k > '0' && k < '0' + NBLOCK) { pick = k - '0'; dirty = 1; }
    else if (k == 'x') dig();
    else if (k == 'c') build();
    else if (k == 'n') make();
    else if (k == 'r') look(6);
    else if (k == 'f') look(-6);
    else if (k == ' ') { if (ground) { vz = JUMP; ground = 0; } }
    else if (k == JT_KEY_UP || k == 'w') walk(ONE / 5);
    else if (k == JT_KEY_DOWN || k == 's') walk(-ONE / 5);
    else if (k == 'q') strafe(-ONE / 5);
    else if (k == 'e') strafe(ONE / 5);
    else if (k == JT_KEY_LEFT || k == 'a') { ang = (ang + 6) & 255; dirty = 1; }
    else if (k == JT_KEY_RIGHT || k == 'd') { ang = (ang - 6) & 255; dirty = 1; }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("voxel: no window\n"); jt_exit(1); }
    make();
    render();
    say("voxel: ready\n");
    unsigned flags = JT_POLL_PRESENT, last = now(), drawn = last;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { render(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) { if (ev.a == JT_KEY_ESC) break; key(ev.a); }
            else if (ev.kind == JT_EV_CLICK && ev.b < 0) break;   /* the red dot */
        } else if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) {
            unsigned n = t - last; if (n > 5) n = 5;
            int h = jt_held();
            for (unsigned i = 0; i < n; i++) {
                if (h & (JT_HELD_UP | JT_HELD_DOWN)) walk(h & JT_HELD_UP ? ONE / 25 : -ONE / 25);
                if (h & (HELD_SL | HELD_SR)) strafe(h & HELD_SR ? ONE / 30 : -ONE / 30);
                if ((h & (JT_HELD_LEFT | JT_HELD_RIGHT)) && ((t - i) & 1)) { ang = (ang + (h & JT_HELD_LEFT ? 2 : 0) - (h & JT_HELD_RIGHT ? 2 : 0)) & 255; dirty = 1; }
                tick();
            }
            last = t;
            if (dirty && t - drawn >= 3) { render(); drawn = t; flags = JT_POLL_PRESENT; }
        } else if (r != 1) jt_sched_yield();
    }
    say("voxel: closed\n");
    jt_exit(0);
}
