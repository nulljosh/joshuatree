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
Mutants that must fail: without the select back to display 0; without the clip; without the pixel-order test.
Needs only clang. Usage: tools/checks/arm64-display2-check.py   (from anywhere)
"""
import os, subprocess, sys, tempfile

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
    disp2_fb = 0; disp2_copy(first, P1, 0, 0, 4, 4);                   /* no second screen: nothing */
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
                   ("without the pixel-order test", "\n             && (int)(mbox[19] == 1) == swap;", ";")]:
    if a not in SRC: fails.append("the mutant %s no longer applies" % name); continue
    if run(SRC.replace(a, b, 1)) == 0: fails.append("the copy %s passed" % name)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: display2.c on a fake firmware: one monitor or an old firmware leaves it alone; two get a mirror allocated on display 1 "
      "with display 0 selected again; a refused, wrong-sized or other-order screen gives none; the copy keeps both pitches and clips "
      "(three mutants fail)")
