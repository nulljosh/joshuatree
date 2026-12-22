#!/usr/bin/env python3
"""Talli, the store app that says when the next BC assistance cheque lands (store/talli.c).

Builds it with tools/mkapp.sh, puts it in JT/APPS/ on the check card, and boots the caltest build (its clock stands still) at
noon in Vancouver on 22 December 2026, the week after the December cheque. At the Terminal:
  1. `userrun talli` opens a window: next is 2027-01-20, in 29 days, and there is no amount yet.
  2. E, 1750.505, Enter: the third digit after the point is refused, and TALLI.TXT on the card reads "amount 1750.50".
     The amount itself is never said on the UART.
  3. Space ticks the 16 December cheque, twice more takes it off and puts it back; the card reads "paid 2026-12-16".
  4. Esc closes it, and opened again it has the amount and the tick.
  5. E, 9, Esc leaves the amount as it was.
Then the list is held against Talli's own: every day in DAYS is a Wednesday, in order, one a month.
JT_TALLI_SHOT=folder keeps the pictures.
Discriminating: drop save() from tick() and step 3's file has no paid line; let edit_key take a third digit and step 2 fails.
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools is missing.
Usage: tools/checks/arm64-talli-check.py   (from the repo root)
"""
import datetime, json, os, re, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy", "mtype")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-talli"))
shots = os.environ.get("JT_TALLI_SHOT")

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-600:]), flush=True)
    if not ok: fails.append(name)

days = [int(d) for d in re.findall(r"\b202[67]\d{4}\b", re.search(r"DAYS\[\] = \{(.*?)\};", (root / "store/talli.c").read_text(), re.S).group(1))]
real = [datetime.date(d // 10000, d // 100 % 100, d % 100) for d in days]
check("the cheque days are Wednesdays, one a month, in order", len(real) == 24 and all(d.weekday() == 2 for d in real)
      and [(d.year, d.month) for d in real] == [(y, m) for y in (2026, 2027) for m in range(1, 13)], days)

utc = int(datetime.datetime(2026, 12, 22, 20, 0, tzinfo=datetime.timezone.utc).timestamp())
subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
r = subprocess.run(["make", "-C", str(arch), "cal-kernel8.elf", "CAL_UTC=%d" % utc], capture_output=True, text=True, timeout=600)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
mk = subprocess.run([str(root / "tools/mkapp.sh"), str(root / "store/talli.c"), str(tmp / "TALLI.APP")], capture_output=True, text=True, timeout=300)
if mk.returncode: print("FAIL: store/talli.c does not build: " + mk.stdout + mk.stderr); sys.exit(1)

card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode or mt("mmd", "::JT/APPS").returncode or mt("mcopy", "-o", str(tmp / "TALLI.APP"), "::JT/APPS/TALLI.APP").returncode:
    print("FAIL: mtools could not put TALLI.APP on the check card"); sys.exit(1)
log, sock = tmp / "uart", tmp / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-device", "ramfb", "-device", "virtio-keyboard-device", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "cal-kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        if q.poll() is not None: return False
        time.sleep(0.1)
    return False
try:
    if not wait_for("M2 input ready", 60): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    QK = {" ": ("spc",), ".": ("dot",)}
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    def say(t, until, secs=15):
        n = len(uart())
        for ch in t: key(*QK.get(ch, (ch,)))
        key("ret"); wait_for(until, secs, n); time.sleep(0.3)
        return uart()[n:]
    key("f2")
    if not wait_for("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal: %r" % uart()[-300:])
    time.sleep(0.5)
    def shot(name):
        if shots: time.sleep(0.4); command("screendump", filename=os.path.join(os.path.abspath(shots), name + ".ppm"))
    def saved(): return mt("mtype", "::JT/TALLI.TXT").stdout.decode(errors="replace").replace("\r", "")
    def press(*keys_then):
        *keys, until = keys_then
        n = len(uart())
        for k in keys: key(k)
        ok = wait_for(until, 10, n); time.sleep(0.4)
        return ok
    out = say("userrun talli", "talli: no amount yet")
    check("it opens, and the next cheque is 20 January, in 29 days", "talli: next 2027-01-20 in 29 days" in out and "talli: no amount yet" in out, out)
    shot("1-new")
    check("E starts typing an amount", press("e", "talli: editing"), uart()[-300:])
    for ch in "1750.505": key(*QK.get(ch, (ch,)))
    shot("2-typing")
    check("Enter keeps it", press("ret", "talli: saved"), uart()[-300:])
    check("the card has it, with two digits after the point", "amount 1750.50\n" in saved(), saved())
    check("and the amount is not said out loud on the serial line", "1750" not in uart(), "")
    check("Space ticks off December's cheque", press("spc", "talli: ticked 2026-12-16"), uart()[-300:])
    check("the card has the tick", "paid 2026-12-16\n" in saved(), saved())
    shot("3-ticked")
    check("Space again takes it off", press("spc", "talli: unticked 2026-12-16") and "paid" not in saved(), saved())
    press("spc", "talli: ticked")
    n = len(uart()); key("esc")
    check("Esc closes it", wait_for("talli: closed", 10, n) and wait_for("M3c app talli exit 0", 10, n), uart()[n:][-300:])
    time.sleep(0.5); key("f2"); time.sleep(0.8)
    out = say("userrun talli", "talli: has an amount")
    check("opened again, it remembers", "talli: has an amount" in out, out)
    press("e", "talli: editing"); key("9"); key("esc"); time.sleep(0.4)
    check("Esc while typing changes nothing", "amount 1750.50\n" in saved() and "talli: closed" not in uart()[-40:], saved())
    shot("4-again")
    check("no kernel crash", "KERNEL CRASH" not in uart(), uart()[-600:])
finally:
    q.kill(); q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: Talli shows the next cheque day, keeps the amount and the ticks on the card, and says neither")
