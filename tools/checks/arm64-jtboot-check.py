#!/usr/bin/env python3
"""24.1.0, toward 25's verified boot: jtboot (arch/arm64/boot0.c), a first stage that checks the kernel's signature before it
runs it and rolls a new kernel back when it never finishes starting. On QEMU virt with throwaway keys (tools/signapp.sh
--new-key built in as APP_KEY, tools/release-key.sh --local as RELEASE_KEY; every signature by tools/release-sign.sh, as
release.yml signs a release). QEMU loads jtboot.elf; the card (tools/checks/sdcard.py's) holds the kernels in JT/:
  1. OS.IMG (kernel8-virt.img) and its OS.SIG: jtboot starts it and the desktop comes up.
  2. One flipped byte in OS.IMG, the good kernel as OS.OLD and OS.OSG: OS.IMG is refused, OS.OLD starts.
  3. The flipped OS.IMG and no OS.OLD: jtboot stops and nothing starts.
  4. A signed OS.IMG that hangs on its first instruction (`b .`), marked new (OS.NEW): jtboot swaps the marker for OS.TRY
     and starts it; it never gets anywhere. On the next start jtboot finds OS.TRY, puts OS.OLD back as OS.IMG (the card's
     OS.IMG is the good kernel again, byte for byte), clears OS.TRY and the desktop comes up.
  5. The good kernel marked new: it gets its one try, runs, and after its settling time clears OS.TRY itself
     (update.c update_tick); the card has no OS.TRY after.
  6. (24.2.0) The Pi's jtboot (pi-jtboot.elf) on QEMU's raspi4b, the card on its SD slot: a signed kernel8.img as OS.IMG
     starts at 0x80000 and brings its other three cores up through the spin table jtboot kept them on; a flipped byte is
     refused and OS.OLD starts instead.
  7. (30.35.0) tools/serial-load.py sends a small signed kernel, one that prints a word, over the serial port: it runs, on
     virt and on raspi4b, and a try the card's own kernel had failed is kept for the next start (OS.TRY back to OS.NEW).
     With one flipped byte it is refused and the card's OS.IMG starts.
Discriminating: make boot0.c's b0_serial skip appsig_os_ok and 7b runs the flipped kernel; leave OS.TRY alone and 7a fails; make boot0.c's load skip appsig_os_ok and 2 and 3 start the flipped kernel; drop the OS.TRY test and 4
never rolls back; drop update_tick's clear and 5 leaves OS.TRY. Skips without clang, ld.lld, QEMU, mtools or openssl."""
import os, shutil, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy", "openssl")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64, mtools or openssl not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-jtboot"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)
def run(*a):
    r = subprocess.run([str(x) for x in a], capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stdout[-1500:], r.stderr[-1500:]); print("FAIL: %s did not run" % a[0]); sys.exit(1)
    return r

run(root / "tools/signapp.sh", "--new-key", tmp / "key.pem", tmp / "key.h")
run(root / "tools/release-key.sh", "--local", tmp / "rel.pem", tmp / "rel.h")
subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
run("make", "-C", arch, "jtboot.elf", "kernel8-virt.img", "pi-jtboot.elf", "kernel8.img", "APP_KEY=%s" % (tmp / "key.h"), "RELEASE_KEY=%s" % (tmp / "rel.h"))
good = (arch / "kernel8-virt.img").read_bytes()
def sign(data):
    (tmp / "img").write_bytes(data)
    run(root / "tools/release-sign.sh", tmp / "img", tmp / "rel.pem", tmp / "rel.h", tmp / "sig")
    return (tmp / "sig").read_bytes()
good_sig = sign(good)
bad = bytearray(good); bad[len(bad) // 2] ^= 0x01; bad = bytes(bad)
hang = b"\x00\x00\x00\x14" * 1024   # b . , 4 KiB of it
hang_sig = sign(hang)

MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
card = str(tmp / "card.img")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *[str(x) for x in a[1:]]], capture_output=True, env=MT)
def put(name, data):
    (tmp / "f").write_bytes(data)
    if mt("mcopy", "-o", tmp / "f", "::JT/" + name).returncode: print("FAIL: mtools could not write " + name); sys.exit(1)
