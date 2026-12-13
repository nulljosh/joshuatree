#!/usr/bin/env python3
"""Landing feature clips show today's desktop (26.16.4). The landing's feature clips (landing/clips/feature-*.mp4, each with
its first frame as feature-*.jpg) are filmed on the Pi's own wallpaper (tools/feature-clips.py builds with PARK_WALL; the
trailer footage from tools/film/shoot.py is the same desktop). The checks' QEMU boots draw a flat blue instead, and a clip
filmed that way, or before the wallpaper, sits on the landing looking stale: feature-samantha did, from 13.21.0 until 26.16.4.
This reads each poster's desktop (a grid over the whole frame) and fails when more than a quarter of it is that flat blue.
Discriminating: the 13.21.0 Samantha poster (flat blue under a Terminal) fails at 49%; the clips on the wallpaper read 1 to 6%.
Fix: refilm the clip (tools/feature-clips.py NAME), or cut it from today's trailer footage.
Usage: tools/checks/landing-clips-desktop-check.py [POSTER.jpg ...]   (from anywhere; default: every landing feature poster)"""
import glob, os, sys
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FLAT = (59, 109, 165)   # the flat desktop blue the checks' boots draw
posters = sys.argv[1:] or sorted(glob.glob(os.path.join(ROOT, "landing", "clips", "feature-*.jpg")))
if len(posters) < 5: sys.exit(f"FAIL: only {len(posters)} feature posters found")
bad = []
for p in posters:
    im = Image.open(p).convert("RGB"); w, h = im.size
    pts = [(x * w // 40, y * h // 30) for x in range(40) for y in range(2, 30)]   # below the menu bar
    flat = sum(all(abs(a - b) <= 8 for a, b in zip(im.getpixel(q), FLAT)) for q in pts) / len(pts)
    print(f"  {os.path.basename(p)}: {flat:.0%} flat blue")
    if flat > 0.25: bad.append(f"{os.path.basename(p)} is {flat:.0%} the checks' flat blue, not the wallpaper: refilm it")
for b in bad: print("FAIL:", b)
if bad: sys.exit(1)
print(f"PASS: all {len(posters)} landing feature clips open on today's wallpaper, none on the checks' flat blue")
