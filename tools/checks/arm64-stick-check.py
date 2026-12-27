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
30.35.0, an external SSD (a GPT disk): the same FAT stick with a protective MBR and a GPT in front of its partition (make_gpt):
9. `stick ls` finds the FAT partition at block 2048 inside the GPT and lists STICK.TXT; `stick cat stick.txt` prints its text.
Discriminating: drop gpt_fat's call from sd_mount and step 9 says "no FAT partition", finds no STICK.TXT, and fails.
An exFAT partition of the same GPT type sits before the FAT one: take the first basic data partition unread and step 9 fails.
10. the same disk grown to 3 TB still reads STICK.TXT. Discriminating: take READ CAPACITY's last block plus one unguarded
    and the size wraps to 0, `stick` says there is no USB stick, and this fails.
30.62.0, an exFAT drive (make_exfat): `stick ls`, `stick cat` over a FAT chain, `stick run` of a file with no chain.
Discriminating: drop ex_mount's call from stick_begin and `stick ls` says there is no partition; read a file's clusters as
one run and `stick cat` misses its last line.
Discriminating: drop card_find's card_from_stick branch and step 7 reads JT/APPS, finds nothing, and fails.
Discriminating: drop msc_start's call from enumerate and step 1 never prints; route dev_read to the card always and `stick ls`
lists the card's root (no STICK.TXT); leave stick_end out and step 4's cat finds no JT/ on the stick.
Skips (exit 0) when clang, ld.lld, qemu-system-aarch64 or mtools is missing.
Usage: tools/checks/arm64-stick-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, struct, subprocess, sys, time, zlib
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, PSECT, build_card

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

# 30.35.0: an external SSD is a GPT disk. The same FAT partition, behind a protective MBR, a GPT header at block 1 and the
# entries at blocks 2 to 33, with a backup at the end; the partition's own blocks are left as they were.
def make_gpt(path):
    size = os.path.getsize(path) // 512
    last = size - 1
    basic = bytes([0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44, 0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7])   # Microsoft basic data
    ent = bytearray(128 * 128)
    # first an exFAT partition (the same type, as a drive split in two has), then the FAT one
    for i, (first, end) in enumerate(((40, PART - 1), (PART, PART + PSECT - 1))):
        ent[128 * i:128 * i + 16] = basic
        ent[128 * i + 16:128 * i + 32] = bytes(range(1 + i, 17 + i))
        struct.pack_into("<QQ", ent, 128 * i + 32, first, end)
    exfat = bytearray(512)
    exfat[0:11] = b"\xeb\x76\x90EXFAT   "
    exfat[510:512] = b"\x55\xaa"
    arr_crc = zlib.crc32(bytes(ent))
    def header(this, other, entries):
        h = bytearray(512)
        h[0:8] = b"EFI PART"
        struct.pack_into("<IIIIQQQQ16sQIII", h, 8, 0x00010000, 92, 0, 0, this, other, 34, last - 33, bytes(range(16, 32)), entries, 128, 128, arr_crc)
        struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:92])))
        return h
    mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\xfe\xff\xff", 0xEE, b"\xfe\xff\xff", 1, min(last, 0xFFFFFFFF))
    mbr[510:512] = b"\x55\xaa"
    with open(path, "r+b") as f:
        f.seek(0); f.write(mbr)
        f.seek(512); f.write(header(1, last, 2))
        f.seek(1024); f.write(ent)
        f.seek(40 * 512); f.write(exfat)
        f.seek(last * 512); f.write(header(last, 1, last - 32))
        f.seek((last - 32) * 512); f.write(ent)

gpt = str(tmp / "gptstick.img")
shutil.copyfile(str(tmp / "stick.img"), gpt)
make_gpt(gpt)
stick = gpt
q, uart, say = boot_once("gpt")
try:
    o = say("stick ls", "joshua@tree %")
    check("stick ls finds the FAT partition inside the GPT (block %d)" % PART, "usb disk fat32 partition at block %d" % PART in o, o[-600:])
    check("stick ls lists STICK.TXT from it", "STICK.TXT" in o, o[-600:])
    o = say("stick cat stick.txt", "hello from")
    check("stick cat prints its text from a GPT stick", "hello from a usb stick" in o, o[-400:])
    check("no kernel crash, no USB timeout (GPT stick)", "KERNEL CRASH" not in uart() and "usb disk timeout" not in uart() and q.poll() is None, uart()[-400:])
finally:
    q.kill(); q.wait()

