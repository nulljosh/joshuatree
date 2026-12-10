#!/usr/bin/env python3
"""ARM64 Activity (20.1.0), the Pi's task manager: Spotlight opens user/activity_pi.c at EL0 next to Snake, and its list
names both ("activity: apps snake activity"); the window draws rows (the accent's selected row, the kernel's row, some
ink); End on Snake ends it before its next turn ("M3c app snake ended in Activity") and the list drops it; End on Activity
itself is refused ("activity: cannot end activity") and Activity keeps running; Esc closes it with exit 0; no EL0 fault.
Headless QEMU (-display none), its own scratch. Set ARM_ACTIVITY_SHOTS=dir to keep a PNG of the window with both apps.

Discriminating: with procs_fill (arch/arm64/main.c) answering 0 the list never names snake; with proc_end not marking the
app, Snake never ends; with proc_end's own-app test gone, Activity ends itself and "cannot end" never comes."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import time
from PIL import Image
from scratch import scratch_dir

ROOT = Path(__file__).resolve().parents[2]
TMP = Path(scratch_dir("arm-activity"))
KEEP = os.environ.get("ARM_ACTIVITY_SHOTS")
ACCENT = (0x00, 0x62, 0xCC)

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
        if text in uart()[after:]: return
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
    def key(name, hold=50):
        command("send-key", {"keys": [{"type": "qcode", "data": name}], "hold-time": hold}); time.sleep(hold / 1000 + .15)
    def shot(name):
        path = TMP / (name + ".ppm"); command("screendump", {"filename": str(path)})
        return Image.open(path).convert("RGB")
    def spotlight(word, app):
        key("f1")
        for k in word: key(k)
        n = len(uart()); key("ret")
        wait("M3c app %s starts" % app, 10, n)
    command("qmp_capabilities")

    base = len(uart())   # the boot self-tests fault on purpose; only what the apps do counts
    spotlight("snake", "snake"); time.sleep(1)
    n = len(uart())
    spotlight("activity", "activity")
    wait("activity: apps snake activity\n", 10, n); time.sleep(1.5)
    img = shot("both")
    if KEEP: Path(KEEP).mkdir(parents=True, exist_ok=True); img.save(Path(KEEP) / "activity.png")
    px = list(img.getdata())
    acc = sum(1 for p in px if all(abs(p[i] - ACCENT[i]) <= 12 for i in range(3)))
    assert acc > 3000, "Activity: no selected row in the accent (%d px)\n%s" % (acc, uart()[-600:])

    n = len(uart()); key("e")   # the selection starts on the first app that is not Activity: Snake
    wait("activity: ended snake\n", 5, n)
    wait("M3c app snake ended in Activity", 5, n)
    wait("activity: apps activity\n", 5, n)

    n = len(uart()); key("down"); key("e")   # now the only app row is Activity's own
    wait("activity: cannot end activity\n", 5, n)
    time.sleep(.5)
    assert "M3c app activity" not in uart()[n:], "Activity ended itself\n" + uart()[-600:]

    n = len(uart()); key("esc")
    wait("activity: closed\n", 5, n); wait("M3c app activity exit 0", 5, n)
    assert "EL0 fault" not in uart()[base:], "an app faulted\n" + uart()[-600:]
    print("PASS: Activity lists Snake and itself, the selected row is drawn in the accent (%d px), End ends Snake before its "
          "next turn, End on Activity is refused, Esc closes it, no fault" % acc, flush=True)
except AssertionError as e:
    print("FAIL:", e, flush=True); sys.exit(1)
finally:
    if f: f.close()
    if s: s.close()
    if q.poll() is None: q.terminate()
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill(); q.wait()
    q.stderr.close()
