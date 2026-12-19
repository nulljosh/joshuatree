#!/usr/bin/env python3
"""Vancouver Vice from its title to its last mission, filmed: the game plays itself (b), a fixed step of the clock a frame, so
the film is smooth however slow the machine. What matters runs at about life speed; long drives and waits run five times as fast.

  python3 tools/film/vice_story.py os OUT.mp4      on Joshua Tree: the Pi's desktop, headless (tools/gen/book-shots.py's boot)
  python3 tools/film/vice_story.py host OUT.mp4 PROGRAM   the same cut from a host build of the game, quick, to look over first

The app steps itself while paused: `.` is SLOW ticks and a frame, `,` is FAST (user/vice.c)."""
import importlib.util, os, re, struct, subprocess, sys, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SLOW, FAST, FPS = 5, 25, 30
NAMES = ["mis", "stp", "done_", "card_t", "say_t", "driving", "px", "py", "tx", "ty", "nfoe", "tcar", "hp", "wanted", "between", "card_kind", "vt", "title"]


def steps():
    """The step kinds of each mission, read from the game's own table."""
    s = open(ROOT + "/user/vice_story.h").read(); out = []
    for m in re.findall(r"static const struct step M\d\[\] = \{(.*?)\};", s, re.S): out.append(re.findall(r"^\s*\{([A-Z]+), ", m, re.M))
    return out


def direct(b):
    """Frames in order: b.step(ticks) plays on and returns the state after it; b.key(k) presses a key."""
    kinds, seg, n, said, talk, total, log = steps(), None, 0, 0, 0, 0, []
    for _ in range(75): b.step(SLOW)
    b.key("ret"); b.key("b"); s = b.step(SLOW); last = 0
    while total < 12000:
        total += 1; now = (s["mis"], s["stp"], s["between"] > 0)
        if now != seg:
            if not now[2]: log.append("%5.1f s  mission %d step %d" % ((total + 75) / FPS, now[0] + 1, now[1] + 1))
            seg, n = now, 0
        n += 1
        if s["say_t"] > last + SLOW: talk = 0
        last = s["say_t"]; talk += s["say_t"] > 0; kind = kinds[s["mis"]][s["stp"]] if 0 <= s["mis"] < len(kinds) and s["stp"] < len(kinds[s["mis"]]) else "DRIVE"
        away = ((s["px"] / 16 - s["tx"]) ** 2 + (s["py"] / 16 - s["ty"]) ** 2) ** .5 if s["tx"] else 0
        slow = {"STEAL": n < 100, "DRIVE": n < 75 or away < 400, "KILL": n < 420, "CHASE": n < 330 or n % 240 < 90, "PICK": n < 150, "ONFOOT": n < 90, "HOLDS": n < 60, "STARS": True, "LOSE": n < 150 or n % 200 < 50}.get(kind, True)
        if s["say_t"] > 0 and talk < 62: slow = True
        if s["card_t"] > 0: slow = n < 85
        if s["done_"] and n > 150: break
        s = b.step(SLOW if slow else FAST)
    print("\n".join(log)); print("film: %s after %d frames, %.0f s; game time %.0f s" % ("the story is over" if s["done_"] else "NOT FINISHED", total, total / FPS, s["vt"] / 100)); return bool(s["done_"])


def encoder(out, w, h, fmt="rgb24"):
    return subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", fmt, "-s", "%dx%d" % (w, h), "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "20", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out], stdin=subprocess.PIPE)


class Host:
    """A host build: `s N` runs N ticks and writes a line of state, then the picture."""
    W, H = 1584, 936
    def __init__(self, program, out): self.p = subprocess.Popen([program], stdin=subprocess.PIPE, stdout=subprocess.PIPE); self.e = encoder(out, self.W, self.H)
    def key(self, k): self.p.stdin.write(("k %d\n" % {"ret": 10}.get(k, ord(k[0]))).encode()); self.p.stdin.flush()
    def step(self, n):
        self.p.stdin.write(b"s %d\n" % n); self.p.stdin.flush(); s = dict(zip(NAMES, map(int, self.p.stdout.readline().split())))
        self.e.stdin.write(self.p.stdout.read(self.W * self.H * 3)); return s
    def close(self): self.p.stdin.close(); self.p.wait(); self.e.stdin.close(); self.e.wait()


class Pi:
    """Joshua Tree: the app in its window made as big as the desk, stepped by its own keys, a screendump a frame. Its variables are read out of the machine's memory."""
    def __init__(self, d, tmp, out):
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import players
        self.d, self.ppm, self.out, self.e, self.t0, self.n = d, tmp + "/f.ppm", out, None, time.time(), 0
        n = len(d.uart()); d.open_app("vice")
        if not d.wait_for("vice: city drawn", 240, n): raise RuntimeError("the game never drew: " + d.uart()[-600:])
        self.v = players.Peek(d, "vice", lambda p: p.ncar > 20)
        d.click(1000, 122); time.sleep(4); d.point(d.W - 1, d.H - 1); d.keys("p", wait=1)   # the green dot; then paused, and on from here a step at a time
    def key(self, k): self.d.keys("p", wait=.3); self.d.keys(k, wait=.3); self.d.keys("p", wait=.3)
    def step(self, n):
        was = self.v.vt; self.d.keys("dot" if n == SLOW else "comma", wait=0); end = time.time() + 120
        while self.v.vt < was + n or self.v.drawn_at < self.v.vt:
            if time.time() > end: raise RuntimeError("a step took two minutes: " + self.d.uart()[-400:])
            time.sleep(.01)
        time.sleep(.03); self.d.cmd("screendump", filename=self.ppm); b = open(self.ppm, "rb").read(); w, h = map(int, b[:20].split()[1:3])
        if not self.e: self.e = encoder(self.out, w, h)
        self.e.stdin.write(b[-w * h * 3:]); self.n += 1
        if self.n % 100 == 0: print("frame %d, %.0f s in, mission %d step %d" % (self.n, time.time() - self.t0, self.v.mis + 1, self.v.stp + 1), flush=True)
        return {k: getattr(self.v, k) for k in NAMES}
    def close(self):
        if self.e: self.e.stdin.close(); self.e.wait()


def on_pi(out):
    import tempfile
    spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py")); book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book); ok = []
    def film(d):
        d.W, d.H = book.W, book.H; b = Pi(d, tempfile.mkdtemp(prefix="jt-vice-film-"), out)
        try: ok.append(direct(b))
        finally: b.close()
        if "KERNEL CRASH" in d.uart() or "vice: story complete" not in d.uart(): ok.append(False)
    book.main(tempfile.mkdtemp(prefix="jt-vice-log-"), film); return bool(ok) and all(ok)


if __name__ == "__main__":
    if sys.argv[1] == "host":
        b = Host(sys.argv[3], sys.argv[2])
        try: ok = direct(b)
        finally: b.close()
    else: ok = on_pi(sys.argv[2])
    sys.exit(0 if ok else 1)
