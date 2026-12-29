#!/usr/bin/env python3
"""Cuts the landing film: a 31 second launch trailer on a 120 beat, 24 frames a second, so a beat is 12 frames. Run it on every new major.

40, talk first. The shape is one problem, one promise, one action: in the first two seconds a few words open an app; then that it
was filmed with no network card; then what it is not built on; then the desktop, fast; and the last frame is the landing's own
first button. Everything shown is the machine: the desktop filmed by voice.py, apps.py, shoot.py, hero.py and offline.py
(tools/film/clips), the Dunes wallpaper, the painted tree and Nimbus. The type is the landing's own, Tree Sans Display.
The sound is tools/film/score.py, which reads TIMELINE below, so every hit lands on its cut. It stamps landing/film-major.txt
for film-major-check.py, writes the poster and cuts the landing's moving windows from the same clips.

Needs ffmpeg, numpy, Pillow and a monospace face (Menlo or DejaVu Sans Mono).
Usage: tools/film/build.py [--out film.mp4] [--only N,N]   (--only renders those shots, silent, for looking at)"""
import argparse, functools, hashlib, io, math, os, subprocess, tempfile
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
at = lambda *p: os.path.join(ROOT, *p)
FILM, POSTER = at("landing/joshua-tree-ad.mp4"), at("landing/joshua-tree-ad-poster.jpg")
W, H, FPS, BPM = 1920, 1080, 24, 120
B = FPS * 60 // BPM                                                                       # frames in a beat
PAPER, INK, NIGHT, SUB, BLUE, WHITE = (244, 243, 236), (38, 26, 19), (21, 17, 14), (102, 87, 74), (0, 98, 204), (255, 255, 255)
major = open(at("VERSION")).read().strip().split(".")[0]
ease = lambda t: (lambda t: t * t * (3 - 2 * t))(max(0.0, min(1.0, t)))
out_ = lambda t: 1 - (1 - max(0.0, min(1.0, t))) ** 3                                     # fast, then settling
CLIP, DUNES = "tools/film/clips/%s.mp4", "art/wallpaper/dunes.jpg"
FULL = (960, 540, 1920)
WIN = lambda w: (min(1384, 1920 - w * 1.32 / 2), 470, w * 1.32)                           # the app's window, at the right of the desktop


@functools.lru_cache(None)
def font(size, weight="Bold"): return ImageFont.truetype(at("tools/fonts/treesans/TreeSansDisplay-%s.ttf" % weight), size)


