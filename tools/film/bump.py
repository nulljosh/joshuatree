#!/usr/bin/env python3
"""Bump the landing film to the current major version (14.0.1; 14.1.1: one ending).

landing/joshua-tree-ad.mp4 ends on "Joshua Tree 13" over the dusk sky (about 11.5 s to 13.75 s, fading in and out). The
film has no source project, so this patches the pixels: on every frame where the title shows, the old number is covered
with the same sky rows from just right of it (the gradient runs top to bottom, so a sideways copy matches), and the new
major is drawn in Tree Sans Regular 39 px, the face and size that match the film's title, at the same fade.

  tools/film/bump.py                 VERSION's major into landing/joshua-tree-ad.mp4, in place
  tools/film/bump.py --major 13 --out /tmp/same.mp4 --check
                                     redraw the number already there and compare: the proof the patch matches the film
Needs ffmpeg and Pillow. The stats card (commits, releases) is not touched: its white curves run through the numbers.
"""
import argparse, os, subprocess, sys
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ap = argparse.ArgumentParser()
ap.add_argument("--film", default=os.path.join(ROOT, "landing/joshua-tree-ad.mp4"))
ap.add_argument("--out")
ap.add_argument("--major")
ap.add_argument("--check", action="store_true", help="print how far each patched title frame is from the original")
a = ap.parse_args()
major = a.major or open(os.path.join(ROOT, "VERSION")).read().strip().split(".")[0]
out = a.out or a.film
W, H, FPS = 1920, 1080, 30
BAND = (800, 506, 1140, 552)   # the title's row: "Joshua Tree NN" sits at x 820..1098, digits 514..544 tall
FONT = ImageFont.truetype(os.path.join(ROOT, "landing/fonts/TreeSans-Regular.woff2"), 39)
PREFIX = "Joshua Tree "

def frames(path):
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE)
    while True:
        b = p.stdout.read(W * H * 3)
        if len(b) < W * H * 3: break
        yield Image.frombytes("RGB", (W, H), b)
    p.wait()

def lum(c): return (c[0] * 299 + c[1] * 587 + c[2] * 114) // 1000

