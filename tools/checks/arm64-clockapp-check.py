#!/usr/bin/env python3
"""30.27.0: the Pi's Clock has a stopwatch with laps and quick timers, as the real Clock app does (nulljosh/tocks).

Boots the Pi build headless, opens Clock from Spotlight and types at it: Space starts the stopwatch, L takes a lap, Space
stops it, 3 starts a three minute timer, Backspace stops the timer, R clears the stopwatch, Esc closes. Each is read back
from the UART, the stopped time must be about the time that went by, and the window must have drawn the new lines.
QEMU, a virtio keyboard and a screendump; no network and no paid call."""
import json, os, re, shutil, socket, subprocess, sys, tempfile, time

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
if subprocess.run(["make", "-C", arch, "kernel8.elf"], capture_output=True, text=True, timeout=900).returncode:
    raise SystemExit("FAIL: make -C arch/arm64 kernel8.elf failed")
tmp = tempfile.mkdtemp(); log = tmp + "/uart"; sock = tmp + "/qmp"; fails = []
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-display", "none",
                      "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: open(log, errors="replace").read() if os.path.exists(log) else ""
def wait(needle, secs=6):
    for _ in range(int(secs * 20)):
        if needle in uart(): return True
        time.sleep(.05)
    return False
def ok(cond, what):
    print(("  ok: " if cond else "  FAIL: ") + what)
    if not cond: fails.append(what)
try:
    if not wait("M1c fb ok", 60): raise SystemExit("FAIL: the desktop did not come up")
    time.sleep(.5)
    s_ = socket.socket(socket.AF_UNIX); s_.settimeout(10); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    def command(c):
        f.write(json.dumps(c) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "error" in r: raise AssertionError(r)
            if "return" in r: return
    def key(k):
        command({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k}], "hold-time": 50}}); time.sleep(.12)
    def shot(name):
        command({"execute": "screendump", "arguments": {"filename": tmp + "/" + name}}); return open(tmp + "/" + name, "rb").read()
    command({"execute": "qmp_capabilities"})
    key("f1")
    for k in "clock": key(k)
    key("ret")
    ok(wait("clock open"), "Clock opens from Spotlight")
    time.sleep(.3); before = shot("a.ppm")
    key("spc"); t0 = time.time()
    ok(wait("clock: stopwatch started 0:00.0"), "Space starts the stopwatch at zero")
    time.sleep(1.2); key("l")
    ok(wait("clock: lap "), "L takes a lap while it runs")
    time.sleep(.8); running = shot("b.ppm"); key("spc"); took = time.time() - t0
    ok(wait("clock: stopwatch stopped "), "Space stops it")
    m = re.search(r"clock: stopwatch stopped (\d+):(\d\d)\.(\d)", uart()); lap = re.search(r"clock: lap (\d+):(\d\d)\.(\d)", uart())
    read = lambda g: int(g.group(1)) * 60 + int(g.group(2)) + int(g.group(3)) / 10 if g else -1
    print("  stopped at %.1f s after %.1f s on the wall, lap %.1f s" % (read(m), took, read(lap)))
    ok(m and 1.5 <= read(m) <= took + 1.5, "the stopped time is the time that went by (a virtual clock may run slow, never fast)")
    ok(lap and 0.5 <= read(lap) < read(m), "the lap is shorter than the whole run")
    ok(running != before, "the window drew the running stopwatch")
    time.sleep(.6); stopped = shot("c.ppm"); time.sleep(.6)
    ok(shot("d.ppm") == stopped, "a stopped stopwatch stands still on the screen")
    key("3")
    ok(wait("clock: timer 3 min"), "3 starts a three minute timer")
    time.sleep(.4); ok(shot("e.ppm") != stopped, "the timer's line is drawn")
    key("backspace")
    ok(wait("clock: timer stopped"), "Backspace stops the timer")
    key("r")
    ok(wait("clock: stopwatch reset"), "R clears the stopwatch")
    key("l"); time.sleep(.3)
    ok(uart().count("clock: lap ") == 1, "L does nothing while it is stopped")
    key("esc")
    ok(wait("clock closed"), "Esc still closes Clock")
    ok("KERNEL CRASH" not in uart() and "Synchronous" not in uart(), "no kernel crash")
finally:
    q.kill(); q.wait(); shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: the Pi's Clock runs a stopwatch with laps and quick timers from the keyboard, draws them, and still closes on Esc")
