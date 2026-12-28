#!/usr/bin/env python3
"""30.62.0: Echo on the Pi (user/echo.c), and an app that listens (arch/arm64/listen.h, hearcut.h).

  1. hearcut.h on the Mac under ASan and UBSan: silence, a click and digital zero are no pieces; talk with pauses is cut in the pauses;
     talk without any is cut before the model's twelve seconds; the same pieces come off a short tape written over many times.
  2. Headless QEMU, the heartest kernel: JT/HEARD.PCM plays in as time goes, instead of a microphone, and JT/HEARING.STT is a tiny random
     model. Two sentences with a pause between them: the first is written down while it still records, and both are, letter for letter,
     what tools/llm/tiny_stt.py's second implementation says of the same two pieces. The mark in the menu bar comes and goes.
  3. Copy, delete, undo; a restart keeps it, and a search finds it. The red dot while recording turns the microphone off and keeps the words.
  4. No model on the card: no recording starts. A file that cannot be read is kept as ECHO.OLD.
That no card app can listen is in arm64-pledge-check.py. Real speech and the real model: .github/workflows/hearing.yml.
JT_ECHO_SHOTS=DIR keeps pictures. Usage: tools/checks/arm64-echo-check.py   (from anywhere)"""
import json, os, re, shutil, socket, struct, subprocess, sys, tempfile, time
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.abspath(os.path.join(here, "..", "..")); arch = os.path.join(root, "arch/arm64")
sys.path[:0] = [here, os.path.join(root, "tools/llm")]
import tiny_stt
from sdcard import PART, build_card
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]), flush=True)
    if not ok: fails.append(name)
tmp = tempfile.mkdtemp(prefix="jt-echo-"); shots = os.environ.get("JT_ECHO_SHOTS")

