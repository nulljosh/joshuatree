#!/usr/bin/env python3
"""26.1.0, toward 27 (a real browser, part two): QuickJS runs on the Pi as the qjs app, and passes five of its own tests.
Builds the virt kernel, puts third_party/quickjs/tests (test_language, test_builtin, test_closure, test_loop, test_bigint;
QuickJS's own, unchanged) on the check card, and at the Terminal runs `userrun qjs -e "print(6*7)"` (it must print 42),
then `userrun qjs NAME.js` for each test: each must exit 0 with no "qjs: " exception line.
What it leans on: the 1920 KiB app window (uimg.h UIMG_MAX, main.c UP_ASTACK 0x200000; 896 KiB until 26.23.0), user/libc's malloc_usable_size,
gettimeofday, fenv and 128-bit divide (__udivti3, the bigint limbs), musl's hyperbolic and log1p/expm1/cbrt/hypot maths,
and user/qjs_pi.c's std.gc and os.setTimeout.
Discriminating: make libc.c's udivmod128 skip its long division (return 0 for wide numbers) and test_bigint fails; put
UIMG_MAX back to 384 KiB and the kernel does not link. Skips without the tools."""
import json, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
tests = root / "third_party/quickjs/tests"
NAMES = ["test_language.js", "test_builtin.js", "test_closure.js", "test_loop.js", "test_bigint.js"]
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-qjs"))
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
img = arch / "uapp_qjs.bin"
if not img.exists() or img.stat().st_size > 1920 * 1024: print("FAIL: uapp_qjs.bin missing or past 1920 KiB"); sys.exit(1)

card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode: print("FAIL: mtools could not make JT on the check card"); sys.exit(1)
for n in NAMES:
    if not (tests / n).exists() or mt("mcopy", "-o", str(tests / n), "::JT/" + n).returncode: print("FAIL: could not copy " + n); sys.exit(1)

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
SHIFT = {'"': "apostrophe", "_": "minus", "(": "9", ")": "0", "*": "8"}
started, results, fails = time.time(), [], []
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
    def run(line, secs):
        n = len(uart())
        for c in line:
            if c in SHIFT: key("shift", SHIFT[c])
            else: key(PLAIN.get(c, c))
        key("ret")
        done = wait_for(["M3c app qjs exit", "M3c app qjs stopped"], secs, n)
        time.sleep(0.5)
        return done, uart()[n:]
    key("f2")
    if not wait_for(["terminal open"], 15): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)
    done, out = run('userrun qjs -e "print(6*7)"', 60)
    lines = out.splitlines()
    if not (done and "42" in lines and "M3c app qjs exit 0" in out): fails.append("-e print(6*7): %r" % out[-600:])
    else: results.append("-e")
    for n in NAMES:
        t0 = time.time()
        done, out = run("userrun qjs " + n, 600)
        bad = [l for l in out.splitlines() if l.startswith("qjs: ") or "fault" in l]
        if done and "M3c app qjs exit 0" in out and not bad: results.append("%s %d s" % (n, time.time() - t0))
        else: fails.append("%s: %s" % (n, "\n".join(l for l in out.splitlines() if not l.startswith(("key ", "M3c svc", "spotlight")))[-1500:]))
finally:
    q.kill(); q.wait()
if fails:
    print("\n".join(fails)); print("FAIL: QuickJS did not pass on the Pi (%d of %d passed)" % (len(results), len(NAMES) + 1)); sys.exit(1)
print("PASS: QuickJS runs on the Pi as qjs (%d KiB): -e printed 42, and %s pass, in %d s" % (img.stat().st_size // 1024, ", ".join(results[1:]), time.time() - started))
