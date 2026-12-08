"""The book's one look (16.0.1): every picture is printed in the house blue on white, as ordered dots with a scanline every
four rows. book-shots.py and gen-book.py both save through here. The result is a two-colour PNG; gen-book.py --check
fails on a picture in landing/book that is not."""
from PIL import Image, ImageFilter, ImageOps

INK, PAPER = (11, 61, 122), (255, 255, 255)
BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]


def ink(im, path, line=PAPER, gamma=1.0):
    """line: the scanlines' colour (the printed cover has white type on its sky, so its lines are a softer blue)."""
    g = ImageOps.autocontrast(im.convert("L"), cutoff=(1, 1)).filter(ImageFilter.UnsharpMask(2, 80, 2))
    px, (w, h) = g.point([round(255 * (v / 255) ** gamma) for v in range(256)]).tobytes(), g.size
    cut = [(b + .5) * 16 for b in BAYER]
    out = bytearray(w * h)
    for y in range(h):
        row = cut[y % 4 * 4:y % 4 * 4 + 4]
        out[y * w:(y + 1) * w] = bytes(1 if v > row[x & 3] else 2 * (y % 4 == 3) for x, v in enumerate(px[y * w:(y + 1) * w]))
    if line == PAPER: out = out.replace(b"\2", b"\1")
    p = Image.frombytes("P", (w, h), bytes(out)); p.putpalette([*INK, *PAPER, *line][:9 if line != PAPER else 6])
    p.save(path, optimize=True, bits=2 if line != PAPER else 1)
