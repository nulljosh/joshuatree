#!/usr/bin/env python3
"""30.54.0: Flamingo on the Pi (user/flamingo.c): the unofficial GTA VI map. No network.

First its file, compiled here and run on its own: what is written reads back the same, an id it does not know is left out, a count
over the total is held to it, and a broken file is refused whole. With ../flamingo beside this repo the header must be its own data.
Then headless QEMU: the map draws land and pins, a place, a mission and a count are ticked, mission names are hidden until S, all of
it is there after a restart, and a broken file is kept as FLAMINGO.OLD.
Discriminating: skip the fill and there is no land; skip FLAMINGO.OLD and the broken file is lost. JT_FLAMINGO_SHOTS=DIR keeps the pictures."""
import json, os, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-flamingo")
if shutil.which("node"):
    r = subprocess.run(["node", os.path.join(root, "tools", "gen", "flamingo-data.mjs"), "--check"], capture_output=True, text=True)
    check("the header is Flamingo's own data (or ../flamingo is not here)", not r.returncode, r.stdout + r.stderr)

code = open(os.path.join(root, "user", "flamingo.c")).read(); cut = lambda a, b: code[code.index(a):code.index(b, code.index(a))]
native = '#include <stdio.h>\n#include <string.h>\n#include "%s"\n' % os.path.join(root, "user", "flamingo_data.h") + cut("#define COUNT(a)", "#define TOP") + cut("#define FILE_MAX", "enum {") + """
static char file[FILE_MAX], kept[FILE_MAX], old[FILE_MAX]; static const char *give, *note; static int glen, wrote, olds;
static unsigned char been[PLACES], done[MISSIONS]; static unsigned short got[THINGS];
static int jt_readfile(const char *n, void *b, unsigned m) { (void)n; int k = glen < (int)m ? glen : (int)m; memcpy(b, give, (size_t)k); return k; }
static int jt_writefile(const char *n, const void *b, unsigned m) { if (strstr(n, "OLD")) { memcpy(old, b, m); olds = (int)m; } else { memcpy(kept, b, m); wrote = (int)m; } return (int)m; }
static void say(const char *a, int v) { (void)a; (void)v; }
""" + cut("static int put(", "static void say(") + cut("/* ---- the file", "/* ---- the map") + """
static void open_(const char *t) { wipe(); give = t; glen = (int)strlen(t); wrote = olds = 0; load(); }
int main(void) {
    for (int i = 0; i < PLACES; i++) been[i] = 1;
    for (int i = 0; i < MISSIONS; i++) done[i] = 1;
    for (int i = 0; i < THINGS; i++) got[i] = f_things[i].total;
    save(); static char all[FILE_MAX]; memcpy(all, kept, (size_t)wrote); all[wrote] = 0; open_(all); save();
    printf("%d %d %d\\n", wrote == (int)strlen(all) && !memcmp(all, kept, (size_t)wrote), olds, wrote < FILE_MAX);
    open_("flamingo 1\\np no-such-place\\nc cocaine-flamingos 9999\\n"); printf("%d %d %d\\n", got[0] == f_things[0].total, olds, been[0]);
    const char *bad[] = {"flamingo 2\\n", "flamingo 1", "flamingo 1\\np", "flamingo 1\\nx y\\n", "flamingo 1\\nc cocaine-flamingos\\n", "flamingo 1\\nc cocaine-flamingos x\\n", "flamingo 1\\np downtown-vice-city\\nrubbish\\n"};
    for (int k = 0; k < 7; k++) { open_(bad[k]); int any = 0; for (int i = 0; i < PLACES; i++) any |= been[i]; printf("%d", olds == (int)strlen(bad[k]) && !any); }
    printf("\\n"); return 0;
}
"""
if shutil.which("clang"):
    open(tmp + "/n.c", "w").write(native)
    b = subprocess.run(["clang", "-w", "-fsanitize=address,undefined", "-o", tmp + "/n", tmp + "/n.c"], capture_output=True, text=True)
    out = subprocess.run([tmp + "/n"], capture_output=True, text=True).stdout.split("\n") if not b.returncode else [b.stderr[-600:]]
    check("everything ticked reads back the same and fits", out[0] == "1 0 1", out)
    check("an unknown id is left out, a silly count is held to the total", len(out) > 1 and out[1] == "1 0 0", out)
    check("seven broken files are each refused whole and kept", len(out) > 2 and out[2] == "1111111", out)

