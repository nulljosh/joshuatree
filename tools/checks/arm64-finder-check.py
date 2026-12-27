#!/usr/bin/env python3
"""ARM64 Finder (3.14.0), shown as Files: user/finder.c runs on the ARM kernel, lists the card's JT/ folder, goes into a folder and back.

The plain kernel on QEMU's virt machine with a virtio keyboard and the check card (tools/checks/sdcard.py) as a virtio disk
holding JT/HELLO.TXT, JT/DOCUMENTS/{NOTE.TXT, SUB/INNER.TXT}, JT/MUSIC/ALPHA.WAV and JT/TRASH/. Through QMP:
  - F1 and "finder", Enter: the kernel starts Finder at EL0 in its own window ("finder: dir=. n=4": three folders and a file,
    folders first); on screen the sidebar and the first rows carry ink and the selected row is shaded;
  - 30.35.0: 2 shows the folder as icons ("finder: layout=icons"), Down, Left and a click choose among them, and the bar's
    list button brings the list back;
  - 30.60.2: the choice is saved on the card, so a new window opens the same way, and the saved file is not listed;
  - Enter on Documents (DOCUME~1 on an 8.3 card, as mtools makes it) lists it (SUB first, then NOTE.TXT), Enter on SUB lists INNER.TXT, Backspace goes back up to Documents;
  - Enter on NOTE.TXT previews it read-only ("finder: preview=NOTE.TXT bytes=N"), the text is on screen, Backspace closes it;
  - 30.14.0, any file: SUB/KINDS holds one of each. Enter shows raw bytes, a film's first picture, C source, a JPEG, a PNG and
    a sound's shape, each drawn by Files itself ("finder: view=picture 64x48"), with its colours or its ink on screen; Down scrolls the
    source; Enter on the open film plays it in Movies, from its own folder;
  - Left and Down in the sidebar go to Music ("finder: dir=MUSIC n=1"); Right and Enter on ALPHA.WAV show it, and Enter again opens it in
    Music through JT_SYS_LAUNCH_REQUEST ("launch music MUSIC/ALPHA.WAV"), Music starts that song ("music: opened
    ALPHA.WAV"), and Esc closes Music;
  - Esc closes it ("finder: closed", exit 0).
A second boot with no card: Spotlight's Files (the dock's tile, slot 1) opens Finder, which says "finder: builtin" and lists the built-in apps with a plain note.
No EL0 fault, no KERNEL CRASH. FINDER_SHOT=path.png keeps a screendump of the window of the list (needs sips or magick).
Skips (exit 0) when clang, ld.lld, qemu-system-aarch64 or mtools is missing.
Usage: tools/checks/arm64-finder-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, struct, subprocess, sys, time, zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = scratch_dir("finder")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-400:]))
    if not ok: fails.append(name)

subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
r = subprocess.run(["make", "-C", arch, "kernel8.elf"], capture_output=True, text=True, timeout=900)
if r.returncode: print("FAIL: arch/arm64 `make kernel8.elf` does not build:\n" + (r.stdout + r.stderr)[-1500:]); sys.exit(1)

NOTE = b"A short note for the Finder preview.\nSecond line of the note.\n"
card = os.path.join(tmp, "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
def png(w, h, rgb):   # one flat colour
    part = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress((b"\0" + bytes(rgb) * w) * h)) + part(b"IEND", b"")
subprocess.run([sys.executable, os.path.join(root, "tools/media/avigen.py"), tmp, "--movie"], check=True, capture_output=True)
FILM = open(os.path.join(tmp, "CLIP.AVI"), "rb").read(); at = FILM.index(b"00dc"); STILL = FILM[at + 8:at + 8 + struct.unpack("<I", FILM[at + 4:at + 8])[0]]
pcm = b"".join(struct.pack("<h", 24000 if i // 40 % 2 else -24000) for i in range(22050))
SOUND = b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 22050, 44100, 2, 16) + b"data" + struct.pack("<I", len(pcm)) + pcm
KINDS = {"BYTES.BIN": bytes(range(256)) * 4, "CLIP.AVI": FILM, "CODE.C": b"int line;  /* a line of source */\n" * 80, "PHOTO.JPG": STILL, "PICTURE.PNG": png(64, 48, (200, 40, 160)), "SONG.WAV": SOUND}
for name, blob in (*KINDS.items(), ("NOTE.TXT", NOTE), ("INNER.TXT", b"inner\n"), ("HELLO.TXT", b"hello\n"), ("ALPHA.WAV", b"RIFF" + bytes(600))):
    open(os.path.join(tmp, name), "wb").write(blob)
for args in (("mmd", "::JT"), ("mmd", "::JT/DOCUMENTS"), ("mmd", "::JT/DOCUMENTS/SUB"), ("mmd", "::JT/DOCUMENTS/SUB/KINDS"), *(("mcopy", os.path.join(tmp, k), "::JT/DOCUMENTS/SUB/KINDS/" + k) for k in KINDS), ("mmd", "::JT/MUSIC"), ("mmd", "::JT/TRASH"),
             ("mcopy", os.path.join(tmp, "NOTE.TXT"), "::JT/DOCUMENTS/NOTE.TXT"), ("mcopy", os.path.join(tmp, "INNER.TXT"), "::JT/DOCUMENTS/SUB/INNER.TXT"),
             ("mcopy", os.path.join(tmp, "HELLO.TXT"), "::JT/HELLO.TXT"), ("mcopy", os.path.join(tmp, "ALPHA.WAV"), "::JT/MUSIC/ALPHA.WAV")):
    if mt(*args).returncode: print("FAIL: mtools could not write %r onto the check card" % (args,)); sys.exit(1)


class Boot:
    def __init__(self, disk):
        Boot.n = getattr(Boot, "n", 0) + 1
        self.log, sock = os.path.join(tmp, "uart%d" % Boot.n), os.path.join(tmp, "q%d" % Boot.n)
        args = ["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device"]
        if disk: args += ["-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card"]
        args += ["-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")]
        self.q = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not self.wait_for("M2 input ready", 60) or (disk and not self.wait_for("sd fat32 partition at block 2048", 20)):
            raise SystemExit(fails.append("the desktop did not come up: %r" % self.uart()[-500:]))
        time.sleep(0.5)
        s_ = socket.socket(socket.AF_UNIX); s_.settimeout(20); s_.connect(sock); self.f = s_.makefile("rw"); self.f.readline()
        self.cmd("qmp_capabilities")
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait_for(self, text, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in self.uart()[after:]: return True
            time.sleep(0.05)
        return False
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def key(self, *qcodes): self.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(0.15)
    def click(self, x, y):
        self.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}}, {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]); time.sleep(0.2)
        for down in (True, False): self.cmd("input-send-event", events=[{"type": "btn", "data": {"button": "left", "down": down}}]); time.sleep(0.1)
    def type(self, text):
        for k in text: self.key(k)
    def shot(self, keep=None):
        path = os.path.join(tmp, "shot%d.ppm" % time.monotonic_ns())
        self.cmd("screendump", filename=path)
        for _ in range(30):
            if os.path.exists(path) and os.path.getsize(path) >= 800 * 600 * 3: break
            time.sleep(0.1)
        if keep:
            os.makedirs(os.path.dirname(keep), exist_ok=True)
            if shutil.which("sips"): subprocess.run(["sips", "-s", "format", "png", path, "--out", keep], capture_output=True)
            elif shutil.which("magick"): subprocess.run(["magick", path, keep], capture_output=True)
        parts = open(path, "rb").read().split(b"\n", 3)
        return int(parts[1].split()[0]), parts[3]
    def close(self): self.q.kill(); self.q.wait()

def ink(img, x, y, w, h, thr=0x60): return sum(1 for j in range(y, y + h) for i in range(x, x + w) if max(img[1][(j * img[0] + i) * 3:(j * img[0] + i) * 3 + 3]) < thr)
def px(img, x, y): i = (y * img[0] + x) * 3; return tuple(img[1][i:i + 3])
def accent(img, x, y, w, h): return sum(1 for j in range(y, y + h) for i in range(x, x + w) if abs(px(img, i, j)[0] - 0x00) < 12 and abs(px(img, i, j)[1] - 0x62) < 12 and abs(px(img, i, j)[2] - 0xCC) < 12)

def open_finder(b, word="finder"):
    n0 = len(b.uart())
    b.key("f1")
    if not b.wait_for("spotlight open", 5, n0): fails.append("F1 did not open Spotlight"); raise SystemExit
    b.type(word)
    check("Spotlight lists %s" % word, b.wait_for("spotlight: %s 1\n" % word, 5, n0), b.uart()[n0:][-300:])
    b.key("ret")
    return n0

b = None
try:
    b = Boot(True)
    n0 = open_finder(b)
    ok = b.wait_for("finder: dir=. n=6\n", 10, n0)
    out = b.uart()[n0:]
    check("Enter starts user/finder.c at EL0 in its own window and it lists JT/: five folders and a file", ok and "finder: made 2 places\n" in out and "M3c app finder starts" in out, out[-500:])
    m = re.search(r"M3c window finder (\d+)x(\d+) at (\d+),(\d+)\n", out)
    if not m: fails.append("no 'M3c window finder' line"); raise SystemExit
    cw, ch, cx, cy = map(int, m.groups())
    b.wait_for("M3c window finder first frame", 5, n0); time.sleep(0.5)
    img = b.shot(os.environ.get("FINDER_SHOT"))
    rows = [ink(img, cx + 170, cy + 32 + i * 24, 120, 24) for i in range(7)]
    check("on screen, the six rows have ink in the name column and the seventh does not (%s)" % rows, all(v > 20 for v in rows[:6]) and rows[6] == 0, rows)
    blue = sum(1 for j in range(cy + 32, cy + 104) for i in range(cx + 146, cx + 166) if px(img, i, j) == (0x6b, 0xb2, 0xf8))
    check("the folder icons are blue (#6bb2f8), three of them", blue > 300, blue)
    places = [ink(img, cx + 36, cy + 32 + i * 26, 90, 24, 0xA0) for i in range(7)]
    check("the sidebar has Home, Desktop, Documents, Music, Movies and Trash, and no seventh (26.28.0)", all(v > 20 for v in places[:6]) and places[6] == 0, places)
    check("the selected row is shaded (#dcebfd) and the one under it is not", px(img, cx + 300, cy + 32 + 3) == (0xdc, 0xeb, 0xfd) and px(img, cx + 300, cy + 32 + 24 + 3) == (0xff, 0xff, 0xff),
          (px(img, cx + 300, cy + 35), px(img, cx + 300, cy + 59)))
    # 30.35.0: 2 is a grid of icons, twice the list's size; the arrows, a click and the bar's buttons work in it
    def folders(img): return sum(1 for j in range(cy + 32, cy + ch - 22) for i in range(cx + 134, cx + cw) if px(img, i, j) == (0x6b, 0xb2, 0xf8))
    NAMES = ["DESKTOP", "DOCUME~1", "MOVIES", "MUSIC", "TRASH", "HELLO.TXT"]; cols = max(1, (cw - 145) // 88); cell = (cw - 145) // cols
    small = folders(img); n1 = len(b.uart()); b.key("2")
    ok = b.wait_for("finder: layout=icons\n", 5, n1); time.sleep(0.5); big = folders(b.shot())
    check("2 shows the folder as icons, four times the blue of the list's (%d, then %d)" % (small, big), ok and small > 300 and big > 3 * small, b.uart()[n1:][-200:])
    n1 = len(b.uart()); b.key("down"); want = NAMES[cols] if cols < 6 else NAMES[0]
    check("Down goes a row of %d icons down, to %s" % (cols, want), b.wait_for("finder: select=%s\n" % want, 5, n1), b.uart()[n1:][-200:])
    b.key("up"); n1 = len(b.uart()); b.click(cx + 139 + cell + cell // 2, cy + 32 + 30)
    check("a click on the second icon chooses it", cols > 1 and b.wait_for("finder: select=DOCUME~1\n", 5, n1), b.uart()[n1:][-200:])
    n1 = len(b.uart()); b.key("left")
    check("Left goes to the icon before it", b.wait_for("finder: select=DESKTOP\n", 5, n1), b.uart()[n1:][-200:])
    n1 = len(b.uart()); b.click(cx + cw - 48, cy + 16); ok = b.wait_for("finder: layout=list\n", 5, n1); time.sleep(0.5)
    check("the bar's list button brings the list back", ok and folders(b.shot()) == small, b.uart()[n1:][-200:])
    n1 = len(b.uart()); b.key("down"); b.key("ret")   # Desktop sorts first
    check("Enter on Documents (DOCUME~1 on an 8.3 card, as mtools makes it) lists it: a folder and a file", b.wait_for("finder: dir=DOCUME~1 n=2\n", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.key("ret")
    check("Enter on SUB (folders sort first) goes a level down", b.wait_for("finder: dir=DOCUME~1/SUB n=2\n", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.key("ret")
    check("Enter on KINDS lists one of each kind of file", b.wait_for("finder: dir=DOCUME~1/SUB/KINDS n=6\n", 5, n1), b.uart()[n1:][-300:])
    def colours(img): return sum(1 for j in range(cy + 70, cy + ch - 30, 3) for i in range(cx + 146, cx + cw - 14, 3) if px(img, i, j) != (255, 255, 255))
    for i, (name, view) in enumerate(zip(KINDS, ("bytes", "film", "text", "picture", "picture", "sound"))):
        n1 = len(b.uart())
        if i: b.key("down")
        b.key("ret")
        ok = b.wait_for("finder: view=%s" % view, 10, n1); time.sleep(0.5)
        img = b.shot(os.environ.get("FINDER_KINDS") and os.path.join(os.environ["FINDER_KINDS"], name + ".png")); on = colours(img)
        check("Files draws %s itself, as %s (%d)" % (name, view, on), ok and on > 200 and "launch " not in b.uart()[n1:], b.uart()[n1:][-300:])
        if name == "PICTURE.PNG": check("the picture's own colour is on screen", px(img, cx + (132 + cw) // 2, cy + 56 + (ch - 80) // 2) == (200, 40, 160), px(img, cx + (132 + cw) // 2, cy + 56 + (ch - 80) // 2))
        if name == "CODE.C":
            for _ in range(3): b.key("down")
            time.sleep(0.4); check("Down scrolls the text and does not close it", "finder: dir" not in b.uart()[n1:] and colours(b.shot()) > 200, b.uart()[n1:][-200:])
        if name == "CLIP.AVI":
            n2 = len(b.uart()); b.key("ret")
            check("Enter on the open film plays it in Movies, from its own folder", b.wait_for("launch movies DOCUME~1/SUB/KINDS/CLIP.AVI\n", 5, n2) and b.wait_for("movie=play CLIP.AVI", 15, n2), b.uart()[n2:][-400:])
            b.key("esc"); time.sleep(0.4); b.key("esc")
            check("Esc twice leaves Movies", b.wait_for("M3c app movies exit", 8, n2), b.uart()[n2:][-300:])
            time.sleep(0.5); behind = b.shot()   # the bug: wallpaper where Movies' window had been, over the Terminal's right side
            holes = sum(1 for y in range(cy + 40, cy + 330, 5) for x in range(cx - 36, cx - 10, 3) if px(behind, x, y) == (0x3b, 0x6e, 0xa5))
            check("the Terminal behind Files is whole after Movies closes (%d points of wallpaper)" % holes, holes == 0, holes)
        b.key("backspace"); time.sleep(0.2)
    n1 = len(b.uart()); b.key("backspace"); b.wait_for("finder: dir=DOCUME~1/SUB n=2\n", 5, n1)
    n1 = len(b.uart()); b.key("backspace")
    check("Backspace goes back up to Documents", b.wait_for("finder: dir=DOCUME~1 n=2\n", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.key("down"); b.key("ret")
    check("Enter on NOTE.TXT previews it read-only", b.wait_for("finder: preview=NOTE.TXT bytes=%d\n" % len(NOTE), 5, n1), b.uart()[n1:][-300:])
    time.sleep(0.4)
    img = b.shot()
    check("the note's text is on screen", ink(img, cx + 140, cy + 80, 340, 60) > 150, ink(img, cx + 140, cy + 80, 340, 60))
    n1 = len(b.uart()); b.key("backspace"); time.sleep(0.4)
    check("Backspace closes the preview and stays in Documents", "finder: up" not in b.uart()[n1:], b.uart()[n1:][-200:])
    n1 = len(b.uart()); b.key("up"); b.key("ret"); b.wait_for("finder: dir=DOCUME~1/SUB n=2\n", 5, n1)   # 26.25.0: the path's parts and Back are to click
    n1 = len(b.uart()); b.click(cx + 133 + 22, cy + 16)
    check("a click on Back goes up to Documents", b.wait_for("finder: up\n", 5, n1) and b.wait_for("finder: dir=DOCUME~1 n=2\n", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.click(cx + 132 + 50, cy + 16)
    check("a click on Home, the first part of the path, goes there", b.wait_for("finder: crumb\n", 5, n1) and b.wait_for("finder: dir=. n=6\n", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.key("left"); b.key("down"); b.wait_for("finder: dir=DESKTOP n=0\n", 5, n1); b.key("down")
    check("Left then Down twice in the sidebar goes past Desktop to Documents", b.wait_for("finder: dir=DOCUME~1 n=2\n", 5, n1), b.uart()[n1:][-200:])
    n1 = len(b.uart()); b.key("down")
    check("Down again lands on MUSIC with its one song", b.wait_for("finder: dir=MUSIC n=1\n", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.key("right"); b.key("ret"); b.wait_for("finder: view=sound\n", 5, n1); b.key("ret")   # 30.14.0: Enter shows the song, Enter again plays it in Music
    ok = b.wait_for("finder: music=MUSIC/ALPHA.WAV\n", 5, n1) and b.wait_for("launch music MUSIC/ALPHA.WAV\n", 5, n1) and b.wait_for("music: opened ALPHA.WAV", 10, n1)
    check("Enter twice on ALPHA.WAV opens Music with it, and Music starts that song", ok, b.uart()[n1:][-400:])
    n1 = open_finder(b); time.sleep(0.5); b.key("ret")   # 30.14.0: Music is open already; Files comes back to the front and asks again
    check("Enter again with Music already open: Music gets the song and starts it", b.wait_for("music: opened ALPHA.WAV", 10, n1), b.uart()[n1:][-400:])
    n1 = len(b.uart()); b.key("esc")
    check("Esc closes Music, Finder is in front again", b.wait_for("M3c app music exit", 5, n1), b.uart()[n1:][-300:])
    n1 = len(b.uart()); b.key("esc"); time.sleep(0.3)
    check("Esc closes the open song and not Files", "finder: closed" not in b.uart()[n1:], b.uart()[n1:][-200:])
    b.key("esc")
    check("Esc closes Finder with exit 0", b.wait_for("finder: closed\n", 5, n1) and b.wait_for("M3c app finder exit 0", 5, n1), b.uart()[n1:][-300:])
    n1 = open_finder(b); b.wait_for("finder: dir=. n=6\n", 10, n1); time.sleep(0.5); b.key("2")   # 30.60.2: the choice is kept
    check("2 saves the icon view to the card", b.wait_for("finder: saved layout\n", 10, n1), b.uart()[n1:][-300:])
    b.key("esc"); b.wait_for("M3c app finder exit 0", 5, n1)
    n1 = open_finder(b)
    ok = b.wait_for("finder: layout=icons\n", 10, n1) and b.wait_for("finder: dir=. n=6\n", 10, n1)
    check("a new Files window opens as icons, and the saved file is not listed", ok, b.uart()[n1:][-300:])
    time.sleep(0.5); b.key("esc"); b.wait_for("M3c app finder exit 0", 5, n1)
    after = b.uart().partition("M3c app finder starts")[2]
    for bad in ("M3 EL0 fault", "KERNEL CRASH", "M3c load FAIL"): check("%r never printed once Finder started" % bad, bad not in after, after[-300:])
    b.close(); b = None

    b = Boot(False)
    n0 = open_finder(b, "files")   # slot 1 is the dock's Files tile, the file window: it opens Finder too
    check("with no card Finder says it is showing what is built in", b.wait_for("finder: builtin\n", 10, n0), b.uart()[n0:][-300:])
    m = re.search(r"M3c window finder (\d+)x(\d+) at (\d+),(\d+)\n", b.uart()[n0:])
    if m:
        cw, ch, cx, cy = map(int, m.groups()); b.wait_for("M3c window finder first frame", 5, n0); time.sleep(0.5)
        img = b.shot()
        check("the built-in list and the note under it are drawn", ink(img, cx + 170, cy + 32, 120, 96) > 80 and ink(img, cx + 140, cy + ch - 20, 400, 18, 0xa0) > 40, "")
except SystemExit:
    pass
finally:
    if b: b.close()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
if fails:
    for msg in fails: print("FAIL: " + str(msg)[:400])
    sys.exit(1)
print("PASS: on the ARM kernel Spotlight opens user/finder.c, which lists the card's JT/ folder with flat icons, goes into a folder and back, "
      "shows any file itself (text, pictures, a film, a sound, bytes), moves between sidebar places, and with no card says it shows the built-in apps")
