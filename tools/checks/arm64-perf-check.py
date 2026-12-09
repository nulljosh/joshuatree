#!/usr/bin/env python3
"""15.4.0, the kernel benchmark on ARM (arch/arm64/perf.c, the `perf` command).

QEMU virt with a card: `perf` typed in the Terminal prints boot_to_desktop, heap_alloc_free, memcpy and disk_read, each
a positive number in its unit, and says context_switch is n/a (no kernel threads to switch between). The numbers move with the host; the board's are
in docs/TESTING.md once Joshua runs it there.

Skips (exit 0) when clang, ld.lld or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-perf-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, subprocess, sys, time
from pathlib import Path
from scratch import scratch_dir
sys.path.insert(0, str(Path(__file__).resolve().parent))
import sdcard

ROOT = Path(__file__).resolve().parents[2]
ARCH = ROOT / "arch/arm64"
TMP = Path(scratch_dir("arm64-perf"))
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 missing"); sys.exit(0)

subprocess.run(["make", "-s", "-C", str(ARCH), "kernel8.elf"], check=True, capture_output=True)
card, log, qmp = TMP / "card.img", TMP / "uart", TMP / "qmp"
for f in (card, log, qmp):
    if f.exists(): f.unlink()
sdcard.build_card(str(card), False)
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "virtio-keyboard-device", "-device", "ramfb",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % qmp, "-kernel", str(ARCH / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        time.sleep(0.1)
    return False
try:
    assert wait_for("M2 input ready", 90) and wait_for("sd fat32 partition at block 2048", 40) and wait_for("dock dots", 40), "virt did not boot: " + uart()[-400:]
    time.sleep(1)
    s = socket.socket(socket.AF_UNIX); s.settimeout(20); s.connect(str(qmp)); f = s.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    def key(*k): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.1)
    cmd("qmp_capabilities")
    key("f2"); wait_for("terminal open", 10)
    n = len(uart())
    for ch in "perf": key(ch)
    key("ret")
    ok = wait_for("perf: disk_read", 30, n)
    out = uart()[n:]
finally:
    q.kill(); q.wait()
assert ok, "perf never printed its disk line: " + out[-600:]
fails = []
for name, unit in (("boot_to_desktop", "ms"), ("heap_alloc_free", "ns/op"), ("memcpy", "MB/s"), ("disk_read", "KB/s")):
    m = re.search(r"^perf: %s (\d+) %s$" % (name, re.escape(unit)), out, re.M)
    v = int(m.group(1)) if m else 0
    print("  %s: %s %s %s" % ("ok" if v > 0 else "FAIL", name, v, unit))
    if v <= 0: fails.append(name)
if "perf: context_switch n/a" not in out: fails.append("context_switch line")
if "KERNEL CRASH" in uart(): fails.append("crash")
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: `perf` on ARM prints boot to desktop, heap, memcpy and card read speed as positive numbers, and says context switch is n/a")
