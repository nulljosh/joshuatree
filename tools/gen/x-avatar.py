#!/usr/bin/env python3
"""landing/brand/x-avatar.png, @joshuatreeOS's round picture (30.17.2): the tree on Nimbus's screen, in the cover's own dots, ink
and scanlines (x-banner.py), so the photo and the cover are one picture. Joshua: "make the profile photo blend with the header".
Usage: python3 tools/gen/x-avatar.py   (numpy, Pillow)"""
import os
import numpy as np
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
CELL, G, HIGH = 5, 80, 50                                                # 400 px; the cover's 4 px dots are this size beside it on X
PAPER, INK = (246, 247, 249), (0, 98, 204)                              # white page, not cream
g = Image.open(os.path.join(ROOT, "docs/brand/glyph.png")).convert("RGBA").getchannel("A"); g = g.crop(g.getbbox())
w = round(HIGH * g.width / g.height); x0, y0 = round((G - w) / 2), (G - HIGH) // 2
tree = np.zeros((G, G), bool); tree[y0:y0 + HIGH, x0:x0 + w] = np.asarray(g.resize((w, HIGH), Image.BOX)) > 127
pic = np.empty((G * CELL, G * CELL, 3), "u1"); pic[:] = PAPER
for j, i in zip(*np.nonzero(~tree)):
    if j % 3 != 2: pic[j * CELL:j * CELL + CELL - 1, i * CELL:i * CELL + CELL - 1] = INK
Image.fromarray(pic).save(os.path.join(ROOT, "landing/brand/x-avatar.png"), optimize=True); print("x-avatar: 400 x 400")