if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")) or os.environ.get("JT_FLAMINGO_NATIVE"):
    print(("FAIL: " + "; ".join(fails)) if fails else "PASS (native half only)"); sys.exit(bool(fails))
from PIL import Image
W, H, SHOTS = 800, 600, os.environ.get("JT_FLAMINGO_SHOTS")
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="FLAMINGO.TXT"): return mt(card, "mtype", "::JT/" + f).stdout
class Pi:
    def __init__(s, name, card):
        s.log, s.sock, s.f = tmp + "/" + name, tmp + "/" + name + ".q", None
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                                "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % s.sock, "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")
def near(img, rgb): return sum(n for n, p in img.getcolors(W * H) if sum(abs(a - b) for a, b in zip(p, rgb)) <= 6)
def says(p, line, after, secs=5): return p.wait("flamingo: " + line + "\n", secs, after)
def run(name, card, look):
    p = Pi(name, card)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "flamingo": p.key(ch)
        p.key("ret"); p.wait("M3c window flamingo first frame", 15, n); time.sleep(.6); look(p, n)
        for _ in range(3): p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app flamingo exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()
def first(p, n):
    s = p.shot("flamingo"); land = near(s, (0xD9, 0xE8, 0xC8)) + near(s, (0x2F, 0x3A, 0x30)); sea = near(s, (0xCF, 0xE3, 0xF6)) + near(s, (0x17, 0x28, 0x3A))
    check("the map has land and sea", land > 8000 and sea > 8000, (land, sea))
    m = len(p.out()); p.key("right"); ok = says(p, "pin 1", m); p.key("spc"); ok = ok and says(p, "places 1", m); p.key("equal"); ok = ok and says(p, "zoom 2", m); time.sleep(.4); p.shot("flamingo-zoom")
    check("a pin is picked, ticked and zoomed to", ok and b"p " in kept(a), (kept(a), p.out()[m:]))
    m = len(p.out()); p.key("tab"); time.sleep(.3)
    for ch in "beach": p.key(ch)
    ok = says(p, "page 1", m) and "flamingo: list " in p.out()[m:]; time.sleep(.3); p.shot("flamingo-places"); p.key("ret"); ok = ok and says(p, "page 0", m); time.sleep(.4); p.shot("flamingo-found")
    check("a typed word finds places, and Enter shows one on the map", ok, p.out()[m:])
    m = len(p.out()); p.key("tab"); p.key("tab"); time.sleep(.3); p.shot("flamingo-missions"); p.key("spc"); ok = says(p, "missions 1", m); hidden = p.shot("flamingo-hidden"); p.key("s"); time.sleep(.4); named = p.shot("flamingo-named")
    check("a mission is ticked, and its names show only when asked", ok and b"m m1-01\n" in kept(a) and hidden.tobytes() != named.tobytes(), (kept(a), p.out()[m:]))
    m = len(p.out()); p.key("tab"); time.sleep(.3); p.key("right"); p.key("right"); p.key("left"); ok = says(p, "found 2", m) and says(p, "found 1", m); time.sleep(.3); p.shot("flamingo-collect")
    check("a collectible is counted up and down", ok and b"c cocaine-flamingos 1\n" in kept(a), (kept(a), p.out()[m:]))
def again(p, n):
    ok = says(p, "places 1", n) and says(p, "missions 1", n)
    check("the ticks are there after a restart", ok and b"c cocaine-flamingos 1\n" in kept(a), (kept(a), p.out()[n:]))
def broken(p, n):
    ok = says(p, "could not read 4000", n); time.sleep(.3); p.shot("flamingo-broken"); p.key("spc"); ok = ok and says(p, "places 1", n); time.sleep(.3)
    check("a broken file is kept as FLAMINGO.OLD and it starts again", ok and kept(b, "FLAMINGO.OLD") == b"\xff" * 4000 and kept(b).startswith(b"flamingo 1\n"), (kept(b)[:80], p.out()[n:]))
a, b = tmp + "/a.img", tmp + "/b.img"
for x in (a, b): build_card(x, False); mt(x, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
open(tmp + "/junk", "wb").write(b"\xff" * 4000); mt(b, "mcopy", tmp + "/junk", "::JT/FLAMINGO.TXT")
run("a", a, first); run("again", a, again); run("b", b, broken)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Flamingo draws its map and keeps places, missions and counts on the card")
