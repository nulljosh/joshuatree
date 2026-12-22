#!/usr/bin/env python3
"""ELF programs load from disk at run time (30.31.0, issue 1210, kernel/exec.c's elf_load).

Builds a small C program with clang and ld.lld's own default layout (no linker script, no --oformat binary), copies it onto a
fresh FAT16 image as DEMO.ELF, and types `exec demo.elf buy milk` at the PC's text shell. The kernel has never seen this
program: it is not in kernel.elf. It proves it was loaded properly by reading its own .rodata, .data, .bss and argv.

Then six damaged copies: cut short, a segment aimed at the kernel, a segment running past the window, an entry point outside
the code, an ARM machine number, and a program header table past the end. Each must be refused before it starts, and the good
one must still run after them.

Discriminating: take the is_elf test out of load_image and DEMO.ELF's header runs as code, so nothing is printed; take the
window test out of elf_load and KERN.ELF is not refused.
"""
import os, re, shutil, struct, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from textshell import to_shell

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
os.chdir(ROOT)
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-i386", "mcopy")):
    print("SKIP: needs clang, ld.lld, qemu-system-i386 and mcopy"); sys.exit(0)

SRC = r"""
#include "jtsys.h"
static const char *const words[] = { "rodata", "pointers" };  /* .rodata holding addresses, right only at the linked address */
static volatile int data = 1210;
static volatile int bss[3000];
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void say(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
void _start(int argc, char **argv) {
    int zero = 1;
    for (int i = 0; i < 3000; i++) if (bss[i]) zero = 0;
    bss[2999] = 7;
    const char *const *volatile w = words;
    if (!same(w[0], "rodata") || !same(w[1], "pointers")) say("elf-demo: BAD rodata\n");
    else if (data != 1210) say("elf-demo: BAD data\n");
    else if (!zero || bss[2999] != 7) say("elf-demo: BAD bss\n");
    else if (argc != 3 || !same(argv[1], "buy") || !same(argv[2], "milk")) say("elf-demo: BAD argv\n");
    else say("elf-demo: all good\n");
    jt_exit(0);
}
"""

tmp = scratch_dir("elf")
at = lambda name: os.path.join(tmp, name)
base = int(re.search(r"^#define JT_USER_BASE\s+(0x[0-9A-Fa-f]+)", open("kernel/memmap.h").read(), re.M).group(1), 16)

open(at("demo.c"), "w").write(SRC)
subprocess.run(["make", "-s", "kernel.elf"], check=True, stdout=subprocess.DEVNULL)
subprocess.run(["clang", "-target", "i386-unknown-none", "-ffreestanding", "-fno-stack-protector", "-fno-pic", "-mno-sse", "-mno-mmx",
                "-fno-builtin", "-Os", "-Wall", "-Wextra", "-Iuser", "-c", at("demo.c"), "-o", at("demo.o")], check=True)
subprocess.run(["ld.lld", "-m", "elf_i386", "-static", "--image-base=0x%X" % base, "-e", "_start", "-o", at("DEMO.ELF"), at("demo.o")], check=True)
good = open(at("DEMO.ELF"), "rb").read()

# The header fields the damaged copies change (ELF32: e_machine at 18, e_entry at 24, e_phoff at 28, e_phnum at 44; in a program
# header p_type at 0, p_offset at 4, p_vaddr at 8, p_filesz at 16, p_memsz at 20).
phoff, phnum = struct.unpack_from("<I", good, 28)[0], struct.unpack_from("<H", good, 44)[0]
loads = [o for o in range(phoff, phoff + 32 * phnum, 32) if struct.unpack_from("<I", good, o)[0] == 1]
ends = [struct.unpack_from("<I", good, o + 4)[0] + struct.unpack_from("<I", good, o + 16)[0] for o in loads]
if len(loads) < 2: print("FAIL: the test program linked into one segment, so it proves too little"); sys.exit(1)


def patched(off, fmt, value):
    b = bytearray(good); struct.pack_into(fmt, b, off, value); return bytes(b)


bad = {"CUT.ELF": good[:max(ends) - 1],
       "KERN.ELF": patched(loads[0] + 8, "<I", 0xC0100000),
       "BIG.ELF": patched(loads[-1] + 20, "<I", 0xFFFFF000),
       "ENTRY.ELF": patched(24, "<I", 0xC0100000),
       "ARM.ELF": patched(18, "<H", 40),
       "TABLE.ELF": patched(28, "<I", 0xFFFFFFF0)}
for name, data in bad.items(): open(at(name), "wb").write(data)

disk, serial = at("disk.img"), at("serial")
subprocess.run(["bash", "tools/mkdisk.sh", disk], check=True, stdout=subprocess.DEVNULL, timeout=120)
for name in ["DEMO.ELF", *bad]:
    subprocess.run(["mcopy", "-i", disk, at(name), "::" + name], check=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1"))

GOOD, REFUSED = "elf-demo: all good", "exec: bad ELF image, not started"
KEYS = {" ": "spc", ".": "dot"}
log = lambda: open(serial, errors="replace").read() if os.path.exists(serial) else ""
vm = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-monitor", "stdio",
                       "-serial", "file:" + serial, "-drive", f"file={disk},format=raw,if=ide,index=0"],
                      stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, text=True)


def monitor(s): vm.stdin.write(s); vm.stdin.flush()


def run(line, want, count):
    """Type one line and wait until `want` has been logged `count` times."""
    for ch in line:
        monitor(f"sendkey {KEYS.get(ch, ch)}\n"); time.sleep(0.05)
    monitor("sendkey ret\n")
    end = time.time() + 20
    while time.time() < end:
        if log().count(want) >= count: time.sleep(0.5); return
        time.sleep(0.1)
    print(f"FAIL: `{line}` never logged {want!r} ({count} wanted)\n--- serial ---\n{log()[-1500:]}"); sys.exit(1)


try:
    if not to_shell(monitor, serial): print("FAIL: never reached the text shell"); sys.exit(1)
    run("exec demo.elf buy milk", GOOD, 1)
    for i, name in enumerate(bad): run("exec " + name.lower(), REFUSED, i + 1)
    run("exec demo.elf buy milk", GOOD, 2)
finally:
    vm.kill(); vm.wait()

out = log()
started = out.count("exec: started ring-3 task from VFS")
if started != 2: print(f"FAIL: {started} programs started, want 2: a damaged one ran"); sys.exit(1)
if "exception: ring-0" in out: print("FAIL: the kernel faulted\n" + out[-1500:]); sys.exit(1)
print(f"PASS: an ELF program the kernel was not built with runs off the disk with its data, bss and argv right, and {len(bad)} damaged ones are refused")
