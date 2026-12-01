#!/usr/bin/env python3
"""x86-64 slice 4a (14.1.0): ring 3 and the syscall instruction, in qemu-system-x86_64.

The kernel builds a GDT with user segments and a TSS, turns on SYSCALL (EFER.SCE, STAR, LSTAR, FMASK), marks one 2 MiB page
user and copies two programs into it. Program A writes "hello from ring 3" with syscall 1 and exits with 42 through syscall
60; program B runs `cli`, which ring 3 may not. The serial log must say, in order: the timer line, the user page,
"JT64 user: hello from ring 3", "JT64 user exit 42", "JT64 back in ring 0, exit 42", then "JT64 user fault 0x0d at ring 3
(CS 0x23 ...), killed", "JT64 back in ring 0 after the fault, code -13" and "JT64 timer still ticking" (the kernel lives on
and its timer interrupts still arrive), and no "halted".

Discriminating: a second build with the user page's U bit left off must not print the hello: program A's first fetch is a
page fault from ring 3 (vector 0x0e), killed the same way, so the U bit is what lets ring 3 in, and the fault path is what
keeps the kernel up. The CS the fault reports (0x23) is ring 3's, so the programs really ran there.
Skips (exit 0) without clang, ld.lld or qemu-system-x86_64.
"""
import os, re, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/x86_64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-x86_64")):
    print("SKIP: clang, ld.lld or qemu-system-x86_64 not installed"); sys.exit(0)
tmp = scratch_dir("x86_64-ring3")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-600:]), flush=True)
    if not ok: fails.append(name)

def build(src_dir, tag, main_text=None):
    d = os.path.join(tmp, tag)
    if os.path.exists(d): shutil.rmtree(d)
    shutil.copytree(src_dir, d, ignore=shutil.ignore_patterns("*.o", "*.bin"))
    if main_text is not None: open(os.path.join(d, "main.c"), "w").write(main_text)
    r = subprocess.run(["make", "-C", d, "-B", "kernel64.bin"], capture_output=True, text=True, timeout=300)
    if r.returncode: print(r.stdout[-1500:], r.stderr[-1500:]); print("FAIL: %s does not build" % tag); sys.exit(1)
    return os.path.join(d, "kernel64.bin")

def boot(img, tag, done, secs=40):
    log = os.path.join(tmp, tag + ".serial")
    if os.path.exists(log): os.remove(log)
    q = subprocess.Popen(["qemu-system-x86_64", "-kernel", img, "-vga", "std", "-display", "none", "-no-reboot", "-m", "256",
                          "-serial", "file:" + log], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    end, out = time.time() + secs, ""
    try:
        while time.time() < end:
            out = open(log, errors="replace").read() if os.path.exists(log) else ""
            if done in out or "halted" in out or q.poll() is not None: break
            time.sleep(0.1)
    finally:
        q.kill(); q.wait()
    return [l for l in out.splitlines() if l.startswith("JT64")], out

src = open(os.path.join(arch, "main.c")).read()
lines, out = boot(build(arch, "ring3"), "ring3", "JT64 timer still ticking")
want = ["JT64 timer 100 Hz", "JT64 ring 3 page at ", "JT64 user: hello from ring 3", "JT64 user exit 42", "JT64 back in ring 0, exit 42",
        "JT64 user fault 0x0d at ring 3 (CS 0x23", "JT64 back in ring 0 after the fault, code -13", "JT64 timer still ticking"]
at = [next((i for i, l in enumerate(lines) if l.startswith(w)), -1) for w in want]
check("program A writes through syscall 1 and exits 42 through syscall 60, back in ring 0", all(i >= 0 for i in at[:5]), lines[-12:])
check("program B's cli is a #GP from ring 3 (CS 0x23), killed, and the kernel goes on", at[5] >= 0 and at[6] >= 0, lines[-8:])
check("the timer still ticks after both programs", at[7] >= 0, lines[-4:])
check("in that order", all(i >= 0 for i in at) and at == sorted(at), at)
check("nothing halted the kernel", "halted" not in out and "JT64 exception" not in out, out[-400:])

anchor = "    pd[user_base >> 21] |= 4;"
assert anchor in src, "mutation anchor gone: the user page's U bit"
lines, out = boot(build(arch, "no-user-bit", src.replace(anchor, "    (void)pd;", 1)), "no-user-bit", "JT64 timer still ticking")
check("without the page's U bit there is no hello: ring 3's first fetch is a page fault (0x0e), killed",
      not any(l.startswith("JT64 user: hello") for l in lines) and any(l.startswith("JT64 user fault 0x0e at ring 3") for l in lines)
      and any(l.startswith("JT64 timer still ticking") for l in lines), lines[-8:])

if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: ring 3 programs run in a user page, call the kernel through syscall (write, exit 42), a #GP from ring 3 kills "
      "only the program, the timer ticks on, and without the page's U bit ring 3 faults instead of running")
