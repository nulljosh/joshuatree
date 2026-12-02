#!/usr/bin/env python3
"""ATA PIO against a drive that is slow to finish (drivers/ata.c, 14.2.1), on the host with clang.

ata.c is compiled for the Mac with its four port helpers (inb, outb, inw, outw) swapped for a fake primary-master drive
that behaves as QEMU's hw/ide/core.c does: status reads show BSY while a command runs; a command, or a write to the other
command-block registers, made while BSY or DRQ is up is dropped (ide_exec_cmd, ide_ioport_write); READ raises DRQ with
the sector once done; WRITE takes its 256 words, then is BSY while it writes; CACHE FLUSH is BSY until done and never
raises DRQ. Time is status reads, the only clock the driver has with interrupts off.

  1. a quick drive: a written sector reads back the same;
  2. a slow write, then a slow flush (300000 status reads each, past the old 100000 budget): the next command waits, and
     the sector reads back right. Before 14.2.1 the flush went in while the write was still BSY (dropped), the wait after
     it spun out on DRQ and gave up, the next command went in while the drive was still BSY, was dropped too, and the
     read failed: ring3stress's R3SYS.TXT short read-back and missing file (CI run 46758385956);
  3. a slow read (300000 status reads) still succeeds;
  4. a flush that ends in an error fails the write;
  5. no drive (a floating bus reads 0xFF) fails at once, and a drive stuck BSY fails within the poll budget.
Discriminating: the pre-14.2.1 ata.c fails the slow write, the slow flush and the slow read.
Skips (exit 0) when clang is missing.
Usage: tools/checks/ata-busy-check.py   (from the repo root)
"""
import os, re, shutil, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if not shutil.which("clang"):
    print("SKIP: clang not installed"); sys.exit(0)
tmp = scratch_dir("ata-busy")
ata = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "drivers/ata.c")   # a second argument-free run is the CI one
src = open(ata).read()
IO = re.compile(r'static inline (u8 inb|void outb|u16 inw|void outw)\(u16 p[^\n]*\n')
if len(IO.findall(src)) != 4:
    print("FAIL: ata.c's four one-line port helpers are not where this check swaps them"); sys.exit(1)
src = IO.sub("", src)
if "typedef unsigned char u8;\n" not in src:
    print("FAIL: ata.c no longer has the u8 typedef the fake port helpers are declared after"); sys.exit(1)
src = src.replace("typedef unsigned char u8;\n", "typedef unsigned char u8;\nu8 inb(u16 p); void outb(u16 p, u8 v); u16 inw(u16 p); void outw(u16 p, u16 v);\n", 1)
open(os.path.join(tmp, "ata_host.c"), "w").write(src)

DRIVE = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned short u16; typedef unsigned char u8;
int ata_read_sector(unsigned int lba, void *buf); int ata_write_sector(unsigned int lba, const void *buf);
void blockdev_register(const char *n, const void *ops) { (void)n; (void)ops; }
/* the fake drive */
static u8 disk[64][512], regs[8], floating, err_on_flush, stuck, err;
static long busy;                 /* status reads left before the running command is done */
static int drq, cmd, words, pending_write;
static unsigned lba_of(void) { return regs[3] | regs[4] << 8 | regs[5] << 16 | (regs[6] & 15) << 24; }
static long read_lat = 10, write_lat = 10, flush_lat = 10;
static long polls;
static u8 status(void) {
    if (floating) return 0xFF;
    if (stuck) return 0x80;
    if (busy > 0) { if (--busy == 0) {
        if (cmd == 0x20) { drq = 1; words = 0; }
        if (cmd == 0x30 && pending_write) { pending_write = 0; cmd = 0; }
        if (cmd == 0xE7) { cmd = 0; err = err_on_flush; }
      } return 0x80; }
    return 0x40 | (drq ? 0x08 : 0) | err;
}
u8 inb(u16 p) { polls++; return p == 0x1F7 ? status() : 0; }
void outb(u16 p, u8 v) {
    int r = p - 0x1F0;
    if (floating || stuck || busy > 0 || drq) return;   /* QEMU drops both while BSY or DRQ */
    if (r != 7) { regs[r] = v; return; }
    cmd = v; err = 0;
    if (v == 0x20) busy = read_lat;
    else if (v == 0x30) { drq = 1; words = 0; }
    else if (v == 0xE7) busy = flush_lat;
}
u16 inw(u16 p) {
    (void)p; if (!drq || cmd != 0x20) return 0xDEAD;
    unsigned l = lba_of() % 64; u16 w = disk[l][words * 2] | disk[l][words * 2 + 1] << 8;
    if (++words == 256) { drq = 0; cmd = 0; }
    return w;
}
void outw(u16 p, u16 v) {
    (void)p; if (!drq || cmd != 0x30) return;
    unsigned l = lba_of() % 64; disk[l][words * 2] = (u8)v; disk[l][words * 2 + 1] = (u8)(v >> 8);
    if (++words == 256) { drq = 0; pending_write = 1; busy = write_lat; }
}
static int fails;
static void check(const char *what, int ok) { printf("%s: %s\n", ok ? "PASS" : "FAIL", what); if (!ok) fails++; }
static int round_trip(unsigned lba, u8 seed) {
    u8 a[512], b[512]; for (int i = 0; i < 512; i++) a[i] = (u8)(i * 7 + seed);
    if (!ata_write_sector(lba, a)) return 0;
    memset(b, 0, 512);
    if (!ata_read_sector(lba, b)) return 0;
    return !memcmp(a, b, 512);
}
int main(void) {
    check("a quick drive: a written sector reads back the same", round_trip(3, 1));
    write_lat = 300000;
    check("a slow write: the next command waits for it, and the sector reads back right", round_trip(5, 2) && round_trip(6, 3));
    write_lat = 10; flush_lat = 300000;
    check("a slow flush: the write and the next read both come back right", round_trip(9, 5) && round_trip(10, 6));
    flush_lat = 10; read_lat = 300000;
    check("a slow read still succeeds", round_trip(7, 4));
    read_lat = 10; err_on_flush = 1;
    u8 z[512] = { 0 };
    check("a flush that ends in an error fails the write", !ata_write_sector(8, z));
    err_on_flush = 0; busy = 0; cmd = 0;
    floating = 1; polls = 0;
    check("no drive (0xFF) fails at once", !ata_read_sector(1, z) && polls < 10);
    floating = 0; stuck = 1; polls = 0;
    check("a drive stuck BSY fails within the poll budget", !ata_read_sector(1, z));
    printf("%d failed\n", fails);
    return fails != 0;
}
'''
open(os.path.join(tmp, "drive.c"), "w").write(DRIVE)
exe = os.path.join(tmp, "ata-busy")
r = subprocess.run(["clang", "-O1", "-Wall", "-Wextra", "-I", os.path.join(root, "drivers"), "-o", exe,
                    os.path.join(tmp, "drive.c"), os.path.join(tmp, "ata_host.c")], capture_output=True, text=True)
if r.returncode:
    print("FAIL: ata.c did not build on the host\n" + r.stderr[-3000:]); sys.exit(1)
r = subprocess.run([exe], capture_output=True, text=True, timeout=120)
print(r.stdout, end="")
if r.returncode or "FAIL" in r.stdout:
    print(r.stderr[-1000:]); print("FAIL: ata-busy-check"); sys.exit(1)
print("PASS: ata-busy-check")
