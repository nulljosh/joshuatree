#!/usr/bin/env python3
"""i386 cores (15.9.0, kernel/smp.c, kernel/smp_tramp.S): the kernel wakes every PC core the MADT names.

Boots kernel.elf on qemu-system-i386 twice, headless, the serial log read back:
  1. -smp 4: "smp: core 1, apic 1 up" for cores 1 to 3, each once, then "smp: 4 cores", and the boot goes on to the
     desktop (the scheduler line after it). Nothing crashes.
     16.1.0: then the cores share a job (kernel/smpwork.h): every core ran some of it, each item once, the total exact.
  2. -smp 1: "smp: 1 core" and no "smp: core" line.
Discriminating: drop the Startup IPIs and every core "did not answer"; skip paging in the trampoline and the core faults
before ap_main, so it never says up.
Skips (exit 0) without qemu-system-i386.
Usage: tools/checks/i386-smp-check.py   (from the repo root; builds kernel.elf)
"""
import os, re, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
if not shutil.which("qemu-system-i386"): print("SKIP: qemu-system-i386 not installed"); sys.exit(0)
r = subprocess.run(["make", "-s", "kernel.elf"], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: kernel.elf does not build"); sys.exit(1)
tmp = scratch_dir("i386-smp")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]))
    if not ok: fails.append(name)
def boot(cpus):
    log = os.path.join(tmp, "smp%d.log" % cpus)
    q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-machine", "pc", "-smp", str(cpus), "-m", "256", "-kernel", "kernel.elf",
                          "-append", "nodhcp", "-display", "none", "-no-reboot", "-serial", "file:" + log],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out, end = "", time.time() + 60
    while time.time() < end:
        out = open(log, errors="replace").read() if os.path.exists(log) else ""
        if "tasks_init" in out or "smp: 1 core" in out and "tasks_init" in out: break
        if q.poll() is not None: break
        time.sleep(0.2)
    time.sleep(1); out = open(log, errors="replace").read() if os.path.exists(log) else ""
    q.kill(); q.wait()
    return out
WORK = re.compile(r"smp test: 4 cores, (\d+) items each ran once, total (\d+) of (\d+), core 0 ran (\d+), core 1 ran (\d+), core 2 ran (\d+), core 3 ran (\d+): ok")
def shared(o):   # 16.1.0: every item once, the total exact, the items the cores ran add up
    m = WORK.search(o); v = [int(x) for x in m.groups()] if m else []
    return bool(v) and v[1] == v[2] == v[0] * 500 and sum(v[3:]) == v[0]
out = boot(4)
check("-smp 4: cores 1 to 3 each say up once", all(out.count("smp: core %d, apic %d up\n" % (c, c)) == 1 for c in (1, 2, 3)), out[-800:])
check("-smp 4: smp: 4 cores", "smp: 4 cores\n" in out and "did not answer" not in out, out[-800:])
check("-smp 4: the boot goes on past it to the scheduler", "tasks_init" in out and "PANIC" not in out.upper().replace("PANIC_TEST", ""), out[-800:])
check("-smp 4: all four cores share a job behind a lock, each item once and the total exact", shared(out) and "a core faulted" not in out, out[-800:])
out = boot(1)
check("-smp 1: smp: 1 core and no core lines", "smp: 1 core\n" in out and "smp: core" not in out, out[-800:])
check("-smp 1: the boot goes on", "tasks_init" in out, out[-800:])
if fails: print("FAIL: %d of the i386 smp checks failed" % len(fails)); sys.exit(1)
print("PASS: i386 wakes every core the MADT names (-smp 4: cores 1 to 3 up, 4 cores), all four share a job behind a lock, and a one-core PC says 1 core, the boot going on in both")
