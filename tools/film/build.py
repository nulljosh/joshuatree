#!/usr/bin/env python3
"""Cuts the landing film (16.0.1): a warm 4:3 trailer, cut to the beat of a Satie waltz. Run it on every new major.

It opens on match cuts: one Joshua tree, and inside its outline 21 museum pieces (Cleveland Museum of Art, Open Access, CC0),
faster and faster, until it is our painted tree. Later, five of the museum's drawn and painted trees become ours
(tools/film/art, named by the museum's artwork id). The rest is ours: the Dunes wallpaper, the painted tree (docs/brand),
Nimbus (docs/hardware) and the Pi's desktop filmed by shoot.py, hero.py and offline.py (tools/film/clips). Renders and art only, no
photos of the desk (Joshua, 2026-12-07).
Every frame gets the same light film look: warm highlights, a soft glow, a trace of grain. The music is tools/film/music.m4a
(tools/film/score.py). It stamps landing/film-major.txt for film-major-check.py and writes the poster.

Needs ffmpeg, numpy and Pillow, and a Mac for the title face (Charter).
Usage: tools/film/build.py [--out film.mp4]"""
import argparse, hashlib, io, math, os, subprocess, tempfile
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
at = lambda *p: os.path.join(ROOT, *p)
FILM, POSTER = at("landing/joshua-tree-ad.mp4"), at("landing/joshua-tree-ad-poster.jpg")
W, H, FPS, BEAT = 1440, 1080, 24, 60 / 84     # score.py's 84 to the minute, three to the bar
SILVER, CREAM = (214, 226, 240), (255, 246, 226)
COOL = np.float32([.85, .885, .965])          # for Nimbus: the film look is warm, and it is silver
major = open(at("VERSION")).read().strip().split(".")[0]
ease = lambda t: (lambda t: t * t * (3 - 2 * t))(max(0.0, min(1.0, t)))
serif = lambda s: next(f for f in (ImageFont.truetype("/System/Library/Fonts/Supplemental/Charter.ttc", s, index=i) for i in range(8)) if f.getname()[1] == "Black Italic")
mono = lambda s: ImageFont.truetype(at("tools/fonts/DejaVuSansMono-Bold.ttf"), s)

# Shots: (beats, source, camera from, camera to, light, title). A camera is (centre x, centre y, width) in the source's own
# pixels. A clip source is "name@start"; "#rrggbb" after a source with a clear background is the paper behind it.
DUNES, CLIP = "art/wallpaper/dunes.jpg", "tools/film/clips/%s.mp4"
FILLS = "103716 159102 98054 98738 95058 157667 163016 140309 299303 135197 441664 141274 147395 140283 168486 104769 380089 155049 160962 160966 160965".split()   # green, blue, white, gold
TREES = "95283 117931 118976 151025 123754".split()                                             # dark to light, so the cuts do not flash
WIN = lambda w: (1384, 470, w)                                                                       # the app's window, at the right of the desktop
SHOTS = [
    (10, "fills", None, None, 1, None),
    (3, DUNES, (3416, 1195, 560), (3000, 1120, 1500), 1, None),                                        # the tree on the far ridge, then the dunes
    (3, "docs/hardware/nimbus-family.jpg", (800, 500, 1320), (600, 340, 760), COOL, None),              # Nimbus with its keyboard and mouse, and in to its screen
    (2, DUNES, (1100, 600, 1500), (1180, 620, 1450), 1, ("mid", "No Linux.")),
    (2, DUNES, (1500, 1720, 1000), (1560, 1720, 960), 1, ("mid", "No libc.")),
    (2, DUNES, (2500, 1130, 1300), (2440, 1130, 1260), .8, ("mid", "All from scratch.")),
    (2, "docs/hardware/nimbus-rear.jpg", (670, 490, 1280), (645, 500, 1120), COOL, None),               # the tree cut into its back
    # the desktop, every shot filmed on the version the film ends on (shoot.py, hero.py, offline.py)
    (2, CLIP % "calendar" + "@2.9", WIN(1060), WIN(1010), 1, None),                                    # something written into Calendar
    (1, CLIP % "depths" + "@0.45", WIN(1040), WIN(1000), 1, None),                                     # Depths, a creature shot...
    (1, CLIP % "depths" + "@9.2", WIN(1040), WIN(960), 1, None),                                       # ...and past a torch
    (1, CLIP % "launchpad" + "@1.0", (960, 420, 840), (960, 440, 760), 1, None),
    *[(.5, CLIP % n + at_s, WIN(1040), WIN(1020), 1, None) for n, at_s in (("bricks", "@2.5"), ("snake", "@3.0"), ("chess", "@1.5"), ("paddle", "@2.5"))],
    (2, CLIP % "itself" + "@2.1", WIN(1060), WIN(1030), 1, None),                                      # 28.1: Blackcomb opens this page...
    (3, CLIP % "itself" + "@6.4", (1384, 480, 620), (1230, 540, 1380), 1, None),                       # ...and there is the desktop again, inside itself
    # bar 13, where the strings come in: 29 and 30, filmed with no network card in the machine
    (2, DUNES, (1500, 900, 1700), (1560, 900, 1640), 1, ("mid", "No internet.")),
    (6, CLIP % "offline" + "@0+window", (1040, 780, 2080), (1040, 780, 1960), 1, None),   # she hears a question, and answers it
    (1.5, CLIP % "calendar" + "@4.4", (1240, 540, 1340), (1240, 540, 1320), 1, None),                  # 20: Calendar in Light...
    (1.5, CLIP % "dark" + "@4.6", (1240, 540, 1320), (1240, 540, 1300), 1, None),                      # ...and the same frame in Dark, on the beat
    *[(.5, "tools/film/art/tree-%s.jpg" % n, (760, 570, 1500), (760, 570, 1490), 1, None) for n in TREES],
    (2.5, "docs/brand/tree.png#a9cbea", (512, 505, 1400), (512, 505, 1340), 1, None),
    (2, "docs/hardware/nimbus-family.jpg", (720, 440, 1100), (800, 500, 1320), COOL, None),
    (14, DUNES, (1500, 1080, 2780), (2400, 1080, 2880), 1, ("title",)),
]
BEATS = [sum(s[0] for s in SHOTS[:k]) for k in range(len(SHOTS) + 1)]
FRAME = [round((b * BEAT + (.12 if b else 0)) * FPS) for b in BEATS]      # the piano comes in .12 s after the film starts
LAST = len(SHOTS) - 1