def get(name):
    if (tmp / "g").exists(): (tmp / "g").unlink()
    return (tmp / "g").read_bytes() if mt("mcopy", "-o", "::JT/" + name, tmp / "g").returncode == 0 and (tmp / "g").exists() else None
def fresh(files):
    build_card(card, False)
    mt("mmd", "::JT")
    for k, v in files.items(): put(k, v)

def boot(secs, until=None, pi=False, wire=None):   # wire: (image, signature) for serial-load.py to send
    log, sock = tmp / "uart", tmp / "wire.sock"
    for f in (log, sock):
        if f.exists(): f.unlink()
    port = "unix:%s,server=on,wait=on" % sock if wire else "file:" + str(log)   # wait=on: nothing runs until the sender is there
    if pi:   # the Pi's console is the mini UART, QEMU's second serial port
        cmd = ["qemu-system-aarch64", "-machine", "raspi4b", "-display", "none", "-serial", "null", "-serial", port,
               "-kernel", str(arch / "pi-jtboot.elf"), "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "sd-card,drive=card,bus=/generic-sdhci/sd-bus"]
    else:
        cmd = ["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
               "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device",
               "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
               "-display", "none", "-serial", port, "-kernel", str(arch / "jtboot.elf")]
    q = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sender = None
    end = time.time() + secs
    try:
        if wire:
            (tmp / "wire.img").write_bytes(wire[0]); (tmp / "wire.sig").write_bytes(wire[1])
            while not sock.exists() and q.poll() is None and time.time() < end: time.sleep(0.1)
            time.sleep(0.3)   # bound, then listening
            with open(log, "wb") as f:   # the sender shows the console on its stdout
                sender = subprocess.Popen([sys.executable, str(root / "tools/serial-load.py"), str(sock), str(tmp / "wire.img"), str(tmp / "wire.sig")], stdout=f, stderr=subprocess.DEVNULL)
        while time.time() < end:
            t = log.read_text(errors="replace") if log.exists() else ""
            if until and until in t: time.sleep(0.5); break
            if q.poll() is not None: break
            time.sleep(0.2)
    finally:
        q.kill(); q.wait()
        if sender: sender.kill(); sender.wait()
    return log.read_text(errors="replace") if log.exists() else ""

UP = "M2 input ready"   # the desktop's own boot reached its input loop
fresh({"OS.IMG": good, "OS.SIG": good_sig})
out = boot(60, UP)
check("1. a signed OS.IMG starts and the desktop comes up", "jtboot: starting OS.IMG" in out and "signature good" in out and UP in out, out[-900:])

fresh({"OS.IMG": bad, "OS.SIG": good_sig, "OS.OLD": good, "OS.OSG": good_sig})
out = boot(60, UP)
check("2. a flipped byte is refused and OS.OLD starts", "OS.IMG refused, it does not match its signature" in out and "jtboot: starting OS.OLD" in out and UP in out, out[-900:])

fresh({"OS.IMG": bad, "OS.SIG": good_sig})
out = boot(15, "stopped, nothing was started")
check("3. a flipped byte with no OS.OLD stops, and nothing starts", "OS.IMG refused" in out and "there is no OS.OLD; stopped, nothing was started" in out and UP not in out, out[-900:])

fresh({"OS.IMG": hang, "OS.SIG": hang_sig, "OS.OLD": good, "OS.OSG": good_sig, "OS.NEW": b"1"})
out = boot(8)
check("4a. a new kernel gets one try (OS.NEW becomes OS.TRY) and this one hangs", "OS.IMG is new; it gets one try" in out and "jtboot: starting OS.IMG, 4096 bytes" in out and UP not in out and get("OS.TRY") is not None and get("OS.NEW") is None, out[-900:])
out = boot(60, UP)
check("4b. the next start rolls back: OS.OLD is OS.IMG again and the desktop comes up",
      "never finished starting last time; rolling back to OS.OLD" in out and "OS.OLD is OS.IMG again" in out and UP in out and get("OS.TRY") is None and get("OS.IMG") == good, out[-900:])

fresh({"OS.IMG": good, "OS.SIG": good_sig, "OS.OLD": good, "OS.OSG": good_sig, "OS.NEW": b"1"})
out = boot(90, "OS.TRY cleared")
check("5. a good new kernel clears OS.TRY itself once it has run a while", "OS.IMG is new; it gets one try" in out and "this kernel is on its one try" in out and "kept, OS.TRY cleared" in out and get("OS.TRY") is None, out[-900:])

pi = (arch / "kernel8.img").read_bytes()
pi_sig = sign(pi)
pi_bad = bytearray(pi); pi_bad[len(pi_bad) // 3] ^= 0x80; pi_bad = bytes(pi_bad)
PIUP = "core 3 up"
fresh({"OS.IMG": pi, "OS.SIG": pi_sig})
out = boot(60, PIUP, pi=True)
check("6a. raspi4b: the Pi's jtboot starts a signed kernel8.img and its cores come up", "jtboot: starting OS.IMG, %d bytes, signature good" % len(pi) in out and "Joshua Tree on ARM64" in out and PIUP in out, out[-900:])
fresh({"OS.IMG": pi_bad, "OS.SIG": pi_sig, "OS.OLD": pi, "OS.OSG": pi_sig})
out = boot(60, PIUP, pi=True)
check("6b. raspi4b: a flipped byte is refused and OS.OLD starts", "OS.IMG refused, it does not match its signature" in out and "jtboot: starting OS.OLD" in out and PIUP in out, out[-900:])

SAID = "OVER-THE-WIRE"
def talker(uart):   # movz x1, uart >> 16, lsl 16; movk x1, uart & 0xffff; then movz w0, letter; str w0, [x1] for each; b . ; 64 KiB of it
    code = [0xD2A00001 | (uart >> 16) << 5, 0xF2800001 | (uart & 0xFFFF) << 5]
    for c in SAID: code += [0x52800000 | ord(c) << 5, 0xB9000020]
    return b"".join(w.to_bytes(4, "little") for w in code + [0x14000000]).ljust(65536, b"\x5a")
wire = talker(0x09000000)
wire_sig = sign(wire)
wire_bad = bytearray(wire); wire_bad[40000] ^= 0x01; wire_bad = bytes(wire_bad)
fresh({"OS.IMG": hang, "OS.SIG": hang_sig, "OS.TRY": b"1"})
out = boot(60, SAID, wire=(wire, wire_sig))
check("7a. a signed kernel sent over serial runs, and the card's failed try waits for the next start",
      "jtboot: starting the serial kernel, 65536 bytes, signature good" in out and SAID in out and get("OS.TRY") is None and get("OS.NEW") is not None and get("OS.IMG") == hang, out[-900:])
fresh({"OS.IMG": hang, "OS.SIG": hang_sig})
out = boot(60, "jtboot: starting OS.IMG", wire=(wire_bad, wire_sig))
check("7b. one flipped byte over serial is refused and the card's kernel starts", "the serial kernel refused, it does not match its signature" in out and "jtboot: starting OS.IMG" in out and SAID not in out, out[-900:])
wire = talker(0xFE215040)
fresh({"OS.IMG": hang, "OS.SIG": hang_sig})
out = boot(60, SAID, pi=True, wire=(wire, sign(wire)))
check("7c. raspi4b: a signed kernel sent over serial runs", "jtboot: starting the serial kernel, 65536 bytes, signature good" in out and SAID in out, out[-900:])

if fails:
    print("FAIL: %d of the jtboot checks failed" % len(fails)); sys.exit(1)
print("PASS: jtboot starts only a signed kernel, on virt and on the Pi's raspi4b: a flipped byte is refused (OS.OLD starts, or nothing does), and a new kernel that hangs rolls back to the last good one while one that runs clears its try; a kernel sent over serial meets the same check")