HOST = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hearcut.h"
#define N (16000 * 60)
static short t[N], tape[N];
static void noise(int a, int b, int amp) { for (int i = a; i < b; i++) t[i] = (short)(rand() % (2 * amp + 1) - amp); }
static void go(const char *n, unsigned len, unsigned size, unsigned step) {   /* recorded a step at a time onto a tape of size */
    struct cut c; unsigned a, b, w = 0; cut_begin(&c); printf("%s:", n);
    while (w < len) {
        unsigned to = w + step < len ? w + step : len; for (; w < to; w++) tape[w % size] = t[w];
        while (cut_next(&c, tape, size, w, w == len, &a, &b)) { printf(" %u-%u", a, b); if (b <= a || b - a > 12 * 16000 || b > w) printf(" BAD"); }
    }
    printf("\n");
}
int main(int argc, char **argv) {
    if (argc > 1) { FILE *f = fopen(argv[1], "rb"); unsigned n = (unsigned)fread(t, 2, N, f); fclose(f); go("file", n, N, 160); return 0; }
    noise(0, N, 20); go("silence", N, N, 777); noise(16000, 16900, 9000); go("click", N, N, 777); memset(t, 0, sizeof t); go("zero", N, N, 777);
    noise(0, N, 20); for (int s = 0; s < 10; s++) noise(80000 * s, 80000 * s + 64000, 2500);
    go("pauses", 800000, N, 5000); go("short tape", 800000, 16000 * 20, 5000); go("one step", 800000, N, 800000);
    noise(0, N, 2500); go("no pause", 16000 * 25, N, 777);
}
"""
open(tmp + "/h.c", "w").write(HOST)
r = subprocess.run(["clang", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Wall", "-Werror", "-I", arch, tmp + "/h.c", "-o", tmp + "/h"], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: hearcut.h does not build on the Mac"); sys.exit(1)
def pieces(*a):
    r = subprocess.run([tmp + "/h", *a], capture_output=True, text=True); assert not r.returncode, r.stderr[-800:]
    return {l.split(":")[0]: l.split(":")[1].split() for l in r.stdout.splitlines()}
c = pieces()
check("silence, a click and digital zero are not speech", c["silence"] == c["click"] == c["zero"] == [], c)
spans = [tuple(map(int, x.split("-"))) for x in c["pauses"]]
check("ten sentences are ten pieces, each whole and cut in the pause after it", len(spans) == 10 and all(a <= 80000 * i and 80000 * i + 64000 <= b <= 80000 * (i + 1) for i, (a, b) in enumerate(spans)), spans)
check("the same off a tape that is written over, and all at once", c["short tape"] == c["one step"] == c["pauses"], c)
span = [tuple(map(int, x.split("-"))) for x in c["no pause"]]
check("talk with no pause is cut before twelve seconds, and none of it is lost", len(span) >= 3 and "BAD" not in str(c) and span[0][0] == 0 and span[-1][1] == 400000 and all(p[1] == q[0] for p, q in zip(span, span[1:])), c["no pause"])

if not all(shutil.which(t) for t in ("ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: the rest needs ld.lld, qemu-system-aarch64 and mtools"); sys.exit(1 if fails else 0)
if subprocess.run(["make", "-C", arch, "hear-kernel8.elf"], capture_output=True).returncode: print("FAIL: arch/arm64 does not build"); sys.exit(1)

# two sentences the tiny model is sure of, with a second of quiet between them
import random
seed = 1
while True:
    t = tiny_stt.Tiny(seed); q = random.Random(seed); hush = lambda n: [q.randint(-12, 12) for _ in range(n)]
    pcm = tiny_stt.sound(seed, 16000 * 2) + hush(16000 * 2) + tiny_stt.sound(seed + 500, 16000 * 2) + hush(8000)
    raw = struct.pack("<%dh" % len(pcm), *pcm); open(tmp + "/pcm", "wb").write(raw)
    cuts = [tuple(map(int, x.split("-"))) for x in pieces(tmp + "/pcm")["file"]]; want = []
    if len(cuts) == 2:
        for a, b in cuts: t.margin = 1e9; w, made = t.hear(pcm[a:b]); want.append(w if t.margin > .003 and len(made) > 6 else "")
        if all(want): break
    seed += 1
t.write(tmp + "/model"); print("  a tiny random model (seed %d) must hear %r" % (seed, want), flush=True)
squash = lambda s: re.sub(r"\s", "", s)

def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="ECHO.TXT"): return mt(card, "mtype", "::JT/" + f).stdout.decode("latin-1")
def new_card(name, *files):
    card = tmp + "/" + name; build_card(card, False); mt(card, "mmd", "::JT")
    for a, b in files: assert not mt(card, "mcopy", tmp + "/" + a, "::JT/" + b).returncode, (a, b)
    return card
class Pi:
    def __init__(s, name, card):
        s.log, sock = tmp + "/" + name + ".uart", tmp + "/" + name + ".qmp"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", "2048", "-global", "virtio-mmio.force-legacy=false", "-nic", "none", "-device", "ramfb",
                                "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                                "-display", "none", "-serial", "file:" + s.log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", arch + "/hear-kernel8.elf"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not s.wait("M2 input ready", 60): raise SystemExit("FAIL: %s did not boot: %r" % (name, s.out()[-600:]))
        time.sleep(.5); s.s = socket.socket(socket.AF_UNIX); s.s.settimeout(30); s.s.connect(sock); s.f = s.s.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities")
        s.key("f2"); s.wait("terminal open", 15); time.sleep(.5)
        for ch in "userrun echo": s.key({" ": "spc"}.get(ch, ch))
        s.key("ret"); s.up = s.wait("echo: ears ", 20); time.sleep(.4)
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            if s.q.poll() is not None: return False
            time.sleep(.1)
        return False
    def cmd(s, name, **a):
        s.f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, *k): s.cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k], **{"hold-time": 40}); time.sleep(.12)
    def does(s, text, *k, secs=10): n = len(s.out()); s.key(*k); return s.wait(text, secs, n)
    def shot(s, name):
        if shots: s.cmd("screendump", filename=os.path.join(shots, name + ".ppm")); time.sleep(.3)
    def end(s): s.q.kill(); s.q.wait()

both = new_card("good", ("model", "HEARING.STT"), ("pcm", "HEARD.PCM"))
p = Pi("first", both)
try:
    check("it opens, and it can hear", p.up and "echo: ears 0" in p.out(), p.out()[-500:])
    check("of all its promises the microphone is one", re.search(r"M24 promises echo:.* mic", p.out()), p.out()[-500:]); p.shot("echo-empty")
    check("Space starts it, and the mark is in the menu bar", p.does("echo: start 0", "spc") and "listen: on" in p.out() and "mic mark on" in p.out(), p.out()[-500:])
    early = p.wait("echo: words ", 40); check("the first sentence is written down while it still records", early and "listen: off" not in p.out(), p.out()[-600:]); p.shot("echo-live")
    time.sleep(4); check("Space stops it: the microphone and the mark go off at once", p.does("listen: off", "spc") and "mic mark off" in p.out(), p.out()[-500:])
    check("the rest of the words come after", p.wait("echo: finished 0", 40), p.out()[-600:]); time.sleep(.8); p.shot("echo-done")
    text = kept(both); m = re.fullmatch(r"echo 1\n@\d{10} (\d{5})\n(.*)\n", text)
    check("both sentences are on the card, letter for letter", m and squash(m.group(2)) == squash("".join(want)), (text, want))
    check("and how long it was", m and 6 <= int(m.group(1)) <= 90, text)
    check("Ctrl+C copies it", m and p.does("echo: copied %d" % len(m.group(2)), "ctrl", "c"), p.out()[-300:])
    check("Delete takes it away", p.does("echo: recordings 0", "delete") and kept(both) == "echo 1\n", kept(both))
    check("Ctrl+Z brings it back as it was", p.does("echo: recordings 1", "ctrl", "z") and kept(both) == text, kept(both))
finally: p.end()
p = Pi("again", both)
try:
    check("after a restart it is still there", "echo: open 1" in p.out() and kept(both) == text, p.out()[-300:])
    word = want[0].split()[0].lower(); word = re.match(r"[a-z]*", word).group(0)[:3]
    for ch in word: p.key(ch)
    time.sleep(.4); found = re.findall(r"echo: found (\d)", p.out()); n = len(p.out()); p.key("q"); p.key("q"); p.key("q"); time.sleep(.4)
    check("typing finds it, and nonsense does not", word and found and found[-1] == "1" and "echo: found 0" in p.out()[n:], (word, p.out()[-300:]))
    p.key("esc"); check("Space listens again once the search is cleared", p.does("echo: start 0", "spc"), p.out()[-300:]); p.wait("echo: words ", 40)
    n = len(p.out()); p.key("esc"); p.wait("echo: finished", 40, n); p.does("echo: start 0", "spc"); p.wait("echo: words ", 40, len(p.out()))
    n = len(p.out()); p.cmd("send-key", keys=[{"type": "qcode", "data": "meta_l"}, {"type": "qcode", "data": "w"}]); gone = p.wait("M3c app echo ", 15, n)
    check("closed while it records: the microphone goes off, and what was written is kept", gone and "listen: off" in p.out()[n:] and "mic mark off" in p.out()[n:] and kept(both).count("@") == 3, (p.out()[n:][-500:], kept(both)))
finally: p.end()
bare = new_card("bare", ("pcm", "HEARD.PCM")); open(tmp + "/junk", "wb").write(b"echo 1\n@17983 oops\n"); mt(bare, "mcopy", tmp + "/junk", "::JT/ECHO.TXT")
p = Pi("bare", bare)
try:
    check("a file that cannot be read is kept as ECHO.OLD", "echo: could not read" in p.out() and kept(bare, "ECHO.OLD") == "echo 1\n@17983 oops\n", p.out()[-300:]); p.shot("echo-bare")
    check("with no model on the card nothing is recorded", p.does("echo: start -2", "spc") and "listen: on" not in p.out(), p.out()[-300:])
    check("Esc closes it", p.does("echo: closed", "esc") and "M3c app echo exit 0" in p.out(), p.out()[-300:])
finally: p.end()
shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Echo writes down what it hears, piece by piece, on the Pi alone, and keeps it")