def spaced(d, xy, text, font, gap):
    w = sum(d.textlength(c, font=font) + gap for c in text) - gap; x, y = xy; x -= w / 2
    for c in text: d.text((x, y), c, font=font, fill=255, anchor="ls"); x += d.textlength(c, font=font) + gap


def words(spec):
    """A full-frame mask: italic serif, small spaced capitals under it."""
    m = Image.new("L", (W, H), 0); d = ImageDraw.Draw(m)
    if spec[0] == "mid": d.text((W // 2, H // 2 + 36), spec[1], font=serif(136), fill=255, anchor="ms")
    else:
        d.text((W // 2, 340), "JOSHUA", font=serif(150), fill=255, anchor="ms"); d.text((W // 2, 510), "TREE", font=serif(206), fill=255, anchor="ms")
        spaced(d, (W // 2, 588), "A COMPUTER, FROM SCRATCH", mono(31), 6)
        spaced(d, (W // 2, 985), "VERSION %s    BY JOSHUA TROMMEL    JOSHUATREE.JAYBULB.COM" % major, mono(25), 3)
    return m


def footage(src, n):
    """n frames of a picture (the same one) or of a clip from its start time; the last frame holds if it runs out."""
    if src == "fills":   # one a beat, then two, then four, then the painted tree for the last beat
        turn = [0, 1, 2] + [3 + i / 2 for i in range(6)] + [6 + i / 4 for i in range(12)] + [9]; done = {}
        tree = camera(Image.open(at("docs/brand/tree.png")).convert("RGBA"), (512, 505, 1300), None); shape = tree.getchannel("A")
        shade = Image.new("L", (W, H), 0); shade.paste(shape.point(lambda v: v * 70 // 255), (0, 18)); shade = shade.filter(ImageFilter.GaussianBlur(20))
        for i in range(n):
            k = sum(b * BEAT + .12 <= i / FPS + .001 for b in turn) or 1
            if k not in done:
                page = Image.composite(Image.new("RGB", (W, H), (120, 92, 60)), Image.new("RGB", (W, H), (244, 232, 206)), shade)
                art = tree.convert("RGB")
                if k <= len(FILLS): art.paste(Image.open(at("tools/film/art/fill-%s.jpg" % FILLS[k - 1])).resize((1120, 1120), Image.LANCZOS), (160, -20))
                page = Image.composite(art, page, shape)
                done[k] = page
            yield done[k], None
        return
    if "@" not in src:
        path, _, paper = src.partition("#"); im = Image.open(at(path))
        if paper: im = im.convert("RGBA"); im = Image.alpha_composite(Image.new("RGBA", im.size, "#" + paper), im)
        im = im.convert("RGB")
        for _ in range(n): yield im, "#" + paper if paper else None
        return
    path, start = src.split("@"); start, floats, _ = start.partition("+window"); w, h = 1920, 1080; size = w * h * 3
    raw = subprocess.run(["ffmpeg", "-v", "error", "-ss", start, "-i", at(path), "-vf", "fps=%d" % FPS, "-frames:v", str(n), "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE, check=True).stdout
    have = len(raw) // size
    if not have: raise SystemExit("%s has nothing at %s s" % (path, start))
    for i in range(n):
        k = min(i, have - 1); im = Image.frombytes("RGB", (w, h), raw[k * size:(k + 1) * size])
        yield afloat(im) if floats else im, None


FLOAT = (34, 68, 1886, 826)   # her window in offline.mp4: wider than this frame can hold with the desktop round it
def afloat(im, kept={}):
    """30.1.0: the window alone, on the dunes it stood on."""
    w, h = FLOAT[2] - FLOAT[0], FLOAT[3] - FLOAT[1]; x, y = (2080 - w) // 2, (1560 - h) // 2
    if not kept:
        big = Image.new("L", (w * 4, h * 4), 0); ImageDraw.Draw(big).rounded_rectangle((0, 0, w * 4 - 1, h * 4 - 1), 88, 255); kept["edge"] = big.resize((w, h), Image.LANCZOS)
        back = Image.open(at(DUNES)).convert("RGB"); s = back.height / 1560; left = (back.width - 2080 * s) / 2
        back = back.resize((2080, 1560), Image.LANCZOS, (left, 0, left + 2080 * s, back.height))
        shade = Image.new("L", back.size, 0); shade.paste(90, (x, y + 18), kept["edge"]); shade = shade.filter(ImageFilter.GaussianBlur(26))
        kept["back"] = Image.composite(Image.new("RGB", back.size, (12, 14, 30)), back, shade)
    page = kept["back"].copy(); page.paste(im.crop(FLOAT), (x, y), kept["edge"]); return page


def camera(im, cam, paper):
    if not cam: return im
    x, y, w = cam; s = w / W
    return im.transform((W, H), Image.AFFINE, (s, 0, x - w / 2, 0, s, y - s * H / 2), Image.BICUBIC, fillcolor=paper)


def develop(im, light, glow, grain, vignette):
    v = np.asarray(im, np.float32) / 255 * light
    v = v / (1 + np.clip(light - 1, 0, 1) * v)                                                    # a lifted photo keeps its whites
    soft = np.asarray(im.resize((W // 8, H // 8)).filter(ImageFilter.GaussianBlur(7)).resize((W, H), Image.BICUBIC), np.float32) / 255 * light
    v = v + .4 * glow * np.clip(soft - .45, 0, 1) * np.float32([.26, .17, .08])                        # highlights bloom, warm
    l = (v @ np.float32([.3, .59, .11]))[..., None]
    v = (l + (v - l) * 1.06) * np.float32([1.02, 1.0, .955])
    v = (np.float32([.035, .028, .030]) + .965 * v) * vignette
    return v + grain[..., None]


def shoot(job):
    """One shot, to a lossless file."""
    k, path = job
    beats, src, c0, c1, light, title = SHOTS[k]; n = FRAME[k + 1] - FRAME[k]; rng = np.random.default_rng(k)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32); r2 = ((xx - W / 2) / (W / 2)) ** 2 + ((yy - H / 2) / (H / 2)) ** 2
    vignette = (1 - .09 * np.clip(r2 - .5, 0, 2))[..., None]
    plates = [np.asarray(Image.fromarray(rng.integers(0, 256, (H, W), dtype=np.uint8)).filter(ImageFilter.GaussianBlur(.6)), np.float32) for _ in range(6)]
    plates = [(g - g.mean()) / g.std() * .0075 for g in plates]
    if title:
        mask = words(title); m0 = np.asarray(mask, np.float32)[..., None] / 255
        shade = np.asarray(mask.filter(ImageFilter.GaussianBlur(18)), np.float32)[..., None] / 255; ink = np.float32(SILVER) / 255
        if k == LAST: ink = np.where(yy[..., None] > 540, np.float32(CREAM), np.float32(SILVER)) / 255       # the small type in cream, it reads better on the dusk
    enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-", "-c:v", "libx264rgb", "-preset", "ultrafast", "-qp", "0", path], stdin=subprocess.PIPE)
    for i, (im, paper) in enumerate(footage(src, n)):
        t, p = i / FPS, i / max(1, n - 1); secs = n / FPS
        g = ease(p) if beats in (5, 6) else p
        if k == LAST: g = ease(p * 1.5)
        f = FRAME[k] + i; cam = [a + (b - a) * g for a, b in zip(c0, c1)] if c0 else None
        if cam: cam[0] += cam[2] * .0012 * math.sin(f * .05); cam[1] += cam[2] * .0012 * math.sin(f * .037 + 1)
        v = develop(camera(im, cam, paper), light, 1, plates[f % 6], vignette)
        if title:
            end = k == LAST; a = ease((t - (1.4 if end else .15)) / (1.3 if end else .45))
            v = v * (1 - .38 * shade * a); m = m0 * a; v = v * (1 - m) + ink * m
        if k == 0: v = np.float32([.97, .91, .79]) * (1 - ease((t + .1) / .6)) + v * ease((t + .1) / .6)
        if k == LAST: v = v * ease((secs - t) / 1.5)
        v = (np.clip(v, 0, 1) * 255).astype(np.uint8); enc.stdin.write(v.tobytes())
        if k == LAST and i == int(n * .72): Image.fromarray(v).save(path + ".png")
    enc.stdin.close()
    if enc.wait(): raise SystemExit("ffmpeg failed on shot %d" % k)
    return path


LOOPS = (("app-blackcomb", "itself", 3.6, 4.6, 1, 4, (864, 69, 1904, 803)), ("app-depths", "depths", .3, 11.7, 0, 1.2, (864, 91, 1904, 825)),
         ("samantha-offline", "offline", 0, 7.5, 0, 7, (34, 68, 1886, 826)))   # name, clip, start, seconds, seconds its last frame is held, the still, the window
# 30.15.1: on a phone her window is 130 px tall and its words cannot be read, so there her face is on top and the words under it, twice the size
PHONE = ("samantha-offline-phone", "offline", 7.5, 7, "crop=1852:758:34:68,split=3[a][b][c];[a]crop=912:540:926:60[f];[b]crop=912:300:14:66[w];[c]crop=912:104:14:640[i];[f][w][i]vstack=3")


def loops():   # 30.0.2: the landing's three windows move: silent loops cut from the film's own clips, and a still of each to wait behind
    for name, clip, start, secs, hold, when, (x0, y0, x1, y1) in LOOPS:
        src, crop = at(CLIP % clip), "crop=%d:%d:%d:%d" % (x1 - x0, y1 - y0, x0, y0)
        png = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(when), "-i", src, "-frames:v", "1", "-vf", crop, "-f", "image2pipe", "-c:v", "png", "-"], stdout=subprocess.PIPE, check=True).stdout
        Image.open(io.BytesIO(png)).convert("RGB").save(at("landing/%s.webp" % name), quality=84, method=6)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", str(start), "-t", str(secs), "-i", src, "-an", "-vf", crop + ",tpad=stop_mode=clone:stop_duration=%s" % hold,
                        "-c:v", "libx264", "-preset", "slow", "-crf", "26", "-pix_fmt", "yuv420p", "-movflags", "+faststart", at("landing/%s.mp4" % name)], check=True)
    name, clip, secs, when, cut = PHONE; src = at(CLIP % clip)
    png = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(when), "-i", src, "-frames:v", "1", "-filter_complex", cut, "-f", "image2pipe", "-c:v", "png", "-"], stdout=subprocess.PIPE, check=True).stdout
    Image.open(io.BytesIO(png)).convert("RGB").save(at("landing/%s.webp" % name), quality=84, method=6)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-t", str(secs), "-i", src, "-an", "-filter_complex", cut,
                    "-c:v", "libx264", "-preset", "slow", "-crf", "26", "-pix_fmt", "yuv420p", "-movflags", "+faststart", at("landing/%s.mp4" % name)], check=True)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("--out", default=FILM); a = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        with Pool(6) as pool: parts = pool.map(shoot, [(k, "%s/%02d.mkv" % (tmp, k)) for k in range(len(SHOTS))], 1)
        open(tmp + "/list", "w").write("".join("file '%s'\n" % p for p in parts))
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-i", at("tools/film/music.m4a"), "-map", "0:v", "-map", "1:a", "-c:v", "libx264", "-preset", "medium", "-crf", "21",
                        "-maxrate", "4M", "-bufsize", "8M", "-pix_fmt", "yuv420p", "-c:a", "copy", "-shortest", "-movflags", "+faststart", a.out], check=True)
        if os.path.abspath(a.out) == FILM:
            Image.open(parts[-1] + ".png").save(POSTER, quality=86, optimize=True)
            loops()
            open(at("landing/film-major.txt"), "w").write("%s %s\n" % (major, hashlib.sha256(open(FILM, "rb").read()).hexdigest()))
    print("film: %.1f s, %d shots, ends on version %s, %.1f MB -> %s" % (FRAME[-1] / FPS, len(SHOTS), major, os.path.getsize(a.out) / 1e6, a.out))
