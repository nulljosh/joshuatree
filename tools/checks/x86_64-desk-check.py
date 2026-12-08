#!/usr/bin/env python3
"""x86-64 desktop (14.2.0), the first half of the 15.0 gate: the 64-bit kernel boots in qemu-system-x86_64 to the Pi's desktop.

`make -C arch/x86_64` links kernel64.bin; arch/x86_64/desk.c draws with the Pi's own code (kernel/gui_paint.c, the dock
art, arch/arm64/wall.c and arch/arm64/text.c). The check boots it headless (-display none, -m 256, QMP) and waits for
"JT64 desk up". The serial log must say: fonts 3 of 3 ok, JT64 desk fb ok (the kernel's own reading of its screen), all 12
dock icons drawn with the tray where kernel/dock_geom.c puts it on a 1024x768 screen (worked out here independently), and
no exception. Then a QMP screendump:
- the wallpaper is the flat blue #3B6EA5 at every sample away from the bar, the window, the line and the dock;
- the menu bar is 36 rows (26 on the 960x540 grid): glass, half blue half white (157, 183, 210), closed by its rule
  (189, 184, 176) on row 35, with the tree mark and the bold "Joshua Tree" in dark ink at the left;
- the dock: the tray colour in its pad, its hairline, and 12 tiles of art, not bare tray, that differ from each other;
- the Console: rounded corner, cream title band, red close and yellow minimize dots, the title in ink, the boot log in
  dark ink in a white well; and no tribute line above the dock (15.9.2).
Then input. QMP moves the PS/2 mouse onto dock slot 3: the log must give "JT64 desk hover 3 Calendar", the screen the
label's pale capsule over slot 3 and the black arrow at the pointer; moved away, "hover none", and the dock's band is back
pixel for pixel. Keys h, i, Shift+J and Backspace give "JT64 desk line" h, hi, hiJ, hi, and dark ink in the Console's
bottom row.

Discriminating: a copy of the kernel whose kmain never calls desk_loop (the slice 1 to 3 screen stays: the flat blue with
the white M0 lines) is booted the same way, and the same screen asserts must fail on it, in the menu bar, the dock and the
window. Skips (exit 0) without clang, ld.lld or qemu-system-x86_64.
"""
import json, os, re, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/x86_64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-x86_64")):
    print("SKIP: clang, ld.lld or qemu-system-x86_64 not installed"); sys.exit(0)
tmp = scratch_dir("x86_64-desk")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x86_64_screen import *   # W, H, the colours, the geometry, at, dark, desktop_faults (15.0.0: shared with x86_64-uefi-check.py)

def build(src_dir, tag, main_text=None):
    d = os.path.join(tmp, tag)
    if os.path.exists(d): shutil.rmtree(d)
    shutil.copytree(src_dir, d, ignore=shutil.ignore_patterns("*.o", "*.bin"))
    if main_text is not None: open(os.path.join(d, "main.c"), "w").write(main_text)
    r = subprocess.run(["make", "-C", d, "-B", "kernel64.bin", "ROOT=" + root], capture_output=True, text=True, timeout=300)
    if r.returncode: print(r.stdout[-1500:], r.stderr[-1500:]); print("FAIL: %s does not build" % tag); sys.exit(1)
    return os.path.join(d, "kernel64.bin")

class Guest:
    def __init__(self, img, tag):
        self.log, sock = os.path.join(tmp, tag + ".serial"), os.path.join(tmp, tag + ".qmp")
        self.tag, self.n = tag, 0
        self.q = subprocess.Popen(["qemu-system-x86_64", "-kernel", img, "-vga", "std", "-display", "none", "-no-reboot", "-m", "256",
                                   "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        end = time.time() + 20
        while not os.path.exists(sock) and time.time() < end: time.sleep(0.05)
        s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(sock); self.f = s.makefile("rw"); self.f.readline()
        self.cmd("qmp_capabilities")
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, **({"arguments": a} if a else {})}) + "\n"); self.f.flush()
        while True:
            rr = json.loads(self.f.readline())
            if "return" in rr or "error" in rr: return rr
    def serial(self):
        return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait(self, pred, secs):
        end = time.time() + secs
        while time.time() < end:
            out = self.serial()
            if pred(out) or self.q.poll() is not None: return out
            time.sleep(0.1)
        return self.serial()
    def shot(self):
        self.n += 1
        ppm = os.path.join(tmp, "%s-%d.ppm" % (self.tag, self.n))
        self.cmd("screendump", filename=ppm)
        for _ in range(50):
            if os.path.exists(ppm) and os.path.getsize(ppm) >= W * H * 3: break
            time.sleep(0.1)
        parts = open(ppm, "rb").read().split(b"\n", 3)
        w, h = (int(x) for x in parts[1].split())
        return (w, h), parts[3]
    def kill(self):
        self.q.kill(); self.q.wait()


