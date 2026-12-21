#!/usr/bin/env python3
"""Samantha's face as the JPEG the ARM64 kernel decodes at run time: arch/arm64/face_art.h.

30.1.0: the 736 px portrait (landing/face/hd.jpg), large enough to fill the chat view's window. 30.18.0: retouched here (she is
our own drawn character, nobody's photograph), and no second picture of a mouth: arch/arm64/face_warp.h moves the lips, the
jaw and the lids of this one. The retouch: the old JPEG's grain and colour noise are gone, her face is a little brighter and less
yellow with her wall left tan, her eyes are clearer and the shine on her glasses fainter, so they can be seen, and two marks on
her forehead are healed. The kernel's own jpeg_decode reads it. Run from the repo root:
  python3 tools/gen/gen_face_art.py          FACE_LOOK=out.png also writes before and after side by side
Uses Pillow and numpy.
"""
import io, os
import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
N = 736   # the portrait's side
yy, xx = np.mgrid[0:N, 0:N].astype(float)
L = np.array([.299, .587, .114])


def blur(a, r):   # a Gaussian, along one way and then the other
    n = int(r * 3 + 1); k = np.exp(-np.arange(-n, n + 1) ** 2 / (2 * r * r)); k /= k.sum()
    for ax in (0, 1):
        p = np.pad(a, [(n, n) if i == ax else (0, 0) for i in range(a.ndim)], "edge")
        a = sum(w * np.take(p, range(i, i + a.shape[ax]), axis=ax) for i, w in enumerate(k))
    return a
def spot(x, y, rx, ry=None, soft=.5): return np.clip((1 - np.hypot((xx - x) / rx, (yy - y) / (ry or rx))) / soft, 0, 1)[..., None]


def calm(a, r, eps):   # a guided filter: what is flatter than eps is smoothed, an edge is left as it is
    box = lambda v: sum(np.roll(np.pad(v, r, "edge"), i, 0) for i in range(-r, r + 1))[r:-r, r:-r] / (2 * r + 1)
    both = lambda v: box(box(v).T).T
    m = both(a); k = (both(a * a) - m * m).clip(0); k = k / (k + eps)
    return both(k) * a + both(m - k * m)


def retouch(im):
    lum = im @ L; col = blur(im - lum[..., None], 1.6)                     # the old JPEG's noise is mostly in the colour
    im = calm(lum, 2, 28)[..., None] + col                                 # and its grain in the light, where nothing is drawn
    for x, y in ((308, 155), (424, 194)):                                  # the two marks, filled from the skin around them
        hole = 1 - spot(x, y, 8, soft=.2); ring = blur(im * hole, 7) / np.maximum(blur(hole, 7), .05); m = spot(x, y, 10); im = im * (1 - m) + ring * m
    skin = blur(im, 14)
    for x, y, rx, ry, keep in ((505, 318, 38, 34, .4), (355, 304, 10, 9, .4), (346, 322, 8, 8, .5)):   # the shine on the lenses, down towards the skin behind it
        m = spot(x, y, rx, ry) * (1 - keep); im = im * (1 - m) + np.minimum(im, skin * .98) * m
    face = np.clip(1.15 - np.hypot((xx - 380) / 185, (yy - 310) / 255) ** 4, 0, 1)
    for x, y, rx, ry in ((312, 268, 48, 24), (466, 274, 50, 24), (383, 432, 72, 34)): face = face * (1 - spot(x, y, rx, ry, .4)[..., 0])   # not her eyes or her lips
    lum = im @ L; soft = calm(calm(lum, 6, 160), 6, 160); im = im + ((soft - lum) * face * .22)[..., None]   # softer skin, its freckles still there
    glow = np.clip(1.1 - np.hypot((xx - 385) / 240, (yy - 320) / 300) ** 3, 0, 1)[..., None]
    im = im * (1 + .07 * glow) + np.array([1, 1, 8]) * glow                 # her face a little brighter, and less yellow
    for x, y in ((313, 271), (466, 278)):                                  # her eyes
        m = spot(x, y, 34, 13, .6); im = im + m * (np.clip((im - 80) * 1.25 + 92, 0, 255) - im) * .8
    m = spot(383, 435, 68, 28, .3); lum = (im @ L)[..., None]; im = im + m * ((im - lum) * .04 + np.array([1, -1, 1]))   # her lips, a touch warmer
    im = im + (im - blur(im, 1.2)) * .3 * (1 - .8 * face[..., None])       # hair, eyes and glasses sharper: the desktop draws her a fifth larger than this
    inner = np.clip((np.minimum(xx, N - 1 - xx) - 30) / 90, 0, 1)[..., None]   # not at her sides: the desktop carries that wall on past the portrait, and it stays the tan it was
    t = np.clip(im / 255, 0, 1); return (t + .07 * (t - .5) * 4 * t * (1 - t) * inner) * 255


def main():
    old = np.asarray(Image.open(os.path.join(ROOT, "landing/face/hd.jpg")).convert("RGB").resize((N, N), Image.LANCZOS)).astype(float)
    new = np.clip(retouch(old), 0, 255).astype(np.uint8)
    buf = io.BytesIO(); Image.fromarray(new).save(buf, "JPEG", quality=88, subsampling=0, optimize=False); jpg = buf.getvalue()
    out = ["/* Samantha's face, %d x %d, a JPEG written by tools/gen/gen_face_art.py from landing/face/hd.jpg; face_warp.h moves it. Do not edit. */" % (N, N),
           "#ifndef FACE_ART_H", "#define FACE_ART_H", "#define FACE_PX %d" % N, "#define FACE_IDLE_LEN %d" % len(jpg), "static const unsigned char face_idle_jpg[FACE_IDLE_LEN] = {"]
    for i in range(0, len(jpg), 16): out.append("    " + ", ".join("0x%02x" % b for b in jpg[i:i + 16]) + ",")
    out += ["};", "#endif"]
    open(os.path.join(ROOT, "arch/arm64/face_art.h"), "w").write("\n".join(out) + "\n")
    print("face_art.h: %d bytes of JPEG" % len(jpg))
    if os.environ.get("FACE_LOOK"): Image.fromarray(np.concatenate([old.astype(np.uint8), np.asarray(Image.open(io.BytesIO(jpg)))], 1)).save(os.environ["FACE_LOOK"])


if __name__ == "__main__":
    main()
