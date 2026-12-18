#!/usr/bin/env python3
"""22.1.0, toward 23's ports: Lua 5.4.7 runs on the Pi as the lua app, built unchanged on user/libc (stdio, malloc,
exact float text, setjmp, time) and musl's maths. Builds the virt kernel, puts tools/checks/lua/T.LUA on the check card
(sdcard.py, mtools) and, headless, at the Terminal:
  1. `userrun lua -v` prints Lua's banner and exits 0.
  2. `userrun lua -e "print(2^10, 7 // 2, #arg)"` splits the quoted words like a shell and prints `1024.0  3  2` (no script: arg holds -e and the chunk).
  3. `userrun lua T.LUA` runs the script: exact %.14g/%.17g/%e/%f text, the musl maths to 14 digits (the line Python
     prints for the same values), pcall and error through setjmp, sort, coroutines, utf8, string.pack, a 1 MB string and
     20000 tables given back by the collector, a file written, read back, seeked and removed, os.time (mktime) and os.date. Every
     one of its 20 tests passes and it exits 0.
Discriminating: make fmt.c's __jt_round round half up and the fmt line changes; drop setjmp.S's d8-d15 saves and pcall
returns garbage floats; make malloc's free a no-op and the gc test fails. Skips without clang, ld.lld, QEMU or mtools."""
import json, math, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-lua"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)

r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
size = (arch / "uapp_lua.bin").stat().st_size
check("the lua image fits an app's 1920 KiB", size <= 1920 * 1024, size)

card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode or mt("mcopy", "-o", str(root / "tools/checks/lua/T.LUA"), "::JT/T.LUA").returncode:
    print("FAIL: mtools could not put T.LUA on the check card"); sys.exit(1)

log, sock = tmp / "uart", tmp / "qmp"
for p in (log, sock):
    if p.exists(): p.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        if q.poll() is not None: return False
        time.sleep(0.1)
    return False
SHIFT = {'"': "apostrophe", "(": "9", ")": "0", "^": "6", "#": "3"}
PLAIN = {" ": "spc", ".": "dot", "-": "minus", ",": "comma", "/": "slash"}
try:
    if not wait_for("M2 input ready", 60): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.1)
    def run(line, secs=60):
        n = len(uart())
        for c in line:
            if c in SHIFT: key("shift", SHIFT[c])
            elif c.isupper(): key("shift", c.lower())
            else: key(PLAIN.get(c, c))
        key("ret")
        wait_for("userrun lua: exit", secs, n)
        time.sleep(0.3)
        return "\n".join(l for l in uart()[n:].splitlines() if not l.startswith(("key ", "M3c svc")))
    key("f2")
    if not wait_for("terminal open", 15): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)
    out = run("userrun lua -v")
    check("lua -v prints the banner and exits 0", "Lua 5.4.7  Copyright (C) 1994-2024 Lua.org, PUC-Rio" in out and "userrun lua: exit 0" in out, out)
    out = run('userrun lua -e "print(2^10, 7 // 2, #arg)"')
    check("lua -e takes the quoted chunk as one word", "1024.0\t3\t2" in out and "userrun lua: exit 0" in out, out)
    out = run("userrun lua T.LUA", 120)
    want_fmt = "fmt %.14g %.14g %.17g %g %.3f %e" % (0.1, 1 / 3, 0.1, 1e300, 2.0005, 5e-324)
    want_math = "math %.14g %.14g %.14g %.14g %.14g" % (math.sin(1), math.exp(1), math.log(10), math.atan2(1, 2), 2 ** 0.5)
    check("floats print exactly what the host's printf prints", want_fmt in out, out)
    check("musl's maths agree with the host's to 14 digits", want_math in out, out)
    check("all 20 of T.LUA's tests pass and it exits 0", "lua: 20 of 20 passed" in out and "lua: FAILED" not in out and "userrun lua: exit 0" in out, out)
finally:
    q.kill(); q.wait()
if fails:
    print("FAIL: %d of the lua checks failed" % len(fails)); sys.exit(1)
print("PASS: Lua 5.4.7 runs on the Pi: the banner, a quoted -e chunk, and a script of 19 libc tests with exact float text")
