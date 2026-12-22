#!/usr/bin/env python3
"""16.5.0: Toroid's board and patterns behave as the real Toroid's do. 30.26.0: so do its seven rules.

user/toroid_life.h carries nulljosh/toroid's life.js PATTERNS (at upstream 7f121a6). This builds a
host harness around it under ASan and UBSan and runs the cases from that repo's life.test.js that apply
to a fixed-size bit board: the four rules, block and beehive still, blinker and toad period 2, pulsar
period 3, the glider one cell diagonally per four generations and home again after 80 on a 20x20
torus, the Gosper gun growing, the R-pentomino alive after 100, every named pattern stamping and
surviving a step, edges and stamps wrapping, and the play page's centring. A broken rule, a wrong
wrap or a mistyped pattern row fails it.
"""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "toroid_life.h"
static struct tl_board G, H;
static int bad;
#define CHECK(c, msg) do { if (!(c)) { bad++; printf("FAIL: %s\n", msg); } else printf("ok: %s\n", msg); } while (0)
static void board(int w, int h, const char *const *rows, int n, int x, int y) { G.w = w; G.h = h; tl_clear(&G); if (rows) tl_stamp(&G, rows, n, x, y); }
static int same(void) { for (int y = 0; y < G.h; y++) for (int x = 0; x < G.w; x++) if (tl_get(&G, x, y) != tl_get(&H, x, y)) return 0; return 1; }
static int period(int p) { H = G; for (int i = 0; i < p; i++) tl_step(&G); int back = same(); if (p > 1) { G = H; tl_step(&G); back = back && !same(); } return back; }
int main(void) {
    board(5, 5, 0, 0, 0, 0); tl_set(&G, 2, 2, 1); tl_step(&G);
    CHECK(!tl_get(&G, 2, 2), "a lone cell dies of underpopulation");
    board(5, 5, 0, 0, 0, 0); tl_set(&G, 2, 2, 1); tl_set(&G, 1, 2, 1); tl_set(&G, 3, 2, 1); tl_step(&G);
    CHECK(tl_get(&G, 2, 2), "a cell with two neighbours survives");
    board(5, 5, 0, 0, 0, 0); tl_set(&G, 2, 2, 1); tl_set(&G, 1, 1, 1); tl_set(&G, 3, 1, 1); tl_set(&G, 1, 3, 1); tl_set(&G, 3, 3, 1); tl_step(&G);
    CHECK(!tl_get(&G, 2, 2), "a cell with four neighbours dies of overcrowding");
    board(5, 5, 0, 0, 0, 0); tl_set(&G, 1, 1, 1); tl_set(&G, 3, 1, 1); tl_set(&G, 2, 3, 1); tl_step(&G);
    CHECK(tl_get(&G, 2, 2), "a dead cell with exactly three neighbours is born");
    board(5, 5, 0, 0, 0, 0); tl_set(&G, 1, 1, 1); tl_set(&G, 3, 1, 1); tl_step(&G);
    CHECK(!tl_get(&G, 2, 2), "a dead cell with two neighbours stays dead");
    static const char *const BLOCK[] = {"OO", "OO"}, *const HIVE[] = {".OO.", "O..O", ".OO."};
    board(6, 6, BLOCK, 2, 2, 2); CHECK(period(1), "block is a still life");
    board(8, 8, HIVE, 3, 2, 2); CHECK(period(1), "beehive is a still life");
    board(8, 8, TL_BLINKER, 1, 2, 3); CHECK(period(2), "blinker has period 2");
    board(10, 10, TL_TOAD, 2, 3, 4); CHECK(period(2), "toad has period 2");
    board(20, 20, TL_PULSAR, 13, 3, 3); CHECK(period(3), "pulsar has period 3");
    board(20, 20, TL_GLIDER, 3, 1, 1); for (int i = 0; i < 4; i++) tl_step(&G);
    CHECK(tl_population(&G) == 5 && tl_get(&G, 3, 2) && tl_get(&G, 4, 3) && tl_get(&G, 2, 4) && tl_get(&G, 3, 4) && tl_get(&G, 4, 4),
          "glider travels one cell diagonally every four generations");
    board(20, 20, TL_GLIDER, 3, 1, 1); H = G; for (int i = 0; i < 80; i++) tl_step(&G);
    CHECK(same() && G.gen == 80, "glider returns to its start after crossing a 20x20 torus");
    board(60, 30, TL_GUN, 9, 1, 1); tl_step(&G); int early = tl_population(&G); for (int i = 0; i < 120; i++) tl_step(&G);
    CHECK(tl_population(&G) > early, "gosper gun keeps producing cells instead of settling");
    board(40, 40, TL_RPENT, 3, 18, 18); for (int i = 0; i < 100; i++) tl_step(&G);
    CHECK(tl_population(&G) > 0, "r-pentomino is still active after 100 generations");
    int all = 1;
    for (int k = 0; k < TL_PATTERN_N; k++) { board(80, 40, TL_PATTERNS[k].rows, TL_PATTERNS[k].n, 2, 2); if (!tl_population(&G)) all = 0; tl_step(&G); }
    CHECK(all, "every named pattern fits its board and survives a step");
    static const int pop[TL_PATTERN_N] = {5, 3, 6, 48, 36, 5};   /* cells in each life.js pattern */
    int rows_ok = 1;
    for (int k = 0; k < TL_PATTERN_N; k++) { board(80, 40, TL_PATTERNS[k].rows, TL_PATTERNS[k].n, 2, 2); if (tl_population(&G) != pop[k]) rows_ok = 0; }
    CHECK(rows_ok, "each pattern has life.js's cell count (Glider 5, Blinker 3, Toad 6, Pulsar 48, Gosper gun 36, R-pentomino 5)");
    board(8, 8, 0, 0, 0, 0); tl_set(&G, 0, 0, 1); tl_set(&G, 7, 0, 1); tl_set(&G, 0, 7, 1); tl_step(&G);
    CHECK(tl_get(&G, 7, 7), "neighbours wrap around the edges");
    board(8, 8, 0, 0, 0, 0); tl_set(&G, -1, 8, 1);
    CHECK(tl_get(&G, 7, 0) && tl_get(&G, -1, -8), "reading and writing out of bounds wraps");
    board(6, 6, TL_BLINKER, 1, 5, 0);
    CHECK(tl_population(&G) == 3 && tl_get(&G, 5, 0) && tl_get(&G, 0, 0) && tl_get(&G, 1, 0), "a stamp that runs off the edge wraps instead of being clipped");
    G.w = 30; G.h = 20; tl_set(&G, 0, 0, 1); tl_stamp_centred(&G, 0);
    CHECK(G.gen == 0 && tl_population(&G) == 5 && tl_get(&G, 14, 8) && tl_get(&G, 15, 10) && !tl_get(&G, 0, 0), "a picked pattern clears the board and is centred as the play page does");
    G.w = 20; G.h = 20; tl_stamp_centred(&G, 4);
    CHECK(tl_population(&G) > 0 && tl_get(&G, 0, 9) && tl_get(&G, 1, 9), "a pattern wider than the board starts at 0");
    /* 30.26.0: the other rules, as the real Toroid's own checks have them (ios/Checks/main.swift) */
    static const char *const SIX[] = {"OOO", "O.O", "O.."};
    board(9, 9, SIX, 3, 3, 3); H = G; H.rule = 1; tl_step(&G); tl_step(&H);
    CHECK(!tl_get(&G, 4, 4) && tl_get(&H, 4, 4), "HighLife: a dead cell with six neighbours is born, and in Life it is not");
    static const char *const TWO[] = {"OO"};
    board(10, 10, TWO, 1, 4, 4); G.rule = 3; tl_step(&G);
    CHECK(!tl_get(&G, 4, 4) && !tl_get(&G, 5, 4) && tl_population(&G) == 4, "Seeds: nothing survives a step");
    board(20, 20, TL_RPENT, 3, 8, 8); G.rule = 6; H = G; tl_step(&G);
    int grew = tl_population(&G) > tl_population(&H);
    for (int y = 0; y < G.h; y++) for (int x = 0; x < G.w; x++) if (tl_get(&H, x, y) && !tl_get(&G, x, y)) grew = 0;
    CHECK(grew, "Life without Death only ever grows");
    board(8, 8, 0, 0, 0, 0); G.rule = 4; tl_clear(&G); tl_stamp_centred(&G, 0);
    CHECK(G.rule == 4, "clearing and stamping keep the rule");
    board(12, 12, TL_BLINKER, 1, 4, 5); G.rule = 2; tl_step(&G); int dn = tl_population(&G);
    board(12, 12, TL_BLINKER, 1, 4, 5); G.rule = 5; tl_step(&G);
    CHECK(dn == 2 && tl_population(&G) == 10 && TL_RULE_N == 7, "Day and Night and Replicator count their own neighbours (a blinker leaves 2 cells, and 10)");
    G.rule = 99; board(8, 8, TL_BLINKER, 1, 2, 3); G.rule = 99; CHECK(period(2), "a rule out of range plays Conway's Life");
    G.rule = 0;
    if (bad) { printf("FAIL: %d Toroid life checks failed\n", bad); return 1; }
    printf("PASS: user/toroid_life.h steps, wraps and stamps the real Toroid's six patterns as its own tests say\n");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src, exe = os.path.join(tmp, "t.c"), os.path.join(tmp, "t")
    open(src, "w").write(HARNESS)
    cc = subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined",
                         "-I", os.path.join(ROOT, "user"), src, "-o", exe], capture_output=True, text=True)
    if cc.returncode: sys.exit("FAIL: the harness did not build\n" + cc.stderr[-2000:])
    r = subprocess.run([exe], capture_output=True, text=True, timeout=120)
    print(r.stdout + r.stderr, end="")
    sys.exit(r.returncode)
