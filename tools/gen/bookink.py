"""The book's pictures, in their own colours (26.23.0, Joshua: "remove the blue filter"; from 16.0.1 they were house-blue dots).
book-shots.py and gen-book.py both save through here. The result is a 256-colour PNG; gen-book.py --check fails on a
picture in landing/book that is not."""
from PIL import Image

PAPER = (255, 255, 255)


def ink(im, path, line=PAPER, gamma=1.0):   # line and gamma were the old print look's; book-shots.py still passes them
    im.convert("RGB").quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG).save(path, optimize=True)
