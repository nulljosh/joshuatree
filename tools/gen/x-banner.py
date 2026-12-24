#!/usr/bin/env python3
"""landing/brand/x-banner.png, X's cover for @joshuatreeOS (30.17.2): the footer's Nimbus in dots, sending out its waves, over
a dock of the system's own icons. Joshua: "make sure the banner ... demonstrates the best part of the OS, and lines up nicely
with the padding and margin of twitter, and doesn't overlap with the profile photo".

X shows it 598 px wide with 16 px at each side, so 40 of our 1500: the dock ends on that line and sits as far from the foot.
The round photo covers x 30 to 400 below y 270, on a phone too: only a few loose dots are drawn there.
Usage: python3 tools/gen/x-banner.py [out.png]   (numpy, Pillow; after tools/gen/nimbus-dots.py)"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); at = lambda p: os.path.join(ROOT, p)
W, H, EDGE, CELL = 1500, 500, 40, 4
DOCK = ["apps", "burrow", "search", "mail", "calendar", "notes", "music", "chat", "vice", "weather", "stocks", "settings"]
PX, GAP, PAD = 70, 14, 16
dw, dh = len(DOCK) * PX + (len(DOCK) - 1) * GAP + 2 * PAD, PX + 2 * PAD
dx, dy = W - EDGE - dw, H - EDGE - dh
PAPER, INK = (246, 247, 249), (0, 98, 204)

GW, GH, HIGH = W // CELL, H // CELL, 76                                   # in dots; Nimbus stands over the dock's middle
cx, cy = (dx + dw / 2) / CELL, (dy / CELL + 1) / 2 + 1
def bayer(n): return np.zeros((1, 1)) if n == 1 else (lambda p: np.block([[4 * p, 4 * p + 2], [4 * p + 3, 4 * p + 1]]))(bayer(n // 2))
th = np.tile((bayer(8) + .5) / 64, (GH // 8 + 1, GW // 8 + 1))[:GH, :GW] + .004
a = Image.open(at("landing/nimbus-dots.png")); w = round(HIGH * a.width / a.height); x0, y0 = round(cx - w / 2), round(cy - HIGH / 2)
q = np.zeros((GH, GW, 4)); q[y0:y0 + HIGH, x0:x0 + w] = np.asarray(a.resize((w, HIGH), Image.BOX)).astype(float) / 255
y, x = np.mgrid[0:GH, 0:GW]; u, v = (x + .5 - cx) / HIGH, -(y + .5 - cy) / HIGH
solid = q[..., 3] > .5; screen = (q[..., 1] > .5) & solid
inner = np.roll(solid, 1, 0) & np.roll(solid, -1, 0) & np.roll(solid, 1, 1) & np.roll(solid, -1, 1)
shell = solid & ~screen & (q[..., 0] - .16 * np.sin(u * 3.4 + v * 2.2 - .6) > th)
glass = screen & (q[..., 2] < .5) & (y % 3 != 2)
d = (np.abs(u * 1.62) ** 2.5 + np.abs(v * 2.05) ** 2.5) ** .4
wave = (.5 + .5 * np.cos((d * 1.7 - .15) * 2 * np.pi)) ** 5 * np.exp(-(d - 1) * .5) * .5 * np.clip((d - 1.02) / .28, 0, 1)
fade = np.clip((x - 6) / (GW * .30), 0, 1) * np.clip((GW - 4 - x) / (GW * .10), 0, 1)
on = (solid & ~inner) | shell | glass | (~solid & (wave * fade > th))
pic = np.empty((H, W, 3), "u1"); pic[:] = PAPER
for j, i in zip(*np.nonzero(on)): pic[j * CELL:j * CELL + 3, i * CELL:i * CELL + 3] = INK
out = Image.fromarray(pic).convert("RGBA")

box = (dx, dy, dx + dw, dy + dh)
shade = Image.new("RGBA", (W, H), (20, 26, 36, 0)); ImageDraw.Draw(shade).rounded_rectangle((dx, dy + 10, dx + dw, dy + dh + 10), 30, fill=(20, 26, 36, 60))
out.alpha_composite(shade.filter(ImageFilter.GaussianBlur(14)))
big = Image.new("L", (W * 2, H * 2)); ImageDraw.Draw(big).rounded_rectangle([2 * k for k in box], 60, fill=255); mask = big.resize((W, H), Image.LANCZOS)
glass_ = Image.blend(out.convert("RGB").filter(ImageFilter.GaussianBlur(9)), Image.new("RGB", (W, H), (255, 255, 255)), .62); out.paste(glass_, (0, 0), mask)
line = Image.new("RGBA", (W * 2, H * 2)); ImageDraw.Draw(line).rounded_rectangle([2 * k for k in box], 60, outline=(255, 255, 255, 255), width=3); out.alpha_composite(line.resize((W, H), Image.LANCZOS))
for i, name in enumerate(DOCK):
    im = Image.open(at("art/icons/%s.png" % name)).convert("RGBA").resize((PX, PX), Image.LANCZOS); out.alpha_composite(im, (dx + PAD + i * (PX + GAP), dy + PAD))
to = sys.argv[1] if len(sys.argv) > 1 else at("landing/brand/x-banner.png")
out.convert("RGB").save(to, optimize=True); print("x-banner: dock %d to %d, %d KB" % (dx, dx + dw, os.path.getsize(to) // 1024))
