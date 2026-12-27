#!/usr/bin/env python3
"""30.58.0: Lantern Jack on the Pi (user/lantern.c, user/lantern_sim.h).

The game's logic is compiled here and played by a computer player under the address and undefined-behaviour checkers: it levels,
evolves a weapon and meets the boss, the same seed gives the same night, and the coins are counted as the game says. In QEMU: a
perk bought on the title is kept, the hero walks, a level up is taken, a fall banks its coins and best time on the card, a restart
remembers, and a save that cannot be read is kept as LANTERN.OLD.
Discriminating: lose the save, stop the walking, or read past an array in the game, and this fails.
Skips when clang's aarch64 target, ld.lld, mtools or qemu-system-aarch64 is missing."""
import json, os, re, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
W, H, SHOTS = 800, 600, os.environ.get("JT_LANTERN_SHOTS")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-lantern")

# the game itself, played on this machine
open(tmp + "/bot.c", "w").write(r"""
#include <stdio.h>
#include <string.h>
#include "lantern_sim.h"
static struct lj g, h;
static void bot(struct lj *s) {
    if (s->state == LJ_LEVEL_UP) { int best = 0; for (int n = s->noffers - 1; n >= 0; n--) if (item_partner[s->offers[n]] >= 0) best = n; for (int n = 0; n < s->noffers; n++) if (lv(s, s->offers[n]) == 5) { best = n; break; } lj_pick(s, best); }
    float vx = 0, vy = 0;
    for (int i = 0; i < s->n_enemies; i++) { struct lj_enemy *e = &s->enemies[i]; float ax = s->x - e->x, ay = s->y - e->y, d = lj_len(ax, ay), l = d - lj_kinds[e->kind].radius; if (l < 150 && d > 0) { float w = lj_kinds[e->kind].dmg * 40 / (l < 8 ? 8 : l); vx += ax / d * w; vy += ay / d * w; } }
    for (int i = 0; i < s->n_embers; i++) { float ax = s->x - s->embers[i].x, ay = s->y - s->embers[i].y, d = lj_len(ax, ay); if (d < 130 && d > 0) { float w = 900 / (d < 8 ? 8 : d); vx += ax / d * w; vy += ay / d * w; } }
    float bd = 1e18f, gx = 0, gy = 0; for (int i = 0; i < s->n_gems; i++) { float ax = s->gems[i].x - s->x, ay = s->gems[i].y - s->y, d = ax * ax + ay * ay; if (d < bd) { bd = d; gx = ax; gy = ay; } }
    float l = lj_len(gx, gy); if (l > 0) { vx += gx / l * 14; vy += gy / l * 14; }
    l = lj_len(vx, vy); s->dir_x = l > 0 ? vx / l : 0; s->dir_y = l > 0 ? vy / l : 0;
}
static int play(struct lj *s, int hero, int field, unsigned seed, int seconds, int *boss, int *level, int *evolved) {
    s->hero = hero; s->field = field; for (int i = 0; i < PERKS; i++) s->perks[i] = 5; s->view_w = 1280; s->view_h = 800;
    lj_start(s, seed);
    for (int steps = 0; steps < 30 * seconds && s->state != LJ_DEAD && s->state != LJ_WON; ) {
        bot(s); if (s->state != LJ_PLAYING) continue;
        lj_step(s, 1.0f / 30); steps++;
        if (s->boss) *boss = 1;
        if (!(s->x == s->x && s->hp == s->hp) || s->n_enemies > ENEMY_CAP || s->n_shots > SHOT_CAP || s->n_gems > GEM_CAP) return 0;
    }
    if (s->level > *level) *level = s->level;
    for (int i = 0; i < ITEMS; i++) if (s->levels[i] == 6) *evolved = 1;
    return lj_reward(s) == (int)((s->coins + s->kills / 10 + 100 * s->dawns) * 2.0f);
}
int main(void) {
    int boss = 0, level = 0, evolved = 0, ok = 1;
    int heroes[] = {0, 3, 4, 1, 2};
    for (int i = 0; i < 5; i++) ok &= play(&g, heroes[i], i % 3 == 2 ? 2 : i % 3, 77 + i, 700, &boss, &level, &evolved);
    ok &= play(&g, 0, 0, 5, 90, &boss, &level, &evolved) && play(&h, 0, 0, 5, 90, &boss, &level, &evolved);
    int same = g.kills == h.kills && g.x == h.x && g.level == h.level;
    printf("%d %d %d %d %d\n", ok, boss, level >= 20, evolved, same);
    return 0;
}
""")
flags = ["clang", "-O1", "-w", "-I", os.path.join(root, "user"), tmp + "/bot.c", "-o", tmp + "/bot"]
b = subprocess.run(flags[:1] + ["-fsanitize=address,undefined", "-fno-sanitize-recover"] + flags[1:], capture_output=True, text=True)
if b.returncode: b = subprocess.run(flags, capture_output=True, text=True)   # a clang with no sanitizer runtime
r = subprocess.run([tmp + "/bot"], capture_output=True, text=True, timeout=600) if not b.returncode else b
check("a computer player's nights stay sound: levels, an evolved weapon, the boss, coins, and the same seed the same night", r.returncode == 0 and r.stdout.split() == ["1", "1", "1", "1", "1"], (r.stdout, r.stderr[-600:]))

