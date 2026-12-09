#!/usr/bin/env python3
"""18.4.0: Epiphany's price alerts (user/epiphany_alerts.h) hold the real app's rules (nulljosh/epiphany
Shared/AlertWatcher.swift: crossed() and the move rule, one notification per alert), on the host with clang, ASan and UBSan:
1. above fires at or over the target, below at or under it, a move when the day's move up or down is at least the percent;
2. each fires once, only on live prices, and setting the same ticker and kind again re-arms it;
3. eight at most, OFF clears one ticker's and keeps the rest in order;
4. targets read exactly ("600", "600.5", "2.5", ".5") and bad ones are refused ("1.234", "-5", "0", "1..2", over $9,999,999.99);
5. the one-line summary is the real app's ("above $600.00", "moves 2.50% in a day").
Copies that fire on the target only past it, or on sample prices, fail. Needs only clang.
Usage: tools/checks/epiphany-alerts-check.py   (from anywhere)"""
import os, shutil, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HDR = open(os.path.join(ROOT, "user", "epiphany_alerts.h")).read()
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "epiphany_alerts.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static int num(const char *s) { int v = -7; return ea_num(s, &v) ? v : -1; }
int main(void) {
    CHECK(ea_kind("ABOVE") == EA_ABOVE && ea_kind("below") == EA_BELOW && ea_kind("Move") == EA_MOVE, "kinds, any case");
    CHECK(!ea_kind("ABOV") && !ea_kind("MOVES") && !ea_kind("") && !ea_kind("GP"), "anything else is no kind");
    CHECK(num("600") == 60000 && num("600.5") == 60050 && num("600.25") == 60025 && num("2.5") == 250 && num(".5") == 50
          && num("5.") == 500 && num("0.01") == 1 && num("9999999.99") == 999999999, "targets read exactly");
    CHECK(num("1.234") < 0 && num("-5") < 0 && num("0") < 0 && num("0.00") < 0 && num("1..2") < 0 && num("") < 0 && num(".") < 0
          && num("abc") < 0 && num("10000000") < 0 && num("99999999999") < 0, "bad targets refused");
    int v = 42; CHECK(!ea_num("x", &v) && v == 42, "a refused target leaves the value alone");
    struct ea_alert a[EA_MAX]; int n = 0;
    int price[4] = { 60000, 58000, 14025, 100 }, bp[4] = { 120, -80, -500, 299 };
    CHECK(ea_add(a, &n, 0, EA_ABOVE, 60000) == 0 && ea_add(a, &n, 1, EA_BELOW, 58000) == 1 && ea_add(a, &n, 2, EA_MOVE, 500) == 2
          && ea_add(a, &n, 3, EA_MOVE, 300) == 3 && n == 4, "four alerts set");
    CHECK(ea_next(a, n, 0, price, bp) == -1 && !a[0].fired && !a[1].fired && !a[2].fired, "sample prices fire nothing and mark nothing");
    int f1 = ea_next(a, n, 1, price, bp), f2 = ea_next(a, n, 1, price, bp), f3 = ea_next(a, n, 1, price, bp), f4 = ea_next(a, n, 1, price, bp);
    CHECK(f1 == 0 && f2 == 1 && f3 == 2 && f4 == -1, "at the target, above and below fire, a -5.00%% day fires a 5%% move, 2.99%% does not: %d %d %d %d", f1, f2, f3, f4);
    CHECK(ea_next(a, n, 1, price, bp) == -1, "each fires once");
    CHECK(ea_add(a, &n, 0, EA_ABOVE, 59000) == 0 && n == 4 && !a[0].fired && a[0].target == 59000, "the same ticker and kind replaces and re-arms");
    CHECK(ea_next(a, n, 1, price, bp) == 0, "a re-armed alert fires again");
    price[0] = 59999; CHECK(!ea_hit(&a[1], 58001, 0) && ea_hit(&a[1], 57000, 0), "below is at or under");
    struct ea_alert up = { 0, EA_ABOVE, 60000, 0 }; CHECK(!ea_hit(&up, 59999, 0) && ea_hit(&up, 60000, 0), "above is at or over");
    for (int p = 4; p < 8; p++) ea_add(a, &n, p, EA_ABOVE, 100);
    CHECK(n == EA_MAX && ea_add(a, &n, 9, EA_ABOVE, 100) == -1 && n == EA_MAX, "eight at most");
    CHECK(ea_add(a, &n, 4, EA_BELOW, 50) == -1, "a new kind on a ticker still needs a free slot");
    ea_add(a, &n, 0, EA_MOVE, 100);   /* full: refused, ticker 0 keeps only its above */
    int gone = ea_clear(a, &n, 1);
    CHECK(gone == 1 && n == 7 && a[0].pool == 0 && a[1].pool == 2 && a[2].pool == 3 && a[6].pool == 7, "OFF clears one ticker, the rest keep their order");
    CHECK(ea_add(a, &n, 1, EA_MOVE, 100) == 7 && ea_clear(a, &n, 0) == 1 && ea_clear(a, &n, 0) == 0, "a cleared slot is free again; clearing twice is safe");
    char s[48];
    struct ea_alert x = { 0, EA_ABOVE, 60000, 0 }, y = { 0, EA_BELOW, 58050, 0 }, z = { 0, EA_MOVE, 250, 0 };
    ea_summary(&x, s); CHECK(!strcmp(s, "above $600.00"), "summary %s", s);
    ea_summary(&y, s); CHECK(!strcmp(s, "below $580.50"), "summary %s", s);
    ea_summary(&z, s); CHECK(!strcmp(s, "moves 2.50% in a day"), "summary %s", s);
    ea_fmt(5, s); CHECK(!strcmp(s, "0.05"), "five cents is 0.05: %s", s);
    if (bad) { printf("FAIL: %d alert checks\n", bad); return 1; }
    printf("PASS: alerts fire at or past their price, or on a day's move that big either way, once each and only on live prices; "
           "same ticker and kind re-arms, eight at most, OFF clears one ticker; targets read exactly; the real app's summaries\n");
    return 0;
}
'''
def run(hdr):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "epiphany_alerts.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return 2, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=60)
        return r.returncode, r.stdout + r.stderr
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
rc, out = run(HDR)
print(out, end="")
if rc: sys.exit(1)
for name, a, b in [("fires only past the target", "if (e->kind == EA_ABOVE) return price >= e->target;", "if (e->kind == EA_ABOVE) return price > e->target;"),
                   ("fires on sample prices", "if (!live) return -1;", "if (0) return -1;")]:
    if a not in HDR or run(HDR.replace(a, b, 1))[0] == 0: sys.exit("FAIL: the copy that %s passed (or no longer applies)" % name)
print("PASS: and the copies that fire only past the target or on sample prices fail")
