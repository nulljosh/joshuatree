#!/usr/bin/env python3
"""18.5.0: Keyrate's lessons (user/keyrate_lesson.h) against the real app's own test (nulljosh/keyrate tests/score.test.mjs
at 2343c2c, "lessonPool: letters stay inside the stage, and the home row makes up groups"), on the host with clang, ASan
and UBSan, over the same thousand words the app ships (user/keyrate_words.h):
1. every stage's words stay inside its letters (home row, then top, then bottom) and hold one from the newest row;
2. the home row has too few real words (under 40), so it makes up groups of 2 to 5 letters, the first from the newest row;
3. f is the left index finger and space the thumb, and every key's finger is score.js's FINGER;
4. 95% accuracy moves you up a row, 94% does not, and the bottom row is the last.
A JavaScript reference written from score.js picks the same real words for each stage, word for word, and names the same
finger for every key, when node is installed. Copies that drop the newest-row rule, let a group start on any row, or
pass at 90% fail. Needs only clang.
Usage: tools/checks/keyrate-lesson-check.py   (from anywhere)"""
import os, re, shutil, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
USER = os.path.join(ROOT, "user")
HDR = open(os.path.join(USER, "keyrate_lesson.h")).read()
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "keyrate_words.h"
#include "keyrate_lesson.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static unsigned short pool[KR_WORD_N];
int main(int argc, char **argv) {
    (void)argv;
    for (int s = 0; s < KR_LESSONS; s++) {
        const char *all = KR_LESSON_SETS[s], *fresh = kr_lesson_fresh(s);
        int n = kr_lesson_words(KR_WORDS, KR_WORD_N, s, pool), inside = 1, holds = 1;
        for (int i = 0; i < n; i++) {
            const char *w = KR_WORDS[pool[i]]; int h = 0;
            for (const char *c = w; *c; c++) { inside &= strchr(all, *c) != 0; h |= strchr(fresh, *c) != 0; }
            holds &= h;
        }
        CHECK(inside && holds, "stage %d: %d real words, inside the letters %d, each holds a new one %d", s, n, inside, holds);
        if (argc > 1) { printf("WORDS%d", s); for (int i = 0; i < n; i++) printf(" %s", KR_WORDS[pool[i]]); printf("\n"); }
        printf("stage %d (%s): %d real words%s\n", s, KR_LESSON_NAMES[s], n, n >= KR_LESSON_MIN ? "" : ", so made-up groups");
        unsigned r = 12345u; int ok = 1, lens[6] = { 0 }, old = 0; char g[6];
        for (int i = 0; i < 4000; i++) {
            int len = kr_lesson_group(s, &r, g);
            ok &= len >= 2 && len <= 5 && (int)strlen(g) == len && strchr(fresh, g[0]) != 0;
            for (int c = 0; c < len; c++) { ok &= strchr(all, g[c]) != 0; old += s && !strchr(fresh, g[c]); }
            lens[len < 6 ? len : 0]++;
        }
        CHECK(ok && lens[2] && lens[3] && lens[4] && lens[5], "stage %d groups: 2 to 5 letters of the stage, the first new (%d)", s, ok);
        CHECK(!s || old > 0, "stage %d groups mix in the rows already learned", s);
    }
    CHECK(kr_lesson_words(KR_WORDS, KR_WORD_N, 0, pool) < KR_LESSON_MIN, "the home row makes up groups, as the real app's test says");
    CHECK(!strcmp(kr_finger('f'), "left index") && !strcmp(kr_finger(' '), "thumb"), "f is the left index finger, space the thumb");
    if (argc > 1) { printf("FINGER"); for (const char *k = " abcdefghijklmnopqrstuvwxyz"; *k; k++) printf(" %c=%s", *k == ' ' ? '_' : *k, kr_finger(*k)); printf("\n"); }
    CHECK(kr_lesson_after(0, 95) == 1 && kr_lesson_after(0, 94) == 0 && kr_lesson_after(1, 100) == 2 && kr_lesson_after(2, 100) == 2,
          "95%% moves up a row, 94%% does not, the bottom row is the last");
    if (bad) { printf("FAIL: %d lesson checks\n", bad); return 1; }
    printf("PASS: each lesson's words stay inside its rows and hold a new letter, the home row makes up groups led by a "
           "new letter, f is the left index and space the thumb, 95%% moves you up a row: the real app's test\n");
    return 0;
}
'''
JS = r'''
import { WORDS } from './words.mjs'
const FINGER = Object.fromEntries(Object.entries({ 'left pinky': 'qaz', 'left ring': 'wsx', 'left middle': 'edc', 'left index': 'rfvtgb', 'right index': 'yhnujm', 'right middle': 'ik', 'right ring': 'ol', 'right pinky': 'p', thumb: ' ' }).flatMap(([f, ks]) => [...ks].map(k => [k, f])))
const LESSON_SETS = ['asdfghjkl', 'asdfghjklqwertyuiop', 'asdfghjklqwertyuiopzxcvbnm']
for (const stage of [0, 1, 2]) {
  const all = LESSON_SETS[stage], old = LESSON_SETS[stage - 1] ?? '', fresh = [...all].filter(c => !old.includes(c))
  const real = WORDS.filter(w => [...w].every(c => all.includes(c)) && [...w].some(c => fresh.includes(c)))
  console.log('WORDS' + stage + real.map(w => ' ' + w).join(''))
}
console.log('FINGER' + [...' abcdefghijklmnopqrstuvwxyz'].map(k => ` ${k === ' ' ? '_' : k}=${FINGER[k] ?? ''}`).join(''))
'''
def run(hdr, dump=False):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "keyrate_lesson.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        shutil.copy(os.path.join(USER, "keyrate_words.h"), t)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return 2, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")] + (["dump"] if dump else []), capture_output=True, text=True, timeout=60)
        return r.returncode, r.stdout + r.stderr
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
rc, out = run(HDR, dump=True)
print("\n".join(l for l in out.splitlines() if not l.startswith(("WORDS", "FINGER"))))
if rc: sys.exit(1)
if shutil.which("node"):
    src = open(os.path.join(USER, "keyrate_words.h")).read()
    words = re.findall(r'"([^"]*)"', src.split("KR_WORDS[KR_WORD_N] = {", 1)[1].split("};", 1)[0])
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "words.mjs"), "w").write("export const WORDS = %s\n" % repr(words).replace("'", '"'))
        open(os.path.join(t, "l.mjs"), "w").write(JS)
        js = subprocess.run(["node", os.path.join(t, "l.mjs")], capture_output=True, text=True, timeout=60).stdout.strip().splitlines()
    c = [l for l in out.splitlines() if l.startswith(("WORDS", "FINGER"))]
    if len(words) != 1000 or js != c:
        diff = next((f"C {a[:80]!r} / JS {b[:80]!r}" for a, b in zip(c, js) if a != b), f"{len(c)} lines against {len(js)}")
        sys.exit("FAIL: the C lessons are not score.js's, word for word and finger for finger (%d words read): %s" % (len(words), diff))
    print("PASS: and each stage's real words and every key's finger are score.js's, word for word")
else:
    print("NOTE: no node, so the word-for-word comparison with score.js did not run")
for name, a, b in [("drops the newest-row rule", "holds |= kr_lesson_has(fresh, *c);", "holds = 1;"),
                   ("lets a group start on any row", "int new_row = i == 0 || kr_lesson_rand(r) % 2;", "int new_row = kr_lesson_rand(r) % 2;"),
                   ("passes at 90%", "#define KR_LESSON_PASS 95", "#define KR_LESSON_PASS 90")]:
    if a not in HDR or run(HDR.replace(a, b, 1))[0] == 0: sys.exit("FAIL: the copy that %s passed (or no longer applies)" % name)
print("PASS: and the copies that drop the newest-row rule, start a group on any row or pass at 90% fail")
