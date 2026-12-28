#!/usr/bin/env python3
"""42, first slice: Sheets on the Pi. The formula engine against a reference workbook (tools/checks/sheets/calc_test.c),
then in QEMU: a CSV on the card opens with its sums, a changed quantity changes them, and the card holds the formulas.
JT_SHEETS_SHOTS=DIR keeps the screen. Usage: tools/checks/arm64-sheets-check.py   (from the repo root)
"""
import json, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mtype", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-sheets"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-600:]))
    if not ok: fails.append(name)

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=600)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)

card = str(tmp / "card.img"); build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *map(str, a[1:])], capture_output=True, env=MT)
mt("mmd", "::JT")
# the calculator first, on this Mac: the reference workbook
r = subprocess.run(["cc", "-fsanitize=address,undefined", "-I", str(root / "user"), str(root / "tools/checks/sheets/calc_test.c"), "-o", str(tmp / "calc")], capture_output=True, text=True)
r = r if r.returncode else subprocess.run([str(tmp / "calc")], capture_output=True, text=True, timeout=30)
check("the reference workbook computes and saves as a known spreadsheet does", r.returncode == 0, r.stdout + r.stderr)
DOC = b"Item,Qty,Price,Total\nTent,1,189.99,=B2*C2\nStove,2,45.5,=B3*C3\nFuel,6,7.25,=B4*C4\nSum,,,=SUM(D2:D4)\n"
(tmp / "doc").write_bytes(DOC); mt("mcopy", tmp / "doc", "::JT/SHEET.CSV")
log, sock, shot = tmp / "uart", tmp / "qmp", tmp / "shot.ppm"
def boot():
    if log.exists(): log.unlink()
    return subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-device", "ramfb", "-device", "virtio-keyboard-device", "-nic", "none",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
q = boot()
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        if q.poll() is not None: return False
        time.sleep(0.1)
    return False
try:
    if not wait_for("M2 input ready", 60): print("FAIL: did not boot: %r" % uart()[-600:]); sys.exit(1)
    time.sleep(3.0)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    def key(*qcodes, gap=0.3): command("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(gap)
    def screen():
        command("screendump", filename=str(shot)); time.sleep(0.3)
        parts = shot.read_bytes().split(b"\n", 3); sw, _ = map(int, parts[1].split()); d = parts[3]
        return lambda x, y: tuple(d[(y * sw + x) * 3:(y * sw + x) * 3 + 3])
    def keys(text, after="ret"):
        for ch in text: key(*{"=": ("equal",), "*": ("shift", "8"), " ": ("spc",), ".": ("dot",)}.get(ch, (ch,)), gap=0.1)
        key(after)
    n = len(uart()); key("f1"); time.sleep(0.6); keys("sheets")
    check("Sheets opens from Spotlight", wait_for("sheets: open", 30, n), uart()[n:][-500:])
    time.sleep(1.5)
    for k in ("right", "right", "right", "down", "down", "down", "down"): key(k, gap=0.15)
    n = len(uart()); key("up", gap=0.15); key("down", gap=0.15)
    key("left"); key("left")   # B5, empty
    n = len(uart()); keys("9")
    check("a number typed is kept and saved", wait_for("sheets: saved", 10, n) and "sheets: B5=9" in uart()[n:], uart()[n:][-300:])
    for k in ("up", "up", "up", "up"): key(k, gap=0.15)   # B2 (Enter had gone down to B6)
    n = len(uart()); keys("3")
    check("the tent's quantity becomes 3", wait_for("sheets: B2=3", 10, n), uart()[n:][-300:])
    time.sleep(0.8); command("screendump", filename=str(shot)); time.sleep(0.3)
    if os.environ.get("JT_SHEETS_SHOTS"): shutil.copy(shot, Path(os.environ["JT_SHEETS_SHOTS"]) / "sheets.ppm")
    got = mt("mtype", "::JT/SHEET.CSV").stdout
    want = DOC.replace(b"Tent,1,", b"Tent,3,").replace(b"Sum,,,", b"Sum,9,,")
    check("the card holds the new numbers and the formulas as typed", got == want, got)
    n = len(uart()); keys("=b2*c2")   # a formula as a person types it, in B3 where Enter left us: 3 tents at 189.99
    check("a typed formula is worked out", wait_for("sheets: B3=569.97", 10, n) and b"=b2*c2" in mt("mtype", "::JT/SHEET.CSV").stdout, uart()[n:][-300:])
    n = len(uart()); key("esc")
    check("Esc closes it", wait_for("sheets: closed", 10, n), uart()[n:][-300:])
    check("no kernel crash", "KERNEL CRASH" not in uart() and q.poll() is None, uart()[-400:])
    check("a file that fits is not read only", "sheets: read only" not in uart())
    # the card without the file, with a ninth column in it, and with more than the kernel will open
    for what, data in (("no file", None), ("a file wider than the grid", b"a,b,c,d,e,f,g,h,i\n1,2,3,4,5,6,7,8,9\n"), ("a 70 KB file", b"x\n" * 35000)):
        q.kill(); q.wait(); s.close()
        if data is None: mt("mdel", "::JT/SHEET.CSV")
        else: (tmp / "case").write_bytes(data); mt("mcopy", "-o", tmp / "case", "::JT/SHEET.CSV")
        sock.unlink(missing_ok=True); q = boot()
        if not wait_for("M2 input ready", 60): print("FAIL: did not boot again"); sys.exit(1)
        time.sleep(3.0)
        s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
        command("qmp_capabilities")
        n = len(uart()); key("f1"); time.sleep(0.6); keys("sheets")
        check(what + ": Sheets opens", wait_for("sheets: open", 30, n), uart()[n:][-400:])
        time.sleep(1.0); keys("9")
        if data is None:
            check("no file: a blank sheet that saves", wait_for("sheets: saved", 10, n) and "read only" not in uart()[n:], uart()[n:][-400:])
            check("no file: the number is in it", mt("mtype", "::JT/SHEET.CSV").stdout == b"9\n", mt("mtype", "::JT/SHEET.CSV").stdout)
        else:
            key("delete"); key("esc"); time.sleep(1.0)
            check(what + ": read only, and left exactly as it was", "sheets: read only" in uart()[n:] and "sheets: saved" not in uart()[n:] and mt("mtype", "::JT/SHEET.CSV").stdout == data, uart()[n:][-400:])
finally:
    q.kill(); q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
if fails: print("FAIL: %d of the Sheets checks" % len(fails)); sys.exit(1)
print("PASS: Sheets works out its formulas and saves them as CSV")
