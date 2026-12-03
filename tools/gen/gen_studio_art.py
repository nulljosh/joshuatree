#!/usr/bin/env python3
"""Studio wallpaper (15.1.0) from our own Nimbus render: silver body and sweep, the real desktop on its screen, a quiet tree mark.
Usage: NOGRAIN=1 python3 tools/gen/gen_studio_art.py docs/hardware/nimbus-hero.jpg docs/brand/studies/tree-sticker.png art/wallpaper/studio.jpg"""
import sys, numpy as np
from PIL import Image
from scipy import ndimage as nd
hero, tree, out = sys.argv[1:4]
im = np.asarray(Image.open(hero).convert("RGB"), np.float32)
L = im @ np.float32([0.299, 0.587, 0.114])
# the screen: the dark bezel ring and all it encloses
dark = L < 70
lab, n = nd.label(dark); sizes = nd.sum(dark, lab, range(1, n + 1))
ring = lab == (1 + int(np.argmax(sizes)))
scr = nd.binary_fill_holes(ring)
scr = nd.gaussian_filter(scr.astype(np.float32), 0.7)[..., None]
# silver: luma, a hair cool, the sweep a little darker than the body so the computer stands off it
Ls = (L - 128) * 1.04 + 128
sil = np.clip(np.stack([Ls * 0.975, Ls * 0.985, Ls * 1.0], -1), 0, 255)
img = sil * (1 - scr) + im * scr
# the tree, printed on the front below the screen: crowns a soft sage-grey, trunk a deeper grey, close to the body
t = np.asarray(Image.open(tree).convert("RGBA"), np.float32)
ys, xs = np.nonzero(t[..., 3] > 8); t = t[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
tl = t[..., :3] @ np.float32([0.299, 0.587, 0.114]); sat = t[..., :3].max(-1) - t[..., :3].min(-1)
crown = (sat > 60).astype(np.float32)                          # the lime
ink = ((tl < 90) & (sat < 60)).astype(np.float32)              # outline and trunk
cov = np.clip(crown + ink, 0, 1) * (t[..., 3] / 255)
tone = crown[..., None] * np.float32([168, 176, 162]) + ink[..., None] * np.float32([128, 128, 130])
src = np.dstack([tone, cov * 255])
Ht, k, cx, cy, slope, fx = 46.0, 4, 742.0, 768.0, -0.25, 0.9
sc = Ht / src.shape[0]; pw, ph = 80, 90
gx, gy = np.meshgrid((np.arange(pw * k) + 0.5) / k, (np.arange(ph * k) + 0.5) / k)
X = gx + cx - pw / 2; Y = gy + cy - ph / 2
u = (X - cx) / fx; v = (Y - cy) - slope * (X - cx)
su = u / sc + src.shape[1] / 2; sv = v / sc + src.shape[0] / 2
pat = np.stack([nd.map_coordinates(src[..., c], [sv, su], order=1, cval=0) for c in range(4)], -1).reshape(ph, k, pw, k, 4).mean((1, 3))
a = pat[..., 3:4] / 255; rgb = pat[..., :3] / np.maximum(a, 1e-3)
ox, oy = int(cx - pw / 2), int(cy - ph / 2)
reg = img[oy:oy + ph, ox:ox + pw]
shade = (reg @ np.float32([0.299, 0.587, 0.114]))[..., None] / 215.0
img[oy:oy + ph, ox:ox + pw] = reg * (1 - a) + np.clip(rgb * shade, 0, 255) * a
img = img[60:960]                                              # 16:9, the computer centred
if not __import__("os").environ.get("NOGRAIN"): img += np.random.default_rng(5).normal(0, 0.8, img.shape)
o = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
o.resize((1920, 1080), Image.LANCZOS).save(out, quality=94)
o.resize((960, 540), Image.LANCZOS).save(out.replace('.jpg', '-960.png'))
o.crop((640, 600, 860, 800)).resize((660, 600), Image.LANCZOS).save(out.replace('.jpg', '-mark.png'))
print("screen px", int(scr.sum()), "sweep", img[30, 30].round(), "body", img[650, 900].round())
