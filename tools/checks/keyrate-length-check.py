#!/usr/bin/env python3
"""18.8.0: Keyrate's lengths (user/keyrate_len.h), the real app's plain runs (nulljosh/keyrate apple/Keyrate/Session.swift
`modes`: 15, 30 and 60 seconds, 25 and 50 words), on the host with clang, ASan and UBSan, over the thousand words the app
ships (user/keyrate_words.h):
1. the five lengths in the real app's order, 30 seconds the default, left and right stepping and wrapping;
2. a timed run's clock is its seconds at 100 Hz, a words run's five minutes;
3. a words run deals exactly 25 or 50 words in all, 25 at most a screen, every screen inside the 256-byte target, over
   a thousand seeds, plain and with punctuation (18.9.0), and still exactly 50 from a list of only 30-letter words
   (each cut to 13 letters, as user/keyrate_punct.h picks them);
4. each length keeps its own best, and the 200 list (18.10.0) its own apart from the 1,000;
5. the 200 list is the first 200 of the thousand, most common first, and a run on it draws only from them.
Copies that deal a 50-word run in one screen (and overrun the target), lose words between screens, or keep one best for
every length fail. Needs only clang.
Usage: tools/checks/keyrate-length-check.py   (from anywhere)"""
import os, shutil, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
USER = os.path.join(ROOT, "user")
HDR = open(os.path.join(USER, "keyrate_len.h")).read()
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "keyrate_words.h"
#include "keyrate_len.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static char target[256];
/* A whole words run the way keyrate.c deals it: screens until none are left. Returns the words dealt, or -1. */
static int run(const char *const *list, int n, unsigned seed, int punct, int words, int *screens) {
    int left = words, total = 0; unsigned r = seed; *screens = 0;
    while (left > 0) {
        int before = left, len = kr_len_fill(target, (int)sizeof target, list, n, &r, punct, &left), got = before - left, sp = 0;
        if (got <= 0 || got > KR_LEN_SCREEN || len >= (int)sizeof target || (int)strlen(target) != len) return -1;
        for (int i = 0; i < len; i++) sp += target[i] == ' ';
        if (sp != got - 1 || target[0] == ' ' || target[len - 1] == ' ') return -1;
        total += got; ++*screens;
    }
    return total;
}
int main(void) {
    static const int secs[KR_LENS] = { 15, 30, 60, 0, 0 }, words[KR_LENS] = { 0, 0, 0, 25, 50 };
    int order = 1;
    for (int i = 0; i < KR_LENS; i++) order &= KR_LEN[i].secs == secs[i] && KR_LEN[i].words == words[i];
    CHECK(order, "the lengths are the real app's 15, 30, 60 seconds, 25, 50 words, in that order");
    CHECK(KR_LEN_DEFAULT == 1 && !strcmp(KR_LEN[KR_LEN_DEFAULT].name, "30 seconds"), "30 seconds is the default");
    CHECK(kr_len_step(1, 1) == 2 && kr_len_step(4, 1) == 0 && kr_len_step(0, -1) == 4 && kr_len_step(1, -1) == 0, "left and right step and wrap");
    CHECK(kr_len_ticks(0) == 1500 && kr_len_ticks(1) == 3000 && kr_len_ticks(2) == 6000 && kr_len_ticks(3) == 30000 && kr_len_ticks(4) == 30000,
          "15, 30 and 60 seconds at 100 Hz; a words run five minutes");
    int ok = 1, most = 0, sc = 0;
    for (unsigned s = 1; s <= 1000; s++)
        for (int w = 25; w <= 50; w += 25)
            for (int pu = 0; pu < 2; pu++) { int t = run(KR_WORDS, KR_WORD_N, s * 2654435761u, pu, w, &sc); ok &= t == w; if (sc > most) most = sc; }
    CHECK(ok, "25 and 50 word runs deal exactly 25 and 50 words over a thousand seeds, plain and with punctuation");
    printf("the app's words: a 50-word run is at most %d screens\n", most);
    CHECK(most >= 2, "a 50-word run takes more than one screen");
    static const char *const longw[1] = { "abcdefghijklmnopqrstuvwxyzabcd" };
    int t = run(longw, 1, 7u, 1, 50, &sc);
    CHECK(t == 50 && sc >= 3, "30-letter words with punctuation: still exactly 50, %d screens (%d words)", sc, t);
    int left = 0; unsigned r = 1;
    CHECK(kr_len_fill(target, (int)sizeof target, KR_WORDS, KR_WORD_N, &r, 0, &left) == 0 && left == 0 && r == 1, "nothing left deals nothing");
    int best[2 * KR_LENS] = { 0 };
    kr_len_best(best, 0, 40); kr_len_best(best, 2, 55);
    CHECK(kr_len_best(best, 0, 30) == 40 && kr_len_best(best, 2, 60) == 60 && best[1] == 0, "each length keeps its own best");
    kr_len_best(best, kr_len_slot(0, 1), 90);
    CHECK(best[kr_len_slot(0, 0)] == 40 && best[kr_len_slot(0, 1)] == 90 && kr_len_slot(4, 1) < 2 * KR_LENS && kr_len_slot(4, 0) != kr_len_slot(4, 1),
          "the 200 list keeps its own best for each length");
    CHECK(kr_list_n(1, KR_WORD_N) == 200 && kr_list_n(0, KR_WORD_N) == KR_WORD_N && kr_list_n(1, 50) == 50, "the 200 list is the first 200 words");
    CHECK(!strcmp(KR_WORDS[0], "the") && !strcmp(KR_WORDS[1], "and"), "the list is most common first, so its first 200 are the 200 most common");
    int in200 = 1, seen = 0; r = 77u;
    for (int s = 0; s < 200; s++) {
        int lf = 50;
        while (lf > 0) {
            kr_len_fill(target, (int)sizeof target, KR_WORDS, kr_list_n(1, KR_WORD_N), &r, 0, &lf);
            for (char *w = strtok(target, " "); w; w = strtok(0, " ")) {
                int f = 0; for (int i = 0; i < 200 && !f; i++) f = !strcmp(KR_WORDS[i], w);
                in200 &= f; seen++;
            }
        }
    }
    CHECK(in200 && seen == 200 * 50, "200 runs of 50 words on the 200 list draw only from it (%d words)", seen);
    if (bad) { printf("FAIL: %d length checks\n", bad); return 1; }
    printf("PASS: the real app's five lengths, 30 seconds first, the clock per length, words runs dealt a screen at a time "
           "inside the target and exactly 25 or 50 words, a best per length, the 200 list apart\n");
    return 0;
}
'''
def run(hdr):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "keyrate_len.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        for h in ("keyrate_words.h", "keyrate_punct.h"): shutil.copy(os.path.join(USER, h), t)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return 2, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=60)
        return r.returncode, r.stdout + r.stderr
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
rc, out = run(HDR)
print(out.strip())
if rc: sys.exit(1)
# Mutants: each must fail, or the check above is not looking.
MUTANTS = {
    "a whole 50-word run in one screen": ("k < KR_LEN_SCREEN && k < *left && len + 1 + KR_PICK_MAX < cap", "k < *left && len + 1 + KR_PICK_MAX < cap"),
    "words lost between screens": ("*left -= k;", "*left -= k + (k == KR_LEN_SCREEN);"),
    "one best for every length": ("if (wpm > best[len]) best[len] = wpm; return best[len];", "if (wpm > best[0]) best[0] = wpm; return best[0];"),
    "the short list as the whole": ("return short_list && n > KR_LIST_SHORT ? KR_LIST_SHORT : n;", "return n;"),
    "one best for both lists": ("return len + (short_list ? KR_LENS : 0);", "return len;"),
    "60 seconds as 30": ("{ 60, 0, \"60 seconds\" }", "{ 30, 0, \"60 seconds\" }"),
    "no room check": ("&& len + 1 + KR_PICK_MAX < cap", ""),
}
for name, (a, b) in MUTANTS.items():
    assert HDR.count(a) == 1, f"mutant anchor gone: {name}"
    mrc, mout = run(HDR.replace(a, b))
    if mrc == 0: print(f"FAIL: the mutant '{name}' passed"); sys.exit(1)
    print(f"ok: mutant '{name}' fails")
print("PASS: keyrate-length-check")
