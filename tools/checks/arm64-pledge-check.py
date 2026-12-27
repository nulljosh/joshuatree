#!/usr/bin/env python3
"""23.1.0, toward 24's locked memory: an app that tries every way out of its box finds each one shut. Builds the virt kernel and
tools/checks/pledge/escape.c with the app SDK (tools/mkapp.sh), puts ESCAPE.APP on the check card and, headless, at the Terminal:
  1. `userrun escape wx`: two instructions written into its data and jumped to. An instruction abort; it never prints ESCAPED.
  2. `userrun escape heap`: the same in a fresh heap page.
  3. `userrun escape code`: a write over its own first instruction. A data abort, permission fault.
  4. `userrun escape veil`: unveil "ESC" rwc and "ESC/RO" r, then a path outside them (-ENOENT), a name that only starts
     with ESC (-ENOENT), the root listing (-ENOENT), a write, an open to write and an unlink under the read-only folder
     (-EACCES), a lower-case path (found), bad perms and ".." (-EINVAL), and after the lock, unveil again (-EPERM).
     Every answer as expected, exit 0.
  5. `userrun escape pledge`: promises only reading, asks for the rest back (-EPERM), then opens a file to write. The
     kernel ends it (`M24 pledge: escape made call 5`) before the open runs: PLEDGE.TXT is never made.
  6. `userrun escape inet`: promises nothing, then connect. Ended the same way, call 412.
  6b. `userrun escape mic` (30.62.0): a card app with every promise asks to listen. Ended: call 424 is in no card app's promises.
  7. (23.2.0, ASLR) `userrun escape where` four times: its code, a stack address and its heap base each take more than
     one value, page aligned for code and heap, every one inside the slots main.c's aslr_pick allows.
  8. (24.0.0) every built-in app runs under the promises its own code names: `userrun lua -v` loads as
     `M24 promises lua: rpath wpath cpath` (no ui, no inet, no proc) and still prints its banner; the card app escape
     loads with `all`; `userrun mines` (a game) loads with `ui` alone and opens its window.
Discriminating: drop exc_el0_sync's pledge_need test and 5 and 6 print ESCAPED; make aslr_pick return before it picks and 7 fails; make veil_check return 0 and 4 fails;
map the app's data pages without UXN and 1 runs the code. Skips without clang, ld.lld, QEMU or mtools."""
import json, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-pledge"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)

r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
mk = subprocess.run([str(root / "tools/mkapp.sh"), str(root / "tools/checks/pledge/escape.c"), str(tmp / "ESCAPE.APP")], capture_output=True, text=True, timeout=300)
if mk.returncode: print(mk.stdout + mk.stderr); print("FAIL: tools/mkapp.sh could not build escape.c"); sys.exit(1)
card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode or mt("mmd", "::JT/APPS").returncode or mt("mcopy", "-o", str(tmp / "ESCAPE.APP"), "::JT/APPS/ESCAPE.APP").returncode:
    print("FAIL: mtools could not put ESCAPE.APP on the check card"); sys.exit(1)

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
    def run(mode):
        n = len(uart())
        for c in "userrun escape " + mode: key({" ": "spc"}.get(c, c))
        key("ret")
        wait_for("M3c app escape ", 30, n)
        time.sleep(0.5)
        return "\n".join(l for l in uart()[n:].splitlines() if not l.startswith(("key ", "M3c svc")))
    key("f2")
    if not wait_for("terminal open", 15): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)
    out = run("wx")
    check("a jump into its data is an instruction abort", "jumping to data" in out and "M3 EL0 fault: instruction abort, permission fault" in out and "ESCAPED" not in out, out)
    out = run("heap")
    check("a jump into its heap is an instruction abort", "jumping to heap" in out and "M3 EL0 fault: instruction abort" in out and "ESCAPED" not in out, out)
    out = run("code")
    check("a write over its own code is a permission fault", "writing over _start" in out and "M3 EL0 fault: data abort, permission fault" in out and "ESCAPED" not in out, out)
    out = run("veil")
    check("unveil: every path outside, every missing perm and every later unveil refused", "escape: veil every answer as expected" in out and "WRONG" not in out and "M3c app escape exit 0" in out, out)
    out = run("pledge")
    check("pledge: the rest is not given back, and an open to write ends it before it runs",
          "pledge everything back -> -1 ok" in out and "opening a file to write" in out and "M24 pledge: escape made call 5, which it had given up" in out and "ESCAPED" not in out, out)
    out = run("inet")
    check("pledge: a connect after promising nothing ends it", "connecting" in out and "M24 pledge: escape made call 412" in out and "ESCAPED" not in out, out)
    out = run("mic")
    check("a card app that asks to listen is ended, and the microphone stays off", "listening" in out and "M24 pledge: escape made call 424" in out and "ESCAPED" not in out and "listen: on" not in out, out)
    import re
    seen = []
    for _ in range(4):
        out = run("where")
        m = re.search(r"escape: where code 0x([0-9a-f]+) stack 0x([0-9a-f]+) heap 0x([0-9a-f]+)", out)
        if not m or "M3c app escape exit 0" not in out: check("escape where reports its addresses", False, out); break
        seen.append(tuple(int(x, 16) for x in m.groups()))
    if len(seen) == 4:
        codes, stacks, heaps = (set(x[i] for x in seen) for i in range(3))
        check("ASLR: the image starts somewhere else across four runs", len(codes) > 1, seen)
        check("ASLR: the stack starts somewhere else across four runs", len(stacks) > 1, seen)
        check("ASLR: the heap starts somewhere else across four runs", len(heaps) > 1, seen)
        check("ASLR: code and heap stay page aligned, within the window (0x1F0000 since 26.23.0) and the 63 page heap slide",
              all(c % 4096 == 0 and h % 4096 == 0 for c, _, h in seen) and max(codes) - min(codes) < 0x1F0000 and max(heaps) - min(heaps) <= 63 * 4096, seen)
    u = uart()
    check("24.0.0: the card app escape loads with every promise", "M24 promises escape: all" in u, u[-600:])
    n0 = len(uart())
    for c in "userrun lua -v": key({" ": "spc", "-": "minus"}.get(c, c))
    key("ret"); wait_for("M3c app lua ", 30, n0); time.sleep(0.5)
    out = uart()[n0:]
    check("24.0.0: lua loads with the file promises only and still runs", "M24 promises lua: rpath wpath cpath\n" in out and "Lua 5.4.7" in out and "M3c app lua exit 0" in out and "M24 pledge" not in out, out[-900:])
    n0 = len(uart())
    for c in "userrun mines": key({" ": "spc"}.get(c, c))
    key("ret"); wait_for("M3c window mines", 30, n0); time.sleep(1)
    out = uart()[n0:]
    check("24.0.0: mines, a game, loads with ui alone and opens its window", "M24 promises mines: ui\n" in out and "M3c window mines" in out and "M24 pledge" not in out and "M3 EL0 fault" not in out, out[-900:])
    check("the kernel carried on through every run", "KERNEL CRASH" not in uart() and q.poll() is None, uart()[-600:])
finally:
    q.kill(); q.wait()
if mt("mdir", "::JT/PLEDGE.TXT").returncode == 0: check("the pledged open never ran", False, "JT/PLEDGE.TXT exists")
if fails:
    print("FAIL: %d of the escape checks failed" % len(fails)); sys.exit(1)
print("PASS: every way out is shut: write-then-jump in data and heap, a write to code, the unveil escapes, two pledged calls; code, stack and heap move on every run; and built-in apps load under the promises their code names")
