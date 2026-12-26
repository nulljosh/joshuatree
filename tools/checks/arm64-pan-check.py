#!/usr/bin/env python3
"""30.43.0: Pan on the Pi (user/pan.c), a graphing calculator, headless QEMU with no network.

Each kind of line is typed and its picture measured against the maths, in window pixels (the picture is 20 units wide):
  - it opens on sin(x) and a circle of radius 3: the circle's ink reaches 3 units each way and no further, the sine passes its peaks;
  - tan(x) has no upright line at its jumps; y > x^2 is shaded above the curve and not below; r = 1 + cos(t) spans -0.25 to 2;
  - zoom in makes the circle a quarter bigger, 0 puts every pixel back; an arrow and a drag each move it by what they say;
  - a click on the picture reads the point off the curve; half a line, 60 brackets and a line past the end draw nothing and end nothing.
Discriminating: set jump to 0 in curve() and the upright line is found; swap a sign in py_() and the shading flips.
JT_PAN_SHOTS=DIR keeps the pictures."""
import json, os, re, shutil, socket, subprocess, sys, time
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make` does not build"); sys.exit(1)
W, H, SHOTS = 800, 600, os.environ.get("JT_PAN_SHOTS")
QC = {"^": ("6", True), "+": ("equal", True), "(": ("9", True), ")": ("0", True), "*": ("8", True), ">": ("dot", True), "<": ("comma", True),
      "=": ("equal", False), "-": ("minus", False), "/": ("slash", False), ".": ("dot", False), " ": ("spc", False)}
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-pan")
class Pi:
    def __init__(s, name, nic):
        s.log, sock = tmp + "/" + name, tmp + "/" + name + ".q"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        s.sock, s.f = sock, None
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def up(s, *lines):
        if not all(s.wait(l, 60) for l in lines): return False
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(s.sock); s.f = c.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities"); time.sleep(.5)
        return True
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def type(s, text):
        for ch in text:
            q, up = QC[ch] if ch in QC else (ch, False)
            s.cmd("send-key", keys=[{"type": "qcode", "data": d} for d in (["shift"] if up else []) + [q]], **{"hold-time": 40}); time.sleep(.2 if up else .09)   # QEMU holds two keys twice as long
    def move(s, x, y): s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
    def button(s, down): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(.25)
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
        for d in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}])
        time.sleep(.25)
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")


INK = [(0x00, 0x74, 0xD9), (0xE0, 0x35, 0x2B), (0x1E, 0x9E, 0x31), (0xD9, 0x6A, 0x0B)]; BG = (0xFA, 0xF8, 0xF6)
SIDE, FOOT = 176, 34
p = Pi("a", ["-nic", "none"])
try:
    if not p.up("M2 input ready", "M1c fb ok"): print("FAIL: the desktop does not come up"); sys.exit(1)
    n = p.open("pan"); ok = p.wait("M3c window pan first frame", 10, n); t = p.out()[n:]
    check("Spotlight opens it on a curve and an equation", ok and "pan: row 1 curve\n" in t and "pan: row 2 equation\n" in t, t)
    w = re.search(r"M3c window pan (\d+)x(\d+) at (\d+),(\d+)", t); ww, wh, wx, wy = (int(v) for v in w.groups()) if w else (1, 1, 0, 0)
    gw, gh = ww - SIDE, wh - FOOT; u = 20 / gw
    def look(name): time.sleep(.6); return p.shot(name).crop((wx + SIDE, wy, wx + ww, wy + gh))
    def spots(im, i):
        px = im.load(); return [((x - gw // 2) * u, (gh // 2 - y) * u) for y in range(gh) for x in range(gw) if px[x, y] == INK[i]]
    def near(a, b, by=.12): return abs(a - b) <= by
    def span(s): return (min(a for a, b in s), max(a for a, b in s), min(b for a, b in s), max(b for a, b in s)) if s else (0, 0, 0, 0)
    def say(text): m = len(p.out()); p.type(text); time.sleep(.3); return re.findall(r"pan: row \d (\w+)", p.out()[m:])[-1:]
    def wipe(k):
        for _ in range(k): p.key("backspace")
    first = look("pan"); s, c = spots(first, 0), spots(first, 1)
    check("the circle reaches three units each way and no further", all(near(a, b) for a, b in zip(span(c), (-3, 3, -3, 3))), span(c))
    check("every bit of it is on the circle, all the way round", len(c) > 200 and all(near((a * a + b * b) ** .5, 3, .2) for a, b in c) and len({(a > 0, b > 0) for a, b in c}) == 4)
    import math
    check("the sine runs edge to edge, on the sine", span(s)[0] < -9.8 and span(s)[1] > 9.8 and all(near(b, math.sin(a), .25) for a, b in s), span(s))
    p.key("down"); p.key("down"); got = say("tan(x)"); s = spots(look("pan-pole"), 2); half = math.pi / 2
    check("tan(x) climbs away on both sides of its jump with no line down the middle", got == ["curve"] and any(b > 5 and 1 < a < half for a, b in s) and any(b < -5 and half < a < 2.2 for a, b in s)
          and not any(abs(a - half) < .15 and abs(b) < 3 for a, b in s), (got, span(s)))
    wipe(6); got = say("y > x^2"); im = look("pan-shade"); at = lambda x, y: im.getpixel((int(gw // 2 + x / u), int(gh // 2 - y / u)))
    check("y > x^2 is shaded above the curve and not below", got == ["equation"] and at(.4, 5.4) != BG and at(.4, 5.4)[1] > 200 and at(4.4, 1.6) == BG and at(.4, -1.6) == BG, (got, at(.4, 5.4), at(4.4, 1.6)))
    wipe(7); got = say("r = 1 + cos(t)"); s = spots(look("pan-polar"), 2)
    check("r = 1 + cos(t) is a cardioid", got == ["polar"] and near(span(s)[0], -.25) and near(span(s)[1], 2) and near(span(s)[3], 1.3), (got, span(s)))
    wipe(14); got = say("x y = tan(1)"); s = spots(look("pan-xy"), 2)
    check("letters side by side multiply", got == ["equation"] and len(s) > 100 and all(near(a * b, math.tan(1), .16 * (abs(a) + abs(b))) for a, b in s), (got, len(s)))
    wipe(12); clean = look("pan-clean"); check("a line rubbed out leaves the picture as it was", clean.tobytes() == first.tobytes())
    got = [say("2+"), say("(" * 60)]; wipe(44); im = look("pan-junk")
    check("half a line and sixty brackets are unread, and rub out clean", got == [["unread"], ["unread"]] and im.tobytes() == first.tobytes(), got)
    p.key("tab"); p.type("+"); c = spots(look("pan-zoom"), 1)
    check("zoom makes the circle a quarter bigger", near(span(c)[1], 3.75) and near(span(c)[0], -3.75), span(c))
    p.type("0"); check("0 puts every pixel back", look("pan-back").tobytes() == first.tobytes())
    p.key("right"); c = spots(look("pan-arrow"), 1); check("an arrow moves it forty pixels", near(span(c)[1], 3 - 40 * u, .06), span(c)); p.type("0")
    gx, gy = wx + SIDE, wy
    p.move(gx + 200, gy + 60); p.button(True); p.move(gx + 230, gy + 60); p.move(gx + 260, gy + 90); p.button(False); c = spots(look("pan-drag"), 1)
    check("a drag carries it along", near((span(c)[0] + span(c)[1]) / 2, 60 * u, .1) and near((span(c)[2] + span(c)[3]) / 2, -30 * u, .1), span(c)); p.type("0")
    p.key("tab"); p.key("up"); p.key("up"); p.click(gx + gw // 2 + int(math.pi / 2 / u), gy + 40); im = look("pan-read"); px = im.load()
    y1 = gh // 2 - 1 / u; dot = [y for y in range(gh) if px[gw // 2 + int(math.pi / 2 / u) + 4, y] == INK[0]]
    check("a click marks the point on the curve", dot and abs(sum(dot) / len(dot) - y1) < 4, (dot, y1))
    open_yet = "pan: closed" not in p.out()[n:]; p.key("esc"); check("it is still open, and Esc closes it", open_yet and p.wait("M3c app pan exit 0", 5, n), p.out()[-300:])
    check("nothing crashed", "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
finally: p.q.kill(); p.q.wait()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Pan draws curves, equations, shaded sides and polar lines where the maths says, and zooms, moves and reads them")
