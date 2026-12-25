#!/usr/bin/env python3
"""30.40.0: Voxel, the block-building game (user/voxel.c), plays on the Pi.

Boots the Pi build headless and opens Voxel from Spotlight at EL0. x digs the block at the crosshair and c builds one there,
each read back from the UART and each changing the picture; standing still changes nothing; Esc closes it with exit 0.
QEMU, a virtio keyboard and screendumps; no network. Its rules are held on the host: tools/checks/voxel-host-check.sh.
Discriminating: drop voxel from user_apps (userapps.S) or from game_names (windows.c) and it never opens."""
import json, os, shutil, socket, subprocess, sys, tempfile, time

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
def wait(needle, secs=15):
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
    def view():   # the middle of the screen, inside the window and clear of the menu bar's clock
        command({"execute": "screendump", "arguments": {"filename": tmp + "/s.ppm"}})
        head, size, _, data = open(tmp + "/s.ppm", "rb").read().split(b"\n", 3)
        w, h = map(int, size.split())
        return b"".join(data[(y * w + w // 3) * 3:(y * w + w * 2 // 3) * 3] for y in range(h // 6, h * 2 // 3))
    command({"execute": "qmp_capabilities"})
    key("f1")
    for k in "voxel": key(k)
    key("ret")
    ok(wait("voxel: ready") and wait("M3c window voxel first frame"), "Voxel opens from Spotlight and draws")
    time.sleep(2); start = view()
    ok(len({start[i:i + 3] for i in range(0, len(start), 3)}) > 20, "the island is drawn in many shades")
    time.sleep(1); ok(view() == start, "standing still changes nothing")
    key("x"); ok(wait("voxel: dug"), "x digs a block")
    time.sleep(2); hole = view(); ok(hole != start, "the hole is on the screen")
    key("7"); key("c"); ok(wait("voxel: built"), "c builds a block")
    time.sleep(2); ok(view() != hole, "the new block is on the screen")
    key("esc")
    ok(wait("voxel: closed") and wait("M3c app voxel exit 0"), "Esc closes it")
    ok("KERNEL CRASH" not in uart() and "M3c app voxel stopped" not in uart(), "no fault")
finally:
    q.kill(); q.wait(); shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); print(uart()[-1500:]); sys.exit(1)
print("PASS: Voxel opens from Spotlight on the Pi, digs and builds at the crosshair, draws both, and closes on Esc")
