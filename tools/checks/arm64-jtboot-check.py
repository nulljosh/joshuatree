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
  7. (30.33.0) The serial loader on raspi4b: tools/serial-load.py sends a small signed kernel over the mini UART and it runs;
     a damaged block is sent again, an OS.TRY on the card becomes OS.NEW, and a wrong signature is refused.
Discriminating: make boot0.c's load skip appsig_os_ok and 2 and 3 start the flipped kernel; drop the OS.TRY test and 4
never rolls back; drop update_tick's clear and 5 leaves OS.TRY; drop boot0_main's serial_load and 7 never starts. Skips
without clang, ld.lld, QEMU, mtools or openssl."""
import importlib.util, os, shutil, subprocess, sys, time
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

def boot(secs, until=None, pi=False):
    log = tmp / "uart"
    if log.exists(): log.unlink()
    if pi:   # the Pi's console is the mini UART, QEMU's second serial port
        cmd = ["qemu-system-aarch64", "-machine", "raspi4b", "-display", "none", "-serial", "null", "-serial", "file:" + str(log),
               "-kernel", str(arch / "pi-jtboot.elf"), "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "sd-card,drive=card,bus=/generic-sdhci/sd-bus"]
    else:
        cmd = ["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
               "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device",
               "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
               "-display", "none", "-serial", "file:" + str(log), "-kernel", str(arch / "jtboot.elf")]
    q = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    end = time.time() + secs
    try:
        while time.time() < end:
            t = log.read_text(errors="replace") if log.exists() else ""
            if until and until in t: time.sleep(0.5); break
            if q.poll() is not None: break
            time.sleep(0.2)
    finally:
        q.kill(); q.wait()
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

# 7. the serial loader: a small signed kernel that prints one line on the mini UART, over QEMU's serial socket
spec = importlib.util.spec_from_file_location("serial_load", root / "tools/serial-load.py")
sl = importlib.util.module_from_spec(spec); spec.loader.exec_module(sl)
(tmp / "s.S").write_text("""    mov w1, #0x5040
    movk w1, #0xfe21, lsl #16
    adr x2, msg
1:  ldrb w3, [x2], #1
    cbz w3, 3f
2:  ldr w4, [x1, #0x14]
    tbz w4, #5, 2b
    str w3, [x1]
    b 1b
3:  wfe
    b 3b
msg: .asciz "serial kernel is up\\n"
    .balign 4
    .space 9000, 0x5a
""")
run("clang", "-target", "aarch64-none-elf", "-c", tmp / "s.S", "-o", tmp / "s.o")
run("ld.lld", "-Ttext=0x80000", "-e", "0x80000", "--oformat", "binary", "-o", tmp / "s.img", tmp / "s.o")
small = (tmp / "s.img").read_bytes()
SERUP = "serial kernel is up"
def serial_boot(drive, secs=60):   # QEMU waits for the socket's other end; drive(path) returns what the console said
    sock = tmp / "ser"
    if sock.exists(): sock.unlink()
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "raspi4b", "-display", "none", "-serial", "null", "-serial", "unix:%s,server=on,wait=on" % sock,
                          "-kernel", str(arch / "pi-jtboot.elf"), "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "sd-card,drive=card,bus=/generic-sdhci/sd-bus"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        end = time.time() + 20
        while not sock.exists() and time.time() < end: time.sleep(0.1)
        time.sleep(0.5)
        return drive(str(sock), time.time() + secs)
    finally:
        q.kill(); q.wait()
def by_tool(path, end):   # as Joshua runs it
    log = tmp / "tool"
    with open(log, "wb") as f:
        t = subprocess.Popen([sys.executable, str(root / "tools/serial-load.py"), path, str(tmp / "s.img"), "--key", str(tmp / "key.pem")], stdout=f, stderr=subprocess.STDOUT)
        try:
            while time.time() < end and t.poll() is None and SERUP not in log.read_text(errors="replace"): time.sleep(0.2)
        finally:
            t.kill(); t.wait()
    return log.read_text(errors="replace")
def by_hand(sig, until, hurt=0):   # the same code, with one byte of the hurt-th write flipped on its way
    def drive(path, end):
        out, writes = [], [0]
        line = sl.Line(path); plain = line.write
        def write(data):
            writes[0] += 1
            plain(bytes([data[0] ^ 1]) + data[1:] if writes[0] == hurt else data)
        line.write = write
        try:
            sl.wait_for_pi(line, out.append)
            sl.send(line, small, sig)
            while time.time() < end and until.encode() not in b"".join(out): out.append(line.read(1))
        except SystemExit as e: out.append(str(e).encode())
        return b"".join(out).decode(errors="replace") + "\nwrites %d" % writes[0]
    return drive
fresh({})
out = serial_boot(by_tool)
check("7a. raspi4b: tools/serial-load.py starts a signed kernel over the serial line", "jtboot: starting the serial kernel, %d bytes, signature good" % len(small) in out and SERUP in out, out[-900:])
fresh({"OS.TRY": b"1"})
out = serial_boot(by_hand(sign(small), SERUP, hurt=4))   # writes: JTSL, the lengths, block 1, block 2 (hurt), block 2 again, block 3
check("7b. a damaged block is sent again, and the card's own new kernel gets its try back", SERUP in out and "writes 6" in out and get("OS.TRY") is None and get("OS.NEW") is not None, out[-900:])
fresh({})
out = serial_boot(by_hand(good_sig, "nothing was started"))
check("7c. a serial kernel with the wrong signature is refused and the card is next", "the serial kernel refused, it does not match its signature" in out and "there is no OS.IMG" in out and SERUP not in out, out[-900:])

if fails:
    print("FAIL: %d of the jtboot checks failed" % len(fails)); sys.exit(1)
print("PASS: jtboot starts only a signed kernel, on virt and on the Pi's raspi4b: a flipped byte is refused (OS.OLD starts, or nothing does), and a new kernel that hangs rolls back to the last good one while one that runs clears its try")
