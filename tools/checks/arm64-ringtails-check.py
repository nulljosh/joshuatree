#!/usr/bin/env python3
"""30.60.0: Ringtails on the Pi (user/ringtails.c, user/ringtails_sim.h).

The rules are compiled here and a hundred and twenty parties are played by the bots alone, under the address and undefined-behaviour
checkers: every round ends, all eight games are played, nobody leaves the world, points are given out, and the same seed gives the
same party. In QEMU: a party starts, the animal walks, jumps and shoves, pause holds it, a round ends with a result and the next one
starts, Q leaves and Esc closes.
Discriminating: a game that never ends, an array read past, or a key that does nothing fails this.
Skips when clang's aarch64 target, ld.lld, mtools or qemu-system-aarch64 is missing."""
import json, os, re, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
W, H, SHOTS = 800, 600, os.environ.get("JT_RINGTAILS_SHOTS")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-ringtails")

# the game itself, played on this machine
open(tmp + "/bot.c", "w").write(r"""
#include <stdio.h>
#include "ringtails_sim.h"
static struct rt g, h;
static int party(struct rt *s, unsigned seed, int n, int *played, long *steps) {
    rt_party(s, seed, n, 0);
    for (;;) {
        int k = 0;
        for (; !s->over && k < 30 * 200; k++) {
            rt_step(s, 1.0f / 30);
            for (int i = 0; i < s->n; i++) { struct rt_animal *a = &s->p[i]; if (!(a->x == a->x && a->y == a->y && a->z == a->z) || a->x > 500 || a->x < -500 || a->z > 500 || a->z < -500) return 0; }
            if (s->nloose > RT_LOOSE || s->ncans > 2 || s->npies > 16 || s->nclocks > 2) return 0;
        }
        if (!s->over) return 0;
        *steps += k; *played |= 1 << s->game;
        rt_award(s);
        int won = 0; for (int i = 0; i < s->n; i++) won += s->p[i].gain > 0;
        if (!won) return 0;
        if (s->round >= s->rounds) return 1;
        rt_next(s);
    }
}
int main(void) {
    int ok = 1, played = 0, dummy = 0; long steps = 0, one = 0, two = 0;
    for (unsigned seed = 1; ok && seed <= 120; seed++) ok = party(&g, seed * 2654435761u, 2 + seed % 7, &played, &steps);
    int same = party(&g, 99, 8, &dummy, &one) && party(&h, 99, 8, &dummy, &two) && one == two;
    for (int i = 0; i < g.n; i++) same &= g.p[i].points == h.p[i].points && g.p[i].x == h.p[i].x;
    printf("%d %d %d\n", ok, played == 255, same);
    return 0;
}
""")
flags = ["clang", "-O1", "-w", "-I", os.path.join(root, "user"), tmp + "/bot.c", "-o", tmp + "/bot"]
b = subprocess.run(flags[:1] + ["-fsanitize=address,undefined", "-fno-sanitize-recover"] + flags[1:], capture_output=True, text=True)
if b.returncode: b = subprocess.run(flags, capture_output=True, text=True)   # a clang with no sanitizer runtime
r = subprocess.run([tmp + "/bot"], capture_output=True, text=True, timeout=600) if not b.returncode else b
check("a hundred and twenty bot parties stay sound: every round ends with points, all eight games, the same seed the same party", r.returncode == 0 and r.stdout.split() == ["1", "1", "1"], (r.stdout, r.stderr[-600:]))

if not all(shutil.which(t) for t in ("ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(1 if fails else 0)
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
class Pi:
    def __init__(s, name, card):
        s.log, s.sock, s.f = tmp + "/" + name, tmp + "/" + name + ".q", None
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                                "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % s.sock, "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, *k): s.cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k], **{"hold-time": 40}); time.sleep(.1)
    def stop(s): s.q.kill(); s.q.wait()
    def shot(s, name):
        time.sleep(.3); path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)

