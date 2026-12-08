#!/usr/bin/env python3
"""Put a current desktop shot on the screen of the Nimbus photo, without Blender.

The render's screen is docs/hardware/nimbus/nimbus-desktop.png seen at an angle. This finds that angle by fitting the
desktop to the photo, measures how much the render dims it, then draws the new shot the same way. It writes the photo, its copies on
the landing and in the book, the book's blue-dot plate, and nimbus-desktop.png, so it can run again on the next desktop.

Needs numpy and Pillow.
Usage: docs/hardware/nimbus_screen.py SHOT.png   (a 1920 x 1080 Pi desktop, e.g. "windows" from tools/gen/book-shots.py)"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageOps

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
at = lambda *p: os.path.join(ROOT, *p)
HERO, DESK = at("docs/hardware/nimbus-hero.jpg"), at("docs/hardware/nimbus/nimbus-desktop.png")
CORNERS = [655.3, 278.0, 1128.7, 188.0, 1137.3, 481.3, 676.0, 591.3]   # top left, top right, bottom right, bottom left
BOX = (620, 160, 1170, 620)                                           # the part of the photo around the screen


def warp(shot, q, k):
    """The shot drawn on corners q inside BOX, at k times the photo's size: (picture, mask)."""
    w, h = shot.size
    pts = [((q[i] - BOX[0]) * k, (q[i + 1] - BOX[1]) * k) for i in range(0, 8, 2)]
    A, b = [], []
    for (x, y), (u, v) in zip(pts, [(0, 0), (w, 0), (w, h), (0, h)]):
        A += [[x, y, 1, 0, 0, 0, -u * x, -u * y], [0, 0, 0, x, y, 1, -v * x, -v * y]]; b += [u, v]
    size = ((BOX[2] - BOX[0]) * k, (BOX[3] - BOX[1]) * k)
    mask = Image.new("L", size, 0); ImageDraw.Draw(mask).polygon(pts, fill=255)
    return shot.transform(size, Image.PERSPECTIVE, list(np.linalg.solve(np.array(A), np.array(b))), Image.BICUBIC), mask


def fit(photo, desk):
    """The corners where the old desktop matches the photo best, and that match's error."""
    want = np.asarray(photo.convert("L"), np.float64)
    small = desk.convert("L").resize((960, 540), Image.LANCZOS)
    def err(q):
        pic, m = warp(small, q, 1); m = np.asarray(m.filter(ImageFilter.MinFilter(5))) > 250
        a, b = np.asarray(pic, np.float64)[m], want[m]
        return 1 - np.corrcoef(a, b)[0, 1]
    q, best, step = list(CORNERS), err(CORNERS), 3.0
    while step > 0.04:
        moved = False
        for i in range(8):
            for d in (step, -step):
                t = list(q); t[i] += d; e = err(t)
                if e < best: q, best, moved = t, e, True
        if not moved: step /= 2
    return q, best


def plate(hero):
    """The book's Appendix B picture: the case alone, dithered in the house blue."""
    im = hero.convert("L"); W, H = im.size
    side = Image.new("L", (2, H))
    for i, x in enumerate((0, W - 60)): side.paste(im.crop((x, 0, x + 60, H)).resize((1, H), Image.BOX), (i, 0))
    a = np.asarray(im, np.float64) / np.maximum(1, np.asarray(side.resize((W, H), Image.BILINEAR), np.float64))   # the sweep behind it goes white
    a = 255 * np.clip((np.minimum(1, a) * 255 - 25) / 215, 0, 1) ** 1.6
    c = Image.new("L", (2260, 832), 255); c.paste(Image.fromarray(a.astype(np.uint8)), (1130 - 838, 416 - 544))
    dots = c.resize((760, 280), Image.LANCZOS).filter(ImageFilter.UnsharpMask(2, 130, 0)).convert("1")
    out = Image.new("RGB", dots.size, "white"); out.paste((15, 57, 107), mask=ImageOps.invert(dots.convert("L")))
    return out.resize((1520, 560), Image.NEAREST)


hero, old, new = (Image.open(p).convert("RGB") for p in (HERO, DESK, sys.argv[1]))
if new.size != (1920, 1080): sys.exit("the shot must be 1920 x 1080, this is %d x %d" % new.size)
photo = hero.crop(BOX)
q, e = fit(photo, old)
print("fit: corners", [round(v, 1) for v in q], "match %.4f" % (1 - e))
if e > 0.03: sys.exit("nimbus-desktop.png is not what the photo's screen shows; nothing written")
K = 4
draw = lambda shot: [x.resize(photo.size, Image.BOX) for x in warp(shot.resize((1440, 810), Image.LANCZOS), q, K)]
was, mask = draw(old); m = np.asarray(mask.filter(ImageFilter.MinFilter(5))) > 250
pa, oa = np.asarray(photo, np.float64), np.asarray(was, np.float64)
pic = np.asarray(draw(new)[0], np.float64)
for c in range(3):
    gain, lift = np.polyfit(oa[..., c][m], pa[..., c][m], 1); print("channel", c, "gain %.3f lift %.1f" % (gain, lift))
    pic[..., c] = pic[..., c] * gain + lift
alpha = np.asarray(mask, np.float64)[..., None] / 255
hero.paste(Image.fromarray(np.clip(pa * (1 - alpha) + pic * alpha, 0, 255).round().astype(np.uint8)), BOX[:2])
hero.save(HERO, quality=92)
hero.resize((1200, 825), Image.LANCZOS).save(at("landing/nimbus-hero.jpg"), quality=88)
book = hero.copy(); book.thumbnail((1200, 1200)); book.save(at("landing/book/img/nimbus-hero.jpg"), quality=82, optimize=True)
plate(hero).save(at("landing/book/art/nimbus.jpg"), quality=82)
new.save(DESK, optimize=True)
