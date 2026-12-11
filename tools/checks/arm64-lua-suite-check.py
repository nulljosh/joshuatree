#!/usr/bin/env python3
"""22.2.0, the gate of 23 (Ports): Lua 5.4.7's own test suite passes on the Pi. Builds the virt kernel, puts every file of
third_party/lua/testes (lua-5.4.7-tests from lua.org, unchanged) on the check card under its long name, and at the
Terminal runs `userrun lua -e "_port=true _soft=true" all.lua`: the suite's own driver, in its portable mode (no C test
library, no shell) and its soft mode (the size the suite gives machines without a lot of memory; an app has 27 MiB). It
must reach "final OK !!!" and exit 0.
What it leans on: drivers/fat.c finding files by long name, 64 KB opens and 32 descriptors (arch/arm64/ufile.c), two
descriptors on one file seeing each other's writes, empty files opening, a 1 MiB app stack (main.c APP_STACK_PAGES),
user/libc's "./" paths, getenv("PATH"), and LUAI_MAXSTACK at 200000 (luaconf.h, JT_LUA).
Discriminating: put APP_STACK_PAGES back to 16 and calls.lua faults; make ufile.c's refresh() return at once and files.lua
fails at line 678; drop the long-name match in find_entry_in and all.lua is not found. Skips without the tools."""
import json, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
tests = root / "third_party/lua/testes"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-lua-suite"))
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)

card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode: print("FAIL: mtools could not make JT on the check card"); sys.exit(1)
names = sorted(p.name for p in tests.glob("*.lua"))
if "all.lua" not in names or len(names) < 30: print("FAIL: third_party/lua/testes lost files: %s" % names); sys.exit(1)
for n in names:
    if mt("mcopy", "-o", str(tests / n), "::JT/" + n).returncode: print("FAIL: mtools could not copy " + n); sys.exit(1)

log, sock = tmp / "uart", tmp / "qmp"
for p in (log, sock):
    if p.exists(): p.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(texts, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        u = uart()[after:]
        if any(t in u for t in texts): return True
        if q.poll() is not None: return False
        time.sleep(0.5)
    return False
PLAIN = {" ": "spc", ".": "dot", "-": "minus", "=": "equal"}
started = time.time()
try:
    if not wait_for(["M2 input ready"], 60): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.1)
    key("f2")
    if not wait_for(["terminal open"], 15): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)
    n = len(uart())
    for c in 'userrun lua -e "_port=true _soft=true" all.lua':
        if c in ('"', "_"): key("shift", {'"': "apostrophe", "_": "minus"}[c])
        else: key(PLAIN.get(c, c))
    key("ret")
    done = wait_for(["M3c app lua exit", "M3c app lua stopped"], 1200, n)
    time.sleep(1)
    out = uart()[n:]
finally:
    q.kill(); q.wait()
files = [l.split("'")[1] for l in out.splitlines() if l.startswith("***** FILE '")]
ok = done and "final OK !!!" in out and "M3c app lua exit 0" in out
if not ok:
    tail = "\n".join(l for l in out.splitlines() if not l.startswith(("key ", "M3c svc", "spotlight")))[-2500:]
    print(tail)
    print("FAIL: Lua's test suite did not finish OK on the Pi (last file %s)" % (files[-1] if files else "none")); sys.exit(1)
print("PASS: Lua 5.4.7's own test suite passes on the Pi: all.lua ran %d files (%s ... %s) to \"final OK !!!\" in %d s" % (len(files), files[0], files[-1], time.time() - started))
