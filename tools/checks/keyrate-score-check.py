#!/usr/bin/env python3
"""16.4.0: Keyrate scores exactly as the real app does.

The real Keyrate (nulljosh/keyrate) makes every port pass its tests/vectors.json,
so a score means the same thing everywhere. tools/checks/keyrate-vectors.json is
that file, copied at upstream 3d6f5246 (2026-12-09). This builds a host harness
around user/keyrate_score.h under the address and undefined-behaviour sanitizers
and runs all of them: wpm, raw, accuracy, right and wrong characters and right
words. It also checks the five-worst-keys order (topMisses: most first, ties in
key order, space before a) and missedKey's three cases. When upstream changes
its vectors, copy the new file here and this says what moved.
"""
import json, os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
vectors = json.load(open(os.path.join(ROOT, "tools", "checks", "keyrate-vectors.json")))

def cstr(s): return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'
rows = []
for n, v in enumerate(vectors):
    typed, target = v["typed"], v["target"]
    ms = max(int(v["seconds"] * 1000 + 1e-9), 0)   # score.js floors the run at 0.001 s; kr_stats does the same with 1 ms
    words = ", ".join("{%s, %s}" % (cstr(w), cstr(target[i] if i < len(target) else "")) for i, w in enumerate(typed)) or "{0, 0}"
    e = v["expect"]
    rows.append("    { %d, %u, {%s}, {%d, %d, %d, %d, %d, %d} }," % (len(typed), ms, words, e["wpm"], e["raw"], e["accuracy"], e["correct"], e["wrong"], e["correctWords"]))
most = max(len(v["typed"]) for v in vectors) or 1
harness = r'''
#include <stdio.h>
#include <string.h>
#include "keyrate_score.h"
struct vec { int n; unsigned ms; struct { const char *w, *t; } words[%d]; unsigned expect[6]; };
static const struct vec V[] = {
%s
};
int main(void) {
    int bad = 0, total = (int)(sizeof V / sizeof V[0]);
    for (int i = 0; i < total; i++) {
        struct kr_tally s = {0, 0, 0}; struct kr_stats o;
        for (int k = 0; k < V[i].n; k++)
            kr_word(&s, V[i].words[k].w, (int)strlen(V[i].words[k].w), V[i].words[k].t, (int)strlen(V[i].words[k].t), k < V[i].n - 1);
        kr_stats(&s, V[i].ms, &o);
        unsigned got[6] = {o.wpm, o.raw, o.accuracy, o.correct, o.wrong, o.words};
        if (memcmp(got, V[i].expect, sizeof got)) {
            bad++;
            printf("FAIL: vector %%d: got wpm %%u raw %%u acc %%u correct %%u wrong %%u words %%u, want %%u %%u %%u %%u %%u %%u\n", i,
                   got[0], got[1], got[2], got[3], got[4], got[5], V[i].expect[0], V[i].expect[1], V[i].expect[2], V[i].expect[3], V[i].expect[4], V[i].expect[5]);
        }
    }
    /* topMisses: e 4, space 2, a 2, z 1, q 1, k 1 -> e, space, a, k, q (ties in key order, space first) */
    unsigned m[27] = {0}; int top[5];
    m[kr_slot('e')] = 4; m[kr_slot(' ')] = 2; m[kr_slot('a')] = 2; m[kr_slot('z')] = 1; m[kr_slot('q')] = 1; m[kr_slot('k')] = 1;
    int tn = kr_top(m, top);
    char order[6] = {0}; for (int i = 0; i < tn; i++) order[i] = kr_key(top[i]);
    if (tn != 5 || strcmp(order, "e akq")) { bad++; printf("FAIL: topMisses order is \"%%s\", want \"e akq\"\n", order); }
    unsigned none[27] = {0};
    if (kr_top(none, top) != 0) { bad++; printf("FAIL: no misses must give no keys\n"); }
    /* missedKey: a wrong letter wants the target's, an extra letter wants the space, an early space wants the next letter */
    if (kr_missed("cxt", 3, "Cat", 3, 1) != 'a' || kr_missed("cat", 3, "cat", 3, 1) != 0 || kr_missed("cats", 4, "cat", 3, 3) != ' '
        || kr_missed("ca", 2, "Cat", 3, 2) != 't' || kr_missed("cat", 3, "cat", 3, 3) != 0 || kr_missed("cxt", 3, "Cat", 3, 0) != 'c') {
        bad++; printf("FAIL: missedKey's cases\n");
    }
    if (bad) { printf("FAIL: %%d Keyrate scoring checks failed\n", bad); return 1; }
    printf("PASS: user/keyrate_score.h scores all %%d of the real Keyrate's vectors exactly, and orders the worst keys its way\n", total);
    return 0;
}
''' % (most, "\n".join(rows))
with tempfile.TemporaryDirectory() as tmp:
    src, exe = os.path.join(tmp, "t.c"), os.path.join(tmp, "t")
    open(src, "w").write(harness)
    cc = subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined",
                         "-I", os.path.join(ROOT, "user"), src, "-o", exe], capture_output=True, text=True)
    if cc.returncode: sys.exit("FAIL: the harness did not build\n" + cc.stderr[-2000:])
    r = subprocess.run([exe], capture_output=True, text=True, timeout=120)
    print(r.stdout + r.stderr, end="")
    sys.exit(r.returncode)
