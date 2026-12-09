#!/usr/bin/env python3
"""16.6.0: user/keyrate_words.h holds the real Keyrate's word list and quotes, whole.

Builds a host harness around the header (ASan, UBSan) and checks: a thousand words, all lower-case
a to z and no two the same; every quote printable ASCII and short enough for keyrate.c's 256-byte
target; and the header says which upstream commit tools/gen/gen_keyrate_words.py took it from.
A hand edit that drops or doubles a word, or a quote that would be cut off, fails it.
"""
import os, re, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
hdr = open(os.path.join(ROOT, "user", "keyrate_words.h")).read()
if not re.search(r"web/words\.js at [0-9a-f]{8}", hdr): sys.exit("FAIL: user/keyrate_words.h does not name the upstream commit it came from")
HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "keyrate_words.h"
int main(void) {
    int bad = 0;
    if (KR_WORD_N != 1000) { bad++; printf("FAIL: %d words, want the real list's 1000\n", KR_WORD_N); }
    for (int i = 0; i < KR_WORD_N; i++) {
        const char *w = KR_WORDS[i];
        if (!*w) { bad++; printf("FAIL: word %d is empty\n", i); }
        for (const char *c = w; *c; c++) if (*c < 'a' || *c > 'z') { bad++; printf("FAIL: word %d (%s) is not lower-case a to z\n", i, w); break; }
        for (int j = 0; j < i; j++) if (!strcmp(w, KR_WORDS[j])) { bad++; printf("FAIL: %s is listed twice\n", w); }
    }
    if (KR_QUOTE_N < 50) { bad++; printf("FAIL: only %d quotes\n", KR_QUOTE_N); }
    for (int i = 0; i < KR_QUOTE_N; i++) {
        const char *q = KR_QUOTES[i]; size_t n = strlen(q);
        if (n < 8 || n > 255) { bad++; printf("FAIL: quote %d is %zu characters; keyrate.c's target holds 255\n", i, n); }
        for (const char *c = q; *c; c++) if (*c < 32 || *c > 126) { bad++; printf("FAIL: quote %d has a byte the face cannot draw\n", i); break; }
    }
    if (bad) { printf("FAIL: %d Keyrate word-list checks failed\n", bad); return 1; }
    printf("PASS: user/keyrate_words.h is the real Keyrate's %d words, each once, and %d quotes that fit\n", KR_WORD_N, KR_QUOTE_N);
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
