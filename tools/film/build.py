#!/usr/bin/env python3
"""Cuts the landing film (16.0.1, 16:9 and clean since 30.16.0): a trailer cut to the beat of its own song. Run it on every new major.

It opens on match cuts: one Joshua tree, and inside its outline 21 museum pieces (Cleveland Museum of Art, Open Access, CC0),
faster and faster, until it is our painted tree. Later, five of the museum's drawn and painted trees become ours
(tools/film/art, named by the museum's artwork id). The rest is ours: the Dunes wallpaper, the painted tree (docs/brand),
Nimbus (docs/hardware) and the Pi's desktop filmed by shoot.py, hero.py and offline.py (tools/film/clips). Renders and art only, no
photos of the desk (Joshua, 2026-12-07).
30.16.0, Joshua: "more Apple or Anthropic like". No grain, glow or vignette: the pictures as they are. The words sit alone on
paper cards in SF Pro, and it ends on the paper with the painted tree. 30.16.1: the name is said once, over the dunes. The music is tools/film/music.m4a
(tools/film/score.py). It stamps landing/film-major.txt for film-major-check.py and writes the poster.

Needs ffmpeg, numpy and Pillow, and a Mac for the title face (SF Pro).
Usage: tools/film/build.py [--out film.mp4]"""
import argparse, hashlib, io, math, os, subprocess, tempfile
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
at = lambda *p: os.path.join(ROOT, *p)
FILM, POSTER = at("landing/joshua-tree-ad.mp4"), at("landing/joshua-tree-ad-poster.jpg")
W, H, FPS, BEAT = 1920, 1080, 24, 60 / 84     # score.py's 84 to the minute, four to the bar
PAPER, INK, WHITE = (244, 243, 236), (38, 26, 19), (255, 255, 255)   # the landing's paper and ink
COOL = 1
major = open(at("VERSION")).read().strip().split(".")[0]
ease = lambda t: (lambda t: t * t * (3 - 2 * t))(max(0.0, min(1.0, t)))
def sf(size, weight="Semibold"):
    f = ImageFont.truetype("/System/Library/Fonts/SFNS.ttf", size); f.set_variation_by_name(weight); return f

# Shots: (beats, source, camera from, camera to, light, title). A camera is (centre x, centre y, width) in the source's own
# pixels. A clip source is "name@start"; "#rrggbb" after a source with a clear background is the paper behind it.
DUNES, CLIP = "art/wallpaper/dunes.jpg", "tools/film/clips/%s.mp4"
FILLS = "103716 159102 98054 98738 95058 157667 163016 140309 299303 135197 441664 141274 147395 140283 168486 104769 380089 155049 160962 160966 160965".split()   # green, blue, white, gold
TREES = "95283 117931 118976 151025 123754".split()                                             # dark to light, so the cuts do not flash
WIN = lambda w: (min(1384, 1920 - w * 1.32 / 2), 470, w * 1.32)                                      # the app's window, at the right of the desktop, as wide as 16:9 needs
SAYS_CUT = round((2 * BEAT) * FPS) / FPS   # where the close shot picks her up: the wide shot's length to the frame
SHOTS = [
    (10, "fills", None, None, 1, None),
    (3, DUNES, (3416, 1195, 560), (3000, 1120, 1500), 1, None),                                        # the tree on the far ridge, then the dunes
    (3, "docs/hardware/nimbus-family.jpg", (800, 500, 1320), (600, 340, 760), COOL, None),              # Nimbus with its keyboard and mouse, and in to its screen
    (2, "card", None, None, 1, ("mid", "No Linux.")),
    (2, "card", None, None, 1, ("mid", "No libc.")),
    (2, "card", None, None, 1, ("mid", "All from scratch.")),
    (2, "docs/hardware/nimbus-rear.jpg", (670, 490, 1280), (645, 500, 1120), COOL, None),               # the tree cut into its back
    # the desktop, every shot filmed on the version the film ends on (shoot.py, hero.py, offline.py)
    (2, CLIP % "windows" + "@5.4", (960, 540, 1900), (960, 525, 1780), 1, None),                       # 30.19.1: Calendar opens over Weather and Stocks, and is dragged
    (1, CLIP % "depths" + "@0.45", WIN(1040), WIN(1000), 1, None),                                     # Depths, a creature shot...
    (1, CLIP % "depths" + "@9.2", WIN(1040), WIN(960), 1, None),                                       # ...and past a torch
    (1.5, CLIP % "vice" + "@1.35", WIN(1040), WIN(980), 1, None),                                      # 30.17.2: Vancouver Vice, down Cambie to the water...
    (1, CLIP % "vice" + "@2.75", WIN(1000), WIN(980), 1, None),                                        # ...on foot...
    (1.5, CLIP % "vice" + "@4.7", WIN(980), WIN(1040), 1, None),                                       # ...and after the car that has his MacBook
    (1, CLIP % "launchpad" + "@1.0", (960, 520, 1500), (960, 540, 1380), 1, None),
    *[(.5, CLIP % n + at_s, WIN(1040), WIN(1020), 1, None) for n, at_s in (("bricks", "@2.5"), ("snake", "@3.0"), ("chess", "@1.5"), ("paddle", "@2.5"))],
    (2, CLIP % "itself" + "@2.1", WIN(1060), WIN(1030), 1, None),                                      # 28.1: Blackcomb opens this page...
    (3, CLIP % "itself" + "@6.4", (1384, 480, 620), (1230, 540, 1380), 1, None),                       # ...and there is the desktop again, inside itself
    # beat 40, where the song drops to one low piano note: she answers out loud (30.22.4). The clip's own sound is her voice, laid under these two shots
    (2, CLIP % "says" + "@0+window", (1040, 780, 2060), (1040, 780, 2000), 1, None),                    # asked for a joke...
    (6, CLIP % "says" + "@%.4f+window" % SAYS_CUT, (1458, 765, 985), (1466, 772, 925), 1, None),          # ...she tells it, close enough to read her lips
    # beat 48, the piano alone: 29 and 30, filmed with no network card in the machine
    (2, "card", None, None, 1, ("mid", "No internet.")),
    (3, CLIP % "asks" + "@1.9+window", (1040, 780, 2060), (1040, 780, 1980), 1, None),   # she hears a question...
    (3, CLIP % "asks" + "@4.05+window", (1458, 765, 985), (1466, 772, 925), 1, None),  # ...and answers it. 30.19.1: close enough to see the lips of 30.18.0
    (1.5, CLIP % "calendar" + "@4.4", (1240, 540, 1340), (1240, 540, 1320), 1, None),                  # 20: Calendar in Light...
    (1.5, CLIP % "dark" + "@4.6", (1240, 540, 1320), (1240, 540, 1300), 1, None),                      # ...and the same frame in Dark, on the beat
    *[(.5, "tools/film/art/tree-%s.jpg" % n, (760, 570, 1500), (760, 570, 1490), 1, None) for n in TREES],
    (2.5, "docs/brand/tree.png#a9cbea", (512, 505, 2200), (512, 505, 2100), 1, None),
    (2, "docs/hardware/nimbus-family.jpg", (720, 440, 1100), (800, 500, 1320), COOL, None),
    (14, DUNES, (1500, 1080, 2780), (2400, 1080, 2880), 1, ("title",)),
]
BEATS = [sum(s[0] for s in SHOTS[:k]) for k in range(len(SHOTS) + 1)]
FRAME = [round((b * BEAT + (.12 if b else 0)) * FPS) for b in BEATS]      # the song comes in .12 s after the film starts
SAYS = next(k for k, s in enumerate(SHOTS) if "says" in str(s[1]))          # the shot her voice starts under
LAST = len(SHOTS) - 1