r = subprocess.run(["make", "-C", arch, "-B", "kernel64.bin"], capture_output=True, text=True, timeout=300)
if r.returncode: print(r.stdout[-1500:], r.stderr[-1500:]); print("FAIL: arch/x86_64 does not build"); sys.exit(1)
img = os.path.join(arch, "kernel64.bin")

g = Guest(img, "desk")
try:
    out = g.wait(lambda o: "JT64 desk up" in o or "JT64 exception" in o, 120)
    lines = [l for l in out.splitlines() if l.startswith(("JT64", "fonts"))]
    check("the desktop comes up after the ring 3 programs (JT64 timer still ticking, then JT64 desk up)",
          "JT64 desk up" in lines and "JT64 timer still ticking" in lines and lines.index("JT64 timer still ticking") < lines.index("JT64 desk up"), lines[-8:])
    check("Tree Sans loads: fonts 3 of 3 ok", "fonts 3 of 3 ok" in lines, lines[-8:])
    check("the kernel's own reading of the screen passes: JT64 desk fb ok", "JT64 desk fb ok" in lines, lines[-8:])
    want_dock = "JT64 desk dock 12 of 12 icons, tray at %d %d, tile %d" % (DOCK_X0, DOCK_Y0, ICON)
    check("all 12 dock icons draw, the tray where dock_geom.c puts it on 1024x768 (%s)" % want_dock[15:], want_dock in lines, [l for l in lines if "desk dock" in l])
    check("the hover band is kept", "JT64 desk hover band kept" in lines, lines[-6:])
    check("no exception and no FAIL", "JT64 exception" not in out and "FAIL" not in out, out[-400:])

    size, px0 = g.shot()
    faults = desktop_faults(size, px0)
    check("the screen is the desktop: wallpaper, menu bar, dock and Console, no tribute line", not faults, faults)

    def last_pos(o):
        found = re.findall(r"JT64 mouse (\d+) (\d+)$", o, re.M)   # no ^: the mouse interrupt can print in the middle of another line
        return (int(found[-1][0]), int(found[-1][1])) if found else (W // 2, H // 2)
    def move_to(tx, ty):
        pos = last_pos(g.serial())
        for _ in range(6):
            dx, dy = tx - pos[0], ty - pos[1]
            if (dx, dy) == (0, 0): break
            while dx or dy:
                sx, sy = max(-60, min(60, dx)), max(-60, min(60, dy))
                evs = ([{"type": "rel", "data": {"axis": "x", "value": sx}}] if sx else []) + ([{"type": "rel", "data": {"axis": "y", "value": sy}}] if sy else [])
                g.cmd("input-send-event", events=evs)
                dx, dy = dx - sx, dy - sy
            out = g.wait(lambda o: last_pos(o) == (tx, ty), 5)
            pos = last_pos(out)
        return pos
    def said(o): return re.sub(r"JT64 mouse \d+ \d+\n", "", o)   # 15.13: "J", a whole mouse line, then "T64 desk hover none" is still "hover none"
    tx, ty = slot_cx(3), DOCK_Y0 + 10 + ICON // 2
    pos = move_to(tx, ty)
    out = said(g.wait(lambda o: "JT64 desk hover 3 Calendar" in said(o), 10))
    check("the mouse reaches dock slot 3 (%d, %d)" % (tx, ty), abs(pos[0] - tx) <= 8 and abs(pos[1] - ty) <= 8, pos)
    check("the hover label follows: JT64 desk hover 3 Calendar", "JT64 desk hover 3 Calendar" in out, out[-300:])
    time.sleep(0.5)
    size, px1 = g.shot()
    ly = DOCK_Y0 - 21
    cap = [at(px1, x, ly + 1) for x in range(slot_cx(3) - 10, slot_cx(3) + 11, 2)]
    check("the label's pale capsule sits over slot 3", all(c == LABEL for c in cap), cap)
    check("the label has the name in ink", dark(px1, slot_cx(3) - 30, ly + 3, slot_cx(3) + 30, ly + 16) >= 20, dark(px1, slot_cx(3) - 30, ly + 3, slot_cx(3) + 30, ly + 16))
    check("the black arrow is drawn at the pointer", at(px1, pos[0] + 2, pos[1] + 6) == (0, 0, 0) and at(px1, pos[0] + 2, pos[1] + 9) == (0, 0, 0),
          (at(px1, pos[0] + 2, pos[1] + 6), at(px1, pos[0] + 2, pos[1] + 9)))
    pos2 = move_to(940, 400)
    out = said(g.wait(lambda o: said(o).rfind("JT64 desk hover none") > said(o).rfind("JT64 desk hover 3 Calendar"), 10))
    check("moved off the dock: JT64 desk hover none", out.rfind("JT64 desk hover none") > out.rfind("JT64 desk hover 3 Calendar"), out[-300:])
    time.sleep(0.5)
    size, px2 = g.shot()
    band = [(x, y) for y in range(BAND_Y, H) for x in range(W) if at(px2, x, y) != at(px0, x, y)]
    check("the dock's band is back pixel for pixel, label and arrow gone", not band, band[:5])
    check("the arrow moved with the mouse", at(px2, pos2[0] + 2, pos2[1] + 6) == (0, 0, 0), (pos2, at(px2, pos2[0] + 2, pos2[1] + 6)))

    before = dark(px0, CON_X + 20, INPUT_Y, WIN_X + WIN_W - 8, INPUT_Y + CON_CH)
    for keys in (["h"], ["i"], ["shift", "j"], ["backspace"]):
        g.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in keys])
        time.sleep(0.3)
    out = g.wait(lambda o: re.search(r"^JT64 desk line h\nJT64 desk line hi\nJT64 desk line hiJ\nJT64 desk line hi$", "\n".join(l for l in o.splitlines() if l.startswith("JT64 desk line")), re.M), 15)
    typed = [l for l in out.splitlines() if l.startswith("JT64 desk line")]
    check("typed keys reach the Console line: h, hi, hiJ (Shift), hi (Backspace)", typed[-4:] == ["JT64 desk line h", "JT64 desk line hi", "JT64 desk line hiJ", "JT64 desk line hi"], typed[-6:])
    time.sleep(0.5)
    size, px3 = g.shot()
    after = dark(px3, CON_X + 20, INPUT_Y, WIN_X + WIN_W - 8, INPUT_Y + CON_CH)
    check("the typed letters are drawn in the Console's bottom row", after - before >= 40, (before, after))
finally:
    g.kill()

src = open(os.path.join(arch, "main.c")).read()
anchor = "    if (screen && !text_mode) desk_loop();\n"
check("the mutation anchor is in main.c", src.count(anchor) == 1)
if src.count(anchor) == 1:
    m = Guest(build(arch, "nodesk", src.replace(anchor, "    (void)desk_loop;   /* the mutation: never called */\n")), "nodesk")
    try:
        out = m.wait(lambda o: "JT64 timer still ticking" in o, 60)
        time.sleep(2)
        size, pxm = m.shot()
        mf = desktop_faults(size, pxm)
        hit = lambda word: any(f.startswith(word) for f in mf)
        check("without desk_loop the same screen asserts fail, in the menu bar, the dock and the Console",
              "JT64 desk up" not in out and hit("menu bar") and hit("dock") and hit("Console"), mf)
    finally:
        m.kill()
subprocess.run(["make", "-s", "-C", arch, "clean"], capture_output=True)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: x86-64 desktop: qemu-system-x86_64 boots to the Pi's desktop on flat blue #3B6EA5, with the menu bar, the dock of 12, "
      "the Console and its boot log; the mouse moves the arrow and the dock's hover label, keys type into the Console, and a kernel "
      "without the desktop fails the same screen asserts")
