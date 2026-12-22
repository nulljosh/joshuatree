#!/usr/bin/env python3
"""18.1.0, the first step of 19 (Any screen): arch/arm64/display2.c mirrors the desktop onto the Pi 4's second HDMI port.

A host harness (clang, ASan, UBSan) builds display2.c against a fake firmware that reads the mailbox tags the way the Pi's
does: get number of displays, set display number, then the framebuffer tags, which land on whichever display was set last.
1. One monitor, or a firmware that does not know the tag: nothing is allocated and no display is selected.
2. Two monitors: display 1 is selected, given the first screen's size, depth, pixel order and its own buffer (the pitch the
   firmware answers, wider than the screen), and display 0 is selected again after; a second call allocates nothing more.
3. A refused allocation, a different size, or the other red-blue order: no mirror, and display 0 is still selected after.
4. disp2_copy copies a rectangle from the first screen's buffer into the second at their own pitches, and clips at the
   second screen's edges (ASan watches the buffer's bounds).
5. main.c's fb_copy mirrors every rectangle, whether the CPU or the V3D (`gpu present on`) presents it (18.11.2).
Mutants that must fail: without the select back to display 0; without the clip; without the pixel-order test; without the
V3D path's mirror.
Needs only clang. Usage: tools/checks/arm64-display2-check.py   (from anywhere)
"""
import os, re, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = open(os.path.join(ROOT, "arch", "arm64", "display2.c")).read()
HOST = r'''
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#define DISP2_HOST_TEST
#define W 64
#define H 40
#define PAD 16                     /* the firmware's pitch is wider than the screen */
volatile unsigned mbox[36];
static unsigned *screen2;
#define D2_PTR(a) ((void)(a), screen2)
static unsigned ndisp = 2, knows = 1, cur, allocs, alloc_on[4], refuse, order = 0, wrong_size;
int mbox_call(void) {
    unsigned i = 2;
    mbox[1] = 0x80000000u;
    while (i < 34 && mbox[i]) {
        unsigned tag = mbox[i], sz = mbox[i + 1] / 4, *v = (unsigned *)&mbox[i + 3];
        mbox[i + 2] = 0x80000000u | mbox[i + 1];
        switch (tag) {
        case 0x00040013u: if (!knows) mbox[i + 2] = 0; else v[0] = ndisp; break;
        case 0x00048013u: if (!knows) mbox[i + 2] = 0; else cur = v[0]; break;
        case 0x48003: case 0x48004: if (wrong_size) v[0] = W / 2; break;
        case 0x48005: break;
        case 0x48006: v[0] = order; break;
        case 0x40001: if (allocs < 4) alloc_on[allocs] = cur; allocs++; v[0] = refuse ? 0 : 0xC0000000u | 0x3E000000u; v[1] = (W + PAD) * H * 4; break;
        case 0x40008: v[0] = (W + PAD) * 4; break;
        }
        i += 3 + sz;
    }
    return 1;
}
#include "display2.c"
static void reset(void) { disp2_fb = 0; disp2_n = 0; cur = 0; allocs = 0; refuse = 0; order = 0; wrong_size = 0; knows = 1; ndisp = 2; }
int main(void) {
    screen2 = malloc((W + PAD) * H * 4);
    reset(); ndisp = 1;
    assert(disp2_setup(W, H, 0) == 0 && !disp2_fb && disp2_n == 1 && allocs == 0 && cur == 0);   /* one monitor */
    reset(); knows = 0;
    assert(disp2_setup(W, H, 0) == 0 && !disp2_fb && disp2_n == 1 && allocs == 0);                /* an old firmware */
    reset();
    assert(disp2_setup(W, H, 0) == 1 && disp2_fb == screen2 && disp2_n == 2);                       /* two */
    assert(allocs == 1 && alloc_on[0] == 1 && cur == 0);              /* allocated on display 1, display 0 selected after */
    assert(disp2_pitch == W + PAD && disp2_w == W && disp2_h == H);
    assert(disp2_setup(W, H, 0) == 1 && allocs == 1);                  /* once */
    reset(); refuse = 1;
    assert(disp2_setup(W, H, 0) == 0 && !disp2_fb && cur == 0);
    reset(); wrong_size = 1;
    assert(disp2_setup(W, H, 0) == 0 && !disp2_fb && cur == 0);
    reset(); order = 1;
    assert(disp2_setup(W, H, 0) == 0 && !disp2_fb && cur == 0);       /* RGB where the first screen is BGR */
    reset(); order = 1;
    assert(disp2_setup(W, H, 1) == 1);                                 /* both RGB: fine */
    /* the copy: a first screen at its own pitch, a rectangle that runs past the second's right and bottom edges */
    reset(); assert(disp2_setup(W, H, 0) == 1);
    unsigned P1 = W + 8, *first = malloc(P1 * (H + 10) * 4);
    for (unsigned k = 0; k < P1 * (H + 10); k++) first[k] = 0x10000u + k;
    memset(screen2, 0, (W + PAD) * H * 4);
    disp2_copy(first, P1, 5, 7, 3, 2);
    for (unsigned y = 0; y < H; y++) for (unsigned x = 0; x < W + PAD; x++) {
        int in = x >= 5 && x < 8 && y >= 7 && y < 9;
        assert(screen2[y * (W + PAD) + x] == (in ? first[y * P1 + x] : 0));
    }
    disp2_copy(first, P1, W - 4, H - 3, 20, 20);                       /* clipped to 4 x 3 */
    assert(screen2[(H - 1) * (W + PAD) + W - 1] == first[(H - 1) * P1 + W - 1] && screen2[(H - 1) * (W + PAD) + W] == 0);
    disp2_copy(first, P1, -1, 0, 4, 4);                                /* a negative start is not the mirror's to fix */
    /* 19.0.0: Settings' Second screen. Off paints it black and stops the copies; Mirror copies the whole first screen back */
    disp2_mirror_set(0, first, P1);
    for (unsigned y = 0; y < H; y++) for (unsigned x = 0; x < W; x++) assert(screen2[y * (W + PAD) + x] == 0);
    disp2_copy(first, P1, 0, 0, W, H); assert(screen2[0] == 0 && screen2[(H - 1) * (W + PAD) + W - 1] == 0);
    disp2_mirror_set(0, first, P1); assert(!disp2_mirror);
    disp2_mirror_set(1, first, P1);
    for (unsigned y = 0; y < H; y++) for (unsigned x = 0; x < W; x++) assert(screen2[y * (W + PAD) + x] == first[y * P1 + x]);
    disp2_fb = 0; disp2_copy(first, P1, 0, 0, 4, 4);                   /* no second screen: nothing */
    disp2_mirror_set(0, first, P1); disp2_mirror_set(1, first, P1); assert(disp2_mirror);   /* and turning it is only the choice */
    free(first); free(screen2);
    return 0;
}
'''