def spaced(d, xy, text, font, gap):
    w = sum(d.textlength(c, font=font) + gap for c in text) - gap; x, y = xy; x -= w / 2
    for c in text: d.text((x, y), c, font=font, fill=255, anchor="ls"); x += d.textlength(c, font=font) + gap


def words(spec):
    """A full-frame mask: one line in SF Pro, or the name."""
    m = Image.new("L", (W, H), 0); d = ImageDraw.Draw(m)
    if spec[0] == "mid": d.text((W // 2, H // 2 + 40), spec[1], font=sf(132), fill=255, anchor="ms")
    else: d.text((W // 2, 450), "Joshua Tree", font=sf(168), fill=255, anchor="ms")   # above the play button, on the poster
    return m


def endcard():
    """The paper and the painted tree, alone: the name was just said. What the film comes to rest on."""
    page = Image.new("RGB", (W, H), PAPER); tree = Image.open(at("docs/brand/tree.png")).convert("RGBA").resize((320, 320), Image.LANCZOS)
    page.paste(tree, (W // 2 - 160, H // 2 - 160), tree)
    return np.asarray(page, np.float32) / 255


def footage(src, n):
    """n frames of a picture (the same one) or of a clip from its start time; the last frame holds if it runs out."""
    if src == "fills":   # one a beat, then two, then four, then the painted tree for the last beat
        turn = [0, 1, 2] + [3 + i / 2 for i in range(6)] + [6 + i / 4 for i in range(12)] + [9]; done = {}
        tree = camera(Image.open(at("docs/brand/tree.png")).convert("RGBA"), (512, 512, 2080), None); shape = tree.getchannel("A"); box = shape.getbbox(); side = max(box[2] - box[0], box[3] - box[1])
        shade = Image.new("L", (W, H), 0); shade.paste(shape.point(lambda v: v * 70 // 255), (0, 18)); shade = shade.filter(ImageFilter.GaussianBlur(20))
        for i in range(n):
            k = sum(b * BEAT + .12 <= i / FPS + .001 for b in turn) or 1
            if k not in done:
                page = Image.composite(Image.new("RGB", (W, H), (150, 140, 128)), Image.new("RGB", (W, H), PAPER), shade)
                art = tree.convert("RGB")
                if k <= len(FILLS): art.paste(Image.open(at("tools/film/art/fill-%s.jpg" % FILLS[k - 1])).resize((side, side), Image.LANCZOS), ((box[0] + box[2] - side) // 2, (box[1] + box[3] - side) // 2))
                page = Image.composite(art, page, shape)
                done[k] = page
            yield done[k], None
        return
    if src == "card":
        for _ in range(n): yield Image.new("RGB", (W, H), PAPER), None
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


FLOAT = (34, 68, 1886, 826)   # her window in asks.mp4: wider than this frame can hold with the desktop round it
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


def develop(im, light):
    """30.16.0: the picture as it is, only lifted where a shot asks for it."""
    v = np.asarray(im, np.float32) / 255 * light
    return v / (1 + np.clip(light - 1, 0, 1) * v)                                                 # a lifted photo keeps its whites


def shoot(job):
    """One shot, to a lossless file."""
    k, path = job
    beats, src, c0, c1, light, title = SHOTS[k]; n = FRAME[k + 1] - FRAME[k]; rng = np.random.default_rng(k)
    if title:
        card = src == "card"; mask = words(title); m0 = np.asarray(mask, np.float32)[..., None] / 255
        shade = np.asarray(mask.filter(ImageFilter.GaussianBlur(24)), np.float32)[..., None] / 255; ink = np.float32(INK if card else WHITE) / 255
    if k == LAST: rest = endcard()
    enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-", "-c:v", "libx264rgb", "-preset", "ultrafast", "-qp", "0", path], stdin=subprocess.PIPE)
    for i, (im, paper) in enumerate(footage(src, n)):
        t, p = i / FPS, i / max(1, n - 1); secs = n / FPS
        g = ease(p) if beats in (5, 6) else p
        if k == LAST: g = ease(p * 1.5)
        f = FRAME[k] + i; cam = [a + (b - a) * g for a, b in zip(c0, c1)] if c0 else None
        if cam: cam[0] += cam[2] * .0012 * math.sin(f * .05); cam[1] += cam[2] * .0012 * math.sin(f * .037 + 1)
        v = develop(camera(im, cam, paper), light)
        if title:   # the words come up and settle a few pixels, the way a keynote slide does
            end = k == LAST; a = ease((t - (1.4 if end else .12)) / (1.1 if end else .5)); rise = int(round(14 * (1 - a)))
            if end: a *= 1 - ease((t - (secs - 3.9)) / .7)                                     # the name has gone before the tree comes in
            m = np.roll(m0, rise, axis=0) * a
            if not card: v = v * (1 - .22 * np.roll(shade, rise, axis=0) * a)
            v = v * (1 - m) + ink * m
        if k == 0: v = np.float32(PAPER) / 255 * (1 - ease((t + .1) / .6)) + v * ease((t + .1) / .6)
        if k == LAST: e = ease((t - (secs - 3.2)) / 1.2); v = v * (1 - e) + rest * e
        v = (np.clip(v, 0, 1) * 255).astype(np.uint8); enc.stdin.write(v.tobytes())
        if k == LAST and i == int((secs - 4) * FPS): Image.fromarray(v).save(path + ".png")   # the poster: before the name leaves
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
    for name, clip, start, secs, hold, when, (x0, y0, x1, y1) in LOOPS:
        src, crop = at(CLIP % clip), "crop=%d:%d:%d:%d" % (x1 - x0, y1 - y0, x0, y0)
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
    ap = argparse.ArgumentParser(); ap.add_argument("--out", default=FILM); a = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        with Pool(3) as pool: parts = pool.map(shoot, [(k, "%s/%02d.mkv" % (tmp, k)) for k in range(len(SHOTS))], 1)
        open(tmp + "/list", "w").write("".join("file '%s'\n" % p for p in parts))
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-i", at("tools/film/music.m4a"), "-i", at(CLIP % "says"),
                        "-filter_complex", "[2:a]volume=6dB,alimiter=limit=0.84:level=false,adelay=%d:all=1[v];[1:a][v]amix=inputs=2:normalize=0:duration=first[a]" % round(FRAME[SAYS] / FPS * 1000),
                        "-map", "0:v", "-map", "[a]", "-c:v", "libx264", "-preset", "medium", "-crf", "21",
                        "-maxrate", "4M", "-bufsize", "8M", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "192k", "-shortest", "-movflags", "+faststart", a.out], check=True)
        # her voice is lifted 6 dB and held under a limiter: as it came it sat 5 dB under the song, and she is the one to hear
        if os.path.abspath(a.out) == FILM:
            Image.open(parts[-1] + ".png").save(POSTER, quality=86, optimize=True)
            loops()
            open(at("landing/film-major.txt"), "w").write("%s %s\n" % (major, hashlib.sha256(open(FILM, "rb").read()).hexdigest()))
    print("film: %.1f s, %d shots, ends on version %s, %.1f MB -> %s" % (FRAME[-1] / FPS, len(SHOTS), major, os.path.getsize(a.out) / 1e6, a.out))
