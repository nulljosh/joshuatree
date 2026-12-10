#!/usr/bin/env python3
"""18.9.0: Keyrate's punctuation and numbers (user/keyrate_punct.h) against the real app's decorate (nulljosh/keyrate
apple/Keyrate/Session.swift: a number under 0.04, a capital under 0.16, then 's under 0.04, a hyphened second word under
0.07, and . , ? ! under 0.17, 0.27, 0.30 and 0.32), on the host with clang, ASan and UBSan, over the thousand words the
app ships (user/keyrate_words.h):
1. off, every pick is the very word the timed run drew before 18.9.0, from the same single LCG step, so plain runs and
   their seeds are unchanged;
2. on, over 200,000 picks, each kind turns up at the real app's odds, within half a point;
3. every pick is printable, has no space, fits KR_PICK_MAX, and a number is 0 to 999 with no leading zero.
Copies that decorate with it off, draw twice for a plain word, swap the full stop and comma odds or make numbers common
fail. Needs only clang.
Usage: tools/checks/keyrate-punct-check.py   (from anywhere)"""
import os, shutil, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
USER = os.path.join(ROOT, "user")
HDR = open(os.path.join(USER, "keyrate_punct.h")).read()
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "keyrate_words.h"
#include "keyrate_punct.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
enum { NUM, CAP, POSS, HYPH, STOP, COMMA, ASK, BANG, PLAIN, KINDS };
static const char *NAME[KINDS] = { "number", "capital", "'s", "hyphen", "full stop", "comma", "question", "exclamation", "plain" };
/* The real app's odds in percent, of all picks: capitals are (0.16 - 0.04) of them, the endings of the 96% that are words. */
static const double WANT[KINDS] = { 4.0, 12.0, 0.96 * 4.0, 0.96 * 3.0, 0.96 * 10.0, 0.96 * 10.0, 0.96 * 3.0, 0.96 * 2.0, 0.96 * 68.0 };
int main(void) {
    char w[KR_PICK_MAX + 1];
    unsigned a = 99u, b = 99u; int same = 1;
    for (int i = 0; i < 20000; i++) {   /* off: the timed run's old draw, word for word */
        a = a * 1103515245u + 12345u;
        const char *old = KR_WORDS[((a >> 16) & 0x7fff) % KR_WORD_N];
        kr_pick(KR_WORDS, KR_WORD_N, &b, 0, w);
        same &= !strcmp(old, w) && a == b;
    }
    CHECK(same, "off, every pick is the word the old timed run drew, from one LCG step");
    long n[KINDS] = { 0 }; int fine = 1; const long N = 200000; unsigned r = 4242u;
    for (long i = 0; i < N; i++) {
        int k = kr_pick(KR_WORDS, KR_WORD_N, &r, 1, w), digits = 1;
        fine &= k > 0 && k <= KR_PICK_MAX && (int)strlen(w) == k;
        for (int c = 0; c < k; c++) { fine &= w[c] > ' ' && w[c] <= '~'; digits &= w[c] >= '0' && w[c] <= '9'; }
        if (digits) { fine &= k == 1 || w[0] != '0'; n[NUM]++; continue; }
        if (w[0] >= 'A' && w[0] <= 'Z') n[CAP]++;
        char e = w[k - 1];
        if (k > 2 && w[k - 2] == '\'' && e == 's') n[POSS]++;
        else if (strchr(w, '-')) n[HYPH]++;
        else if (e == '.') n[STOP]++; else if (e == ',') n[COMMA]++; else if (e == '?') n[ASK]++; else if (e == '!') n[BANG]++;
        else n[PLAIN]++;
    }
    CHECK(fine, "every pick printable, no space, at most %d long, numbers without a leading zero", KR_PICK_MAX);
    for (int k = 0; k < KINDS; k++) {
        double got = 100.0 * (double)n[k] / (double)N;
        printf("%-12s %5.2f%%  (the real app %5.2f%%)\n", NAME[k], got, WANT[k]);
        CHECK(got > WANT[k] - 0.5 && got < WANT[k] + 0.5, "%s at %.2f%%, the real app's %.2f%%", NAME[k], got, WANT[k]);
    }
    if (bad) { printf("FAIL: %d punctuation checks\n", bad); return 1; }
    printf("PASS: off, the old words from the old draw; on, numbers, capitals, 's, hyphens, . , ? and ! at the real app's odds\n");
    return 0;
}
'''
def run(hdr):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "keyrate_punct.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        shutil.copy(os.path.join(USER, "keyrate_words.h"), t)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return 2, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=120)
        return r.returncode, r.stdout + r.stderr
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
rc, out = run(HDR)
print(out.strip())
if rc: sys.exit(1)
MUTANTS = {
    "decorates with it off": ("if (punct) {", "if (1) {"),
    "two draws for a plain word": ("int k = kr_put(out, 0, list[kr_draw(rng, (unsigned)n)]);", "kr_draw(rng, 2); int k = kr_put(out, 0, list[kr_draw(rng, (unsigned)n)]);"),
    "comma odds raised": ("else if (e < 170) out[k++] = '.';\n            else if (e < 270) out[k++] = ',';",
                                         "else if (e < 170) out[k++] = ',';\n            else if (e < 200) out[k++] = '.';\n            else if (e < 270) out[k++] = ',';"),
    "numbers common": ("if (r < 40) {", "if (r < 140) {"),
}
for name, (a, b) in MUTANTS.items():
    assert HDR.count(a) == 1, f"mutant anchor gone: {name}"
    mrc, _ = run(HDR.replace(a, b))
    if mrc == 0: print(f"FAIL: the mutant '{name}' passed"); sys.exit(1)
    print(f"ok: mutant '{name}' fails")
print("PASS: keyrate-punct-check")
