#!/usr/bin/env python3
"""8.9.0, USB sticks: xhci.c drives a USB mass storage device (bulk-only transport, SCSI READ and WRITE(10)) and `stick` in
the Terminal reads its FAT partition (emmc.c points fat.c at it for the one command, then back at the card).

Boots the ARM64 kernel in QEMU's virt machine with the check card as a virtio disk and a second FAT32 image as a usb-storage
device on qemu-xhci behind a PCIe root port, the Pi 4's shape. Then:
1. the boot finds it: "usb disk ... MB", by READ CAPACITY;
2. `stick ls` lists the stick's root, STICK.TXT among it;
3. `stick cat stick.txt` prints its text, read sector by sector over USB;
4. `stick copy stick.txt` puts it in JT/ on the card, and `cat jt/stick.txt` reads the same text back from the card, so the
   card was mounted again after the stick and nothing went to the wrong disk;
5. `stick cat nofile.txt` says there is no such file, and the kernel carries on.
17.2.0, a stick formatted on a Mac (the 18 gate's QEMU half): tools/checks/macstick-fixture.img.gz is a 40 MB stick image a Mac
made (hdiutil, "MS-DOS FAT32", MBR: newfs_msdos's "BSD  4.4" boot sector, its partition at block 1, one block a cluster), with
Notes.txt and HI.APP copied on by the Mac's Finder, so it holds the AppleDouble ._Notes.txt beside them. The check puts the
Makefile's uapp_hello.bin into HI.APP (mtools, over the Mac's own entry) and boots with it as the stick:
6. `stick ls` lists NOTES.TXT and HI.APP; `stick cat notes.txt` prints the text the Mac wrote;
7. `stick run hi` loads HI.APP from the stick (`M3c card app the stick's HI.APP`) and runs it at EL0 to its exit;
8. `userrun hi` then finds no HI.APP in JT/APPS (the card is the disk again), and `stick run nope` says the stick has none.
30.33.0, a GPT disk, as most external SSDs are: the first stick's MBR becomes a protective one, and a GPT names an empty EFI
System partition and then, as a Mac lays it out, the FAT one:
9. `stick ls` and `stick cat stick.txt` read the FAT partition.
Discriminating: drop sd_mount's gpt_fat call, or let gpt_fat take the EFI System partition first, and step 9 fails.
Discriminating: drop card_find's card_from_stick branch and step 7 reads JT/APPS, finds nothing, and fails.
Discriminating: drop msc_start's call from enumerate and step 1 never prints; route dev_read to the card always and `stick ls`
lists the card's root (no STICK.TXT); leave stick_end out and step 4's cat finds no JT/ on the stick.
Skips (exit 0) when clang, ld.lld, qemu-system-aarch64 or mtools is missing.
Usage: tools/checks/arm64-stick-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-stick"))

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=600)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)

card = str(tmp / "card.img")
build_card(card, False)
stick = str(tmp / "stick.img")
build_card(stick, False)
(tmp / "STICK.TXT").write_text("hello from a usb stick\n")
if subprocess.run(["mcopy", "-i", f"{stick}@@{PART * 512}", "-o", str(tmp / "STICK.TXT"), "::STICK.TXT"], capture_output=True,
                  env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).returncode: print("FAIL: mtools could not put STICK.TXT on the stick"); sys.exit(1)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)

QK = {" ": ("spc",), ".": ("dot",), "/": ("slash",)}
def boot_once(tag):
    log, sock = tmp / ("uart-" + tag), tmp / ("qmp-" + tag)
    for p_ in (log, sock):
        if p_.exists(): p_.unlink()
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                          "-device", "ramfb", "-device", "virtio-keyboard-device", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                          "-device", "pcie-root-port,id=rp,chassis=1", "-device", "qemu-xhci,id=x,bus=rp",
                          "-drive", "if=none,id=stick,file=%s,format=raw" % stick, "-device", "usb-storage,bus=x.0,port=1,drive=stick",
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
    if not wait_for("M2 input ready", 60): q.kill(); raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    def say(t, until, secs=20):
        n = len(uart())
        for ch in t: key(*QK.get(ch, (ch,)))
        key("ret"); wait_for(until, secs, n); time.sleep(0.4)
        return uart()[n:]
    key("f2")
    if not wait_for("terminal open", 10): q.kill(); raise SystemExit("FAIL: F2 did not open the Terminal: %r" % uart()[-300:])
    time.sleep(0.5)
    return q, uart, say
q, uart, say = boot_once("one")
try:
    m = re.search(r"usb disk addr \d+ port \S+ \w+ \S+ (\d+) MB", uart())
    check("the boot finds the stick by READ CAPACITY (%s MB)" % (m.group(1) if m else "?"), m and int(m.group(1)) > 0, uart()[-600:])
    o = say("stick ls", "joshua@tree %")
    check("stick ls lists the stick's root, with STICK.TXT", "STICK.TXT" in o, o[-600:])
    o = say("stick cat stick.txt", "hello from")
    check("stick cat prints its text over USB", "hello from a usb stick" in o, o[-400:])
    o = say("stick copy stick.txt", "stick: ")
    check("stick copy puts it in JT/ on the card", "stick: copied STICK.TXT to JT/, 23 bytes" in o or "stick: copied stick.txt to JT/, 23 bytes" in o, o[-400:])
    o = say("cat jt/stick.txt", "hello from")
    check("cat reads the copy back from the card (the card is the disk again)", "hello from a usb stick" in o, o[-400:])
    o = say("stick cat nofile.txt", "stick: ")
    check("a file that is not there is said so", "no file" in o, o[-300:])
    check("no kernel crash, no USB timeout", "KERNEL CRASH" not in uart() and "usb disk timeout" not in uart() and q.poll() is None, uart()[-400:])
finally:
    q.kill(); q.wait()

# 30.33.0: the same stick as a GPT disk: a protective MBR, the header at block 1, the entries from block 2
import struct, uuid
from sdcard import PSECT
def gpt_entry(kind, first, last): return struct.pack("<16s16sQQQ72s", uuid.UUID(kind).bytes_le, uuid.uuid4().bytes_le, first, last, 0, b"")
with open(stick, "r+b") as f:
    f.seek(446); f.write(struct.pack("<B3sB3sII", 0, b"\0\2\0", 0xEE, b"\xff\xff\xff", 1, 0xFFFFFFFF) + bytes(48))
    f.seek(512); f.write(struct.pack("<8sIIIIQQQQ16sQIII", b"EFI PART", 0x10000, 92, 0, 0, 1, 0, 34, PART + PSECT - 1, uuid.uuid4().bytes_le, 2, 128, 128, 0))
    f.seek(1024); f.write(gpt_entry("C12A7328-F81F-11D2-BA4B-00A0C93EC93B", 34, PART - 1) + gpt_entry("EBD0A0A2-B9E5-4433-87C0-68B6B72699C7", PART, PART + PSECT - 1))
q, uart, say = boot_once("gpt")
try:
    o = say("stick ls", "joshua@tree %")
    check("stick ls lists the FAT partition of a GPT disk, past its EFI one", "STICK.TXT" in o, o[-600:])
    o = say("stick cat stick.txt", "hello from")
    check("stick cat reads a file off the GPT disk", "hello from a usb stick" in o, o[-400:])
    check("no kernel crash, no USB timeout (GPT disk)", "KERNEL CRASH" not in uart() and "usb disk timeout" not in uart() and q.poll() is None, uart()[-400:])
finally:
    q.kill(); q.wait()

# 17.2.0: a stick a Mac formatted, with an app copied onto it (the kernel and uapp_hello.bin from the build above)
import gzip
stick = str(tmp / "macstick.img")
with gzip.open(root / "tools/checks/macstick-fixture.img.gz") as g, open(stick, "wb") as o: shutil.copyfileobj(g, o)
build_card(card, False)
if subprocess.run(["mcopy", "-i", f"{stick}@@512", "-o", str(arch / "uapp_hello.bin"), "::HI.APP"], capture_output=True, env=MT).returncode:
    print("FAIL: mtools could not put the hello app on the Mac's stick"); sys.exit(1)
q, uart, say = boot_once("mac")
try:
    check("the boot finds the Mac's stick", re.search(r"usb disk addr \d+ port \S+ \w+ \S+ (\d+) MB", uart()) is not None, uart()[-600:])
    o = say("stick ls", "joshua@tree %")
    check("stick ls lists what the Mac copied: NOTES.TXT and HI.APP", "NOTES.TXT" in o and "HI.APP" in o, o[-600:])
    o = say("stick cat notes.txt", "from a mac")
    check("stick cat prints the text the Mac wrote", "from a mac" in o, o[-400:])
    o = say("stick run hi", "M3c app hi exit", 30)
    check("stick run hi loads HI.APP from the stick and runs it at EL0 to its exit",
          "M3c card app the stick's HI.APP: %d bytes" % (arch / "uapp_hello.bin").stat().st_size in o and "jt-hello: start" in o and "M3c app hi exit" in o, o[-700:])
    o = say("userrun hi", "userrun: ")
    check("userrun hi after it finds no HI.APP on the card: the card is the disk again", "no program called that" in o, o[-400:])
    o = say("stick run nope", "stick run: ")
    check("stick run with no such app on the stick says so", "no such NAME.APP on the stick" in o, o[-300:])
    check("no kernel crash, no USB timeout (Mac stick)", "KERNEL CRASH" not in uart() and "usb disk timeout" not in uart() and q.poll() is None, uart()[-400:])
finally:
    q.kill(); q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
if fails: print("FAIL: %d of the stick checks" % len(fails)); sys.exit(1)
print("PASS: a USB stick on the xHCI controller is found, listed, read and copied from, and the card is the disk again after; a GPT disk reads too (30.33.0); a stick a Mac formatted lists, reads, and runs the app copied onto it (17.2.0)")