def run(src):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "display2.c"), "w").write(src)
        open(os.path.join(t, "h.c"), "w").write(HOST)
        b = subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return "build: " + b.stderr[-600:]
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=60)
        return r.returncode if r.returncode else 0

r = run(SRC)
if r != 0: sys.exit("FAIL: display2.c on the fake firmware: %r" % (r,))
fails = []
for name, a, b in [("without the select back to display 0", "    d2_select(0);   /* always back", "    /* d2_select(0); */   /* always back"),
                   ("without the clip", "    if (x + w > (int)disp2_w) w = (int)disp2_w - x;\n    if (y + h > (int)disp2_h) h = (int)disp2_h - y;\n", ""),
                   ("with Off still copying", "    if (!disp2_fb || !disp2_mirror || x < 0 || y < 0) return;", "    if (!disp2_fb || x < 0 || y < 0) return;"),
                   ("with Mirror not refilling", "    if (on) { disp2_copy(src, pitch, 0, 0, (int)disp2_w, (int)disp2_h); return; }", "    if (on) return;"),
                   ("without the pixel-order test", "\n             && (int)(mbox[19] == 1) == swap;", ";")]:
    if a not in SRC: fails.append("the mutant %s no longer applies" % name); continue
    if run(SRC.replace(a, b, 1)) == 0: fails.append("the copy %s passed" % name)

