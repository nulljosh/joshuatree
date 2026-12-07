#!/usr/bin/env python3
"""x86-64 cores (15.9.1, arch/x86_64/smp.c, smp_tramp.S): the kernel wakes every core the MADT names into long mode.

Boots kernel64.bin on qemu-system-x86_64 twice, headless, the serial log read back:
  1. -smp 4: "JT64 smp: core N, apic N up" for cores 1 to 3, each once, then "JT64 smp: 4 cores", and the boot goes on
     (ring 3 runs, the timer still ticks).
  2. -smp 1: "JT64 smp: 1 core" and no core lines; the boot goes on.
Discriminating: leave EFER.LME off in the trampoline and every core faults on the 64-bit jump, so none says up.
Skips (exit 0) without clang, ld.lld or qemu-system-x86_64.
Usage: tools/checks/x86_64-smp-check.py   (from the repo root)
"""
import os, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-x86_64")):
    print("SKIP: clang, ld.lld or qemu-system-x86_64 not installed"); sys.exit(0)
arch = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "arch", "x86_64")
r = subprocess.run(["make", "-s", "-C", arch], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: kernel64.bin does not build"); sys.exit(1)
tmp = scratch_dir("x86_64-smp")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]))
    if not ok: fails.append(name)
def boot(cpus):
    log = os.path.join(tmp, "smp%d.log" % cpus)
    q = subprocess.Popen(["qemu-system-x86_64", "-kernel", os.path.join(arch, "kernel64.bin"), "-smp", str(cpus), "-m", "256",
                          "-append", "text", "-display", "none", "-no-reboot", "-serial", "file:" + log],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out, end = "", time.time() + 60
    while time.time() < end and "JT64 timer still ticking" not in out and q.poll() is None:
        time.sleep(0.2); out = open(log, errors="replace").read() if os.path.exists(log) else ""
    q.kill(); q.wait()
    return open(log, errors="replace").read() if os.path.exists(log) else ""
out = boot(4)
check("-smp 4: cores 1 to 3 each say up once", all(out.count("JT64 smp: core %d, apic %d up\n" % (c, c)) == 1 for c in (1, 2, 3)), out[-800:])
check("-smp 4: JT64 smp: 4 cores", "JT64 smp: 4 cores\n" in out and "did not answer" not in out, out[-800:])
check("-smp 4: the boot goes on (ring 3, the timer)", "JT64 ring 3 ready" in out and "JT64 timer still ticking" in out, out[-800:])
out = boot(1)
check("-smp 1: JT64 smp: 1 core and no core lines", "JT64 smp: 1 core\n" in out and "JT64 smp: core" not in out, out[-800:])
check("-smp 1: the boot goes on", "JT64 timer still ticking" in out, out[-800:])
if fails: print("FAIL: %d of the x86-64 smp checks failed" % len(fails)); sys.exit(1)
print("PASS: x86-64 wakes every core the MADT names into long mode (-smp 4: cores 1 to 3 up, 4 cores) and a one-core PC says 1 core, the boot going on in both")