# A drive over 2 TB: the same GPT disk grown to 3 TB (a sparse file, so it takes no room). READ CAPACITY(10) answers all ones.
os.truncate(gpt, 3 << 40)
q, uart, say = boot_once("big")
try:
    o = say("stick cat stick.txt", "hello from")
    check("stick cat reads from a 3 TB drive", "hello from a usb stick" in o, o[-600:])
    check("no kernel crash, no USB timeout (3 TB drive)", "KERNEL CRASH" not in uart() and "usb disk timeout" not in uart() and q.poll() is None, uart()[-400:])
finally:
    q.kill(); q.wait()
    os.remove(gpt)

# 30.62.0: an exFAT drive, as an SSD comes from the shop: an MBR partition (type 0x07) at block 2048, two blocks a cluster.
# The root folder and longer-name.txt each sit in two clusters apart, joined by the FAT; HI.APP's run one after another
# with no FAT entries at all.
def make_exfat(path, app):
    at, fat, heap, count, spc = 2048, 24, 64, 4096, 2
    text = b"a" * 1500 + b"\nend of the exfat file\n"   # two clusters: the second holds the last line
    table = [0] * (count + 2)
    table[0], table[1] = 0xFFFFFFF8, 0xFFFFFFFF
    table[2], table[5] = 5, 0xFFFFFFFF   # the root folder
    table[3], table[7] = 7, 0xFFFFFFFF   # longer-name.txt
    def entries(name, first, size, contig):
        parts = [name[i:i + 15] for i in range(0, len(name), 15)]
        head = bytearray(32); head[0], head[1], head[4] = 0x85, 1 + len(parts), 0x20
        stream = bytearray(32); stream[0], stream[1], stream[3] = 0xC0, 3 if contig else 1, len(name)
        struct.pack_into("<Q", stream, 8, size); struct.pack_into("<IQ", stream, 20, first, size)
        return head + stream + b"".join(b"\xc1\x00" + p.encode("utf-16-le").ljust(30, b"\0") for p in parts)
    # 29 deleted entries fill the root folder's first cluster, so the second file is in its second
    folder = entries("longer-name.txt", 3, len(text), False) + (b"\x05" + bytes(31)) * 29 + entries("HI.APP", 8, len(app), True)
    boot = bytearray(512)
    boot[0:11] = b"\xeb\x76\x90EXFAT   "
    struct.pack_into("<QQIIIII", boot, 64, at, heap + count * spc, fat, (count + 2 + 127) // 128, heap, count, 2)
    boot[108], boot[109], boot[110] = 9, 1, 1
    boot[510:512] = b"\x55\xaa"
    mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\0\0\0", 0x07, b"\0\0\0", at, heap + count * spc)
    mbr[510:512] = b"\x55\xaa"
    with open(path, "wb") as f:
        def put(block, data): f.seek(block * 512); f.write(data)
        def cluster(c, data): put(at + heap + (c - 2) * spc, data)
        put(0, mbr); put(at, boot); put(at + fat, struct.pack("<%dI" % len(table), *table))
        cluster(2, folder[:1024]); cluster(5, folder[1024:])
        cluster(3, text[:1024]); cluster(7, text[1024:])
        cluster(8, app)
        f.truncate((at + heap + count * spc) * 512)

stick = str(tmp / "exfat.img")
make_exfat(stick, (arch / "uapp_hello.bin").read_bytes())
QK["-"] = ("minus",)
q, uart, say = boot_once("exfat")
try:
    o = say("stick ls", "joshua@tree %")
    check("stick ls lists an exFAT drive, long names and both root clusters", "longer-name.txt" in o and "HI.APP" in o, o[-600:])
    o = say("stick cat longer-name.txt", "end of the exfat file")
    check("stick cat follows a file's chain through the exFAT FAT", "end of the exfat file" in o, o[-400:])
    o = say("stick run hi", "M3c app hi exit", 30)
    check("stick run hi runs HI.APP from the exFAT drive", "M3c app hi exit" in o, o[-700:])
    o = say("stick cat nofile.txt", "stick: ")
    check("a file that is not on the exFAT drive is said so", "no file" in o, o[-300:])
    check("no kernel crash, no USB timeout (exFAT drive)", "KERNEL CRASH" not in uart() and "usb disk timeout" not in uart() and q.poll() is None, uart()[-400:])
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
print("PASS: a USB stick on the xHCI controller is found, listed, read and copied from, and the card is the disk again after; a stick a Mac formatted lists, reads, and runs the app copied onto it (17.2.0)")