# 5 (18.11.2). main.c's fb_copy, cut out of main.c and built here with its cache maintenance taken out: whether the CPU or
# the V3D (`gpu present on`, a stub that paints the first screen) presents a rectangle, the second screen gets it too.
# Before 18.11.2 the V3D's path returned early and the mirror froze.
MAIN = open(os.path.join(ROOT, "arch", "arm64", "main.c")).read()
FBC = re.search(r"\nvoid fb_copy_src\(unsigned \*src, int x, int y, int w, int h\) \{.*?\n\}\nstatic void fb_copy\(int x, int y, int w, int h\) \{.*?\n\}\n", MAIN, re.S)
FBHOST = r'''
#include <assert.h>
#include <string.h>
#define DISP2_HOST_TEST
#define D2_PTR(a) ((void)(a), (unsigned *)0)
volatile unsigned mbox[36];
int mbox_call(void) { return 0; }
#include "display2.c"
#define W 64
#define H 40
static unsigned back[W * H], scan[W * H], two[W * H];
unsigned *fb = back, *fb_scan = scan, fb_pitch = W;
static int dock_under, dock_under_top; static void dock_band_touch(void) {}   /* 30.22.0: no window under the dock here */
static int fb_wc;   /* 30.31.1: only picks whether the cache is cleaned, which is taken out here */
static int v3d;
int gpu_present(unsigned *s, unsigned *b, unsigned pitch, int x, int y, int w, int h) {   /* the V3D: paints the first screen */
    if (!v3d) return 0;
    for (int j = y; j < y + h; j++) memcpy(s + j * pitch + x, b + j * pitch + x, (unsigned)w * 4);
    return 1;
}
#include "fbcopy.c"
int main(void) {
    disp2_fb = two; disp2_pitch = W; disp2_w = W; disp2_h = H;
    for (v3d = 0; v3d < 2; v3d++) {
        memset(scan, 0, sizeof scan); memset(two, 0, sizeof two);
        for (unsigned i = 0; i < W * H; i++) back[i] = 0x00102030u + i + (unsigned)v3d;
        fb_copy(8, 4, 20, 10);
        for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) {
            int in = i >= 8 && i < 28 && j >= 4 && j < 14;
            unsigned want = in ? back[j * W + i] : 0;
            if (scan[j * W + i] != want) return 10 + v3d;   /* the first screen */
            if (two[j * W + i] != want) return 20 + v3d;    /* the mirror */
        }
    }
    return 0;
}
'''
def run_fb(fbc):
    fbc = re.sub(r'__asm__ volatile \(".*?"[^;]*\);', ";", fbc, flags=re.S)
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "display2.c"), "w").write(SRC)
        open(os.path.join(t, "fbcopy.c"), "w").write(fbc)
        open(os.path.join(t, "h.c"), "w").write(FBHOST)
        b = subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return "build: " + b.stderr[-600:]
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=60)
        return r.returncode
if not FBC: fails.append("fb_copy is no longer in arch/arm64/main.c")
else:
    r = run_fb(FBC.group(0))
    if r != 0: fails.append("fb_copy: %r (10/11: the first screen, 20: the mirror by the CPU, 21: the mirror while the V3D presents)" % (r,))
    a5 = "        if (disp2_fb) disp2_copy(src, fb_pitch, x, y, w, h);   /* 18.11.2"
    if a5 not in FBC.group(0): fails.append("the mutant without the V3D path's mirror no longer applies")
    elif run_fb(FBC.group(0).replace(a5, "        /* */ /* 18.11.2", 1)) != 21: fails.append("fb_copy without the V3D path's mirror passed")
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: display2.c on a fake firmware: one monitor or an old firmware leaves it alone; two get a mirror allocated on display 1 "
      "with display 0 selected again; a refused, wrong-sized or other-order screen gives none; the copy keeps both pitches and clips; "
      "main.c's fb_copy mirrors whether the CPU or the V3D presents; Settings' Second screen, Off, blanks it and stops the copies and Mirror fills it again (six mutants fail)")
