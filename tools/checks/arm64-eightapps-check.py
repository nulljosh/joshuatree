#!/usr/bin/env python3
"""ARM64 runs eight apps at once (40.5.0), and opening a window ends none of them (40.6.0). Built for the checks' QEMU as
eight-kernel8.elf with 512 MiB: six apps open one after another through Spotlight and each must get a window, then Calculator,
Blackcomb, Brick and Clock open and none of the apps may end. With app_kill back in browser_open, brick_open, calc_open or
clock_open the apps end. Skips without clang, ld.lld or QEMU."""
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
TMP = Path(scratch_dir("arm-eightapps"))
subprocess.run(["make", "-s", "-C", str(ROOT / "arch/arm64"), "eight-kernel8.elf"], check=True)
log = TMP / "uart"; sock = TMP / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "512",
    "-nic", "none", "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
    "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
    "-serial", "file:" + str(log), "-qmp", "unix:" + str(sock) + ",server,nowait",
    "-kernel", str(ROOT / "arch/arm64/eight-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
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
    apps = ("notes", "calendar", "stocks", "weather", "chess", "snake")
    for name in apps:
        open_app(name, name); time.sleep(1)
    print("PASS: six apps open at once, each with a window of its own (40.5.0, four until then)")
    for word, said in (("calculator", "calc open"), ("blackcomb", "browser open"), ("brick", "brick open"), ("clock", "clock open")):
        key("f1")
        for k in word: key(k)
        n = len(uart()); key("ret"); wait(said, 15, n); time.sleep(1)
    n = len(uart())
    command("send-key", {"keys": [{"type": "qcode", "data": "meta_l"}, {"type": "qcode", "data": "w"}], "hold-time": 80})
    wait("clock closed", 10, n); time.sleep(1)
    for name in ("notes", "snake"):   # still open: its window comes forward, no second start
        n = len(uart()); key("f1")
        for k in name: key(k)
        key("ret"); wait("focus app", 10, n); time.sleep(1)
        assert len(re.findall(r"M3c window %s \d+x\d+ at " % name, uart())) == 1, name + " was started again\n" + uart()[-900:]
    ended = re.search(r".*(closed for|M3c app swap|calc closed).*", uart())
    assert not ended, "opening a window closed another: " + ended.group(0)
    print("PASS: Calculator, Blackcomb, Brick and Clock open over six apps and none of them ends (40.6.0)")
finally:
    q.kill(); q.wait()