@functools.lru_cache(None)
def mono(size):
    for p in ("/System/Library/Fonts/Menlo.ttc", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"):
        if os.path.exists(p): return ImageFont.truetype(p, size)
    raise SystemExit("build: no monospace face")


# ---- pictures ----------------------------------------------------------------------------------------------------------
def footage(name, start, n, speed=1.0):
    """n frames of a clip from start (seconds); the last holds if it runs out."""
    path = at(CLIP % name); size = W * H * 3
    raw = subprocess.run(["ffmpeg", "-v", "error", "-ss", "%.3f" % start, "-i", path, "-vf", "setpts=PTS/%s,fps=%d,scale=%d:%d" % (speed, FPS, W, H),
                          "-frames:v", str(n), "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE, check=True).stdout
    have = len(raw) // size
    if not have: raise SystemExit("build: %s has nothing at %s s" % (path, start))
    for i in range(n):
        k = min(i, have - 1); yield Image.frombytes("RGB", (W, H), raw[k * size:(k + 1) * size])


def camera(im, cam):
    x, y, w = cam; s = w / W
    return im.transform((W, H), Image.AFFINE, (s, 0, x - w / 2, 0, s, y - s * H / 2), Image.BICUBIC)


def move(c0, c1, p): return [a + (b - a) * p for a, b in zip(c0, c1)]


def punch(im, i, much=.055):
    """The frame lands: a little close on the hit, and home in a quarter second."""
    z = 1 + much * (1 - out_(i / (FPS * .28)))
    return im if z < 1.001 else camera(im, (W / 2, H / 2, W / z))


def stamp(im, xy, text, f, fill, anchor="ls", shadow=0, alpha=1.0):
    """Words, with a soft shade under them when they sit on a picture."""
    if alpha <= 0: return im
    m = Image.new("L", (W, H), 0); ImageDraw.Draw(m).text(xy, text, font=f, fill=255, anchor=anchor)
    if shadow:
        s = m.filter(ImageFilter.GaussianBlur(shadow)).point(lambda v: int(min(255, v * 1.5) * .42 * alpha))
        im = Image.composite(Image.new("RGB", (W, H), (8, 16, 36)), im, s)
    if alpha < 1: m = m.point(lambda v: int(v * alpha))
    return Image.composite(Image.new("RGB", (W, H), fill), im, m)


def fit(text, width, size, weight="Bold"):
    while font(size, weight).getlength(text) > width: size -= 4
    return size


# ---- F5 and the words --------------------------------------------------------------------------------------------------
@functools.lru_cache(None)
def envelope(name):
    """How loud the recording is, frame by frame: it draws the bars, and says when the words start and stop."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", at("tools/film/voice/%s.m4a" % name), "-ac", "1", "-ar", "16000", "-f", "s16le", "-"], capture_output=True, check=True).stdout
    a = np.frombuffer(raw, np.int16).astype(np.float32); hop = 16000 // 100
    e = np.array([np.sqrt((a[k:k + hop] ** 2).mean()) for k in range(0, len(a) - hop, hop)]); e /= e.max()
    loud = np.where(e > .06)[0]
    return e[loud[0]:loud[-1] + 1]


def talk(im, name, text, p, held, alpha=1.0):
    """The left of the screen: what is being said, large, over an F5 key that is down or up. p: how much of it has been said."""
    words = text.split(" ", 1); size = min(fit(w, 660, 208) for w in words)
    said = int(math.ceil(len(text) * max(0, min(1, p))))
    y, left = 440, 118
    for k, w in enumerate(words):
        seen = w[:max(0, said - sum(len(x) + 1 for x in words[:k]))]
        if seen: im = stamp(im, (left, y + k * size), seen, font(size), WHITE, shadow=22, alpha=alpha)
    d = ImageDraw.Draw(im, "RGBA"); ky = y + size + 92; down = 7 if held else 0
    a = int(255 * alpha)
    d.rounded_rectangle((left, ky + 9, left + 128, ky + 105), 22, fill=(8, 16, 36, int(a * .35)))
    d.rounded_rectangle((left, ky + down, left + 128, ky + 96 + down), 22, fill=(BLUE if held else PAPER) + (a,))
    d.text((left + 64, ky + 50 + down), "F5", font=font(46), fill=(WHITE if held else INK) + (a,), anchor="mm")
    e = envelope(name)
    for i in range(34):
        k = int(p * len(e) * 1.02) - 33 + i
        v = float(e[k]) if held and 0 <= k < len(e) else 0
        h = 8 + 84 * v ** .7
        d.rounded_rectangle((left + 162 + i * 14, ky + 48 - h / 2, left + 170 + i * 14, ky + 48 + h / 2), 4, fill=(255, 255, 255, a))
    return im


# ---- the shots: each is (n frames) -> frames -----------------------------------------------------------------------------
def say(name, text):
    def shot(n):
        for i, im in enumerate(footage(name + "-hold", 0, n)):
            yield talk(camera(im, move((960, 540, 1920), (948, 540, 1884), i / max(1, n - 1))), name, text, (i + 1) / max(1, n - 2), True)
    return shot


DRAWN = {"open-notes": 1.65, "open-music": .65, "open-chess": .9, "open-depths": 2.4, "open-calendar": .65}


def opened(name, text, last=False):
    def shot(n):
        # start where the window has drawn: the emulator shows it empty for a moment first, seconds from the clip's start
        for i, im in enumerate(footage(name, DRAWN[name], n)):
            im = punch(camera(im, move((960, 540, 1884), (984, 540, 1850), i / max(1, n - 1))), i)
            yield talk(im, name, text, 1, False, 1 - ease((i - n * .72) / (n * .28)) if last else 1)
    return shot


def card(big, small=None, night=False, size=300):
    def shot(n):
        bg, fg = (NIGHT, PAPER) if night else (PAPER, INK); s = fit(big, W - 240, size)
        for i in range(n):
            im = Image.new("RGB", (W, H), bg)
            im = stamp(im, (W // 2, H // 2 + (10 if small else 40)), big, font(s), fg, "mm" if not small else "ms")
            if small: im = stamp(im, (W // 2, H // 2 + 130), small, font(76, "SemiBold"), PAPER if night else SUB, "ms", alpha=ease((i - 1.5 * B) / (.5 * B)))
            z = 1 + .05 * (1 - out_(i / (FPS * .3))) + .018 * i / n
            yield camera(im, (W / 2, H / 2, W / z)) if z > 1 else im
    return shot


def own_lines():
    """The lines of C and assembly written for this: what is in the repo, less what was borrowed and what a script wrote."""
    total = 0
    for f in subprocess.run(["git", "-C", ROOT, "ls-files", "*.c", "*.h", "*.S"], capture_output=True, text=True, check=True).stdout.split():
        if f.startswith(("third_party/", "landing/", "tools/", "drivers/app_")) or f.endswith(("_font.h", "stb_truetype.h", "wallpaper.h", "editor_fonts.h", "vgafont.h", "icon_art.h")): continue
        b = open(at(f), "rb").read(); n = b.count(b"\n")
        if b"generated" in b[:600].lower() or len(b) / max(1, n) > 200 or b.count(b"0x") > n * 2: continue
        total += n
    return total


def code(n):
    """The kernel's own source going by, and the count."""
    assert own_lines() >= 100000, "the card says 100,000 lines: %d" % own_lines()
    text = []
    for f in ("arch/arm64/main.c", "arch/arm64/ask.c", "kernel/syscall.c", "drivers/net.c", "arch/arm64/bt.c"):
        text += [l.expandtabs(4).rstrip()[:58] for l in open(at(f), errors="replace").read().splitlines() if l.strip()]
    lh = 30; rows = len(text) // 3; wall = Image.new("RGB", (W, H * 7), NIGHT); d = ImageDraw.Draw(wall)
    for c in range(3):
        for r in range(min(rows, H * 7 // lh)):
            line = text[(c * rows + r) % len(text)]
            d.text((36 + c * 640, r * lh), line, font=mono(19), fill=(150, 137, 122) if not line.lstrip().startswith(("/*", "*", "//")) else (99, 150, 214))
    for i in range(n):
        p = i / max(1, n - 1)
        im = wall.crop((0, int(H * 5.6 * p ** 1.7), W, int(H * 5.6 * p ** 1.7) + H))
        count = int(100000 * out_(p / .82))
        pop = out_(i / (FPS * .25)); bw, bh = int(1040 * (.9 + .1 * pop)), int(430 * (.9 + .1 * pop))
        ImageDraw.Draw(im).rounded_rectangle((W // 2 - bw // 2, H // 2 - bh // 2, W // 2 + bw // 2, H // 2 + bh // 2), 40, fill=PAPER)
        im = stamp(im, (W // 2, H // 2 + 36), "{:,}".format(count) + ("+" if count == 100000 else ""), font(230), INK, "ms")
        yield stamp(im, (W // 2, H // 2 + 140), "lines, written from scratch", font(62, "SemiBold"), BLUE, "ms")


def clip(name, start, c0=FULL, c1=(960, 540, 1800), speed=1.0, label=None, hit=True, tag=None):
    def shot(n):
        for i, im in enumerate(footage(name, start, n, speed)):
            im = camera(im, move(c0, c1, i / max(1, n - 1)))
            if hit: im = punch(im, i, .04)
            if label: im = stamp(im, (118, 560), label, font(fit(label, 660, 168)), WHITE, shadow=22, alpha=ease(i / 4))
            if tag: im = pill(im, (60, 944), tag, 76, ease((i - 4) / 6))
            yield im
    return shot


def app_names(): return open(at("tools/film/clips/apps.txt")).read().split("\n")[:-1]


@functools.lru_cache(None)
def app_frames():   # one picture a frame, exactly: no rate change, or a name would land on its neighbour
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", at(CLIP % "apps"), "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE, check=True).stdout
    names, size = app_names(), W * H * 3
    assert len(raw) == len(names) * size, "apps.mp4 and apps.txt do not match"
    return {k: Image.frombytes("RGB", (W, H), raw[i * size:(i + 1) * size]) for i, k in enumerate(names)}


# the ones with most to look at. Portfolio and Contacts stay out: they hold a person's details
RUN = ("Weather", "Chess", "Ho Ho Horde", "Toroid", "Solitaire", "Voxel", "Hamurapi", "Ringtails", "Lantern Jack", "Mines", "Coda", "Maps", "Pan", "Airwell")
GRID = RUN + ("Samantha", "Depths", "Bricks", "Paddle", "Snake", "Calendar", "Activity", "Movies", "Talli", "Patois")
stem = lambda a: a.lower().replace(" ", "-")


def apprun(n):
    """App after app, in the same place on the screen, faster and faster, each with its name."""
    have = app_frames(); names = [a for a in RUN if stem(a) in have]
    holds, left = [], n
    for k in range(len(names)):
        h = max(2, round(7 - 5 * min(1, k / 9)))
        if left < h: break
        holds.append(h); left -= h
    holds[-1] += left
    for k, h in enumerate(holds):
        im = camera(have[stem(names[k])], (1180, 470, 1480))
        for i in range(h):
            yield stamp(punch(im, i, .03), (52, 1000), names[k], font(fit(names[k], 470, 100)), WHITE, shadow=20)


WINDOW = (866, 58, 1906, 862)     # where the Pi opens an app, on its 1080p screen


def grid(n):
    """All of them at once, landing in no order, and the view backing off."""
    have = app_frames(); tiles = [have[stem(k)] for k in GRID if stem(k) in have]
    cols, tw = 6, 348; th = tw * (WINDOW[3] - WINDOW[1]) // (WINDOW[2] - WINDOW[0]); gap = 18
    rows = -(-len(tiles) // cols); sheet_w, sheet_h = cols * (tw + gap) - gap, rows * (th + gap) - gap
    small = [t.crop(WINDOW).resize((tw, th), Image.LANCZOS) for t in tiles]
    order = np.random.default_rng(40).permutation(len(small)); bw = max(W, sheet_w + 100, (sheet_h + 80) * W // H); base = (bw, bw * H // W)
    for i in range(n):
        im = Image.new("RGB", base, NIGHT); shown = int(len(small) * out_((i + 2) / (B * 1.1)))
        for k in order[:shown]:
            im.paste(small[k], ((base[0] - sheet_w) // 2 + (k % cols) * (tw + gap), (base[1] - sheet_h) // 2 + (k // cols) * (th + gap)))
        yield camera(im, (base[0] / 2, base[1] / 2, base[0] * (.62 + .38 * out_(i / (n * .8)))))


def pill(im, xy, text, size, alpha=1.0):
    """A label on paper, for a picture too pale for white words."""
    if alpha <= 0: return im
    f = font(size); x, y = xy; w = int(f.getlength(text)); d = ImageDraw.Draw(im, "RGBA")
    d.rounded_rectangle((x, y, x + w + size, y + int(size * 1.6)), int(size * .8), fill=INK + (int(255 * alpha),))
    d.text((x + size // 2, y + int(size * .8)), text, font=f, fill=PAPER + (int(255 * alpha),), anchor="lm")
    return im


def photo(path, c0, c1, label):
    def shot(n):
        src = Image.open(at(path)).convert("RGB")
        for i in range(n):
            im = punch(camera(src, move(c0, c1, i / max(1, n - 1))), i, .04)
            yield pill(im, (72, 876), label, 92, ease(i / 5))
    return shot


def title(n):
    src = Image.open(at(DUNES)).convert("RGB")
    for i in range(n):
        im = punch(camera(src, move((1500, 1080, 2780), (1900, 1080, 2860), i / max(1, n - 1))), i, .07)
        im = stamp(im, (W // 2, 452), "Joshua Tree " + major, font(212), WHITE, "ms", shadow=26)      # above the play button, on the poster
        yield stamp(im, (W // 2, 690), PROMISE, font(92, "SemiBold"), WHITE, "ms", shadow=18, alpha=ease((i - 2 * B) / 6))


PROMISE = "Say it. It opens."
CTA = "Try it in your browser"    # the landing's first button, word for word: the last frame is the first click


def arrow(d, x, y, s=3.6):
    pts = [(0, 0), (0, 22), (5.2, 17), (8.6, 25), (12.4, 23.4), (9.2, 15.6), (16, 15.6)]
    d.polygon([(x + px * s, y + py * s) for px, py in pts], fill=(20, 20, 20), outline=(255, 255, 255), width=3)


def end(n):
    tree = Image.open(at("docs/brand/tree.png")).convert("RGBA").resize((360, 360), Image.LANCZOS)
    bw = int(font(64, "SemiBold").getlength(CTA)) + 140; by = 772
    tap = int(n * .52)
    for i in range(n):
        im = Image.new("RGB", (W, H), PAPER)
        up = lambda k: int(26 * (1 - out_((i - k) / (FPS * .45))))
        im.paste(tree, (W // 2 - 180, 74 + up(0)), tree)
        im = stamp(im, (W // 2, 590 + up(3)), "A computer, from scratch.", font(138), INK, "ms", alpha=ease((i - 3) / 8))
        d = ImageDraw.Draw(im)
        pressed = tap <= i < tap + 5; sh = 4 if pressed else 0
        if i >= 8:
            d.rounded_rectangle((W // 2 - bw // 2 + sh, by - 66 + sh, W // 2 + bw // 2 - sh, by + 66 - sh), 66, fill=(0, 74, 156) if pressed else BLUE)
            d.text((W // 2, by), CTA, font=font(64, "SemiBold"), fill=WHITE, anchor="mm")
        im = stamp(im, (W // 2, 968), "joshuatree.jaybulb.com", font(56, "SemiBold"), SUB, "ms", alpha=ease((i - 12) / 8))
        g = out_((i - 14) / max(1, tap - 16))
        if i >= 14: arrow(ImageDraw.Draw(im), int(1620 + (W // 2 + 150 - 1620) * g), int(1000 + (by + 6 - 1000) * g))
        yield im


# ---- the running order ---------------------------------------------------------------------------------------------------
# (beats, shot, sounds): a sound is (beats after the cut, name, a number score.py reads as it likes)
def heard(name, text, hold, rest, note, last=False):
    letters = [(.15 + (hold - .4) * k / len(text), "type", 0) for k in range(0, len(text), 2)]
    return [(hold, say(name, text), [(0, "keydown", 0), (.1, "listen", 0)] + letters),
            (rest, opened(name, text, last), [(0, "keyup", 0), (0, "hit", note), (-.6, "whoosh", .6)])]


TIMELINE = [
    *heard("open-notes", "Open Notes.", 3, 3, 0),                       # the app is there at 1.5 s
    *heard("open-music", "Open Music.", 1.5, 1.5, 1),
    *heard("open-chess", "Open Chess.", 1, 1, 2),
    *heard("open-depths", "Open Depths.", 1, 1, 3),
    *heard("open-calendar", "Open Calendar.", 1, 2, 4, True),
    (4, card("No internet.", "Filmed with no network card.", night=True), [(0, "boom", 0)]),          # beat 16
    (2, card("No Linux."), [(0, "slam", 0)]),
    (2, card("No libc."), [(0, "slam", 1)]),
    (4, code, [(0, "slam", 2), (0, "riser", 3.75), *[(k / 4, "count", k) for k in range(0, 13)]]),
    (2, clip("windows", 5.6, (960, 540, 1920), (960, 525, 1760)), [(0, "drop", 0)]),                  # beat 28
    (1, clip("vice", 1.35, WIN(1040), WIN(980)), [(0, "whoosh", .3)]),
    (1, clip("vice", 4.7, WIN(980), WIN(1040)), []),
    (1, clip("depths", .45, WIN(1040), WIN(1000)), [(0, "whoosh", .3)]),
    (1, clip("depths", 9.2, WIN(1040), WIN(960)), []),
    *[(.5, clip(n, s, WIN(1040), WIN(1000)), [(0, "tick", k)]) for k, (n, s) in enumerate((("bricks", 2.5), ("snake", 1.2), ("chess", 1.5), ("paddle", 2.5)))],
    (4, apprun, [(0, "slam", 2), *[(x, "tick", 4 + k) for k, x in enumerate((0, .58, 1.08, 1.5, 1.92, 2.25, 2.58, 2.83, 3.08, 3.25, 3.42, 3.58, 3.75, 3.92))], (2.5, "riser", 1.5)]),
    (2, grid, [(0, "drop", 1), *[(k / 8, "count", 12 - k) for k in range(8)]]),                       # beat 40
    (1, clip("dark", 2.5, (1240, 540, 1340), (1240, 540, 1320), hit=False), [(0, "tick", 2)]),
    (1, clip("dark", 8.4, (1240, 540, 1320), (1240, 540, 1300), hit=False), [(0, "slam", 0)]),        # the same frame, dark, on the beat
    (2, clip("itself", 6.4, (1384, 480, 620), (1230, 540, 1380), hit=False), [(0, "whoosh", 1)]),
    (4, clip("offline", 8.0, (960, 540, 1920), (880, 473, 1680), speed=2.5, hit=False, tag="Still no internet."), [(0, "soft", 0)]),   # beat 46: she answers
    (2, photo("docs/hardware/nimbus-family.jpg", (800, 500, 1320), (650, 380, 900), "On a Raspberry Pi."), [(0, "slam", 1)]),
    (4, title, [(-1, "riser", 1), (0, "finale", 0)]),                                                 # beat 52
    (6, end, [(0, "soft", 1), (.52 * 6, "click", 0)]),
]
STARTS = [sum(s[0] for s in TIMELINE[:k]) for k in range(len(TIMELINE) + 1)]
FRAME = [round(b * B) for b in STARTS]


def shoot(job):
    """One shot, to a lossless file."""
    k, path = job
    beats, shot, _ = TIMELINE[k]; n = FRAME[k + 1] - FRAME[k]
    enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-", "-c:v", "libx264rgb", "-preset", "ultrafast", "-qp", "0", path], stdin=subprocess.PIPE)
    for i, im in enumerate(shot(n)):
        enc.stdin.write(im.tobytes())
        if shot is title and i == int(1.8 * B): im.save(path + ".png")                                      # the poster
    enc.stdin.close()
    if enc.wait(): raise SystemExit("ffmpeg failed on shot %d" % k)
    return path


# 30.21.1: each window with 14 px of the desktop round it. Cut at the window's own edge, the wallpaper showed in the corners of the
# card, and Blackcomb's window is 22 px taller than the cut was, so its last line was sliced through.
LOOPS = (("app-blackcomb", "itself", 3.6, 4.6, 1, 4, (850, 56, 1918, 838)), ("app-depths", "depths", .3, 11.7, 0, 1.2, (850, 78, 1918, 860)),
         ("windows", "windows", 0, 60, 0, 14, (0, 0, 1920, 1080)))   # name, clip, start, seconds, seconds its last frame is held, the still, the window
# 30.17.3: she is asked four things and not one (tools/film/offline.py). 30.18.0: clips/asks.mp4 is in real time with its waits already cut, so ASKED only cuts her window out of it.
# On a phone her window is 130 px tall and its words cannot be read, so there her face is on top and the words under it, twice the size (30.15.1)
ASKED = "crop=1852:758:34:68"
SAM = (("samantha-offline", ASKED), ("samantha-offline-phone", ASKED + ",split[a][b];[a]crop=912:540:926:60[f];[b]crop=912:678:14:66[w];[f][w]vstack"))


def loops():   # 30.0.2: the landing's windows move: silent loops cut from the film's own clips, and a still of each to wait behind
    for name, clip_, start, secs, hold, when, (x0, y0, x1, y1) in LOOPS:
        src, crop = at(CLIP % clip_), "crop=%d:%d:%d:%d" % (x1 - x0, y1 - y0, x0, y0)
        png = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(when), "-i", src, "-frames:v", "1", "-vf", crop, "-f", "image2pipe", "-c:v", "png", "-"], stdout=subprocess.PIPE, check=True).stdout
        Image.open(io.BytesIO(png)).convert("RGB").save(at("landing/%s.webp" % name), quality=84, method=6)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", str(start), "-t", str(secs), "-i", src, "-an", "-vf", crop + ",tpad=stop_mode=clone:stop_duration=%s" % hold,
                        "-c:v", "libx264", "-preset", "slow", "-crf", "26", "-pix_fmt", "yuv420p", "-movflags", "+faststart", at("landing/%s.mp4" % name)], check=True)
    for name, cut in SAM:
        out, src = at("landing/%s.mp4" % name), at(CLIP % "asks")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", src, "-an", "-filter_complex", cut, "-r", "30",
                        "-c:v", "libx264", "-preset", "slow", "-crf", "26", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out], check=True)
        png = subprocess.run(["ffmpeg", "-v", "error", "-i", src, "-filter_complex", cut, "-update", "1", "-f", "image2pipe", "-c:v", "png", "-"], stdout=subprocess.PIPE, check=True).stdout
        Image.open(io.BytesIO(png[png.rindex(b"\x89PNG"):])).convert("RGB").save(at("landing/%s.webp" % name), quality=84, method=6)   # the still is the last frame: all four answered
    for name, cut in (("samantha-says", ASKED), ("samantha-says-phone", SAM[1][1])):   # 30.22.4: the page's Hear her button plays her window with its sound
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", at(CLIP % "says"), "-filter_complex", cut, "-r", "30", "-c:v", "libx264", "-preset", "slow", "-crf", "26", "-pix_fmt", "yuv420p",
                        "-c:a", "aac", "-b:a", "96k", "-movflags", "+faststart", at("landing/%s.mp4" % name)], check=True)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("--out", default=FILM); ap.add_argument("--only"); ap.add_argument("--no-loops", action="store_true"); a = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        only = [int(x) for x in a.only.split(",")] if a.only else range(len(TIMELINE))
        with Pool(3) as pool: parts = pool.map(shoot, [(k, "%s/%02d.mkv" % (tmp, k)) for k in only], 1)
        open(tmp + "/list", "w").write("".join("file '%s'\n" % p for p in parts))
        sound = [] if a.only else ["-i", at("tools/film/music.m4a"), "-map", "0:v", "-map", "1:a", "-c:a", "copy", "-shortest"]
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", *sound, "-c:v", "libx264", "-preset", "medium", "-crf", "20",
                        "-maxrate", "6M", "-bufsize", "12M", "-pix_fmt", "yuv420p", "-movflags", "+faststart", a.out], check=True)
        if os.path.abspath(a.out) == FILM and not a.only:
            poster = next(p for p, k in zip(parts, only) if TIMELINE[k][1] is title)
            Image.open(poster + ".png").save(POSTER, quality=86, optimize=True)
            if not a.no_loops: loops()
            open(at("landing/film-major.txt"), "w").write("%s %s\n" % (major, hashlib.sha256(open(FILM, "rb").read()).hexdigest()))
    print("film: %.1f s, %d shots, ends on version %s, %.1f MB -> %s" % (FRAME[-1] / FPS, len(TIMELINE), major, os.path.getsize(a.out) / 1e6, a.out))
