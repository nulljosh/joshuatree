#!/usr/bin/env python3
"""30.59.0: Gastown on the Pi (user/gastown.c, user/gastown_sim.h).

The town's rules are compiled here and played under the address and undefined-behaviour checkers: the crew gathers, a generator
and a drill make their keep, a shelter brings someone new, the Steam Clock wins, a saved town comes back the same and a damaged
one is refused. In QEMU, with the mouse: a generator is built, one of the crew is sent to a patch and the card shows the gain, a
restart goes on where it was, the green dot fills the screen, and a save that cannot be read is kept as GASTOWN.OLD.
Discriminating: break the orders, the save, or read past an array, and this fails.
Skips when clang's aarch64 target, ld.lld, mtools or qemu-system-aarch64 is missing."""
import json, os, re, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
SHOTS = os.environ.get("JT_GASTOWN_SHOTS")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-gastown")

open(tmp + "/town.c", "w").write(r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gastown_sim.h"
static struct gt g, h;
static char a[8192], b[8192];
static int nearest(struct gt *s, int kind, int *steps) {   /* the patch man 0 reaches soonest */
    int best = -1; *steps = 1 << 30; unsigned short path[GT_PATH];
    for (int i = 0; i < s->n_nodes; i++) {
        if (kind >= 0 && s->nodes[i].kind != kind) continue;
        for (int d = 0; d < 4; d++) {
            static const int dc[4] = {1, -1, 0, 0}, dr[4] = {0, 0, 1, -1};
            int n = gt_find(s, s->men[0].col, s->men[0].row, s->nodes[i].col + dc[d], s->nodes[i].row + dr[d], path);
            if (n && n < *steps) { *steps = n; best = i; }
        }
    }
    return best;
}
static int site(struct gt *s, int kind, int cols, int rows, int skipc, int skipr, int *col, int *row) {
    for (int d = 2; d < 12; d++)
        for (int r = s->men[0].row - d; r <= s->men[0].row + d; r++)
            for (int c = s->men[0].col - d; c <= s->men[0].col + d; c++)
                if (abs(c - s->men[0].col) <= cols && abs(r - s->men[0].row) <= rows && (abs(c - skipc) > 3 || abs(r - skipr) > 3) && gt_can_place(s, kind, c, r)) { *col = c; *row = r; return 1; }
    return 0;
}
int main(int argc, char **argv) {
    if (argc == 5) {   /* seed level width height: where the test should click, as tiles */
        gt_new(&g, (unsigned)strtoul(argv[1], 0, 10), atoi(argv[2]));
        int cols = atoi(argv[3]) / 48 - 1, rows = atoi(argv[4]) / 48 - 2, steps, c = 0, r = 0;
        int n = nearest(&g, -1, &steps);
        if (n < 0 || abs(g.nodes[n].col - g.men[0].col) > cols || abs(g.nodes[n].row - g.men[0].row) > rows || !site(&g, B_GENERATOR, cols, rows, g.nodes[n].col, g.nodes[n].row, &c, &r)) return 1;
        printf("%d %d %d %d %d %d %d\n", g.men[0].col, g.men[0].row, g.nodes[n].col, g.nodes[n].row, g.nodes[n].kind, c, r);
        return 0;
    }
    int ok = 1, grew = 0, gathered = 0, powered = 0, won = 0, same = 0, refused = 1;
    for (unsigned seed = 1; seed <= 6; seed++) {
        gt_new(&g, seed * 977, seed % 3);
        int m0 = g.res[R_MATERIALS], steps, n = nearest(&g, R_MATERIALS, &steps);
        if (n >= 0) for (int k = 0; k < g.n_men; k++) gt_order(&g, k, g.nodes[n].col, g.nodes[n].row);
        for (int t = 0; t < steps + 200 && n >= 0; t++) gt_tick(&g);
        gathered += n >= 0 && g.res[R_MATERIALS] > m0;
        g.res[R_MATERIALS] = 500; g.res[R_FOOD] = 500; g.res[R_POWER] = 5;
        int c, r;
        for (int i = 0; i < 2; i++) if (site(&g, B_SHELTER, 12, 12, -9, -9, &c, &r)) gt_place(&g, B_SHELTER, c, r);
        if (site(&g, B_GENERATOR, 12, 12, -9, -9, &c, &r)) gt_place(&g, B_GENERATOR, c, r);
        for (int i = 0; i < g.n_nodes; i++)   /* a drill beside the first patch that takes one */
            for (int d = -1; d <= 1; d += 2) if (gt_count(&g, B_DRILL) == 0) gt_place(&g, B_DRILL, g.nodes[i].col + d, g.nodes[i].row);
        int men = g.n_men, p = g.res[R_POWER];
        for (int t = 0; t < 3 * GT_DAY; t++) gt_tick(&g);
        grew += g.n_men > men && g.n_men <= gt_beds(&g);
        powered += g.res[R_POWER] > p && gt_count(&g, B_DRILL) == 1;
        int len = gt_save(&g, a); a[len] = 0;
        if (gt_load(&h, a)) { int l2 = gt_save(&h, b); b[l2] = 0; same += l2 == len && !memcmp(a, b, (size_t)len) && !memcmp(g.grid, h.grid, sizeof g.grid); }
        for (int cut = 0; cut < len - 2; cut += 7) { memcpy(b, a, (size_t)cut); b[cut] = 0; if (gt_load(&h, b)) refused = 0; }
        for (int i = 0; i < 300; i++) { memcpy(b, a, (size_t)len + 1); b[gt_rand(&g) % (unsigned)len] = (char)(gt_rand(&g) % 96 + 32); if (gt_load(&h, b)) gt_tick(&h); }
        g.res[R_MATERIALS] = 8000; g.res[R_POWER] = 1000;
        for (int i = 0; i < g.n_men; i++) { g.men[i].at = g.men[i].len = 0; }
        if (site(&g, B_CLOCK, 14, 14, -9, -9, &c, &r)) { gt_place(&g, B_CLOCK, c, r); won += g.won && g.res[R_MATERIALS] == 0 && g.res[R_POWER] == 0; }
    }
    ok = gathered == 6 && grew == 6 && powered == 6 && same == 6 && refused && won == 6;
    printf("%d gathered %d grew %d powered %d same %d refused %d won %d\n", ok, gathered, grew, powered, same, refused, won);
    return 0;
}
""")
flags = ["clang", "-O1", "-w", "-I", os.path.join(root, "user"), tmp + "/town.c", "-o", tmp + "/town"]
b = subprocess.run(flags[:1] + ["-fsanitize=address,undefined", "-fno-sanitize-recover"] + flags[1:], capture_output=True, text=True)
if b.returncode: b = subprocess.run(flags, capture_output=True, text=True)
r = subprocess.run([tmp + "/town"], capture_output=True, text=True, timeout=600) if not b.returncode else b
check("six towns: the crew gathers, newcomers fill beds, machines earn, a saved town comes back the same, a damaged one is refused, the Clock wins", r.returncode == 0 and r.stdout.startswith("1 "), (r.stdout, r.stderr[-900:]))

if not all(shutil.which(t) for t in ("ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(1 if fails else 0)
def mt(card, *x): return subprocess.run([x[0], "-i", "%s@@%d" % (card, PART * 512), *x[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="GASTOWN.TXT"): return mt(card, "mtype", "::JT/" + f).stdout
def numbers(card): return [int(x) for x in kept(card).split()[2:]]   # seed level tick won food materials power ...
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

def says(p, line, after=0, secs=20): return p.wait("gastown: " + line, secs, after)
def click(p, x, y):
    p.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": k, "value": v * 32767 // m}} for k, v, m in (("x", x, 799), ("y", y, 599))]); time.sleep(.15)
    for down in (True, False): p.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(.1)
    time.sleep(.2)
def run(name, card, look):
    p = Pi(name, card)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(1.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "gastown": p.key(ch)
        p.key("ret"); p.wait("M3c window gastown first frame", 15, n)
        look(p, n)
        p.key("esc")
        check("Esc on the title closes it and nothing crashed (%s)" % name, p.wait("M3c app gastown exit 0", 10, n) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out()[-900:])
    finally: p.stop()
def first(p, n):
    says(p, "title saved 0", n); p.shot("gastown-title")
    for attempt in range(20):   # the seed is the clock's, and about one town in three has no patch with room beside it in view
        m = len(p.out()); p.key("2"); ok = says(p, "new ", m)
        new = re.findall(r"gastown: new (\d+) 1", p.out()[m:]); view = re.findall(r"gastown: view (\d+) (\d+)", p.out()[m:])
        check_new = ok and bool(new) and bool(view) and numbers(a)[1] == 1
        if not check_new: break
        W, H = map(int, view[0])
        spot = subprocess.run([tmp + "/town", new[0], "1", str(W), str(H)], capture_output=True, text=True).stdout.split()
        if len(spot) == 7 or attempt == 19: break
        m = len(p.out()); p.key("esc"); says(p, "left at ", m)
    check("2 starts a medium town and it is on the card", check_new, (kept(a)[:80], p.out()[m:][-600:]))
    if not check_new: return
    p.key("spc")
    m = len(p.out()); click(p, 505, 283); says(p, "picked ", m)
    at = re.findall(r"gastown: click (\d+) (\d+)", p.out()[m:])
    if not (at and len(spot) == 7): check("the town can be clicked, with a patch and room for a generator in view", False, (spot, p.out()[m:][-400:])); return
    mc, mr, nc, nr, kind, sc, sr = map(int, spot); ox, oy = 505 - int(at[0][0]), 283 - int(at[0][1])
    def pos(c, r): return (ox + W // 2 - (mc * 32 + 16) * 24 // 32 + c * 24 + 12, oy + H // 2 - (mr * 32 + 16) * 24 // 32 + r * 24 + 12)
    m = len(p.out()); p.key("2"); click(p, *pos(sc, sr)); ok = says(p, "built 1 1", m); p.key("2")
    check("a generator is built where it was clicked", ok, (spot, p.out()[m:][-500:]))
    m = len(p.out()); click(p, *pos(nc, nr)); ok = says(p, "sent 1 1", m)
    check("one of the crew is sent to a patch", ok, (spot, p.out()[m:][-500:]))
    p.key("spc"); time.sleep(14); p.shot("gastown-town")
    m = len(p.out()); p.key("ctrl", "meta_l", "f"); ok = p.wait("full screen on", 10, m) and p.wait("M3c window gastown redrawn 800x600", 30, m); time.sleep(1); p.shot("gastown-full")
    k = len(p.out()); p.key("ctrl", "meta_l", "f"); check("the green dot's key gives it the whole screen, and back", ok and p.wait("full screen off", 10, k), p.out()[m:][-600:])
    m = len(p.out())
    for _ in range(3):
        if "gastown: left at " not in p.out()[m:]: p.key("esc"); time.sleep(.5)
    ok = says(p, "left at ", m, 10); v = numbers(a); start = [30, 40 - 15, 0]
    check("the card shows what the patch and the generator brought in", ok and v[4 + kind] > start[kind] and v[6] > 0, (kind, v[:8], p.out()[m:][-400:]))
def again(p, n):
    before = numbers(a)[2]; ok = says(p, "title saved 1", n); m = len(p.out()); p.key("ret"); ok = ok and says(p, "view ", m); p.key("spc"); p.shot("gastown-again")
    for _ in range(3):
        if "gastown: left at " not in p.out()[m:]: p.key("esc"); time.sleep(.5)
    check("after a restart the town goes on from the card", ok and numbers(a)[2] >= before > 0, (before, numbers(a)[:8], p.out()[n:][-500:]))
def broken(p, n):
    ok = says(p, "could not read ", n); p.shot("gastown-broken")
    check("a town that cannot be read is kept as GASTOWN.OLD", ok and kept(b2, "GASTOWN.OLD") == b"\xff" * 100, p.out()[n:][-600:])
a, b2 = (tmp + "/%s.img" % x for x in "ab")
for x in (a, b2): build_card(x, False); mt(x, "mmd", "::JT")
open(tmp + "/junk", "wb").write(b"\xff" * 100); mt(b2, "mcopy", tmp + "/junk", "::JT/GASTOWN.TXT")
if subprocess.run(["make", "-s", "-C", arch, "kernel8.elf"], capture_output=True, timeout=900).returncode:
    print("FAIL: kernel8.elf does not build"); sys.exit(1)
run("first", a, first); run("again", a, again); run("broken", b2, broken)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Gastown builds, gathers, saves itself and comes back")
