#!/usr/bin/env python3
"""20 (Themes) QA in QEMU at 1920x1080, on the book's desktop (tools/gen/book-shots.py): Notes, Reminders and Calendar
open, then Settings steps the Theme row through all six (Light, Dark, Auto, Midnight, Graphite, Contrast). Each one gets
a still (OUTDIR/theme-N-Name.png) and the whole walk is one video (OUTDIR/themes.mp4), so a person can look at TESTING.md
70 to 93's desktop, dock, windows and apps without a board.

PASS/FAIL per theme, from the screen itself: its window band and dock tray colours (arch/arm64/theme.h) cover real
area, and the band of the theme before it is gone. Auto follows the clock (9:41 AM here), so it must look like Light.
The login screen is not here: the fixture card has no accounts (board QA keeps it).
Usage: python3 tools/film/qa-themes.py [OUTDIR]   (default qa-themes; needs what book-shots.py needs, and ffmpeg)"""
import importlib.util, os, re, shutil, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
from PIL import Image
OUT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ROOT, "qa-themes")
W, H = book.W, book.H

# theme.h's table: name, then band (the window frame) and tray (the dock), read from the source so they cannot drift
src = open(os.path.join(ROOT, "arch/arm64/theme.h")).read()
COLOURS = {}
for m in re.finditer(r'\{ "(\w+)",\s*0x([0-9A-F]{8})u,\s*0x([0-9A-F]{8})u,\s*0x([0-9A-F]{8})u,\s*\d+,[^\n]*\n\s*0x([0-9A-F]{8})u,[^\n]*\n\s*0x([0-9A-F]{8})u', src):
    COLOURS[m.group(1)] = (int(m.group(5), 16), int(m.group(6), 16))
STEPS = ["Light", "Dark", "Auto", "Midnight", "Graphite", "Contrast"]


def qa(d):
    tmp, frames, results = tempfile.mkdtemp(prefix="jt-qa-"), [], []

    def grab(hold=1 / 10):
        p = "%s/%05d.ppm" % (tmp, len(frames)); d.cmd("screendump", filename=p); frames.append((p, hold)); return p

    def live(secs):
        t0 = time.time()
        while time.time() - t0 < secs: grab(0.25)

    def count(img, rgb):
        r, g, b = (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255
        return sum(n for n, c in img.getcolors(W * H) if c == (r, g, b))

    os.makedirs(OUT, exist_ok=True)
    for a in ("notes", "reminders", "calendar"): d.open_app(a); live(0.8)
    d.point(W - 1, H - 1); live(1)
    prev = None
    for k, name in enumerate(STEPS):
        d.open_app("settings"); live(0.6)
        d.keys("down", wait=0.6)                      # Display
        for _ in range(4): d.keys("tab", wait=0.3)    # Wallpaper, Glass, Screen saver, Accent, Theme (arm64-settings-check.py)
        for _ in range(k): d.keys("left", wait=0.25)  # back to Light, the row's first, so each step lands where it says
        for _ in range(k): d.keys("right", wait=0.25)
        live(1.0)
        d.keys("esc", wait=0); live(2.0)              # 19.14.0: the apps stayed open behind Settings, now in the new theme
        d.point(W - 1, H - 1); time.sleep(0.8)
        p = grab(1.5)
        img = Image.open(p).convert("RGB")
        img.save("%s/theme-%d-%s.png" % (OUT, k + 1, name), optimize=True)
        want = "Light" if name == "Auto" else name
        band, tray = COLOURS[want]
        nb, nt = count(img, band), count(img, tray)
        ok = nb > 2000 and nt > 2000
        detail = "band #%06X %d px, tray #%06X %d px" % (band, nb, tray, nt)
        if prev and prev != want and COLOURS[prev][0] != band:
            left = count(img, COLOURS[prev][0])
            ok = ok and left < 500; detail += ", %s's band %d px" % (prev, left)
        results.append((name, ok, detail)); prev = want
        print(("  ok: " if ok else "  FAIL: ") + "%s: %s" % (name, detail), flush=True)

    d.keys("ctrl", "up", wait=0); live(2.5); d.keys("esc", wait=1)   # Mission Control in the last theme
    with open(tmp + "/list", "w") as f:
        for p, s in frames: f.write("file '%s'\nduration %.4f\n" % (p, s))
        f.write("file '%s'\n" % frames[-1][0])
    r = subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-vf", "fps=30,scale=1280:-2",
                        "-an", "-c:v", "libx264", "-preset", "medium", "-crf", "20", "-pix_fmt", "yuv420p", OUT + "/themes.mp4"])
    shutil.rmtree(tmp, ignore_errors=True)
    bad = [n for n, ok, _ in results if not ok]
    if r.returncode: bad.append("video")
    if "KERNEL CRASH" in d.uart(): bad.append("kernel crash")
    with open(OUT + "/report.txt", "w") as f:
        for n, ok, det in results: f.write("%s %s: %s\n" % ("PASS" if ok else "FAIL", n, det))
        f.write("video: themes.mp4, %d frames\n" % len(frames))
    if bad: sys.exit("qa-themes: FAIL %s" % ", ".join(bad))
    print("PASS: all six themes reach the desktop, the dock and the open windows; themes.mp4 is the walk", flush=True)


if __name__ == "__main__":
    book.main(tempfile.mkdtemp(prefix="jt-qa-log-"), qa)
