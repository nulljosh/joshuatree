#!/usr/bin/env python3
"""ARM64 windows taken hold of as on a Mac (20.1.0). Notes and then Calendar open at EL0, so Notes is behind. Through QMP's
tablet it:
  - presses on the part of Notes' title band that Calendar does not cover, moves 60 left and 20 up and releases: one press
    raises Notes ("focus app") and drags it ("window at" the new place), where it used to take a second press;
  - presses on Notes' top edge (1 px inside it) and moves 30 down: the top follows and the bottom stays ("window at" 30
    lower, "window size" 30 shorter);
  - presses on its top-right corner and moves 20 right and 20 down: 20 wider and 20 shorter, the left and bottom edges kept;
  - clicks Calendar's title band (press and release, no move) while Notes is in front: Calendar comes forward and no
    "window at" line comes, since nothing moved.
Headless QEMU (-display none) on the 800x600 ramfb desktop, its own scratch. Skips without clang, ld.lld or QEMU.

Discriminating: with raise_take (arch/arm64/windows.c) gone the first drag never says "window at"; with RS_T gone the top
press moves the window instead of sizing it; with grab_quiet gone the still click on Calendar says "window at".
26.19.0: last, Blackcomb over the Terminal is resized, dragged to the menu bar and closed. With con_fit gone from pane_draw
(arch/arm64/pointer.c) the Terminal's text lands over the menu bar, and without fb_rect's clip the kernel crashes, as it
did on the board."""
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import time
from scratch import scratch_dir

