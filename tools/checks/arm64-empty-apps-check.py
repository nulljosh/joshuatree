#!/usr/bin/env python3
"""The empty Music and Books screens of the ARM64 desktop are words alone, with no tree in them (30.0.2; Joshua: "i thought we
removed the logo from inside the app").

Boots the virt build with a keyboard and the check card, which has no JT/MUSIC songs and no JT/BOOKS books. Spotlight (F1, the
letters, Enter) opens each app in turn; for each one:
  1. the app logs an empty library (`music: library n=0`, `books: books=0`);
  2. a screendump of its library has the caption's ink, and none of the painted tree's terracotta (the 3.7.0 mascot had over 60
     such pixels). Esc closes each app.
Then a second boot with one book as big as the King James Bible (30.33.0, issue 1278): Books opens it, which it refused at 3 MB,
and Find goes to words on its last page without the watchdog stopping the app.
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools is missing.
Usage: tools/checks/arm64-empty-apps-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else "  (" + str(detail)[-600:] + ")"))
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-empty-apps")
subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
r = subprocess.run(["make", "-C", arch, "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print("FAIL: arch/arm64 `make kernel8.elf` does not build:\n" + (r.stdout + r.stderr)[-1500:]); sys.exit(1)

card = os.path.join(tmp, "card.img")
build_card(card, False)
log, sock = os.path.join(tmp, "uart"), os.path.join(tmp, "qmp")
def start():
    return subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                             "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device",
                             "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                             "-display", "none", "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                             "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
q = start()
def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
def wait_re(pat, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        m = re.search(pat, uart()[after:])
        if m: return m
        time.sleep(0.05)
    return None
def wait_for(text, secs, after=0): return wait_re(re.escape(text), secs, after)
try:
    if not wait_for("M2 input ready", 60) or not wait_for("sd fat32 partition at block 2048", 20):
        fails.append("the desktop or the card did not come up: %r" % uart()[-600:]); raise SystemExit
    time.sleep(0.5)
    s_ = socket.socket(socket.AF_UNIX); s_.settimeout(20); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    cmd("qmp_capabilities")
    def key(*qcodes): cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(0.15)
    def shot():
        path = os.path.join(tmp, "shot%d.ppm" % time.monotonic_ns())
        cmd("screendump", filename=path)
        for _ in range(30):
            if os.path.exists(path) and os.path.getsize(path) >= 800 * 600 * 3: break
            time.sleep(0.1)
        parts = open(path, "rb").read().split(b"\n", 3)
        return int(parts[1].split()[0]), parts[3]
    def count(img, x, y, w, h, test):
        n = 0
        for j in range(y, y + h):
            for i in range(x, x + w):
                o = (j * img[0] + i) * 3
                if test(*img[1][o:o + 3]): n += 1
        return n
    warm = lambda r, g, b: r > 140 and r - g > 40 and r - b > 50   # the painted tree's soil and its warm tints, never the grey or ink words
    dark = lambda r, g, b: max(r, g, b) < 0x90                     # caption ink

    for app, lib, area in (("music", "music: library n=0\n", "left pane"), ("books", "books: books=0\n", "page")):
        n0 = len(uart())
        key("f1")
        if not wait_for("spotlight open", 5, n0): fails.append("F1 did not open Spotlight for %s" % app); break
        for k in app: key(k)
        key("ret")
        m = wait_re(r"M3c window %s (\d+)x(\d+) at (\d+),(\d+)\n" % app, 10, n0)
        check("%s: Enter starts it at EL0 in its own window" % app, m, uart()[n0:][-400:])
        if not m: break
        cw, ch, cx, cy = map(int, m.groups())
        check("%s: it reports an empty library" % app, wait_for(lib, 10, n0), uart()[n0:][-400:])
        wait_for("M3c window %s first frame" % app, 5, n0); time.sleep(0.6)
        img = shot()
        if app == "music":   # the library pane, its words from LIST_Y 46
            lw = min(270, max(150, cw // 3))
            pane, cap = (cx + 10, cy + 46, lw - 4, 200), (cx + 20, cy + 46 + 4, 130, 24)
        else:                # the page, its words in the middle
            pane, cap = (cx + cw // 2 - 100, cy + 50, 200, ch - 60), (cx + cw // 2 - 60, cy + ch // 2 - 26, 120, 24)
        w_, i_ = count(img, *pane, warm), count(img, *cap, dark)
        check("%s: no tree in the %s (%d warm pixels)" % (app, area, w_), w_ < 10, w_)
        check("%s: the caption is there (%d ink pixels)" % (app, i_), i_ > 20, i_)
        if app == "music":   # 30.19.2: the empty cover is a quiet grey tile, not the app's blue icon
            tile = (cx + lw + 28, cy + 40, 110, 120)
            b_ = count(img, *tile, lambda r, g, b: b > 150 and b - r > 90)
            check("music: the empty cover is grey, not the blue icon (%d blue pixels)" % b_, b_ < 40, b_)
        n1 = len(uart())
        key("esc")
        check("%s: Esc closes it" % app, wait_for("M3c app %s exit 0" % app, 6, n1), uart()[n1:][-300:])
        time.sleep(0.5)
    u = uart().partition("M3c app music starts")[2]   # the boot's own EL0 probes fault on purpose
    for bad in ("M3 EL0 fault", "KERNEL CRASH", "oom", "M3c load FAIL"):
        check("%r never printed once Music started" % bad, bad not in u, u[-300:])

    # 30.33.0: a book the size of the King James Bible, on a card of its own
    q.kill(); q.wait()
    book = os.path.join(tmp, "KJV.TXT")
    with open(book, "w") as b:
        for i in range(60000): b.write("%d:%d And these are the words of the line numbered %06d, one after another.\n" % (i // 30 + 1, i % 30 + 1, i))
        b.write("22:21 The grace of our Lord be with you all. Amen.\n")
    size = os.path.getsize(book)
    check("the big book is over 4.4 MB and under 6 (%d bytes)" % size, 4400000 < size < 6 << 20)
    card, log, sock = (os.path.join(tmp, n) for n in ("card2.img", "uart2", "qmp2"))
    build_card(card, False)
    for a in (("mmd", "::JT"), ("mmd", "::JT/BOOKS"), ("mcopy", book, "::JT/BOOKS/KJV.TXT")):
        m = subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, text=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1"))
        if m.returncode: fails.append("mtools could not write %r: %s" % (a, m.stderr)); raise SystemExit
    q = start()
    if not wait_for("M2 input ready", 60) or not wait_for("sd fat32 partition at block 2048", 20):
        fails.append("the second boot did not come up: %r" % uart()[-600:]); raise SystemExit
    time.sleep(0.5)
    s_ = socket.socket(socket.AF_UNIX); s_.settimeout(20); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    cmd("qmp_capabilities")
    n0 = len(uart())
    key("f1")
    if not wait_for("spotlight open", 5, n0): fails.append("F1 did not open Spotlight on the second boot"); raise SystemExit
    for k in "books": key(k)
    key("ret")
    check("books: the big book is on the shelf", wait_for("books: books=1\n", 15, n0), uart()[n0:][-400:])
    time.sleep(0.6); key("ret")
    check("books: it opens", wait_for("books: open KJV.TXT page 1\n", 60, n0), uart()[n0:][-400:])
    time.sleep(0.5); key("f")
    for k in "grace of our lord": key("spc" if k == " " else k)
    key("ret")
    m = wait_re(r"books: found page (\d+)\n", 120, n0)
    check("books: Find goes to its last line", m and int(m.group(1)) > 500, uart()[n0:][-400:])
    n1 = len(uart()); time.sleep(0.5)
    key("esc"); check("books: Esc goes back to the shelf", wait_for("books: back\n", 10, n1), uart()[n1:][-300:])
    for bad in ("M3 EL0 fault", "KERNEL CRASH", "oom", "without a syscall"):
        check("%r never printed with the big book" % bad, bad not in uart()[n0:], uart()[n0:][-300:])
except SystemExit:
    pass
finally:
    q.kill(); q.wait()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
if fails:
    for msg in fails: print("FAIL: " + str(msg)[:400])
    sys.exit(1)
print("PASS: on the ARM kernel an empty Music and an empty Books show their words and no tree, and Books opens and searches a book the size of the King James Bible")
