#!/usr/bin/env python3
"""18.11.0: Keyrate's custom text (user/keyrate_custom.h), the real app's custom mode (nulljosh/keyrate web/app: tidy =
t => t.replace(/\\s+/g, ' ').trim()), pasted from the clipboard into the 256-byte target, on the host with clang, ASan
and UBSan:
1. whitespace of every kind collapses to one space and the ends are trimmed, as tidy() does, over a hundred texts
   compared with a Python copy of tidy() wherever they fit;
2. anything but printable ASCII is dropped: controls, NUL, accents, emoji;
3. a long text is cut at its last whole word inside 255 characters, and one long word is cut hard;
4. nothing typeable gives 0.
Copies that keep a double space, keep UTF-8 bytes, or cut mid-word fail. Needs only clang.
Usage: tools/checks/keyrate-custom-check.py   (from anywhere)"""
import os, random, re, shutil, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HDR = open(os.path.join(ROOT, "user", "keyrate_custom.h")).read()
HARNESS = r'''
#include <stdio.h>
#include "keyrate_custom.h"
int main(void) {   /* stdin: texts as hex lines; stdout: each tidied, as hex */
    static char line[8192], in[4096], out[KR_CUSTOM_MAX + 1];
    while (fgets(line, sizeof line, stdin)) {
        int n = 0; for (char *p = line; p[0] && p[1] && p[0] != '\n'; p += 2) { unsigned v; sscanf(p, "%2x", &v); in[n++] = (char)v; }
        int k = kr_tidy(in, n, out, (int)sizeof out);
        if (out[k] != 0) { printf("UNTERMINATED\n"); continue; }
        for (int i = 0; i < k; i++) printf("%02x", (unsigned char)out[i]);
        printf("\n");
    }
    return 0;
}
'''
def tidy(t):   # the real app's, then this port's own rules on top
    t = re.sub(r"[ \t\n\r\f\v]+", " ", t)
    t = "".join(c for c in t if " " <= c <= "~")
    return re.sub(" +", " ", t).strip()
def run(hdr, texts):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "keyrate_custom.h"), "w").write(hdr); open(os.path.join(t, "h.c"), "w").write(HARNESS)
        b = subprocess.run(["clang", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-g", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h")], capture_output=True, text=True)
        if b.returncode: return None, "build: " + b.stderr[-800:]
        r = subprocess.run([os.path.join(t, "h")], input="".join(x.hex() + "\n" for x in texts), capture_output=True, text=True, timeout=60)
        if r.returncode: return None, r.stderr[-800:]
        return [bytes.fromhex(l).decode("latin-1") if l != "UNTERMINATED" else None for l in r.stdout.splitlines()], ""
def judge(hdr, quiet=False):
    bad = []
    def check(label, ok):
        if not ok: bad.append(label)
        elif not quiet: print("ok: " + label)
    rnd = random.Random(7)
    words = ["the", "quick", "brown", "fox", "jumps", "over", "lazy", "dog's", "back,", "again!", "Why?", "1999", "e.g."]
    gaps = [" ", "  ", "\t", "\n", "\r\n", " \n\t ", "\f", "\v"]
    fits = []
    for _ in range(100):
        s = rnd.choice(["", " ", "\n"]) + "".join(rnd.choice(words) + rnd.choice(gaps) for _ in range(rnd.randint(1, 20))) + rnd.choice(["", "  ", "\n"])
        fits.append(s.encode())
    cases = {
        "spaces": b"  Hello,\t\tworld \n\n  again  ",
        "utf8": "café naïve \U0001F600 done".encode(),
        "controls": b"a\x00b\x07c \x1bd\x7fe",
        "only junk": b" \t\n\x01\x02 \xc3\xa9 ",
        "long": (" ".join(["alpha", "beta", "gamma", "delta", "epsilon"] * 20)).encode(),
        "one word": b"x" * 400,
        "exact": (b"abcd " * 51)[:255],
    }
    out, err = run(hdr, fits + list(cases.values()))
    if out is None: return [err]
    got = dict(zip(cases, out[len(fits):]))
    check("a hundred pastes come out as the real app's tidy() makes them", all(o == tidy(t.decode()) for o, t in zip(out, fits)))
    check("whitespace runs become one space, the ends trimmed", got["spaces"] == "Hello, world again")
    check("accents and emoji dropped, not passed on as bytes", got["utf8"] == "caf nave done")
    check("controls, NUL and DEL dropped", got["controls"] == "abc de")
    check("nothing typeable gives an empty text", got["only junk"] == "")
    L = got["long"]
    check(f"a long text cut at a whole word inside 255 ({len(L)})", L is not None and 240 <= len(L) <= 255 and not L.endswith(" ")
          and L.split(" ")[-1] in ("alpha", "beta", "gamma", "delta", "epsilon") and (" ".join(["alpha", "beta", "gamma", "delta", "epsilon"] * 20)).startswith(L + " "))
    check("one long word cut hard at 255", got["one word"] == "x" * 255)
    check("255 characters that end on a word kept whole", got["exact"] == (b"abcd " * 51)[:255].decode().strip())
    return bad
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
bad = judge(HDR)
for b in bad: print("FAIL: " + b)
if bad: sys.exit(1)
MUTANTS = {
    "keeps a double space": ("if (kr_space(c)) { gap = k > 0; continue; }", "if (kr_space(c)) { if (k > 0) out[k++] = ' '; continue; }"),
    "keeps UTF-8 bytes": ("if (c < 33 || c > 126) continue;", "if (c < 33) continue;"),
    "cuts mid-word": ("if (s > 0) k = s - 1;", "(void)s;"),
}
for name, (a, b) in MUTANTS.items():
    assert HDR.count(a) == 1, f"mutant anchor gone: {name}"
    if not judge(HDR.replace(a, b), quiet=True): print(f"FAIL: the mutant '{name}' passed"); sys.exit(1)
    print(f"ok: mutant '{name}' fails")
print("PASS: pasted text tidied as the real app does, printable ASCII only, cut at a whole word to fit, empty when nothing is typeable")
