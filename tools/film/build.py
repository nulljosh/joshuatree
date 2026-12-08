#!/usr/bin/env python3
"""Cuts the landing film from real footage of the Pi's desktop (16.0.0: one camera, no hard jumps). Run it on every new major.

tools/film/shoot.py films the scenes at 1920x1080 into tools/film/clips. Every scene has the same wallpaper, menu bar and dock, so
the camera glides from one to the next while the windows change under it (and cuts straight into the game), each change on a beat of music.m4a:
  the bare desktop and "A computer, from scratch.", then SCENES, then the desktop with the tree, "Joshua Tree <major>" and the address.
It stamps landing/film-major.txt for film-major-check.py.

Needs ffmpeg and Pillow.
Usage: tools/film/build.py [--out film.mp4]"""
import argparse, hashlib, os, subprocess
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
at = lambda *p: os.path.join(ROOT, *p)
FILM = at("landing/joshua-tree-ad.mp4")
ap = argparse.ArgumentParser(); ap.add_argument("--out", default=FILM); a = ap.parse_args()
W, H, FPS = 1920, 1080, 30
BEAT, BEAT0 = 0.672, 0.010          # music.m4a's beat grid (onset-flux fit over its first 15 s, ~89 bpm)
GLIDE, PUSH = 0.6, 0.025            # seconds the camera takes to reach a scene; how much closer it creeps while there
FULL = (960, 540, 1920)
WINDOW, TERM = (960, 437, 1390), (958, 490, 1230)
# clip, start (s), speed, beats, camera (centre x, centre y, width)
SCENES = [("launchpad", 0.25, 1, 3, (960, 530, 1800)), ("notes", 0.5, 1.9, 3, WINDOW), ("weather", 0.3, 1, 2, WINDOW), ("samantha", 0.55, 1.25, 4, TERM),
          ("samantha", 10.85, 1, 3, WINDOW), ("depths", 4.75, 1, 3, (1383, 408, 912))]
INTRO, OUTRO = 4, 3.7               # beats, seconds
major = open(at("VERSION")).read().strip().split(".")[0]
font = lambda size: ImageFont.truetype(at("tools/fonts/treesans/TreeSansDisplay-SemiBold.ttf"), size)
ease = lambda t: (lambda t: t * t * t * (t * (6 * t - 15) + 10))(max(0.0, min(1.0, t)))


def card(lines, glyph=False):
    """A full-frame transparent picture: centred white lines over a soft navy shadow, optionally the tree above."""
    ink = Image.new("RGBA", (W, H), (255, 255, 255, 0)); shade = Image.new("L", (W, H), 0)
    d, s, y = ImageDraw.Draw(ink), ImageDraw.Draw(shade), int(H * 0.40)
    if glyph:
        g = Image.open(at("docs/brand/glyph.png")).convert("RGBA").getchannel("A").resize((132, 132), Image.LANCZOS)
        ink.paste(Image.merge("RGBA", [Image.new("L", g.size, 255)] * 3 + [g]), ((W - 132) // 2, y - 190)); shade.paste(g, ((W - 132) // 2, y - 186))
    for text, size, alpha in lines:
        f = font(size); s.text((W // 2, y + 4), text, font=f, fill=170, anchor="mm"); d.text((W // 2, y), text, font=f, fill=(255, 255, 255, alpha), anchor="mm"); y += int(size * 1.15)
    soft = shade.filter(ImageFilter.GaussianBlur(16))
    return Image.alpha_composite(Image.merge("RGBA", [Image.new("L", (W, H), v) for v in (12, 24, 60)] + [soft]), ink)


def over(frame, pic, t):
    if t <= 0: return frame
    return Image.composite(pic.convert("RGB"), frame, pic.getchannel("A").point(lambda v: round(v * t))) if t < 1 else Image.alpha_composite(frame.convert("RGBA"), pic).convert("RGB")


def clip(name, start, speed, n):
    """n frames of a clip from start; the last one holds if it runs out."""
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-ss", "%.3f" % start, "-i", at("tools/film/clips", name + ".mp4"), "-vf", "setpts=PTS/%g,fps=%d" % (speed, FPS), "-frames:v", str(n),
                          "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE)
    last = None
    for _ in range(n):
        raw = p.stdout.read(W * H * 3)
        if len(raw) == W * H * 3: last = Image.frombytes("RGB", (W, H), raw)
        if last is None: raise SystemExit("%s.mp4 has nothing at %.2f s" % (name, start))
        yield last
    p.stdout.close(); p.wait()


def shot(frame, cam):
    x, y, w = cam; h = w * H / W
    x, y = max(w / 2, min(W - w / 2, x)), max(h / 2, min(H - h / 2, y))
    return frame if w >= W else frame.resize((W, H), Image.BICUBIC, box=(x - w / 2, y - h / 2, x + w / 2, y + h / 2))


desk = Image.open(at("tools/film/clips/desktop.png")).convert("RGB")
title, end = card([("A computer, from scratch.", 104, 255)]), card([("Joshua Tree %s" % major, 120, 255), ("joshuatree.jaybulb.com", 44, 225)], glyph=True)
cut = [round((BEAT0 + b * BEAT) * FPS) for b in [sum([INTRO] + [s[3] for s in SCENES[:k]]) for k in range(len(SCENES) + 1)]]
total = cut[-1] + round(OUTRO * FPS); secs = total / FPS
enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-", "-i", at("tools/film/music.m4a"),
                        "-filter_complex", "[1:a]atrim=0:%.2f,afade=in:d=0.3,afade=out:st=%.2f:d=1.8,treble=g=-3:f=6000,volume=-4dB,alimiter=limit=0.75:level=false[a]" % (secs, secs - 1.8),
                        "-map", "0:v", "-map", "[a]", "-c:v", "libx264", "-preset", "slow", "-crf", "20", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "160k", "-movflags", "+faststart", a.out], stdin=subprocess.PIPE)
cam = FULL
def play(frames, n, goal, draw=lambda f, t: f):
    """n frames with the camera gliding from where it is to goal, then creeping closer."""
    global cam
    start = cam
    for i, f in enumerate(frames):
        t = i / FPS; g, creep = ease(t / GLIDE), 1 - PUSH * ease(t / (n / FPS)) if goal[2] < W or start is FULL and n == cut[0] else 1
        cam = tuple(p + (q - p) * g for p, q in zip(start, (goal[0], goal[1], goal[2] * creep)))
        enc.stdin.write(draw(shot(f, cam), t).tobytes())
play((desk for _ in range(cut[0])), cut[0], FULL, lambda f, t: over(f, title, ease((t - 0.2) / 0.5) * ease((cut[0] / FPS - 0.05 - t) / 0.4)))
for k, (name, start, speed, beats, goal) in enumerate(SCENES):
    if name == "depths": cam = goal   # a straight cut into the game
    n = cut[k + 1] - cut[k]; play(clip(name, start, speed, n), n, goal)
n, black = total - cut[-1], Image.new("RGB", (W, H))
play((desk for _ in range(n)), n, FULL, lambda f, t: Image.blend(over(f, end, ease((t - 0.35) / 0.6)), black, ease((t - OUTRO + 0.6) / 0.55)))
enc.stdin.close()
if enc.wait(): raise SystemExit("ffmpeg failed")
if os.path.abspath(a.out) == FILM:
    open(at("landing/film-major.txt"), "w").write("%s %s\n" % (major, hashlib.sha256(open(FILM, "rb").read()).hexdigest()))
print("film: %.1f s, %d scenes, ends on Joshua Tree %s -> %s" % (secs, len(SCENES), major, a.out))
