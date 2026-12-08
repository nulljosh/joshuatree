#!/usr/bin/env python3
"""Cut a painted icon to the dock's shared tile and write art/icons/NAME.png (16.0.0).

The glass icons come from an image model at 1024 px, each with its own idea of the corner. This trims its rim, scales it to 296 px,
gives it exactly the outline of art/icons/music.png, and fills any sliver its own corner left empty with the nearest
painted colour, so every tile in the dock and the Launchpad has one silhouette. Then run tools/gen/gen_icon_art.py.

Usage: python3 tools/gen/mask_icons.py DIR NAME...   (reads DIR/NAME.png)"""
import os, sys
from PIL import Image, ImageChops, ImageFilter

ICONS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "art", "icons")
SIZE = 296
RIM = 12   # source pixels of rim, of 1024


def cut(src, shape):
    im = Image.open(src).convert("RGBA")
    # the model's own bright rim goes first: it never follows this tile's corner, so cutting through it leaves crumbs
    body = im.getchannel("A").point(lambda v: 255 * (v > 127))
    for _ in range(RIM // 4): body = body.filter(ImageFilter.MinFilter(9))
    edge = Image.new("L", im.size, 0); edge.paste(255, (RIM, RIM, im.width - RIM, im.height - RIM))
    body = ImageChops.darker(body, edge); box = body.getbbox()
    im = im.crop(box).resize((SIZE, SIZE), Image.LANCZOS)
    solid = body.crop(box).resize((SIZE, SIZE), Image.LANCZOS).point(lambda v: 255 * (v > 250))
    gap = ImageChops.subtract(shape.point(lambda v: 255 * (v > 0)), solid)
    rgb = im.convert("RGB")
    for _ in range(24):   # grow the painted colours outwards, one pixel a pass
        if not gap.getbbox(): break
        weight = solid.filter(ImageFilter.BoxBlur(1))
        black = Image.composite(rgb, Image.new("RGB", rgb.size), solid).filter(ImageFilter.BoxBlur(1))
        w, b, px = weight.load(), black.load(), rgb.load()
        ring = ImageChops.subtract(weight.point(lambda v: 255 * (v > 20)), solid); r = ring.load()
        x0, y0, x1, y1 = ring.getbbox() or (0, 0, 0, 0)
        for y in range(y0, y1):
            for x in range(x0, x1):
                if r[x, y]: px[x, y] = tuple(min(255, c * 255 // w[x, y]) for c in b[x, y])
        solid = ImageChops.lighter(solid, ring); gap = ImageChops.subtract(gap, ring)
    left = sum(gap.histogram()[128:])
    if left: sys.exit(f"{src}: {left} pixels of the tile were never painted, its shape is too far off")
    rgb.putalpha(shape)
    return rgb


if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    shape = Image.open(os.path.join(ICONS, "music.png")).convert("RGBA").getchannel("A")
    for name in sys.argv[2:]:
        cut(os.path.join(sys.argv[1], name + ".png"), shape).save(os.path.join(ICONS, name + ".png"), optimize=True)
        print("cut", name)
