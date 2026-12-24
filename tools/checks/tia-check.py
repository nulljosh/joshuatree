#!/usr/bin/env python3
"""30.37.1: the console's picture chip (user/tia.h) draws what the published TIA registers say.

Builds a host harness around the header under ASan and UBSan and reads the dots it drew, colour by colour:
- the playfield repeated and mirrored, both players' shapes, copies and widths, missiles, the ball, the edge of the line;
- where a strobe puts an object, HMOVE both ways with its black comb, the delayed shapes, a missile let go by its player;
- who is in front, score colours, all fifteen collisions one at a time, blanking, and the start of a picture;
- a program on user/cpu6502.h that changes the background colour in mid-line, and must hit the same dot on every line.
A dot out of place fails it.
"""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "cpu6502.h"
#include "tia.h"
static unsigned char pix[TIA_W * TIA_LINES];
static struct tia t;
static int bad;
#define CHECK(ok, msg) do { if (!(ok)) { bad++; printf("FAIL: %s\n", msg); } else printf("ok: %s\n", msg); } while (0)
#define W(at, v) tia_write(&t, at, v)
enum { C0 = 0x12, C1 = 0x24, CF = 0x36, CB = 0x48 };   /* the colours of player 0, player 1, the playfield and the background */

static void fresh(void) {
    memset(&t, 0, sizeof t); memset(pix, 0xFF, sizeof pix); t.pix = pix;
    W(0x06, C0); W(0x07, C1); W(0x08, CF); W(0x09, CB);
}
static void rest(void) { tia_run(&t, 228 - t.x); }
static const unsigned char *draw(void) { unsigned l = t.line; rest(); return pix + l * 160; }   /* the line we are at the start of */
static void put(int who, unsigned p) {   /* players land 5 dots after the strobe, the rest 4 */
    tia_run(&t, 68 + p - (who < 2 ? 5 : 4)); W(0x10 + who, 0); rest();
}
/* Is this colour on exactly these dots: "3 10-17" */
static int is(const unsigned char *row, int colour, const char *want) {
    char got[1024]; int n = 0;
    got[0] = 0;
    for (int p = 0; p < 160; p++) if (row[p] == colour) {
        int q = p;
        while (q < 159 && row[q + 1] == colour) q++;
        n += snprintf(got + n, sizeof got - (size_t)n, "%s%d", n ? " " : "", p);
        if (q > p) n += snprintf(got + n, sizeof got - (size_t)n, "-%d", q);
        p = q;
    }
    if (!strcmp(got, want)) return 1;
    printf("  colour %02X is on \"%s\", want \"%s\"\n", (unsigned)colour, got, want);
    return 0;
}

static unsigned char M[65536];
static int held, held_at, held_v;
static unsigned char rd(void *b, unsigned short at) { (void)b; return M[at]; }
static void wr(void *b, unsigned short at, unsigned char v) { (void)b; if (at < 0x40) { held = 1; held_at = at; held_v = v; } else M[at] = v; }

