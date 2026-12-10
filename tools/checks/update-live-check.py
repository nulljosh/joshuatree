#!/usr/bin/env python3
"""20.0.1: `update` against the real release on GitHub, the way a Pi on an older version meets it. Builds a kernel from
SRC (a checkout of any tag, the repo by default) with Joshua's own keys and the real UPDATE_BASE and UPDATE_DL, as
JT_VERSION (16.0.0 by default, what the test card in the Pi runs), boots it in QEMU with tools/checks/sdcard.py's card,
types `update` then `update install` in the Terminal and reads what it says. Passes when the latest release is staged
on the card byte for byte: KERNEL8.NEW is the release's kernel8.img and KERNEL8.SIG its kernel8.sig.
It talks to github.com, so it runs from update-live.yml, never on the PR path.
JT_KFLAGS adds kernel flags: update-live.yml builds one at 1080p with HEAP_RAMFB, so QEMU's ramfb comes on top of the heap
a Pi has, as on a Pi with a 1080p or 4K screen. 20.0.2: there a 16 MiB heap left under 6 MiB in one piece and `update install`
said "the image could not be fetched"; the 32 MiB heap holds it. Discriminating: HEAP_SIZE=16 MiB plus HEAP_RAMFB fails the same way.
Usage: tools/checks/update-live-check.py [SRC] [JT_VERSION]
"""
import json, os, shutil, socket, subprocess, sys, time, urllib.request
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
src = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root
ver = sys.argv[2] if len(sys.argv) > 2 else "16.0.0"
arch = src / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mtype", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("update-live"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]), flush=True)
    if not ok: fails.append(name)

def fetch(url):
    with urllib.request.urlopen(url, timeout=60) as r: return r.read()
latest = fetch("https://github.com/nulljosh/joshuatree/releases/latest/download/version.txt").decode().split("\n")[0].strip()
img = fetch("https://github.com/nulljosh/joshuatree/releases/download/%s/kernel8.img" % latest)
sig = fetch("https://github.com/nulljosh/joshuatree/releases/download/%s/kernel8.sig" % latest)
print("release %s: kernel8.img %d bytes, kernel8.sig %d bytes; building %s as %s" % (latest, len(img), len(sig), src, ver), flush=True)

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
kflags = os.environ.get("JT_KFLAGS", "")   # e.g. a Pi-sized screen: -DFB_BOOT_W=1920 -DFB_BOOT_H=1080 and the heap grown by the ramfb it holds
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf", "JT_VERSION=" + ver] + (["KFLAGS=" + kflags] if kflags else []), capture_output=True, text=True, timeout=1500)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: the kernel did not build"); sys.exit(1)
elf = tmp / "kernel.elf"; shutil.copy(arch / "kernel8.elf", elf)

card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *map(str, a[1:])], capture_output=True, env=MT)
mt("mmd", "::JT")

log, sock = tmp / "uart", tmp / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:%s" % log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(elf)],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(texts, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        u = uart()[after:]
        if any(t in u for t in texts): return True
        if q.poll() is not None: return False
        time.sleep(0.2)
    return False
f = None
def command(name, **a):
    f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
    while True:
        rr = json.loads(f.readline())
        if "return" in rr or "error" in rr: return rr
def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
def say(t, until, secs):
    n = len(uart())
    for ch in t: key({" ": "spc"}.get(ch, ch))
    key("ret"); t0 = time.time(); wait_for(until, secs, n); time.sleep(1.0)
    return uart()[n:], time.time() - t0

try:
    if not wait_for(["M2 input ready"], 90): raise SystemExit("FAIL: did not boot: %r" % uart()[-900:])
    check("it got an address", wait_for(["net dhcp 10.0.2.15"], 60), uart()[-600:])
    time.sleep(1.0)
    s = socket.socket(socket.AF_UNIX); s.settimeout(60); s.connect(str(sock)); f = s.makefile("rw"); f.readline(); command("qmp_capabilities")
    key("f2"); wait_for(["terminal open"], 15); time.sleep(0.5)
    out, secs = say("mem", ["heap", "Heap", "pages"], 20)
    print("--- mem ---\n%s" % out.strip()[-800:], flush=True)
    out, secs = say("update", ["update: "], 180)
    print("--- update (%.0f s) ---\n%s" % (secs, out.strip()[-1500:]), flush=True)
    check("update says %s is out" % latest, ("update: %s is out" % latest) in out, out)
    out, secs = say("update install", ["restarting into", "update: the", "update: no", "update: this", "update: run", "update: CONFIG"], 900)
    print("--- update install (%.0f s) ---\n%s" % (secs, out.strip()[-1500:]), flush=True)
    check("update install stages %s and restarts" % latest, ("restarting into %s" % latest) in out, out)
    time.sleep(2.0)
finally:
    if q.poll() is None: q.kill()
    q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
new = mt("mtype", "::KERNEL8.NEW").stdout
check("KERNEL8.NEW is the release's kernel8.img, byte for byte (%d of %d bytes)" % (len(new), len(img)), new == img)
check("KERNEL8.SIG is its kernel8.sig", mt("mtype", "::KERNEL8.SIG").stdout == sig)
print("--- heap/oom lines ---\n" + "\n".join(l for l in uart().splitlines() if "oom" in l.lower() or "heap" in l.lower())[-800:])
if fails: print("FAIL: %d of the live update checks" % len(fails)); sys.exit(1)
print("PASS: a %s kernel takes %s from GitHub with update" % (ver, latest))
