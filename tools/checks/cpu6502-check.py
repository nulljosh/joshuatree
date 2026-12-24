#!/usr/bin/env python3
"""30.34.1: the 6502 core (user/cpu6502.h) does what MOS's programming manual says.

Builds a host harness around the header under ASan and UBSan, on a flat 64 KB of memory, and checks:
- the length and cycles of each instruction from the table below, written out by addressing mode and not taken from the
  header, with a page crossing costing a cycle on reads only; the other 105 byte values stop the processor;
- ADC and SBC for every pair of bytes with and without carry, and in decimal mode for every pair from 0 to 99;
- loads, stores, logic, compares, shifts, moves, the stack, every branch both ways, JSR, RTS, BRK, RTI, the pointer
  wraps, and a small multiply program with its answer and its total cycles.
A wrong cycle, flag or address fails it.
"""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# bytes, cycles, extra cycles when the address crosses a page (-1: this mode cannot cross), instructions
TIMES = [
    (2, 2, -1, "69 29 C9 E0 C0 49 A9 A2 A0 09 E9"),                    # immediate
    (2, 3, -1, "65 25 24 C5 E4 C4 45 A5 A6 A4 05 E5 85 86 84"),        # zero page
    (2, 5, -1, "06 C6 E6 46 26 66"),
    (2, 4, -1, "75 35 D5 55 B5 B6 B4 15 F5 95 96 94"),                 # zero page, X or Y
    (2, 6, -1, "16 D6 F6 56 36 76"),
    (3, 4, -1, "6D 2D 2C CD EC CC 4D AD AE AC 0D ED 8D 8E 8C"),        # absolute
    (3, 6, -1, "0E CE EE 4E 2E 6E"),
    (3, 4, 1, "7D 79 3D 39 DD D9 5D 59 BD B9 BE BC 1D 19 FD F9"),      # absolute, X or Y
    (3, 5, 0, "9D 99"),
    (3, 7, 0, "1E DE FE 5E 3E 7E"),
    (2, 6, -1, "61 21 C1 41 A1 01 E1 81"),                             # (zero page, X)
    (2, 5, 1, "71 31 D1 51 B1 11 F1"),                                 # (zero page), Y
    (2, 6, 0, "91"),
    (1, 2, -1, "0A 4A 2A 6A 18 D8 58 B8 CA 88 E8 C8 EA 38 F8 78 AA A8 BA 8A 9A 98"),
    (1, 3, -1, "48 08"),
    (1, 4, -1, "68 28"),
]
JUMPS = "10 30 50 70 90 B0 D0 F0 00 20 40 60 4C 6C"                    # timed one at a time in the harness
rows = [(int(op, 16), size, cyc, extra) for size, cyc, extra, ops in TIMES for op in ops.split()]
known = {r[0] for r in rows} | {int(op, 16) for op in JUMPS.split()}
if len(known) != 151 or len(rows) + len(JUMPS.split()) != 151:
    sys.exit("FAIL: this check's own table does not list 151 instructions once each")

HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "cpu6502.h"
static const struct { unsigned char op; int size, cyc, extra; } T[] = {@ROWS@};
static const unsigned char KNOWN[256] = {@KNOWN@};
static unsigned char M[65536], last[2];
static struct m65 c;
static int bad;
#define CHECK(ok, msg) do { if (!(ok)) { bad++; printf("FAIL: %s\n", msg); } else printf("ok: %s\n", msg); } while (0)
static unsigned char rd(void *b, unsigned short at) { return ((unsigned char *)b)[at]; }
static void wr(void *b, unsigned short at, unsigned char v) { ((unsigned char *)b)[at] = v; last[0] = last[1]; last[1] = v; }
static void fresh(void) {
    memset(M, 0, sizeof M); memset(&c, 0, sizeof c);
    c.rd = rd; c.wr = wr; c.bus = M; M[0xFFFD] = 0x02;
    m65_reset(&c);
}
static int go(const unsigned char *code, unsigned len, int steps) {   /* code at 0x0200, so many instructions, the cycles */
    int n = 0;
    memcpy(M + 0x200, code, len); c.pc = 0x200;
    while (steps--) n += m65_step(&c);
    return n;
}
#define GO(steps, ...) go((const unsigned char[]){__VA_ARGS__}, sizeof((const unsigned char[]){__VA_ARGS__}), steps)
#define F(mask) (c.p & (mask))

