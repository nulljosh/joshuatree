#!/usr/bin/env python3
"""landing/nimbus-dots.png (30.17.1): what the footer's shader draws Nimbus from, small and with no colours in it. Red is how
dark the shell is, green the screen, blue our tree on it in the screen's own perspective, alpha the outline. Cut from the
render's cutout (docs/hardware/nimbus-cutout.webp) and the flat mark (docs/brand/glyph.png). It also writes the still that
stands in where there is no WebGL, landing/nimbus-footer.webp, set in the same dots.
Usage: python3 tools/gen/nimbus-dots.py   (numpy, Pillow)"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); at = lambda p: os.path.join(ROOT, p)
BOX = (790, 70, 1530, 700)                                               # Nimbus in the 2400 x 800 cutout
QUAD = [(919, 207), (1447, 141), (1462, 452), (944, 533)]                # its screen, bezel and all, clockwise from the top left
INK = (0, 98, 204)

im = Image.open(at("docs/hardware/nimbus-cutout.webp")).convert("RGBA").crop(BOX); w, h = im.size
quad = [(x - BOX[0], y - BOX[1]) for x, y in QUAD]
a = np.asarray(im).astype(float) / 255; lum = a[..., :3] @ (.299, .587, .114)
solid = np.clip((a[..., 3] - .90) / .08, 0, 1)                           # the soft shadow goes
big = Image.new("L", (w * 4, h * 4)); ImageDraw.Draw(big).polygon([(x * 4, y * 4) for x, y in quad], fill=255)
screen = np.asarray(big.filter(ImageFilter.GaussianBlur(40)).point(lambda v: 255 if v > 127 else 0).resize((w, h), Image.LANCZOS)).astype(float) / 255   # blurred and cut: round corners

g = Image.open(at("docs/brand/glyph.png")).convert("RGBA"); g = g.crop(g.getchannel("A").getbbox()); m = g.getchannel("A")
sw, sh = 1000, 600; flat = Image.new("L", (sw, sh)); k = 400 / m.height; m = m.resize((round(m.width * k), 400), Image.LANCZOS); flat.paste(m, ((sw - m.width) // 2, (sh - 400) // 2))
A, b = [], []
for (X, Y), (x, y) in zip([(0, 0), (sw, 0), (sw, sh), (0, sh)], quad): A += [[x, y, 1, 0, 0, 0, -X * x, -X * y], [0, 0, 0, x, y, 1, -Y * x, -Y * y]]; b += [X, Y]
tree = np.asarray(flat.transform((w, h), Image.PERSPECTIVE, np.linalg.solve(np.array(A, float), np.array(b, float)), Image.BICUBIC)).astype(float) / 255
tone = np.clip(.06 + (.86 - lum) * 2.2, .04, .8) * (1 - screen)
fill = tone.copy()                                                       # under the screen the shell's own tone goes on, so nothing dark leaks round its edge
out = np.stack([fill, screen, tree * screen, solid], -1)
data = Image.fromarray((out * 255).round().astype("u1"), "RGBA").resize((w // 2, h // 2), Image.BOX); data.save(at("landing/nimbus-dots.png"), optimize=True)

cell, W, H = 6, 1000, 760; q = np.asarray(data.resize((W * 7 // 10 // cell, W * 7 // 10 * h // w // cell), Image.BOX)).astype(float) / 255; gh, gw = q.shape[:2]
def bayer(n): return np.zeros((1, 1)) if n == 1 else (lambda p: np.block([[4 * p, 4 * p + 2], [4 * p + 3, 4 * p + 1]]))(bayer(n // 2))
B = np.tile((bayer(8) + .5) / 64, (gh // 8 + 1, gw // 8 + 1))[:gh, :gw]; s = q[..., 3] > .5
edge = s & ~(np.roll(s, 1, 0) & np.roll(s, -1, 0) & np.roll(s, 1, 1) & np.roll(s, -1, 1))
row = np.arange(gh)[:, None] % 3 != 2
on = edge | (s & np.where(q[..., 1] > .5, (q[..., 2] < .5) & row, q[..., 0] > B))
pic = np.zeros((H, W, 4), "u1"); y0, x0 = (H - gh * cell) // 2, (W - gw * cell) // 2
for y, x in zip(*np.nonzero(on)): pic[y0 + y * cell:y0 + y * cell + 5, x0 + x * cell:x0 + x * cell + 5] = (*INK, 255)
Image.fromarray(pic, "RGBA").save(at("landing/nimbus-footer.webp"), lossless=True, method=6)
print("nimbus-dots:", data.size, os.path.getsize(at("landing/nimbus-dots.png")), "bytes; still", os.path.getsize(at("landing/nimbus-footer.webp")), "bytes")
