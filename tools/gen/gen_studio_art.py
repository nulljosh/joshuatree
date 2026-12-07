#!/usr/bin/env python3
"""Studio wallpaper (15.1.0) from our own Nimbus render: silver body and sweep, the real desktop on its screen, a quiet tree mark.
Usage (PHONE=1 for the iPhone copy, 1290 x 2796; SCREEN=shot.webp puts a desktop shot on the display): NOGRAIN=1 python3 tools/gen/gen_studio_art.py docs/hardware/nimbus-hero.jpg docs/brand/studies/tree-sticker.png art/wallpaper/studio.jpg"""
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
# 15.1.0: the screen shows today's desktop (SCREEN=path, a 1920 x 1080 shot), not the October one baked into the render.
# The display's four corners come from the bezel's inner edge; the shot is mapped onto them with a homography.
inner = nd.binary_erosion(nd.binary_fill_holes(ring) & ~ring, iterations=2)
if __import__("os").environ.get("SCREEN"):
    yy, xx = np.nonzero(inner)
    q = [(xx[np.argmin(xx + yy)], yy[np.argmin(xx + yy)]), (xx[np.argmax(xx - yy)], yy[np.argmax(xx - yy)]),
         (xx[np.argmax(xx + yy)], yy[np.argmax(xx + yy)]), (xx[np.argmin(xx - yy)], yy[np.argmin(xx - yy)])]
    shot = np.asarray(Image.open(__import__("os").environ["SCREEN"]).convert("RGB"), np.float32)
    sh, sw = shot.shape[:2]
    src = [(0, 0), (sw - 1, 0), (sw - 1, sh - 1), (0, sh - 1)]
    A = []
    for (X, Y), (u, v) in zip(q, src):           # image (X, Y) -> shot (u, v)
        A += [[X, Y, 1, 0, 0, 0, -u * X, -u * Y, -u], [0, 0, 0, X, Y, 1, -v * X, -v * Y, -v]]
    Hm = np.linalg.svd(np.float64(A))[2][-1].reshape(3, 3)
    pts = np.stack([xx, yy, np.ones_like(xx)]).astype(np.float64)
    uvw = Hm @ pts; u, v = uvw[0] / uvw[2], uvw[1] / uvw[2]
    soft = nd.gaussian_filter(shot, (1.2, 1.2, 0))          # the shot is ~5x the screen's size: soften before sampling
    col = np.stack([nd.map_coordinates(soft[..., c], [v, u], order=1, mode="nearest") for c in range(3)], -1)
    t = np.clip(((xx - q[0][0]) / max(q[1][0] - q[0][0], 1) * -0.5 + (yy - q[0][1]) / max(q[3][1] - q[0][1], 1) * -0.5 + 0.55), 0, 1)
    col = col * 0.93 + 255 * 0.07 * t[:, None]              # a soft sheen from the top left, as the render's glass
    im[yy, xx] = col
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
if __import__("os").environ.get("PHONE"):                      # iPhone, 1290 x 2796: the computer in the lower middle, the sweep run on
    Wp, Hp, sc = 1290, 2796, 1.4
    big = np.asarray(Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).resize((round(img.shape[1] * sc), round(img.shape[0] * sc)), Image.LANCZOS), np.float32)
    x0 = round(828 * sc - Wp / 2); y0 = round(1600 - 470 * sc)  # the computer's centre near x 828, y 470 in the render
    top, bot = big[:40, x0:x0 + Wp].mean((0, 1)), big[-40:, x0:x0 + Wp].mean((0, 1))
    t = np.linspace(0, 1, Hp, dtype=np.float32)[:, None, None]
    phone = np.broadcast_to(top + (bot - top) * t, (Hp, Wp, 3)).copy()
    band = big[:, x0:x0 + Wp]; hb = band.shape[0]
    f = np.ones(hb, np.float32); e = 160; f[:e] = np.linspace(0, 1, e); f[-e:] = np.linspace(1, 0, e); f = f[:, None, None]
    ys0, ys1 = max(y0, 0), min(y0 + hb, Hp)
    phone[ys0:ys1] = phone[ys0:ys1] * (1 - f[ys0 - y0:ys1 - y0]) + band[ys0 - y0:ys1 - y0] * f[ys0 - y0:ys1 - y0]
    Image.fromarray(np.clip(phone, 0, 255).astype(np.uint8)).save(out, quality=92); print("phone", phone.shape); raise SystemExit
img = img[60:960]                                              # 16:9, the computer centred
if not __import__("os").environ.get("NOGRAIN"): img += np.random.default_rng(5).normal(0, 0.8, img.shape)
o = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
o.resize((1920, 1080), Image.LANCZOS).save(out, quality=94)
o.resize((960, 540), Image.LANCZOS).save(out.replace('.jpg', '-960.png'))
o.crop((640, 600, 860, 800)).resize((660, 600), Image.LANCZOS).save(out.replace('.jpg', '-mark.png'))
print("screen px", int(scr.sum()), "sweep", img[30, 30].round(), "body", img[650, 900].round())
