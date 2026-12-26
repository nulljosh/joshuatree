#!/usr/bin/env python3
"""30.40.0: the console's memory, timer and controls chip, and its bus (user/riot.h).

Builds a host harness around the header under ASan and UBSan:
- the timer at all four rates, past 0, its flag, and the ports with their directions;
- a 2 KB cartridge that syncs the picture, times it with the timer, keeps its stack and a counter in the 128 bytes
  and paints the background from the joystick port, with every picture the same height.
"""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "riot.h"
static unsigned char pix[TIA_W * TIA_LINES], rom[2048];
static struct console c;
static int bad;
#define CHECK(ok, msg) do { if (!(ok)) { bad++; printf("FAIL: %s\n", msg); } else printf("ok: %s\n", msg); } while (0)

int main(void) {
    struct riot r;
    int ok = 1;
    static const unsigned EVERY[4] = {1, 8, 64, 1024};

    for (unsigned i = 0; i < 4; i++) {
        memset(&r, 0, sizeof r);
        riot_write(&r, 0x294 + i, 9);
        ok = ok && riot_read(&r, 0x284) == 8;
        riot_tick(&r, EVERY[i] - 1); ok = ok && riot_read(&r, 0x284) == 8;
        riot_tick(&r, 1); ok = ok && riot_read(&r, 0x284) == 7;
    }
    CHECK(ok, "the timer counts every 1, 8, 64 and 1024 cycles");
    memset(&r, 0, sizeof r);
    riot_write(&r, 0x295, 3); riot_tick(&r, 7 + 1 + 8 + 7);
    ok = riot_read(&r, 0x284) == 0 && !riot_read(&r, 0x285);
    riot_tick(&r, 1 + 5); ok = ok && riot_read(&r, 0x285) == 0x80 && riot_read(&r, 0x284) == 0xFA && !riot_read(&r, 0x285);
    riot_tick(&r, 7); ok = ok && riot_read(&r, 0x284) == 0xFA;
    riot_tick(&r, 1); ok = ok && riot_read(&r, 0x284) == 0xF9;
    CHECK(ok, "past 0 it flags and counts every cycle, until the count is read");

    memset(&r, 0, sizeof r);
    r.in[0] = 0x3C; r.in[1] = 0x0B;
    ok = riot_read(&r, 0x280) == 0x3C && riot_read(&r, 0x282) == 0x0B;
    riot_write(&r, 0x281, 0xF0); riot_write(&r, 0x280, 0x5A); riot_write(&r, 0x283, 0x34); riot_write(&r, 0x282, 0xF0);
    CHECK(ok && riot_read(&r, 0x281) == 0xF0 && riot_read(&r, 0x280) == 0x1C && riot_read(&r, 0x282) == 0x3B, "both ports and their directions");

    /* F000: set up the stack. F005: VSYNC, then 43 * 64 cycles on the timer, count the picture in $80, again. */
    static const unsigned char CODE[] = {
        0x78, 0xD8, 0xA2, 0xFF, 0x9A,
        0xA9, 0x02, 0x85, 0x00, 0x85, 0x02, 0xA9, 0x00, 0x85, 0x00,
        0xA9, 0x2B, 0x8D, 0x96, 0x02, 0x20, 0x30, 0xF0,
        0xAD, 0x84, 0x02, 0xD0, 0xFB,
        0x85, 0x02, 0xE6, 0x80, 0x4C, 0x05, 0xF0};
    static const unsigned char PAINT[] = {0xAD, 0x80, 0x02, 0x85, 0x09, 0x60};   /* F030: background = joystick port */
    memcpy(rom, CODE, sizeof CODE); memcpy(rom + 0x30, PAINT, sizeof PAINT);
    rom[0x7FD] = 0xF0;
    console_reset(&c, rom, sizeof rom, pix);
    c.riot.in[0] = 0x4E;
    ok = c.cpu.pc == 0xF000;
    for (unsigned steps = 0, seen = 0; c.tia.frames < 3 && steps < 100000 && console_step(&c); steps++)
        if (c.tia.frames != seen) {
            seen = c.tia.frames;
            if (seen > 1 && c.tia.tall != 37) { ok = 0; printf("  picture %u is %u lines\n", seen, c.tia.tall); }
        }
    CHECK(ok && !c.cpu.jam && c.tia.frames == 3, "a cartridge times its pictures with the timer, all one height");
    CHECK(c.riot.ram[0] == 2 && c.riot.ram[0x7F] == 0xF0 && console_rd(&c, 0x180) == 2, "the 128 bytes hold a counter and the stack, and are mirrored");
    CHECK(pix[10 * TIA_W] == 0x4E && pix[10 * TIA_W + 159] == 0x4E, "the joystick port reaches the picture");

    if (bad) { printf("FAIL: %d timer chip checks failed\n", bad); return 1; }
    printf("PASS: user/riot.h joins the console's three parts\n");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src, exe = os.path.join(tmp, "t.c"), os.path.join(tmp, "t")
    open(src, "w").write(HARNESS)
    cc = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined",
                         "-fno-sanitize-recover=all", "-I", os.path.join(ROOT, "user"), src, "-o", exe], capture_output=True, text=True)
    if cc.returncode: sys.exit("FAIL: the harness did not build\n" + cc.stderr[-2000:])
    r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
    print(r.stdout + r.stderr, end="")
    sys.exit(r.returncode)