if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
ROOT = Path(__file__).resolve().parents[2]
TMP = Path(scratch_dir("arm-windowgrab"))
subprocess.run(["make", "-s", "-C", str(ROOT / "arch/arm64"), "kernel8.elf"], check=True)
log = TMP / "uart"; sock = TMP / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
    "-nic", "none", "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
    "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
    "-serial", "file:" + str(log), "-qmp", "unix:" + str(sock) + ",server,nowait",
    "-kernel", str(ROOT / "arch/arm64/kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
s = None; f = None
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait(text, secs=10, after=0):
    for _ in range(int(secs * 10)):
        m = re.search(text, uart()[after:])
        if m: return m
        assert q.poll() is None, "QEMU exited"
        time.sleep(.1)
    raise AssertionError("timed out waiting for %r\n%s" % (text, uart()[-900:]))
try:
    wait("M2 input ready", 30)
    s = socket.socket(socket.AF_UNIX); s.settimeout(10); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, args=None):
        f.write(json.dumps({"execute": name, **({"arguments": args} if args else {})}) + "\n"); f.flush()
        while True:
            reply = json.loads(f.readline())
            assert "error" not in reply, reply
            if "return" in reply: return reply["return"]
    command("qmp_capabilities")
    shot = TMP / "size.ppm"; command("screendump", {"filename": str(shot)}); time.sleep(.3)
    W, H = map(int, open(shot, "rb").read().split(b"\n", 3)[1].split())
    S = 2 if H >= 1080 else 1
    def key(name, hold=50):
        command("send-key", {"keys": [{"type": "qcode", "data": name}], "hold-time": hold}); time.sleep(hold / 1000 + .15)
    def at(x, y):   # logical px
        command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": x * S * 32767 // (W - 1)}},
                                                {"type": "abs", "data": {"axis": "y", "value": y * S * 32767 // (H - 1)}}]}); time.sleep(.08)
    def button(down): command("input-send-event", {"events": [{"type": "btn", "data": {"down": down, "button": "left"}}]}); time.sleep(.12)
    def drag(x0, y0, x1, y1, n=8):
        at(x0, y0); time.sleep(.2); button(True)
        for i in range(1, n + 1): at(x0 + (x1 - x0) * i // n, y0 + (y1 - y0) * i // n)
        time.sleep(.3); button(False); time.sleep(.5)
    def frame(name, after=0):   # the frame from "M3c window NAME WxH at X,Y" (the content's place: the frame is 8 wider each side, 32 above)
        m = wait(r"M3c window %s (\d+)x(\d+) at (\d+),(\d+)\n" % name, 10, after)
        cw, ch, cx, cy = map(int, m.groups())
        return [cx - 8, cy - 32, cw + 16, ch + 40]
    def open_app(word, name):
        key("f1")
        for k in word: key(k)
        n = len(uart()); key("ret")
        return frame(name, n)
    base = len(uart())
    notes = open_app("notes", "notes"); time.sleep(1)
    cal = open_app("calendar", "calendar"); time.sleep(1)
    inside = lambda r, x, y: r[0] <= x < r[0] + r[2] and r[1] <= y < r[1] + r[3]
    ty = notes[1] + 15
    spots = [x for x in range(notes[0] + 90, notes[0] + notes[2] - 20, 4) if not inside(cal, x, ty)]
    assert spots, "Calendar covers all of Notes' title band: %r %r" % (notes, cal)
    x0 = spots[len(spots) // 2]

    n = len(uart()); drag(x0, ty, x0 - 60, ty - 20)
    wait("focus app\n", 3, n)
    m = wait(r"window at (\d+),(\d+)\n", 3, n)
    got = tuple(map(int, m.groups())); want = (notes[0] - 60, notes[1] - 20)
    assert got == want, "one press on Notes behind: window at %r, want %r (pressed at %d,%d; Calendar %r)\n%s" % (got, want, x0, ty, cal, uart()[n:][-700:])
    notes[0], notes[1] = want

    n = len(uart()); mx = notes[0] + notes[2] // 2; drag(mx, notes[1] + 1, mx, notes[1] + 31, 6)
    m = wait(r"window at (\d+),(\d+)\nwindow size (\d+)x(\d+)\n", 3, n)
    x, y, w, h = map(int, m.groups())
    assert (x, y, w, h) == (notes[0], notes[1] + 30, notes[2], notes[3] - 30), "top edge: %r, want %r" % ((x, y, w, h), (notes[0], notes[1] + 30, notes[2], notes[3] - 30))
    notes = [x, y, w, h]

    n = len(uart()); cx, cy = notes[0] + notes[2] - 2, notes[1] + 1; drag(cx, cy, cx + 20, cy + 20, 5)
    m = wait(r"window at (\d+),(\d+)\nwindow size (\d+)x(\d+)\n", 3, n)
    x, y, w, h = map(int, m.groups())
    assert (x, y, w, h) == (notes[0], notes[1] + 20, notes[2] + 20, notes[3] - 20), "top-right corner: %r, want %r" % ((x, y, w, h), (notes[0], notes[1] + 20, notes[2] + 20, notes[3] - 20))
    notes = [x, y, w, h]

    cpts = [(xx, cal[1] + 15) for xx in range(cal[0] + 90, cal[0] + cal[2] - 20, 4) if not inside(notes, xx, cal[1] + 15)]
    assert cpts, "Notes covers all of Calendar's title band"
    n = len(uart()); at(*cpts[len(cpts) // 2]); button(True); button(False); time.sleep(.6)
    wait("focus app\n", 3, n)
    assert "window at" not in uart()[n:], "a click on Calendar's title band that moved nothing said window at\n" + uart()[-400:]
    assert "EL0 fault" not in uart()[base:], "an app faulted\n" + uart()[-600:]

    # 26.19.0: the Terminal keeps its text inside its frame after another window used its place (the board crashed here)
    def red_dot():   # the front window's close dot: its first row's middle, top of the screen down
        command("screendump", {"filename": str(shot)}); time.sleep(.4)
        px = open(shot, "rb").read().split(b"\n", 3)[3]
        for yy in range(30 * S, (H * 3 // 4)):
            row = [xx for xx in range(W) if px[(yy * W + xx) * 3:(yy * W + xx) * 3 + 3] == b"\xff\x5f\x57"]
            if row: return (row[0] + row[-1]) // 2 // S, yy // S + 6
        raise AssertionError("no window with a red dot on screen")
    for _ in range(2): key("esc"); time.sleep(.4)
    n = len(uart()); key("f2"); wait("terminal open\n", 10, n); time.sleep(.5)
    for k in "help": key(k)
    key("ret"); time.sleep(1)   # words from its first row to its last
    def text_rows():   # the screen's pixels
        command("screendump", {"filename": str(shot)}); time.sleep(.4)
        return open(shot, "rb").read().split(b"\n", 3)[3]
    before = text_rows()
    key("f1"); n = len(uart())
    for k in "blackcomb": key(k)
    key("ret"); wait("browser open\n", 10, n); time.sleep(.5); key("esc")   # the address bar lets go of the keys
    wx, wy = red_dot(); wx -= 24; wy -= 16
    drag(wx + 200, wy + 1, wx + 200, wy + 141, 8)    # the top edge down 140: a new size
    m = wait(r"window at (\d+),(\d+)\nwindow size", 3, n); wy2 = int(m.group(2))
    drag(wx + 200, wy2 + 15, wx + 200, 46, 8)        # then up to the menu bar: further than the Terminal's text had above it
    n = len(uart()); key("esc"); wait("terminal open\n", 5, n); time.sleep(.8)
    assert "KERNEL CRASH" not in uart(), "closing Blackcomb drew the Terminal off the screen\n" + uart()[-600:]
    cx, cy = red_dot(); cx -= 24; cy -= 16
    after = text_rows()
    bar = lambda p: p[:W * 24 * S * 3]
    diff = sum(a != b for a, b in zip(bar(before), bar(after)))
    assert diff < 200, "the Terminal's text is over the menu bar (%d bytes changed)" % diff
    ink = sum(1 for yy in range((cy + 34) * S, (cy + 60) * S) for xx in range((cx + 8) * S, (cx + 200) * S) if sum(after[(yy * W + xx) * 3:(yy * W + xx) * 3 + 3]) < 250)
    assert ink > 20, "no text at the top of the Terminal's own frame at %d,%d (%d dark pixels)" % (cx, cy, ink)
    print("PASS: one press raises Notes from behind and drags it, its top edge and top-right corner resize it (bottom and left kept), "
          "a still click on Calendar's title raises it and says nothing moved, and the Terminal's text stays in its frame after a resized Blackcomb", flush=True)
except AssertionError as e:
    print("FAIL:", e, flush=True); sys.exit(1)
finally:
    if f: f.close()
    if s: s.close()
    if q.poll() is None: q.terminate()
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill(); q.wait()
    q.stderr.close()
