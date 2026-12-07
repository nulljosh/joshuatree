#!/usr/bin/env python3
"""Paints art/icons/NAME.png glass tiles for the dock tiles that only had a flat SVG (15.11.0: Blackcomb, Photos, Music,
Movies). The 13 glass tiles of 15.1.0 are hand-painted; this borrows their shape and light instead of guessing it: the
silhouette is terminal.png's alpha, and the rim and top light are terminal.png's own brightness map with its glyph
corner masked out, laid over a new two-colour body. The glyph is the flat SVG's light shape, drawn as a white object lit
from the top with one soft contact shadow, as the painted ones are. Then python3 tools/gen/gen_icon_art.py.
Usage: python3 tools/gen/glass_icons.py [NAME ...]"""
import io, os, subprocess, sys
from PIL import Image, ImageChops, ImageFilter, ImageDraw

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ICONS = os.path.join(ROOT, "art", "icons")
N = 296
# name: (top colour, bottom colour), the body's light at the top and its depth at the foot
TILES = {"search": ((0x5A, 0xC8, 0xFA), (0x0A, 0x5F, 0xD6)),    # Blackcomb: sky to deep blue, as Safari
         "photos": ((0xFF, 0xD2, 0x4A), (0xF2, 0x8C, 0x1E)),    # Photos: warm sun yellow to amber
         "music":  ((0xFF, 0x5E, 0x8A), (0xE0, 0x1E, 0x4F)),    # Music: Apple Music's pink-red
         "movies": ((0x3A, 0x3D, 0x44), (0x0E, 0x0F, 0x12))}    # Movies: the TV app's black

def light_map():
    """terminal.png's brightness above its body's own level: the rim and the top light, glyph corner removed."""
    t = Image.open(os.path.join(ICONS, "terminal.png")).convert("RGBA")
    lum = t.convert("L")
    flip = lum.transpose(Image.FLIP_LEFT_RIGHT)                       # the glyph sits top left: take that corner from the right
    m = Image.new("L", (N, N), 0); ImageDraw.Draw(m).rectangle((40, 40, 150, 130), fill=255)
    lum = Image.composite(flip, lum, m)
    body = sorted(lum.crop((100, 150, 200, 250)).getdata())[50 * 100]  # the plain body's median
    return t.getchannel("A"), lum.point(lambda v: max(-60, min(120, v - body)) + 60)

def glyph_mask(name):
    png = subprocess.run(["rsvg-convert", "-w", str(N), "-h", str(N), os.path.join(ICONS, name + ".svg")], capture_output=True, check=True).stdout
    im = Image.open(io.BytesIO(png)).convert("RGB")
    return im.convert("L").point(lambda v: 255 if v > 205 else 0).filter(ImageFilter.GaussianBlur(0.6))   # the flat art's light glyph

def paint(name, alpha, light):
    (r0, g0, b0), (r1, g1, b1) = TILES[name]
    body = Image.new("RGB", (N, N))
    px = body.load()
    for y in range(N):
        t = y / (N - 1)
        c = (int(r0 + (r1 - r0) * t), int(g0 + (g1 - g0) * t), int(b0 + (b1 - b0) * t))
        for x in range(N): px[x, y] = c
    lp = light.load(); bp = body.load()
    for y in range(N):
        for x in range(N):
            d = lp[x, y] - 60
            bp[x, y] = tuple(max(0, min(255, v + d)) for v in bp[x, y])
    g = glyph_mask(name)
    shadow = g.filter(ImageFilter.GaussianBlur(6)).point(lambda v: v * 45 // 255)
    body = Image.composite(Image.new("RGB", (N, N), (0, 0, 0)), body, ImageChops.offset(shadow, 0, 6))
    obj = Image.new("RGB", (N, N)); op = obj.load()
    for y in range(N):
        v = 255 - y * 34 // N                                            # white at the top, a cool grey at the foot
        for x in range(N): op[x, y] = (v, v, min(255, v + 6))
    body = Image.composite(obj, body, g)
    out = body.convert("RGBA"); out.putalpha(alpha)
    out.save(os.path.join(ICONS, name + ".png"))
    print("painted art/icons/%s.png" % name)

if __name__ == "__main__":
    alpha, light = light_map()
    for n in sys.argv[1:] or list(TILES): paint(n, alpha, light)
