#!/usr/bin/env python3
"""Smooth the landing film and give it its music back (14.1.1).

13.27.8 cut the film to 17 s and silent, and left it choppy: seven hard cuts in 17 s and one stray frame of the
hardware photo (frame 341) flashing between the stats card and the title. This, on landing/joshua-tree-ad.mp4:

  1. replaces any lone frame with a cut on both sides (a flash) by the frame before it;
  2. turns every remaining hard cut into a quarter-second dissolve (8 frames: the last frame of the shot before and the
     first of the shot after, blended), so the length does not change;
  3. lays tools/film/music.m4a under it (the music of the 28 s film before 13.27.8), cut to the film's length with a
     1.5 s fade-out.

Run it after tools/film/bump.py. Needs ffmpeg and Pillow.
Usage: tools/film/recut.py [--film landing/joshua-tree-ad.mp4]
"""
import argparse, os, subprocess, sys
from PIL import Image, ImageChops

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ap = argparse.ArgumentParser()
ap.add_argument("--film", default=os.path.join(ROOT, "landing/joshua-tree-ad.mp4"))
a = ap.parse_args()
MUSIC = os.path.join(ROOT, "tools/film/music.m4a")
W, H, FPS, FADE = 1920, 1080, 30, 8

def read(path):
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE)
    out = []
    while True:
        b = p.stdout.read(W * H * 3)
        if len(b) < W * H * 3: break
        out.append(Image.frombytes("RGB", (W, H), b))
    p.wait()
    return out

def diff(x, y):   # mean absolute difference on a small copy, 0..255
    s = ImageChops.difference(x.resize((96, 54)), y.resize((96, 54))).getdata()
    return sum(sum(px) for px in s) / (len(s) * 3)

frames = read(a.film)
if not frames: sys.exit("recut: no frames in " + a.film)
n = len(frames)
# 1. flashes: a lone frame unlike both neighbours, which match each other
flashes = [i for i in range(1, n - 1) if diff(frames[i], frames[i - 1]) > 20 and diff(frames[i], frames[i + 1]) > 20]   # a cut on both sides of one frame
for i in flashes: frames[i] = frames[i - 1]
# 2. hard cuts: dissolve over FADE frames centred on the cut
cuts = [i for i in range(1, n) if diff(frames[i], frames[i - 1]) > 20]
out = list(frames)
for c in cuts:
    a0, b0 = frames[c - 1], frames[c]
    lo, hi = max(1, c - FADE // 2), min(n - 1, c + FADE // 2)
    for k in range(lo, hi):
        t = (k - lo + 1) / (hi - lo + 1)
        out[k] = Image.blend(a0, b0, t)
print("recut: %d frames, flashes at %s, dissolves at %s" % (n, flashes, cuts))

tmp = a.film + ".tmp.mp4"
dur = n / FPS
enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-",
                        "-i", MUSIC, "-map", "0:v", "-map", "1:a", "-t", "%.3f" % dur,
                        "-af", "afade=t=out:st=%.3f:d=1.5" % (dur - 1.5),
                        "-c:v", "libx264", "-crf", "18", "-preset", "slow", "-pix_fmt", "yuv420p",
                        "-c:a", "aac", "-b:a", "128k", "-movflags", "+faststart", tmp], stdin=subprocess.PIPE)
for f in out: enc.stdin.write(f.tobytes())
enc.stdin.close(); enc.wait()
if enc.returncode: sys.exit("recut: ffmpeg failed")
os.replace(tmp, a.film)
print("recut: wrote %s (%.2f s, with music)" % (a.film, dur))
# 15.0.3: stamp the major bump.py drew (its .major sidecar) and the film's bytes, only for the landing film;
# tools/checks/film-major-check.py holds VERSION to it.
import hashlib
side = a.film + ".major"
if os.path.exists(side):
    major = open(side).read().strip(); os.remove(side)
    landing = os.path.join(ROOT, "landing", "joshua-tree-ad.mp4")
    if os.path.realpath(a.film) == os.path.realpath(landing):
        with open(os.path.join(ROOT, "landing", "film-major.txt"), "w") as f:
            f.write("%s %s\n" % (major, hashlib.sha256(open(a.film, "rb").read()).hexdigest()))
        print("recut: stamped landing/film-major.txt with major " + major)
