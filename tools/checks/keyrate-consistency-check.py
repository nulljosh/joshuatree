#!/usr/bin/env python3
"""30.29.0: Keyrate's consistency score is the real app's, to the point.

The real Keyrate (nulljosh/keyrate, web/score.js consistency) scores how even the keys per second were:
round(100 * (1 - tanh(cv + cv^3/3 + cv^5/5))), cv being the spread over the mean, 100 for under two seconds and 0 for
a run with no keys. user/keyrate_score.h does it with no floats, from a table of cv squared. This builds a host harness
around that header under the sanitizers and compares 20,000 runs with the formula: even ones, ragged ones, long ones,
ones at the caller's limits (60 keys a second, 600 seconds). It also holds user/keyrate.c to counting keys by the
second and showing the score. No QEMU."""
import math, os, random, re, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
def real(per):   # score.js, line for line; Math.round rounds halves up
    if len(per) < 2: return 100
    mean = sum(per) / len(per)
    if not mean: return 0
    cv = math.sqrt(sum((b - mean) ** 2 for b in per) / len(per)) / mean
    return math.floor(100 * (1 - math.tanh(cv + cv ** 3 / 3 + cv ** 5 / 5)) + 0.5)
rnd = random.Random(30280); runs = [[], [7], [0, 0, 0], [5, 5, 5, 5], [0, 9], [60] * 600, [60] + [0] * 599, [1] + [0] * 29, [4, 5, 6, 5, 4, 6, 5]]
for _ in range(20000):
    n = rnd.choice((2, 3, 5, 15, 30, 60, 120, rnd.randint(2, 600))); base = rnd.randint(0, 12); spread = rnd.choice((0, 1, 2, 4, 8, 20, 60))
    runs.append([max(0, min(60, base + rnd.randint(-spread, spread))) for _ in range(n)])
harness = r'''
#include <stdio.h>
#include "keyrate_score.h"
int main(void) {
    static unsigned char per[600]; int n, c;
    while (scanf("%d", &n) == 1) {
        for (int i = 0; i < n; i++) { if (scanf("%d", &c) != 1) return 2; per[i] = (unsigned char)c; }
        printf("%u\n", kr_consistency(per, n));
    }
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src = os.path.join(tmp, "h.c"); exe = os.path.join(tmp, "h"); open(src, "w").write(harness)
    cc = subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                         "-I", os.path.join(ROOT, "user"), src, "-o", exe], capture_output=True, text=True)
    if cc.returncode: print("FAIL: the harness did not build:\n" + cc.stderr[-1500:]); sys.exit(1)
    run = subprocess.run([exe], input="".join("%d %s\n" % (len(r), " ".join(map(str, r))) for r in runs), capture_output=True, text=True)
    if run.returncode: print("FAIL: the harness stopped:\n" + run.stderr[-1500:]); sys.exit(1)
got = [int(x) for x in run.stdout.split()]; want = [real(r) for r in runs]
bad = [(r[:12], w, g) for r, w, g in zip(runs, want, got) if w != g]
fails = []
if len(got) != len(runs): fails.append("%d answers for %d runs" % (len(got), len(runs)))
if bad: fails.append("%d of %d runs score differently from the real app, the first %r: real %d, here %d" % (len(bad), len(runs), bad[0][0], bad[0][1], bad[0][2]))
if len(set(want)) < 90: fails.append("the runs tried only %d of the 101 scores" % len(set(want)))
app = open(os.path.join(ROOT, "user", "keyrate.c")).read()
for needle, what in (("persec[s]++", "counts keys by the second"), ("kr_consistency(persec", "scores the run's seconds"),
                     ('" cons "', "says the score on the serial line"), ('"% consistency"', "shows the score on the result")):
    if needle not in app: fails.append("user/keyrate.c no longer " + what)
if not re.search(r"for \(int i = 0; i < SEC_MAX; i\+\+\) persec\[i\] = 0;", app): fails.append("user/keyrate.c does not clear the seconds when a run starts")
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: %d runs score as the real Keyrate's consistency does, over %d of the 101 scores, and the app counts keys by the second" % (len(runs), len(set(want))))