def title_alpha(im):
    """How far the title has faded in, 0..1: its brightest pixel against the sky around it."""
    reg = im.crop(BAND); px = list(reg.getdata())
    sky = sorted(lum(c) for c in px)[len(px) // 2]
    top = max(px, key=lum)
    return max(0.0, min(1.0, (lum(top) - sky) / max(1, 250 - sky))), top

def is_title(im):
    """The title card, not the end card ("Joshua Tree" with no number) and not a white window: dark sky in the band, the
    J lit at x 818..838, the number's column lit at x 1068..1100 and the space before it (x 1045..1056) dark."""
    px = im.load()
    sky = sorted(lum(px[x, y]) for x in range(BAND[0], BAND[2], 7) for y in range(BAND[1], BAND[3], 5))
    if sky[len(sky) // 2] > 140: return False
    lit = lambda xa, xb: max(lum(px[x, y]) for x in range(xa, xb) for y in range(514, 545)) - sky[len(sky) // 2] > 25
    return lit(818, 838) and lit(1068, 1100) and not lit(1047, 1054)   # the space before the number; the end card's "Tree" fills it

def patch(im, alpha, ink, left):
    x0 = left + int(FONT.getlength(PREFIX))   # where the number starts
    x1 = BAND[2]
    w = x1 - x0
    sky = im.crop((x1 + 6, BAND[1], x1 + 6 + w, BAND[3]))   # the same rows just right of the title
    im.paste(sky, (x0 - 2, BAND[1]))
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    top = FONT.getbbox(major)[1]
    d.text((x0, 514 - top), major, font=FONT, fill=ink + (int(255 * alpha),))
    return Image.alpha_composite(im.convert("RGBA"), layer).convert("RGB")

def is_end(im):
    """The end card: the mark at x 823..856 and "Tree" across the space the title card keeps dark (x 1047..1054)."""
    px = im.load()
    sky = sorted(lum(px[x, y]) for x in range(BAND[0], BAND[2], 7) for y in range(BAND[1], BAND[3], 5))
    if sky[len(sky) // 2] > 140: return False
    lit = lambda xa, xb: max(lum(px[x, y]) for x in range(xa, xb) for y in range(514, 545)) - sky[len(sky) // 2] > 25
    return lit(823, 856) and lit(1047, 1054)

def end_patch(im, alpha, ink, right):
    """ " NN" after the end card's "Joshua Tree", at the same fade (14.1.1: one ending, the version on it). """
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    top = FONT.getbbox(major)[1]
    d.text((right + int(FONT.getlength(" ")), 514 - top), major, font=FONT, fill=ink + (int(255 * alpha),))
    return Image.alpha_composite(im.convert("RGBA"), layer).convert("RGB")

# pass 1: the frames the title is on, its left edge and ink at full strength
peak, left, ink, on = 0.0, None, (244, 243, 236), []
for n, im in enumerate(frames(a.film)):
    if not is_title(im): continue
    al, top = title_alpha(im)
    on.append(n)
    if al > peak:
        peak, ink = al, top
        reg = im.crop(BAND).load()
        xs = [x for x in range(BAND[2] - BAND[0]) for y in range(514 - BAND[1], 545 - BAND[1]) if lum(reg[x, y]) > lum(top) - 60]
        left = BAND[0] + min(xs) if xs else 820
if not on: sys.exit("bump: no title card found in " + a.film)
print("bump: title on frames %d..%d, left edge x=%d, drawing %r" % (on[0], on[-1], left, PREFIX + major))
# 14.1.1: the film ended on two titles ("Joshua Tree 13", then the end card "Joshua Tree" with the mark). By default the
# title card is cut and the version goes on the end card; --check keeps the old redraw in place as its proof.
end, right, end_ink, end_peak = [], 0, ink, 0.0
if not a.check:
    for n, im in enumerate(frames(a.film)):
        if n in on or not is_end(im): continue
        end.append(n)
        al, top = title_alpha(im)
        if al > end_peak:
            end_peak, end_ink = al, top
            reg = im.crop(BAND).load()
            xs = [x for x in range(BAND[2] - BAND[0]) for y in range(514 - BAND[1], 545 - BAND[1]) if lum(reg[x, y]) > lum(top) - 60]
            right = BAND[0] + max(xs) + 1 if xs else 1100
    if not end: sys.exit("bump: no end card found")
    print("bump: dropping the title card, %r after the end card's text at x=%d on frames %d..%d" % (major, right, end[0], end[-1]))

tmp = out + ".tmp.mp4"
enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-",
                        "-c:v", "libx264", "-crf", "18", "-preset", "slow", "-pix_fmt", "yuv420p", "-movflags", "+faststart", tmp], stdin=subprocess.PIPE)
worst = 0
for n, im in enumerate(frames(a.film)):
    if not a.check and on[0] - 1 <= n < end[0]: continue   # one ending: the whole title stretch goes, its faint fade frames too
    if n in end:
        al, _ = title_alpha(im)
        im = end_patch(im, al, end_ink[:3], right)
    if n in on:
        al, _ = title_alpha(im)
        new = patch(im, al, ink[:3], left)
        if a.check:
            o, p = list(im.crop(BAND).getdata()), list(new.crop(BAND).getdata())
            worst = max(worst, sum(abs(lum(x) - lum(y)) for x, y in zip(o, p)) / len(o))
        im = new
    enc.stdin.write(im.tobytes())
enc.stdin.close(); enc.wait()
if enc.returncode: sys.exit("bump: ffmpeg failed")
os.replace(tmp, out)
if a.check: print("bump: worst mean luminance change in the title band: %.2f (redrawing the same number should stay small)" % worst)
print("bump: wrote " + out)
open(out + ".major", "w").write(major + "\n")   # 15.0.3: recut.py stamps the number actually drawn, not VERSION's
