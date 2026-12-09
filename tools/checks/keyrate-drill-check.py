#!/usr/bin/env python3
"""18.3.0: Keyrate's drill (user/keyrate_drill.h) against the real app's own tests (nulljosh/keyrate tests/drill.test.mjs
at dd63a27a), on the host with clang, ASan and UBSan, over the same thousand words the app ships (user/keyrate_words.h):
1. drill keeps words with a weak key, the highest share of weak letters first, and cuts to max(60, half of them);
2. it falls back to every word when no weak key is a letter, or too few words hold one;
3. misses fade by a tenth each run and add up ({e: 10} then {e: 1, t: 2} is {e: 10, t: 2});
4. weak keys rank by miss rate, letters only ({e: 6, q: 2, space: 9} over {e: 300, q: 3} is q, e);
5. seen counts the letters of the words typed ("ab a zz", two words, is a 2, b 1).
A JavaScript reference written from score.js ranks the same pool for q, z and x, word for word, when node is installed.
Copies that drop the fade, or rank by count instead of share, fail. Needs only clang.
Usage: tools/checks/keyrate-drill-check.py   (from anywhere)"""
import os, re, shutil, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
USER = os.path.join(ROOT, "user")
HDR = open(os.path.join(USER, "keyrate_drill.h")).read()
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "keyrate_words.h"
#include "keyrate_drill.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static unsigned short pool[KR_WORD_N]; static unsigned char sn[KR_WORD_N], sd[KR_WORD_N];
static int slot(char c) { return c == ' ' ? 0 : c - 'a' + 1; }
static int hits(const char *w, const char *set) { int n = 0; for (; *w; w++) n += strchr(set, *w) != 0; return n; }
int main(int argc, char **argv) {
    (void)argv;
    int weak[3] = { slot('q'), slot('z'), slot('x') };
    int n = kr_drill_pool(KR_WORDS, KR_WORD_N, weak, 3, pool, sn, sd, 5);
    int all = 1, sorted = 1, found = 0;
    for (int w = 0; w < KR_WORD_N; w++) found += hits(KR_WORDS[w], "qzx") > 0;
    for (int i = 0; i < n; i++) {
        const char *w = KR_WORDS[pool[i]]; all &= hits(w, "qzx") > 0;
        if (i) { const char *p = KR_WORDS[pool[i - 1]]; sorted &= hits(p, "qzx") * (int)strlen(w) >= hits(w, "qzx") * (int)strlen(p); }
    }
    CHECK(n >= 5 && all && sorted, "drill for q z x: %d words, all hold one %d, by share %d", n, all, sorted);
    CHECK(n == ((found + 1) / 2 > 5 ? (found + 1) / 2 : 5), "drill keeps max(min, half of %d), not %d", found, n);
    if (argc > 1) { for (int i = 0; i < n; i++) printf("%s%s", i ? " " : "POOL ", KR_WORDS[pool[i]]); printf("\n"); }
    n = kr_drill_pool(KR_WORDS, KR_WORD_N, weak, 0, pool, sn, sd, 60);
    int same = n == KR_WORD_N; for (int i = 0; i < n && same; i++) same = pool[i] == i;
    CHECK(same, "no weak keys: the drill is every word, in order");
    int marks[2] = { slot(' '), -1 };
    n = kr_drill_pool(KR_WORDS, KR_WORD_N, marks, 2, pool, sn, sd, 60);
    CHECK(n == KR_WORD_N && pool[0] == 0 && pool[999] == 999, "space and marks are not drillable: every word");
    static const char *const few[2] = { "cat", "dog" }; int q = slot('q');
    n = kr_drill_pool(few, 2, &q, 1, pool, sn, sd, 60);
    CHECK(n == 2 && pool[0] == 0 && pool[1] == 1, "too few weak words: every word");
    unsigned m10[27] = { 0 }, run[27] = { 0 };
    m10[slot('e')] = 100; run[slot('e')] = 1; run[slot('t')] = 2; kr_merge(m10, run);
    CHECK(m10[slot('e')] == 100 && m10[slot('t')] == 20, "misses fade by a tenth and add up: e %u t %u (tenths)", m10[slot('e')], m10[slot('t')]);
    unsigned none[27] = { 0 }, one[27] = { 0 }; one[slot('a')] = 1; kr_merge(none, one);
    CHECK(none[slot('a')] == 10, "nothing saved plus a run is the run");
    unsigned mm[27] = { 0 }, ss[27] = { 0 }; int out[5];
    mm[slot('e')] = 60; mm[slot('q')] = 20; mm[slot(' ')] = 90; ss[slot('e')] = 3000; ss[slot('q')] = 30;
    int k = kr_weak(mm, ss, out);
    CHECK(k == 2 && out[0] == slot('q') && out[1] == slot('e'), "weak keys by miss rate, letters only: %d keys", k);
    unsigned m7[27] = { 0 }, s7[27] = { 0 };
    for (int i = 1; i <= 7; i++) m7[i] = 10 * (unsigned)i;   /* a..g, g missed most */
    k = kr_weak(m7, s7, out);
    CHECK(k == 5 && out[0] == 7 && out[4] == 3, "the five weakest of seven, worst first: %d %d", out[0], out[4]);
    unsigned seen[27] = { 0 }; kr_seen("ab a zz", 4, seen);
    CHECK(seen[slot('a')] == 2 && seen[slot('b')] == 1 && seen[slot('z')] == 0, "seen counts the letters of the words typed");
    if (bad) { printf("FAIL: %d drill checks\n", bad); return 1; }
    printf("PASS: drill keeps the words with weak letters by share and falls back to every word, misses fade a tenth a run, "
           "weak keys rank by miss rate (letters only), seen counts the letters typed: the real app's tests\n");
    return 0;
}
'''
JS = r'''
import { WORDS } from './words.mjs'
function drillPool(words, weak, min = 60) {
  const set = new Set(weak.filter(k => /^[a-z]$/.test(k)))
  if (!set.size) return words
  const ranked = words.map(w => [w, [...w].reduce((n, c) => n + set.has(c), 0) / w.length]).filter(([, r]) => r > 0).sort((a, b) => b[1] - a[1])
  return ranked.length >= min ? ranked.slice(0, Math.max(min, Math.ceil(ranked.length / 2))).map(([w]) => w) : words
}
console.log('POOL ' + drillPool(WORDS, ['q', 'z', 'x'], 5).join(' '))
'''
def run(hdr, pool=False):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "keyrate_drill.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        shutil.copy(os.path.join(USER, "keyrate_words.h"), t)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return 2, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")] + (["pool"] if pool else []), capture_output=True, text=True, timeout=60)
        return r.returncode, r.stdout + r.stderr
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
rc, out = run(HDR, pool=True)
print("\n".join(l for l in out.splitlines() if not l.startswith("POOL ")))
if rc: sys.exit(1)
if shutil.which("node"):
    src = open(os.path.join(USER, "keyrate_words.h")).read()
    words = re.findall(r'"([^"]*)"', src.split("KR_WORDS[KR_WORD_N] = {", 1)[1].split("};", 1)[0])
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "words.mjs"), "w").write("export const WORDS = %s\n" % repr(words).replace("'", '"'))
        open(os.path.join(t, "d.mjs"), "w").write(JS)
        js = subprocess.run(["node", os.path.join(t, "d.mjs")], capture_output=True, text=True, timeout=60).stdout.strip()
    c = next((l for l in out.splitlines() if l.startswith("POOL ")), "")
    if len(words) != 1000 or js != c: sys.exit("FAIL: the C drill pool for q z x is not the real app's, word for word (%d words read)" % len(words))
    print("PASS: and the pool for q, z and x is score.js's, word for word")
else:
    print("NOTE: no node, so the word-for-word comparison with score.js did not run")
for name, a, b in [("drops the fade", "saved10[i] * 9 / 10 + run[i] * 10", "saved10[i] + run[i] * 10"),
                   ("ranks by count, not share", "(unsigned)share_n[at - 1] * len < hit * share_d[at - 1]", "share_n[at - 1] < hit")]:
    if a not in HDR or run(HDR.replace(a, b, 1))[0] == 0: sys.exit("FAIL: the copy that %s passed (or no longer applies)" % name)
print("PASS: and the copies that drop the fade or rank by count fail")
