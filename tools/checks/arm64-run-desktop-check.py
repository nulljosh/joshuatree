#!/usr/bin/env python3
"""20.0.3, the desktop on this computer: `make -C arch/arm64 run-desktop` is the one command that boots the whole Pi
desktop in a QEMU window, so this runs exactly that target with no window (DESKTOP_DISPLAY=none) and its own card:
1. the desktop comes up (`M2 input ready`) with the network (`net dhcp`),
2. the card is read: no `sd FAIL`, and a card the target made itself (build_card, a partitioned FAT32),
3. the screen is 1920 x 1080 (a QMP screendump through DESKTOP_EXTRA) and not blank,
4. no `oom` and no kernel crash with the 1080p ramfb in the heap (HEAP_RAMFB, 20.0.2).
Discriminating: take run-desktop out of the Makefile and (1) fails; give it a raw FAT card with no partition table
and (2) fails (`sd FAIL partition runs past the disk`, as the first try on this Mac did). Skips (exit 0) when clang's aarch64 target, ld.lld or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-run-desktop-check.py   (from the repo root)
"""
import json, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-run-desktop"))
card, sock, dump = tmp / "desktop.card", tmp / "qmp.sock", tmp / "screen.ppm"

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)

b = subprocess.run(["make", "-s", "-C", str(arch), "desktop-kernel8.elf"], capture_output=True, text=True)
if b.returncode: print(b.stderr[-2000:]); sys.exit("FAIL: desktop-kernel8.elf did not build")
log = open(tmp / "uart", "w")
q = subprocess.Popen(["make", "-s", "-C", str(arch), "run-desktop", "DESKTOP_DISPLAY=none", "DESKTOP_CARD=%s" % card,
                      "DESKTOP_EXTRA=-qmp unix:%s,server,nowait" % sock], stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                     start_new_session=True)
def uart(): return open(tmp / "uart", errors="replace").read()
def wait_for(text, secs):
    t0 = time.time()
    while time.time() - t0 < secs:
        if text in uart(): return True
        time.sleep(0.25)
    return False
try:
    check("run-desktop boots the desktop", wait_for("M2 input ready", 120), uart()[-1500:])
    check("... with the network", wait_for("net dhcp ", 30), uart()[-600:])
    time.sleep(4)
    check("the card is the target's own (desktop.card, made by build_card)", card.exists() and card.stat().st_size > 1 << 20)
    check("the card is read: no sd FAIL", "sd FAIL" not in uart() and "sd virtio disk" in uart(), [l for l in uart().splitlines() if l.startswith("sd ")])
    s = socket.socket(socket.AF_UNIX); s.connect(str(sock)); f = s.makefile("rw")
    f.readline(); f.write(json.dumps({"execute": "qmp_capabilities"}) + "\n"); f.flush(); f.readline()
    f.write(json.dumps({"execute": "screendump", "arguments": {"filename": str(dump)}}) + "\n"); f.flush(); f.readline()
    time.sleep(1)
    data = dump.read_bytes() if dump.exists() else b""
    head = data.split(b"\n", 3)
    size = head[1].split() if len(head) > 2 else []
    check("the screen is 1920 x 1080", size == [b"1920", b"1080"], size)
    px = head[3] if len(head) > 3 else b""
    check("the screen is drawn, not one colour", len(set(px[i:i + 3] for i in range(0, len(px), 3 * 997))) > 20)
    check("no oom, no kernel crash", "oom" not in uart() and "KERNEL CRASH" not in uart(), uart()[-600:])
finally:
    try: os.killpg(q.pid, 9)
    except ProcessLookupError: pass
    q.wait()

if fails: sys.exit("FAIL: run-desktop: " + ", ".join(fails))
print("PASS: make run-desktop boots the 1080p desktop with the network and its own card, no oom")