int main(void) {
    int ok;
    const unsigned char *r;

    fresh(); W(0x0D, 0x10); W(0x0E, 0x01); W(0x0F, 0x80);
    CHECK(is(draw(), CF, "0-3 44-47 76-83 124-127 156-159"), "the playfield, its right half a repeat");
    W(0x0A, 0x01);
    CHECK(is(draw(), CF, "0-3 44-47 76-83 112-115 156-159"), "the playfield, its right half a mirror");
    fresh(); W(0x0D, 0x80); W(0x0E, 0x80); W(0x0F, 0x01);
    CHECK(is(draw(), CF, "12-19 48-51 92-99 128-131"), "PF0 and PF2 run low bit first, PF1 high bit first");

    fresh(); put(0, 20); W(0x1B, 0xC1); ok = is(draw(), C0, "20-21 27"); W(0x0B, 0x08);
    CHECK(ok && is(draw(), C0, "20 26-27"), "a player's shape, and mirrored");
    static const char *COPIES[8] = {"20-27", "20-27 36-43", "20-27 52-59", "20-27 36-43 52-59", "20-27 84-91", "21-36", "20-27 52-59 84-91", "21-52"};
    ok = 1;
    for (int n = 0; n < 2; n++) for (int size = 0; size < 8; size++) {
        fresh(); put(n, 20); W(0x1B + n, 0xFF); W(0x04 + n, size);
        if (!is(draw(), n ? C1 : C0, COPIES[size])) ok = 0;
    }
    CHECK(ok, "both players in all eight copies and widths");
    fresh(); put(1, 156); W(0x1C, 0xFF);
    CHECK(is(draw(), C1, "0-3 156-159"), "a player past the right edge comes back at the left");
    fresh(); put(2, 30); W(0x1D, 2); W(0x04, 0x21); ok = is(draw(), C0, "30-33 46-49");
    fresh(); put(3, 30); W(0x1E, 2); ok = ok && is(draw(), C1, "30");
    fresh(); put(4, 100); W(0x1F, 2); W(0x0A, 0x30);
    CHECK(ok && is(draw(), CF, "100-107"), "the missiles and the ball, with their widths and copies");
    fresh(); tia_run(&t, 30); W(0x10, 0); W(0x12, 0); rest(); W(0x1B, 0xFF); ok = is(draw(), C0, "3-10"); W(0x1B, 0); W(0x1D, 2);
    CHECK(ok && is(draw(), C0, "2"), "a strobe in the blank puts a player at 3 and a missile at 2");

    fresh(); put(0, 20); W(0x1B, 0xFF); W(0x20, 0x70); W(0x2A, 0); r = draw();
    ok = is(r, C0, "13-20") && is(r, 0, "0-7");
    r = draw(); ok = ok && is(r, C0, "13-20") && is(r, 0, "");
    W(0x20, 0x80); W(0x2A, 0); ok = ok && is(draw(), C0, "21-28");
    CHECK(ok, "HMOVE goes 7 left and 8 right, and blacks out 8 dots on its own line only");
    W(0x2B, 0); W(0x2A, 0); ok = is(draw(), C0, "21-28");
    W(0x20, 0x70); tia_run(&t, 100); W(0x2A, 0); rest();
    CHECK(ok && is(draw(), C0, "21-28"), "HMCLR stops the movement, and HMOVE outside the blank does nothing");
    ok = 1;
    for (int who = 0; who < 5; who++) {
        fresh(); tia_run(&t, 30); W(0x10 + who, 0); W(0x20 + who, 0x70); rest(); W(0x2A, 0);
        if (t.at[who] != (who < 2 ? 156 : 155)) ok = 0;
        W(0x20 + who, 0x80); W(0x2A, 0);
        if (t.at[who] != (who < 2 ? 4 : 3)) ok = 0;
    }
    CHECK(ok, "all five objects move over the edge of the line and back");

    fresh(); put(0, 20); put(1, 60); put(4, 100); W(0x25, 1); W(0x26, 1); W(0x27, 1);
    W(0x1F, 2); W(0x1B, 0xFF); r = draw(); ok = is(r, C0, "") && is(r, CF, "");
    W(0x1C, 0xFF); r = draw(); ok = ok && is(r, C0, "20-27") && is(r, CF, "100") && is(r, C1, "");
    W(0x1B, 0);
    r = draw();
    CHECK(ok && is(r, C1, "60-67") && is(r, C0, "20-27"), "delayed shapes and ball wait for the other player's write");
    fresh(); put(0, 50); put(2, 90); W(0x1D, 2); W(0x28, 2); ok = is(draw(), C0, ""); W(0x28, 0); ok = ok && is(draw(), C0, "54");
    W(0x04, 7); W(0x28, 2); W(0x28, 0);
    CHECK(ok && is(draw(), C0, "66"), "a missile hides in its player and is let go from the middle");

    fresh(); put(0, 20); put(1, 24); W(0x1B, 0xFF); W(0x1C, 0xFF); W(0x0E, 0xFF); r = draw();
    ok = is(r, C0, "20-27") && is(r, C1, "28-31") && is(r, CF, "16-19 32-47 96-127") && is(r, CB, "0-15 48-95 128-159");
    W(0x0A, 0x02); r = draw(); ok = ok && is(r, C0, "16-27 32-47") && is(r, C1, "28-31 96-127") && is(r, CF, "");
    W(0x0A, 0x06); r = draw();
    CHECK(ok && is(r, CF, "16-47 96-127") && is(r, C0, "") && is(r, C1, ""), "who is in front, score colours, and the playfield in front of both");

    /* objects: 0 and 1 the players, 2 and 3 the missiles, 4 the ball, 5 the playfield; then the register and bit for the pair */
    static const unsigned char HIT[15][4] = {
        {2, 1, 0, 0x80}, {2, 0, 0, 0x40}, {3, 0, 1, 0x80}, {3, 1, 1, 0x40}, {0, 5, 2, 0x80}, {0, 4, 2, 0x40}, {1, 5, 3, 0x80}, {1, 4, 3, 0x40},
        {2, 5, 4, 0x80}, {2, 4, 4, 0x40}, {3, 5, 5, 0x80}, {3, 4, 5, 0x40}, {4, 5, 6, 0x80}, {0, 1, 7, 0x80}, {2, 3, 7, 0x40}};
    static const unsigned char ON[6][2] = {{0x1B, 0x80}, {0x1C, 0x80}, {0x1D, 2}, {0x1E, 2}, {0x1F, 2}, {0x0E, 0x02}};
    ok = 1;
    for (int i = 0; i < 15; i++) {
        fresh();
        for (int who = 0; who < 5; who++) put(who, 40);
        W(ON[HIT[i][0]][0], ON[HIT[i][0]][1]); draw();
        for (int a = 0; a < 8; a++) if (tia_read(&t, a)) ok = 0;
        W(ON[HIT[i][1]][0], ON[HIT[i][1]][1]); draw();
        for (int a = 0; a < 8; a++) if (tia_read(&t, a) != (a == HIT[i][2] ? HIT[i][3] : 0)) { ok = 0; printf("  pair %d, register %d: %02X\n", i, a, tia_read(&t, a)); }
        W(0x2C, 0);
        for (int a = 0; a < 8; a++) if (tia_read(&t, a)) ok = 0;
    }
    CHECK(ok, "all fifteen collisions, each in its own bit, and CXCLR");
    fresh(); put(0, 40); put(1, 41); W(0x1B, 0x80); W(0x1C, 0x80); draw(); t.in[4] = 0x80;
    CHECK(!tia_read(&t, 7) && tia_read(&t, 0x0C) == 0x80 && !tia_read(&t, 0x0D), "side by side is not a collision, and the fire buttons read");

    fresh(); W(0x01, 2); ok = is(draw(), 0, "0-159"); W(0x01, 0);
    CHECK(ok && is(draw(), CB, "0-159"), "VBLANK is black");
    fresh(); tia_run(&t, 228 * 10); W(0x00, 2); tia_run(&t, 228 * 3); ok = t.line == 13 && !t.frames; W(0x00, 0);
    CHECK(ok && t.line == 0 && t.tall == 13 && t.frames == 1, "the end of VSYNC starts a new picture");
    fresh(); tia_run(&t, 228 * 400);
    CHECK(t.line == TIA_LINES && t.x == 0, "a picture that never ends stays inside its memory");
    fresh(); W(0x02, 0); ok = !t.wait; tia_run(&t, 3); W(0x02, 0); ok = ok && t.wait; rest();
    CHECK(ok && !t.wait, "WSYNC waits for the end of the line, and not at the start of one");

    /* Each line: wait, background $48, 14 NOPs, background $24. The second store ends on cycle 34, clock 102, dot 34. */
    static const unsigned char CODE[] = {0xA9, 0x48, 0xA0, 0x24, 0x85, 0x02, 0x85, 0x09, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA,
                                         0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0x84, 0x09, 0x4C, 0x04, 0xF0};
    struct m65 c;
    memset(&c, 0, sizeof c); c.rd = rd; c.wr = wr;
    memcpy(M + 0xF000, CODE, sizeof CODE); M[0xFFFD] = 0xF0;
    fresh(); m65_reset(&c);
    while (t.line < 200 && !c.jam) {
        held = 0;
        tia_run(&t, (unsigned)m65_step(&c) * 3);
        if (held) W((unsigned)held_at, (unsigned)held_v);
        if (t.wait) rest();
    }
    ok = !c.jam;
    for (int l = 1; l < 200 && ok; l++) ok = is(pix + l * 160, 0x48, "0-33") && is(pix + l * 160, 0x24, "34-159");
    CHECK(ok, "a 6502 program changes the background at dot 34 on every line");

    if (bad) { printf("FAIL: %d picture chip checks failed\n", bad); return 1; }
    printf("PASS: user/tia.h puts every dot where the registers say\n");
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
