#!/bin/bash
# Voxel on the host (30.33.0): user/voxel.c built whole under ASan and UBSan, its window in memory, its rules held to cases:
# standing still, digging and building at the crosshair, never building into yourself, a jump that clears one block and not
# two, a wall that stops you, the bottom layer that stays, the sky overhead. Then 60000 random steps at two window sizes.
# Discriminating: let build() skip its fits() test, dig() take the bottom layer, or go() skip fits(), and a named case fails.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
cat > "$dir/host.c" <<'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
int jt_text_width(int face, const char *s) { (void)face; return 7 * (int)strlen(s); }
int jt_text_draw(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s) {
    jt_fill(w, x, y, jt_text_width(face, s), 10, rgb); return x + jt_text_width(face, s);
}
#define section(x) unused   /* the app's own sections mean nothing here */
#define _start voxel_start
#include "voxel.c"
#undef _start

static unsigned pix[804 * 540], was[804 * 540];
static int fails;
static void ok(int cond, const char *what) { printf("  %s: %s\n", cond ? "ok" : "FAIL", what); if (!cond) fails++; }
static void window(int w, int h) { win.width = (unsigned)w; win.height = (unsigned)h; win.pitch = (unsigned)w * 4; win.pixels = pix; }
static int blocks(int kind) { int n = 0; for (int z = 0; z < H; z++) for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) n += kind ? world[z][y][x] == kind : world[z][y][x] != AIR; return n; }
static void flat(int h) { make(); for (int z = 0; z < H; z++) for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) world[z][y][x] = z < h ? STONE : AIR; pz = h * ONE; }

int main(void) {
    window(804, 345);
    make(); int z0 = pz, n;
    for (int i = 0; i < 300; i++) tick();
    ok(pz == z0 && ground && fits(px, py, pz), "you start on the ground and stay there");
    render(); memcpy(was, pix, sizeof pix);
    n = blocks(0); key('x');
    ok(blocks(0) == n - 1, "x digs the block at the crosshair");
    render(); ok(memcmp(was, pix, sizeof pix) != 0, "and the view shows the hole");
    int bricks = blocks(BRICK); key('7'); key('c');
    ok(blocks(0) == n && blocks(BRICK) == bricks + 1, "c puts the chosen block there");

    flat(4); pitch = -56; n = blocks(0); key('c');
    ok(blocks(0) == n && fits(px, py, pz), "no block goes where you stand");
    int top = pz; z0 = pz; key(' ');
    for (int i = 0; i < 300; i++) { tick(); if (pz > top) top = pz; }
    ok(top - z0 > ONE && top - z0 < 2 * ONE && pz == z0, "a jump clears one block, not two, and lands");
    for (int y = 0; y < W; y++) for (int z = 4; z < 6; z++) world[z][y][W / 2 + 2] = STONE;
    for (int i = 0; i < 300; i++) { walk(ONE / 25); tick(); }
    ok(px + HALF < (W / 2 + 2) * ONE && px > (W / 2 + 1) * ONE, "a wall stops you");
    flat(1); pitch = -56; n = blocks(0); key('x');
    ok(blocks(0) == n, "the bottom layer cannot be dug");
    pitch = 56; render();
    ok(pix[0] == SKYHI, "the sky is overhead");

    static const char keys[] = "wasdqexxccrf 12345678";
    srand(7);
    for (int size = 0; size < 2; size++) {
        window(size ? 301 : 804, size ? 540 : 345); make();
        for (int i = 0; i < 30000; i++) {
            key(keys[rand() % (int)(sizeof keys - 1)]); walk(ONE / 25); tick();
            if (i % 300 == 0) render();
            if (!fits(px, py, pz) || px < 0 || py < 0 || pz < ONE || px >= W * ONE || py >= W * ONE) { ok(0, "a random step left you inside a block or off the island"); break; }
        }
    }
    if (fails) { printf("FAIL: %d of Voxel's rules broke\n", fails); return 1; }
    puts("PASS: Voxel digs, builds, jumps, stops at walls and draws on the host, and 60000 random steps never fault");
    return 0;
}
EOF
clang -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -Iuser -o "$dir/voxel-host" "$dir/host.c"
ASAN_OPTIONS=detect_leaks=0 "$dir/voxel-host"
