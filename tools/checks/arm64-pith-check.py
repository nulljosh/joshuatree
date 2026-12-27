#!/usr/bin/env python3
"""pith runs on the Pi: at the Terminal, `pith c` packs a 3D mesh (binary STL and text OBJ) and `pith d` gives back the same
bytes. Builds the virt kernel, puts the files on the check card (sdcard.py, mtools), boots headless, then reads the card.
A file already there is not written over, and a damaged file is refused. Discriminating: drop the `pith` word from cmd.c
and nothing runs; break __cxa_throw and the damaged file does not say why. Skips without clang, ld.lld, QEMU or mtools."""
import json, math, os, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-pith"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)

def sphere(n):
    def p(i, j):
        a, b = math.pi * i / n, 2 * math.pi * j / n
        return (10 * math.sin(a) * math.cos(b), 10 * math.sin(a) * math.sin(b), 10 * math.cos(a))
    return [t for i in range(n) for j in range(n) for t in ((p(i, j), p(i + 1, j), p(i + 1, j + 1)), (p(i, j), p(i + 1, j + 1), p(i, j + 1)))]
tris = sphere(60)
stl = bytes(80) + struct.pack("<I", len(tris)) + b"".join(struct.pack("<12fH", 0, 0, 0, *[c for v in t for c in v], 0) for t in tris)
obj = "".join("v %.6f %.6f %.6f\n" % v for t in tris[:2000] for v in t).encode()
big = "".join("v %.6f %.6f %.6f\n" % v for t in sphere(250) for v in t).encode()[:6 << 20]
files = {"M.STL": stl, "M.OBJ": obj, "M.BIG": big, "HUGE.DAT": bytes(7 << 20), "BAD.PTH": b"PITH\x0b\x01junk that is not a block"}

r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)

card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
mt("mmd", "::JT")
for name, data in files.items():
    (tmp / name).write_bytes(data)
    if mt("mcopy", "-o", str(tmp / name), "::JT/" + name).returncode: print("FAIL: mtools could not fill the card"); sys.exit(1)

log, sock = tmp / "uart", tmp / "qmp"
for p in (log, sock):
    if p.exists(): p.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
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
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.1)
    def run(line, secs=240):
        n = len(uart())
        for c in line:
            if c.isupper(): key("shift", c.lower())
            else: key({" ": "spc", ".": "dot"}.get(c, c))
        key("ret")
        wait_for("userrun pith: exit", secs, n)
        time.sleep(0.3)
        return "\n".join(l for l in uart()[n:].splitlines() if not l.startswith(("key ", "M3c svc")))
    key("f2")
    if not wait_for("terminal open", 15): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)
    for stem, ext in (("S", "STL"), ("O", "OBJ"), ("X", "BIG")):
        start = time.time()
        out = run("pith c M.%s %s.PTH" % (ext, stem))
        check("pith packs the %s (%.0f s in QEMU)" % (ext, time.time() - start), "userrun pith: exit 0" in out, out)
        out = run("pith d %s.PTH %s.OUT" % (stem, stem))
        check("pith unpacks it", "userrun pith: exit 0" in out, out)
    out = run("pith c M.STL S.PTH")
    check("it does not write over a file", "already there" in out and "exit 1" in out, out)
    out = run("pith c M.OBJ M.STL")
    check("nor over a file too big for open", "already there" in out and "exit 1" in out, out)
    out = run("pith c HUGE.DAT H.PTH")
    check("an input over 6 MB is refused", "over 6 MB" in out and "exit 1" in out, out)
    out = run("pith d BAD.PTH B.OUT")
    check("a damaged file is refused, with a reason", "pith: " in out and "exit 1" in out, out)
finally:
    q.kill(); q.wait()
for stem, ext in (("S", "STL"), ("O", "OBJ"), ("X", "BIG")):
    for name in (stem + ".PTH", stem + ".OUT"):
        (tmp / name).unlink(missing_ok=True)
        mt("mcopy", "::JT/" + name, str(tmp / name))
    got = (tmp / (stem + ".OUT")).read_bytes() if (tmp / (stem + ".OUT")).exists() else b""
    packed = (tmp / (stem + ".PTH")).read_bytes() if (tmp / (stem + ".PTH")).exists() else b""
    check("the %s came back byte for byte: %d -> %d" % (ext, len(files["M." + ext]), len(packed)), got == files["M." + ext], (len(got), len(packed)))
(tmp / "KEPT").unlink(missing_ok=True)
mt("mcopy", "::JT/M.STL", str(tmp / "KEPT"))
check("M.STL is as it was", (tmp / "KEPT").exists() and (tmp / "KEPT").read_bytes() == stl)
print("FAIL: " + ", ".join(fails) if fails else "PASS: pith packs and unpacks on the Pi")
sys.exit(1 if fails else 0)