if not all(shutil.which(t) for t in ("ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(1 if fails else 0)
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="LANTERN.TXT"): return mt(card, "mtype", "::JT/" + f).stdout
def numbers(card): return [int(x) for x in kept(card).split()[2:]]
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

def says(p, line, after=0, secs=20): return p.wait("lantern: " + line, secs, after)
def run(name, card, look):
    p = Pi(name, card)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(1.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "lantern": p.key(ch)
        p.key("ret"); p.wait("M3c window lantern first frame", 15, n)
        look(p, n)
        p.key("esc")
        check("Esc on the title closes it and nothing crashed (%s)" % name, p.wait("M3c app lantern exit 0", 10, n) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out()[-900:])
    finally: p.stop()
def first(p, n):
    ok = says(p, "title coins 100", n); p.shot("lantern-title")
    m = len(p.out()); p.key("6"); ok = ok and says(p, "bought 1", m)
    check("a perk bought on the title is paid for and kept", ok and numbers(a)[0] == 60 and numbers(a)[5] == 1, (kept(a), p.out()[n:][-600:]))
    m = len(p.out()); p.key("3"); ok = says(p, "hero 2", m); m = len(p.out()); p.key("ret"); ok = ok and says(p, "start 20", m)
    for _ in range(12): p.key("right")
    time.sleep(.3); p.key("p"); ok = ok and says(p, "paused y ", m); p.shot("lantern-paused")
    x = re.findall(r"lantern: paused x (-?\d+)", p.out()[m:])
    check("the hero walks where the arrows say", ok and x and int(x[-1]) > 20, (x, p.out()[m:][-600:]))
    m = len(p.out()); p.key("p"); ok = says(p, "level ", m, 150); time.sleep(.5); p.shot("lantern-levelup"); p.key("1")
    check("a level up offers things and one is taken", ok and says(p, "took ", m), p.out()[m:][-600:])
    m = len(p.out()); p.key("ctrl", "meta_l", "f"); ok = p.wait("full screen on", 10, m) and p.wait("M3c window lantern redrawn 800x600", 30, m); time.sleep(1); p.shot("lantern-full")
    k = len(p.out()); p.key("ctrl", "meta_l", "f")
    check("the green dot's key gives it the whole screen, and back", ok and p.wait("full screen off", 10, k), p.out()[m:][-600:])
    time.sleep(3); p.shot("lantern-playing"); p.key("1"); m = len(p.out()); p.key("p"); says(p, "paused y ", m); m = len(p.out()); p.key("q")
    check("Q leaves a paused run for the title", says(p, "title coins 60", m), p.out()[m:][-600:])
def fall(p, n):
    ok = says(p, "title coins 60", n); m = len(p.out()); p.key("2"); p.key("ret"); ok = ok and says(p, "start 10", m)
    check("after a restart the coins, the perk and the hero are still there", ok and numbers(a)[5] == 1, (kept(a), p.out()[n:][-600:]))
    end = time.time() + 420
    while time.time() < end and "lantern: died at " not in p.out()[m:]:
        p.key("1"); time.sleep(2)   # a level up waits for a choice
    time.sleep(.5); p.shot("lantern-fallen")
    got = re.findall(r"lantern: died at (\d+)", p.out()[m:]); v = numbers(a)
    check("a fall banks its coins and best time on the card", bool(got) and v[0] >= 60 and v[1] == int(got[-1]) > 0, (got, v, p.out()[m:][-500:]))
    k = len(p.out()); p.key("esc"); says(p, "title coins ", k)
def broken(p, n):
    ok = says(p, "could not read ", n); p.shot("lantern-broken")
    check("a save that cannot be read is kept as LANTERN.OLD", ok and kept(b, "LANTERN.OLD") == b"\xff" * 100, p.out()[n:][-600:])
a, b = (tmp + "/%s.img" % x for x in "ab")
for x in (a, b): build_card(x, False); mt(x, "mmd", "::JT")
open(tmp + "/save", "w").write("lantern 1\n100 0 0 0 0 0 0 0 0 0 0\n"); mt(a, "mcopy", tmp + "/save", "::JT/LANTERN.TXT")
open(tmp + "/junk", "wb").write(b"\xff" * 100); mt(b, "mcopy", tmp + "/junk", "::JT/LANTERN.TXT")
if subprocess.run(["make", "-s", "-C", arch, "kernel8.elf"], capture_output=True, timeout=900).returncode:
    print("FAIL: kernel8.elf does not build"); sys.exit(1)
run("first", a, first); run("fall", a, fall); run("broken", b, broken)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Lantern Jack plays soundly, walks, levels up and keeps what you earn")