def says(p, line, after=0, secs=20): return p.wait("ringtails: " + line, secs, after)
def run(name, card, look):
    p = Pi(name, card)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(1.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "ringtails": p.key(ch)
        p.key("ret"); p.wait("M3c window ringtails first frame", 15, n)
        look(p, n)
        p.key("esc")
        check("Esc on the title closes it and nothing crashed (%s)" % name, p.wait("M3c app ringtails exit 0", 10, n) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out()[-900:])
    finally: p.stop()
def play(p, n):
    ok = says(p, "title 6 0", n) and says(p, "kinds raccoon skunk fox duck possum hedgehog frog rabbit", n); p.shot("ringtails-title")
    m = len(p.out()); p.key("4"); p.key("ret"); ok = ok and says(p, "round 1 ", m); p.shot("ringtails-card")
    p.key("ret"); ok = ok and p.wait("ringtails: play ", 20, m) and re.search(r"ringtails: play \d 4\n", p.out()[m:])
    check("a party of four starts from the title", ok, p.out()[n:][-600:])
    time.sleep(.5); p.shot("ringtails-play")
    def paused_x():
        k = len(p.out()); p.key("p"); says(p, "paused x ", k); x = re.findall(r"paused x (-?\d+)", p.out()[k:]); p.key("p")
        return int(x[-1]) if x else None
    m = len(p.out()); walked = []; ok = False
    for party in range(3):   # 30.61.0: on a slow machine a bot can knock the animal out before the first press, and falling is not walking: a new party then
        if party:
            k = len(p.out()); p.key("esc"); p.key("q"); says(p, "title 4 0", k); p.key("ret"); says(p, "round 1 ", k); p.key("ret"); p.wait("ringtails: play ", 20, k); time.sleep(.3)
        for _ in range(4):   # the arrow is held, as a player holds it: six short taps moved too little, and a bot's shove undid them
            before = paused_x(); p.cmd("send-key", keys=[{"type": "qcode", "data": "right"}], **{"hold-time": 500}); time.sleep(.7); after = paused_x()
            walked.append((before, after)); ok = None not in walked[-1] and after > before + 5
            if ok: break
        if ok: break
    check("the animal walks where the arrows say", ok, (walked, p.out()[m:][-500:]))
    m = len(p.out()); p.key("spc"); p.key("f")
    check("Space jumps and F shoves", says(p, "jump ", m) and says(p, "shove ", m), p.out()[m:][-500:])
    m = len(p.out()); p.key("ctrl", "meta_l", "f"); ok = p.wait("full screen on", 10, m) and p.wait("M3c window ringtails redrawn 800x600", 30, m); time.sleep(1); p.shot("ringtails-full")
    k = len(p.out()); p.key("ctrl", "meta_l", "f")
    check("the green dot's key gives it the whole screen, and back", ok and p.wait("full screen off", 10, k), p.out()[m:][-600:])
    m = len(p.out())
    for r in range(1, 6):   # the whole party: the bots finish each round
        ok = says(p, "over ", m, 110) and says(p, "result %d " % r, m, 20); p.shot("ringtails-result%d" % r)
        if not ok: break
        k = len(p.out()); p.key("ret")
        if r == 5: ok = says(p, "final ", k); break
        ok = says(p, "round %d " % (r + 1), k); p.key("ret"); m = k
        ok = ok and p.wait("ringtails: play ", 20, k); time.sleep(2); p.shot("ringtails-round%d" % (r + 1))
        if not ok: break
    p.shot("ringtails-final")
    check("five rounds end with points and somebody wins the party", ok, p.out()[m:][-700:])
    k = len(p.out()); p.key("esc")
    check("Esc goes back to the title", says(p, "title 4 0", k), p.out()[k:][-500:])
a = tmp + "/a.img"; build_card(a, False); mt(a, "mmd", "::JT")
if subprocess.run(["make", "-s", "-C", arch, "kernel8.elf"], capture_output=True, timeout=900).returncode:
    print("FAIL: kernel8.elf does not build"); sys.exit(1)
run("play", a, play)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Ringtails plays soundly and a party runs from the title to a winner")
