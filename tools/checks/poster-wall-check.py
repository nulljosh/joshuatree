#!/usr/bin/env python3
"""18.2.0: Poster (arch/arm64/poster_wall.h), the first step of the 20 redesign: a wallpaper of flat shapes only.

Renders it on the host (clang, ASan, UBSan) by day and by night at 960 x 540 and at 1920 x 1080, and checks:
1. flat: every pixel is one of the seven named colours, no blends or shades, and each scene uses at least five of them;
2. the shapes are where the design puts them: by day the red sun, white clouds, cobalt sky, green hills; by night the yellow
   crescent with its black bite, white and yellow stars, a black sky, the same hills;
3. day and night differ in the sky and the sun or moon, and match in the hills;
4. the 1920 x 1080 picture is the 960 x 540 one at twice the size, pixel for pixel, so it is the same picture on any screen.
A copy that ignores the night flag, or draws the sun as a ring, fails. Needs only clang.
Usage: tools/checks/poster-wall-check.py   (from anywhere)"""
import os, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HDR = open(os.path.join(ROOT, "arch", "arm64", "poster_wall.h")).read()
HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include "poster_wall.h"
static const unsigned PAL[7] = { POSTER_COBALT, POSTER_BLACK, POSTER_RED, POSTER_YELLOW, POSTER_WHITE, POSTER_GREEN, POSTER_DEEP };
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static int used(const unsigned *p, int n, unsigned *mask) {
    for (int i = 0; i < n; i++) { int k = 0; while (k < 7 && PAL[k] != p[i]) k++; if (k == 7) return 0; *mask |= 1u << k; }
    return 1;
}
static int popcount(unsigned m) { int c = 0; while (m) { c += m & 1; m >>= 1; } return c; }
#define AT(p, x, y) (p)[(y) * 960 + (x)]
int main(void) {
    unsigned *d = malloc(960 * 540 * 4), *n = malloc(960 * 540 * 4), *big = malloc(1920 * 1080 * 4);
    poster_draw(d, 960, 540, 0); poster_draw(n, 960, 540, 1);
    unsigned md = 0, mn = 0;
    CHECK(used(d, 960 * 540, &md) && popcount(md) >= 5, "the day is not flat colours from the palette (%d used)", popcount(md));
    CHECK(used(n, 960 * 540, &mn) && popcount(mn) >= 5, "the night is not flat colours from the palette (%d used)", popcount(mn));
    CHECK(AT(d, 650, 250) == POSTER_RED && AT(d, 560, 250) == POSTER_RED, "no red sun in the middle right");
    CHECK(AT(d, 70, 70) == POSTER_WHITE && AT(d, 334, 102) == POSTER_WHITE, "no white clouds top left");
    CHECK(AT(d, 480, 200) == POSTER_COBALT && AT(d, 900, 40) == POSTER_COBALT, "the day sky is not cobalt");
    CHECK(AT(d, 80, 535) == POSTER_GREEN && AT(d, 240, 535) == POSTER_GREEN && AT(d, 480, 535) == POSTER_DEEP, "no green hills along the bottom");
    CHECK(AT(n, 540, 250) == POSTER_YELLOW && AT(n, 712, 196) == POSTER_BLACK, "no yellow crescent with its bite at night");
    CHECK(AT(n, 60, 60) == POSTER_WHITE && AT(n, 150, 110) == POSTER_YELLOW, "no white and yellow stars at night");
    CHECK(AT(n, 480, 240) == POSTER_BLACK, "the night sky is not black");
    int hills_same = 1, sky_diff = 0;
    for (int y = 0; y < 540; y++) for (int x = 0; x < 960; x++) {
        unsigned a = AT(d, x, y), b = AT(n, x, y);
        if ((a == POSTER_GREEN || a == POSTER_DEEP) != (b == POSTER_GREEN || b == POSTER_DEEP) || ((a == POSTER_GREEN || a == POSTER_DEEP) && a != b)) hills_same = 0;
        sky_diff += a != b;
    }
    CHECK(hills_same, "the hills are not the same by day and by night");
    CHECK(sky_diff > 960 * 540 / 2, "day and night differ in only %d pixels", sky_diff);
    for (int night = 0; night < 2; night++) {
        poster_draw(big, 1920, 1080, night);
        const unsigned *s = night ? n : d; int same = 1;
        for (int y = 0; y < 540 && same; y++) for (int x = 0; x < 960; x++)
            if (big[(2 * y) * 1920 + 2 * x] != AT(s, x, y) || big[(2 * y + 1) * 1920 + 2 * x + 1] != AT(s, x, y)) { same = 0; break; }
        CHECK(same, "at 1920 x 1080 the %s is not the 960 x 540 picture at twice the size", night ? "night" : "day");
    }
    free(d); free(n); free(big);
    if (bad) { printf("FAIL: %d Poster checks\n", bad); return 1; }
    printf("PASS: Poster is flat (only its seven colours), the sun, clouds, crescent and stars sit where the design puts them, "
           "day and night share the hills, and it is the same picture at 960 x 540 and 1920 x 1080\n");
    return 0;
}
'''
def run(hdr, quiet=False):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "poster_wall.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return 2, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=120)
        return r.returncode, r.stdout + r.stderr
rc, out = run(HDR)
print(out, end="")
if rc: sys.exit(1)
for name, a, b in [("ignores the night flag", "    if (!night) {", "    if (1) {"),
                   ("draws the sun as a ring", "if (poster_in_circle(gx, gy, 650, 250, 150)) return POSTER_RED;",
                    "if (poster_in_circle(gx, gy, 650, 250, 150) && !poster_in_circle(gx, gy, 650, 250, 120)) return POSTER_RED;")]:
    if a not in HDR or run(HDR.replace(a, b, 1))[0] == 0: sys.exit("FAIL: the copy that %s passed (or no longer applies)" % name)
print("PASS: and the copies that ignore the night or hollow the sun fail")
