#!/usr/bin/env python3
"""Films the landing film's footage on the Pi's desktop at 1920x1080 (16.0.0), with the boot, clock and weather that
tools/gen/book-shots.py uses, so the film shows the same desktop as the book: the full dock, Dunes, 9:41.

Typing and the pointer are filmed one frame per key or step, so they play smoothly however slow QEMU is. Games and windows
opening are filmed as they run, each frame with its time. One near-lossless clip a scene into OUTDIR; tools/film/build.py cuts them.
Usage: python3 tools/film/shoot.py [OUTDIR] [scene ...]   (default tools/film/clips, all; needs what book-shots.py needs, and ffmpeg)"""
import importlib.util, os, shutil, subprocess, sys, tempfile, time, traceback

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
OUT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ROOT, "tools/film/clips")
ONLY = sys.argv[2:]
W, H = book.W, book.H


def film(d):
    tmp, frames = tempfile.mkdtemp(prefix="jt-film-"), []      # frames: (file, seconds on screen)

    def grab(hold=2 / 30):
        p = "%s/%05d.ppm" % (tmp, len(frames)); d.cmd("screendump", filename=p); frames.append((p, hold))

    def live(secs, *events):
        """Film for secs; each event is (second, function)."""
        todo, t0 = sorted(events, key=lambda e: e[0]), time.time(); last = t0
        while time.time() - t0 < secs:
            while todo and time.time() - t0 >= todo[0][0]: todo.pop(0)[1]()
            grab(); now = time.time(); frames[-1] = (frames[-1][0], now - last); last = now

    def typed(t, settle=0.16):
        for ch in t: d.keys(*(book.KEYS.get(ch) or (["shift", ch.lower()] if ch.isupper() else [ch])), wait=settle); grab(2 / 30 if ch not in ".,\n" else 5 / 30)

    def at(x, y):
        d.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": v * 32767 // (m - 1)}} for a, v, m in (("x", x, W), ("y", y, H))]); time.sleep(0.09)

    def glide(x0, y0, x1, y1, n=22):
        for i in range(n + 1):
            t = i / n; t = t * t * (3 - 2 * t); at(round(x0 + (x1 - x0) * t), round(y0 + (y1 - y0) * t)); grab(1 / 30)

    def button(down): d.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}])
    def key(k, down): d.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
    def hold(k, a, b): return (a, lambda: key(k, True)), (b, lambda: key(k, False))
    def tap(k, t): return hold(k, t, t + 0.12)

    def desktop(): grab(1.0)
    def spotlight():
        grab(0.3); d.keys("meta_l", "spc", wait=0.8); grab(0.25); typed("notes"); grab(0.3); d.keys("ret", wait=0); live(2.5)
    def notes():
        d.open_app("notes"); d.text("n"); time.sleep(3); d.centre(); d.point(W - 1, H - 1); time.sleep(0.5); grab(0.2)
        typed("Packing list\nTent, two sleeping bags, a stove.\nWater for three days.\nThe map.\n"); grab(0.6)
    def weather():
        d.keys("meta_l", "spc", wait=0.8); d.text("weather"); time.sleep(0.4); grab(0.1); d.keys("ret", wait=0); live(4)
    def samantha():
        d.keys("f2", wait=2); grab(0.3)
        for q, s in (("sam what's the weather like\n", 4), ("sam what is 17*24\n", 3), ("sam open calendar\n", 5)): typed(q); live(s)
    def face():
        d.click(315 + 86 * 10, 975); live(6)
    def launchpad():
        glide(1500, 420, 315 + 86, 975); button(True); time.sleep(0.1); grab(1 / 30); button(False); live(2)
        glide(315 + 86, 975, 1180, 560, 16); grab(0.4)
    def depths():
        d.open_app("depths"); live(9, *hold("up", 0.3, 2.6), *hold("right", 2.7, 3.5), *hold("up", 3.6, 5.8), *tap("spc", 6.0), *tap("spc", 6.6), *hold("left", 7.0, 7.6), *hold("up", 7.7, 8.8))
    def snake():
        d.open_app("snake"); live(9, *tap("right", 0.2), *tap("down", 2.0), *tap("right", 3.2), *tap("up", 4.4), *tap("right", 5.6), *tap("down", 6.8))
    def bricks():
        d.open_app("bricks"); live(9, *tap("spc", 0.3), *hold("right", 1.0, 1.6), *hold("left", 2.4, 3.2), *hold("right", 4.2, 4.9), *hold("left", 6.0, 6.6))
    def chess():
        d.open_app("chess"); live(3)
    def calendar():
        d.open_app("calendar"); live(6, *tap("1", 0.8), *tap("2", 2.0), *tap("3", 3.2))
    def mission():
        for a in ("notes", "weather", "calendar"): d.open_app(a)
        d.keys("ctrl", "up", wait=0); live(4); d.keys("esc", wait=1)
    def dark():   # 20 (Themes): Notes, Reminders and Calendar open in Light, Settings turns Theme to Dark on camera, and they come back dark. Last: it leaves Dark on
        for a in ("notes", "reminders", "calendar"): d.open_app(a); live(1.2)   # no Stocks: the fixture server has no quotes
        d.open_app("settings"); grab(0.4)
        d.keys("down", wait=0.6); grab(0.3)                      # Display
        for _ in range(4): d.keys("tab", wait=0.3)               # Wallpaper, Glass, Screen saver, Accent, Theme (arm64-settings-check.py)
        live(2.5, (0.5, lambda: d.keys("right", wait=0)))         # Light to Dark: the bar, the frames and the dock flip
        d.keys("esc", wait=0); live(2)                           # 19.14.0: the apps stayed open behind Settings and come back dark
        d.keys("ctrl", "up", wait=0); live(3); d.keys("esc", wait=1)

    os.makedirs(OUT, exist_ok=True)
    scenes = (desktop, spotlight, notes, weather, samantha, face, launchpad, depths, snake, bricks, chess, calendar, mission, dark)
    unknown = [n for n in ONLY if n not in [s.__name__ for s in scenes]]
    if unknown: sys.exit("shoot: no scene named %s" % " ".join(unknown))   # a typo must not pass with the old clips in place
    bad = []
    try:
        for scene in scenes:
            name = scene.__name__
            if ONLY and name not in ONLY: continue
            frames.clear(); d.point(W - 1, H - 1); time.sleep(0.6)
            try: scene()
            except Exception: traceback.print_exc(); print("scene", name, "broke", flush=True); bad.append(name)
            time.sleep(0.3)
            if not frames: bad.append(name); continue
            with open(tmp + "/list", "w") as f:
                for p, s in frames: f.write("file '%s'\nduration %.4f\n" % (p, s))
                f.write("file '%s'\n" % frames[-1][0])
            r = subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-vf", "fps=30", "-an", "-c:v", "libx264", "-preset", "medium",
                                "-crf", "12", "-pix_fmt", "yuv444p", "%s/%s.mp4" % (OUT, name)])
            print("scene %s: %d frames, %.1f s, ffmpeg %d" % (name, len(frames), sum(s for _, s in frames), r.returncode), flush=True)
            if r.returncode: bad.append(name)
            for p, _ in frames:
                if os.path.exists(p): os.remove(p)
            for _ in range(4): d.keys("esc", wait=0.4)         # back to a bare desktop for the next one
            for _ in range(3): d.close()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if "KERNEL CRASH" in d.uart(): bad.append("kernel crash")
    if bad: sys.exit("shoot: FAIL %s" % ", ".join(sorted(set(bad))))   # red CI, not a green run with stale or broken clips


if __name__ == "__main__":
    book.main(tempfile.mkdtemp(prefix="jt-film-log-"), film)
