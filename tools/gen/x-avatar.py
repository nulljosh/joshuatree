#!/usr/bin/env python3
"""landing/brand/x-avatar.png, @joshuatreeOS's round picture: the painted tree (docs/brand/tree.png) on the cover's white
(x-banner.py), kept inside X's circle.
Usage: python3 tools/gen/x-avatar.py   (Pillow)"""
import os
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SIZE, HIGH = 400, 320
PAPER = (246, 247, 249)                                                  # white page, not cream
tree = Image.open(os.path.join(ROOT, "docs/brand/tree.png")).convert("RGBA"); tree = tree.crop(tree.getchannel("A").getbbox())
w = round(HIGH * tree.width / tree.height); tree = tree.resize((w, HIGH), Image.LANCZOS)
pic = Image.new("RGBA", (SIZE, SIZE), PAPER + (255,)); pic.alpha_composite(tree, ((SIZE - w) // 2, (SIZE - HIGH) // 2))
pic.convert("RGB").save(os.path.join(ROOT, "landing/brand/x-avatar.png"), optimize=True); print("x-avatar: 400 x 400")
