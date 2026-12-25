#!/usr/bin/env python3
"""x86-64 slice 4 in qemu-system-x86_64: ring 3 and the syscall instruction (4a, 14.1.0), and an address space per
program (4b).

The kernel builds a GDT with user segments and a TSS and turns on SYSCALL (EFER.SCE, STAR, LSTAR, FMASK). Every program
gets its own PML4: the kernel's slot 0 (the 4 GiB identity map, U clear) shared by reference, and its own zeroed 4 KiB
code, data and stack pages at the same virtual addresses (0x8000000000 up) in every program. CR3 switches on the way into
ring 3 and back, and the program's tables and frames are freed after it ends. Five programs:
  A writes "hello from ring 3" (syscall 4), stores a marker in its data page, reads it back and reports it (syscall 2),
    exits 42 (syscall 1);
  B, made before A runs (both alive at once), reads the same address and must report zero: its own page, not A's marker;
  C runs `cli`: #GP from ring 3 (CS 0x23), killed, code -13;
  D reads the kernel image at 1 MiB: #PF from ring 3 with CR2 0x100000, killed, code -14;
  E is placed so its syscall ends at 0x800000000000, the first non-canonical address: syscall_entry refuses the SYSRET
    (which would #GP in ring 0 on Intel) and kills it.
A sixth, arch/x86_64/hello.c, is C built with libjt: it must write its line through jtsys.h and exit 64.
Then the free frame count after the first five must be back where it started, the timer still ticks, and nothing halted.

Discriminating, two more builds: with the leaf PTEs' U bit left off there is no hello (A's first fetch is a #PF from
ring 3, killed, and the kernel goes on); and with one data frame shared between A and B, B reports A's marker, so the
isolation assertion above fails on it.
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
    r = subprocess.run(["make", "-C", d, "-B", "kernel64.bin", "ROOT=" + root], capture_output=True, text=True, timeout=300)   # the copy finds the shared sources (14.2.0)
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

def in_order(lines, want):   # the index of each wanted prefix, each found after the one before; -1 from the first miss on
    at, i = [], 0
    for w in want:
        j = next((k for k in range(i, len(lines)) if lines[k].startswith(w)), -1) if i >= 0 else -1
        at.append(j); i = j + 1 if j >= 0 else -1
    return at

MARKER, ZERO = "0x4a5436344a543634", "0x0000000000000000"
def reads(lines): return [l.split()[-1] for l in lines if l.startswith("JT64 user reads ")]
def isolated(lines):   # A sees its own marker, B at the same address sees its own zeroed page
    r = reads(lines)
    return len(r) == 2 and r[0] == MARKER and r[1] == ZERO

src = open(os.path.join(arch, "main.c")).read()
lines, out = boot(build(arch, "ring3"), "ring3", "JT64 timer still ticking")
want = ["JT64 timer 100 Hz", "JT64 ring 3 ready, programs at 0x0000008000000000",
        "JT64 program A in address space ", "JT64 user: hello from ring 3", "JT64 user reads ", "JT64 user exit 42", "JT64 back in ring 0, exit 42",
        "JT64 program B in address space ", "JT64 user reads ", "JT64 user exit 7", "JT64 back in ring 0, exit 7",
        "JT64 program C in address space ", "JT64 user fault 0x0d at ring 3 (CS 0x23", "JT64 back in ring 0 after the fault, code -13",
        "JT64 program D in address space ", "JT64 user fault 0x0e at ring 3 (CS 0x23", "JT64 back in ring 0 after the fault, code -14",
        "JT64 program E in address space ", "JT64 sysret refused: user RIP 0x0000800000000000", "JT64 back in ring 0 after the fault, code -13",
        "JT64 frames free ", "JT64 timer still ticking"]
at = in_order(lines, want)
check("program A writes through syscall 1 and exits 42 through syscall 60, back in ring 0", all(i >= 0 for i in at[:7]), lines[-16:])
spaces = re.findall(r"^JT64 program ([A-E]) in address space (0x[0-9a-f]+)$", "\n".join(lines), re.M)
check("A and B, alive at the same time, have different PML4s", len(spaces) == 5 and spaces[0][1] != spaces[1][1], spaces)
check("isolation: A reads back its marker, B at the same virtual address reads its own zeroed page", isolated(lines), reads(lines))
check("program C's cli is a #GP from ring 3 (CS 0x23), killed, and the kernel goes on", all(i >= 0 for i in at[11:14]), lines[-10:])
dl = lines[at[15]] if at[15] >= 0 else ""
check("program D touching the kernel at 1 MiB is a #PF from ring 3 (CR2 0x100000), killed, and the kernel goes on",
      all(i >= 0 for i in at[14:17]) and "CR2 0x0000000000100000" in dl, dl or lines[-8:])
check("program E's syscall leaves a non-canonical RIP: the sysret is refused and only the program dies", all(i >= 0 for i in at[17:20]), lines[-8:])
fr = re.search(r"^JT64 frames free (\d+) of (\d+) after five address spaces$", "\n".join(lines), re.M)
check("every address space's tables and frames come back", fr is not None and fr.group(1) == fr.group(2) and int(fr.group(2)) > 0,
      fr.group(0) if fr else lines[-4:])
hello = ["JT64 program hello in address space ", "JT64 user: hello from libjt, 64-bit", "JT64 user exit 64", "JT64 back in ring 0, exit 64"]
check("a C program built with libjt writes its line and exits 64, the pointer size in bits", all(i >= 0 for i in in_order(lines, hello)), lines[-8:])
check("the timer still ticks after all five programs", at[-1] >= 0, lines[-4:])
check("in that order", all(i >= 0 for i in at), at)
check("nothing halted the kernel", "halted" not in out and "JT64 exception" not in out, out[-400:])

anchor = "    t[va >> 12 & 511] = frame | 7;"
assert src.count(anchor) == 1, "mutation anchor gone: the leaf PTE's U bit"
lines, out = boot(build(arch, "no-user-bit", src.replace(anchor, "    t[va >> 12 & 511] = frame | 3;", 1)), "no-user-bit", "JT64 timer still ticking")
check("without the leaf's U bit there is no hello: ring 3's first fetch is a page fault (0x0e), killed",
      not any(l.startswith("JT64 user: hello") for l in lines) and any(l.startswith("JT64 user fault 0x0e at ring 3") for l in lines)
      and any(l.startswith("JT64 timer still ticking") for l in lines), lines[-8:])

anchor = "    f[1] = zframe();"
assert src.count(anchor) == 1, "mutation anchor gone: the data page's own frame"
shared = "    static u64 shared, made; f[1] = made++ == 1 ? shared : (shared = zframe());   /* B gets A's data frame */"
lines, out = boot(build(arch, "shared-page", src.replace(anchor, shared, 1)), "shared-page", "JT64 timer still ticking")
check("with one data frame shared by A and B, B reads A's marker and the isolation assertion fails",
      not isolated(lines) and reads(lines)[:2] == [MARKER, MARKER], reads(lines) or lines[-8:])

if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: each ring 3 program has its own PML4 and pages at the same address (B cannot see A's marker), syscalls write, "
      "report and exit, a #GP or a #PF on the kernel from ring 3 kills only the program, a non-canonical SYSRET is refused, "
      "every frame comes back, the timer ticks on; without the leaf U bit ring 3 faults, and a shared page breaks isolation")