int main(void) {
    fresh();
    CHECK(c.pc == 0x200 && c.s == 0xFD && c.p == (M65_I | M65_U), "reset starts at the address in FFFC");

    int ok = 1;
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) for (int cross = 0; cross < 2; cross++) {
        if (cross && T[i].extra < 0) continue;
        fresh(); c.x = c.y = 1;
        int lo = cross && T[i].size == 3 ? 0xFF : 0x10;
        if (cross && T[i].size == 2) { M[0x10] = 0xFF; M[0x11] = 0x03; }
        int n = GO(1, T[i].op, (unsigned char)lo, 0x03), want = T[i].cyc + (cross ? T[i].extra : 0);
        if (n != want || c.pc != 0x200 + T[i].size || c.jam) {
            ok = 0; printf("  %02X%s: %d cycles, want %d, pc %04X\n", T[i].op, cross ? " across a page" : "", n, want, c.pc);
        }
    }
    CHECK(ok, "every instruction has its published length and cycles, and only reads pay for a page crossing");
    ok = 1;
    for (int op = 0; op < 256; op++) {
        fresh(); int n = GO(1, (unsigned char)op);
        if (KNOWN[op] ? c.jam || !n : !c.jam || n || c.pc != 0x200 || m65_step(&c)) { ok = 0; printf("  %02X\n", op); }
    }
    CHECK(ok, "the 105 other bytes stop the processor where they are");

    ok = 1;
    fresh();   /* the long loops below use no other memory, so they reset the processor alone */
    for (int a = 0; a < 256; a++) for (int m = 0; m < 256; m++) for (int k = 0; k < 2; k++) {
        m65_reset(&c); c.a = (unsigned char)a; c.p |= (unsigned char)k;
        GO(1, 0x69, (unsigned char)m);
        int u = a + m + k, s = (signed char)a + (signed char)m + k;
        if (c.a != (u & 255) || !!F(M65_C) != (u > 255) || !!F(M65_Z) != !(u & 255) || !!F(M65_N) != (u >> 7 & 1) || !!F(M65_V) != (s < -128 || s > 127)) ok = 0;
        m65_reset(&c); c.a = (unsigned char)a; c.p |= (unsigned char)k;
        GO(1, 0xE9, (unsigned char)m);
        u = a - m - !k; s = (signed char)a - (signed char)m - !k;
        if (c.a != (u & 255) || !!F(M65_C) != (u >= 0) || !!F(M65_Z) != !(u & 255) || !!F(M65_N) != ((u & 128) != 0) || !!F(M65_V) != (s < -128 || s > 127)) ok = 0;
    }
    CHECK(ok, "ADC and SBC, all 131072 cases each, with C, Z, N and V");
    ok = 1;
    for (int a = 0; a < 100; a++) for (int m = 0; m < 100; m++) for (int k = 0; k < 2; k++) {
        unsigned char A = (unsigned char)(a / 10 * 16 + a % 10), B = (unsigned char)(m / 10 * 16 + m % 10);
        m65_reset(&c); c.a = A; c.p |= (unsigned char)k;
        GO(2, 0xF8, 0x69, B);
        int t = a + m + k, r = t % 100;
        if (c.a != r / 10 * 16 + r % 10 || !!F(M65_C) != (t > 99)) ok = 0;
        m65_reset(&c); c.a = A; c.p |= (unsigned char)k;
        GO(2, 0xF8, 0xE9, B);
        t = a - m - !k; r = (t + 100) % 100;
        if (c.a != r / 10 * 16 + r % 10 || !!F(M65_C) != (t >= 0)) ok = 0;
    }
    CHECK(ok, "decimal ADC and SBC, every pair from 0 to 99");
    fresh(); c.a = 0x99; GO(2, 0xF8, 0x69, 0x01);
    CHECK(c.a == 0 && F(M65_C) && !F(M65_Z) && F(M65_N), "decimal 99 + 1 is 00 with carry, and Z comes from the binary sum");

    fresh(); GO(3, 0xA9, 0x80, 0xA2, 0x00, 0xA0, 0x7F);
    CHECK(c.a == 0x80 && c.x == 0 && c.y == 0x7F && !F(M65_N | M65_Z), "LDA, LDX and LDY");
    fresh(); GO(1, 0xA9, 0x80); ok = F(M65_N) && !F(M65_Z); GO(1, 0xA9, 0x00);
    CHECK(ok && F(M65_Z) && !F(M65_N), "a load sets N and Z");
    fresh(); c.a = 0x11; c.x = 0x22; c.y = 0x33; ok = c.p;
    GO(4, 0x8D, 0x00, 0x03, 0x8E, 0x01, 0x03, 0x8C, 0x02, 0x03, 0x96, 0x10);
    CHECK(M[0x300] == 0x11 && M[0x301] == 0x22 && M[0x302] == 0x33 && M[0x43] == 0x22 && c.p == ok, "STA, STX and STY, STX $10,Y, no flags touched");
    fresh(); c.a = 0xCC; GO(1, 0x09, 0x0F); ok = c.a == 0xCF; GO(1, 0x29, 0x3C); ok = ok && c.a == 0x0C; GO(1, 0x49, 0x0C);
    CHECK(ok && c.a == 0 && F(M65_Z), "ORA, AND and EOR");
    fresh(); M[0x10] = 0xC0; c.a = 0x3F; GO(1, 0x24, 0x10);
    CHECK(F(M65_N) && F(M65_V) && F(M65_Z) && c.a == 0x3F, "BIT takes N and V from memory and Z from the AND");
    ok = 1;
    for (int r = 0; r < 256; r++) for (int m = 0; m < 256; m++) for (int k = 0; k < 3; k++) {
        static const unsigned char OP[3] = {0xC9, 0xE0, 0xC0};
        m65_reset(&c); *(k == 0 ? &c.a : k == 1 ? &c.x : &c.y) = (unsigned char)r;
        GO(1, OP[k], (unsigned char)m);
        if (!!F(M65_C) != (r >= m) || !!F(M65_Z) != (r == m) || !!F(M65_N) != (((r - m) & 128) != 0)) ok = 0;
    }
    CHECK(ok, "CMP, CPX and CPY, every pair");
    ok = 1;
    for (int v = 0; v < 256; v++) for (int k = 0; k < 2; k++) for (int kind = 0; kind < 4; kind++) {
        static const unsigned char OP[4] = {0x0A, 0x2A, 0x4A, 0x6A};
        int want[4] = {v * 2 & 255, (v * 2 + k) & 255, v / 2, v / 2 + k * 128}, out = kind < 2 ? v > 127 : v % 2;
        fresh(); c.a = (unsigned char)v; c.p |= (unsigned char)k; GO(1, OP[kind]);
        if (c.a != want[kind] || (int)F(M65_C) != out || !!F(M65_Z) != !want[kind] || !!F(M65_N) != (want[kind] > 127)) ok = 0;
        fresh(); M[0x10] = (unsigned char)v; c.p |= (unsigned char)k; GO(1, (unsigned char)(OP[kind] - 4), 0x10);
        if (M[0x10] != want[kind] || (int)F(M65_C) != out) ok = 0;
    }
    CHECK(ok, "ASL, ROL, LSR and ROR, on A and in memory");
    fresh(); M[0x10] = 0xFF; GO(1, 0xE6, 0x10); ok = M[0x10] == 0 && F(M65_Z) && last[0] == 0xFF && last[1] == 0; GO(1, 0xC6, 0x10);
    CHECK(ok && M[0x10] == 0xFF && F(M65_N), "INC and DEC wrap, and write the old value before the new one");
    fresh(); GO(2, 0xCA, 0x88); ok = c.x == 0xFF && c.y == 0xFF && F(M65_N); GO(2, 0xE8, 0xC8);
    CHECK(ok && !c.x && !c.y && F(M65_Z), "INX, INY, DEX and DEY");
    fresh(); c.a = 0x81; GO(2, 0xAA, 0xA8); ok = c.x == 0x81 && c.y == 0x81 && F(M65_N);
    c.x = 1; GO(1, 0x8A); ok = ok && c.a == 1 && !F(M65_N); c.y = 0; GO(1, 0x98); ok = ok && !c.a && F(M65_Z);
    c.x = 0x80; GO(1, 0x9A); ok = ok && c.s == 0x80 && F(M65_Z) && !F(M65_N); c.x = 0; GO(1, 0xBA);
    CHECK(ok && c.x == 0x80 && F(M65_N), "TAX, TAY, TXA, TYA, TSX, and TXS with no flags");
    fresh(); GO(3, 0x38, 0xF8, 0x58); ok = F(M65_C | M65_D | M65_I) == (M65_C | M65_D); c.p |= M65_V; GO(4, 0x18, 0xD8, 0x78, 0xB8);
    CHECK(ok && c.p == (M65_I | M65_U), "SEC, SED, CLI, CLC, CLD, SEI and CLV");

    fresh(); c.a = 0x42; GO(3, 0x48, 0xA9, 0x00, 0x68);
    CHECK(c.a == 0x42 && c.s == 0xFD && M[0x1FD] == 0x42 && !F(M65_Z), "PHA and PLA");
    fresh(); GO(1, 0x08); ok = M[0x1FD] == (M65_I | M65_U | M65_B); M[0x1FD] = 0xFF; GO(1, 0x28);
    CHECK(ok && c.p == 0xEF, "PHP pushes B, and PLP leaves it out");
    fresh(); c.s = 0; c.a = 7; GO(1, 0x48); ok = c.s == 0xFF && M[0x100] == 7; c.a = 0; GO(1, 0x68);
    CHECK(ok && c.a == 7 && c.s == 0, "the stack wraps inside its page");

    static const unsigned char BR[8] = {0x10, 0x30, 0x50, 0x70, 0x90, 0xB0, 0xD0, 0xF0}, FL[4] = {0x80, 0x40, 0x01, 0x02};
    ok = 1;
    for (int i = 0; i < 8; i++) for (int set = 0; set < 2; set++) {
        int taken = set == (i & 1);
        fresh(); if (set) c.p |= FL[i / 2];
        if (GO(1, BR[i], 0x10) != 2 + taken || c.pc != (taken ? 0x212 : 0x202)) ok = 0;
        fresh(); if (set) c.p |= FL[i / 2];
        if (GO(1, BR[i], 0x80) != 2 + 2 * taken || c.pc != (taken ? 0x182 : 0x202)) ok = 0;
    }
    CHECK(ok, "all eight branches, both ways: 2 cycles, 3 when taken, 4 into another page");
    fresh(); M[0x300] = 0x60;
    ok = GO(1, 0x20, 0x00, 0x03) == 6 && c.pc == 0x300 && M[0x1FD] == 0x02 && M[0x1FC] == 0x02;
    CHECK(ok && m65_step(&c) == 6 && c.pc == 0x203 && c.s == 0xFD, "JSR and RTS");
    fresh(); M[0xFFFF] = 0x04; M[0x400] = 0x40; c.p = M65_U | M65_C;
    ok = GO(1, 0x00) == 7 && c.pc == 0x400 && F(M65_I) && !F(M65_B) && M[0x1FD] == 0x02 && M[0x1FC] == 0x02 && M[0x1FB] == (M65_U | M65_B | M65_C);
    CHECK(ok && m65_step(&c) == 6 && c.pc == 0x202 && c.p == (M65_U | M65_C) && c.s == 0xFD, "BRK and RTI");
    fresh(); ok = GO(1, 0x4C, 0x34, 0x12) == 3 && c.pc == 0x1234;
    M[0x3FF] = 0x78; M[0x300] = 0x56; M[0x400] = 0x99;
    CHECK(ok && GO(1, 0x6C, 0xFF, 0x03) == 5 && c.pc == 0x5678, "JMP, and an indirect one whose pointer wraps in its page");
    fresh(); M[0xFF] = 0x10; M[0x00] = 0x03; M[0x100] = 0x77; M[0x310] = 0x5A; M[0x311] = 0x5B; M[0x01] = 0x5C;
    GO(1, 0xA1, 0xFF); ok = c.a == 0x5A; c.y = 1; GO(1, 0xB1, 0xFF); ok = ok && c.a == 0x5B; c.x = 2; GO(1, 0xB5, 0xFF);
    CHECK(ok && c.a == 0x5C, "zero page pointers and indexes wrap in the zero page");
    fresh(); c.x = 1; c.y = 2; M[0x301] = 0x61; M[0x302] = 0x62;
    GO(1, 0xBD, 0x00, 0x03); ok = c.a == 0x61; GO(1, 0xB9, 0x00, 0x03); ok = ok && c.a == 0x62; GO(1, 0xBE, 0x00, 0x03);
    CHECK(ok && c.x == 0x62, "absolute indexed by X and by Y, and LDX by Y");

    fresh(); M[0x10] = 13; M[0x11] = 11;   /* shift and add: 13 times 11 into $12, then a byte that stops it */
    static const unsigned char MUL[] = {0xA9, 0x00, 0xA2, 0x08, 0x46, 0x10, 0x90, 0x03, 0x18, 0x65, 0x11, 0x06, 0x11, 0xCA, 0xD0, 0xF4, 0x85, 0x12, 0x02};
    int n = go(MUL, sizeof MUL, 200);
    CHECK(c.jam && c.pc == 0x212 && M[0x12] == 143 && n == 162, "a multiply program gets 143 in 162 cycles");

    if (bad) { printf("FAIL: %d 6502 checks failed\n", bad); return 1; }
    printf("PASS: user/cpu6502.h runs all 151 instructions with the published lengths, cycles and results\n");
    return 0;
}
'''
HARNESS = HARNESS.replace("@ROWS@", ", ".join("{0x%02X, %d, %d, %d}" % r for r in rows))
HARNESS = HARNESS.replace("@KNOWN@", ", ".join("1" if i in known else "0" for i in range(256)))
with tempfile.TemporaryDirectory() as tmp:
    src, exe = os.path.join(tmp, "t.c"), os.path.join(tmp, "t")
    open(src, "w").write(HARNESS)
    cc = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined",
                         "-fno-sanitize-recover=all", "-I", os.path.join(ROOT, "user"), src, "-o", exe], capture_output=True, text=True)
    if cc.returncode: sys.exit("FAIL: the harness did not build\n" + cc.stderr[-2000:])
    r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
    print(r.stdout + r.stderr, end="")
    sys.exit(r.returncode)
