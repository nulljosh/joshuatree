#!/usr/bin/env python3
"""Build the landing film from real OS shots (15.1.1): full screen, quick cuts, no dome.

The old film had no source project and framed everything in a dome over a desert painting; bump.py and recut.py only
patched its pixels. This builds it fresh from the tiles tools/landing-shots.py films:
  1. the bare desktop (landing/shots/desktop-apps.webp) full frame, a slow push in, "A computer, from scratch." over it;
  2. each app clip (landing/clips/app-*.mp4) large on that desktop, SHOT seconds apiece, hard cuts; each clip's part
     is its busiest stretch (most pixels changing), and the window rises and fades in like an opening window;
  3. the desktop again with the tree glyph, "Joshua Tree <VERSION's major>" and the address fading in;
then tools/film/music.m4a under it (cuts on its beat grid, -4 dB, the top end eased, peaks capped) with a 1.5 s fade-out, and landing/film-major.txt stamped for film-major-check.py.

Needs ffmpeg and Pillow.
Usage: tools/film/build.py [--apps terminal depths ...] [--desktop shot.webp] [--out film.mp4]
"""
import argparse, hashlib, os, subprocess, tempfile
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ap = argparse.ArgumentParser()
ap.add_argument("--apps", nargs="+", default=["terminal", "notes", "stocks", "weather", "depths", "snake", "calendar"])
ap.add_argument("--desktop", default=os.path.join(ROOT, "landing/shots/desktop-apps.webp"))
ap.add_argument("--clips", default=os.path.join(ROOT, "landing/clips"))
ap.add_argument("--out", default=os.path.join(ROOT, "landing/joshua-tree-ad.mp4"))
a = ap.parse_args()
W, H, FPS = 1920, 1080, 30
BEAT, BEAT0 = 0.672, 0.010               # music.m4a's beat grid (onset-flux fit over its first 15 s, ~89 bpm)
OUTRO = 3.2
SHOT = 2 * BEAT                          # nominal; each cut is placed on the grid, rounded to a frame
WIN_W, RISE = 1525, 0.2                  # a window at 1.55x (984 -> 1525 px); it rises 24 px and fades in over RISE s
major = open(os.path.join(ROOT, "VERSION")).read().strip().split(".")[0]
tmp = tempfile.mkdtemp()
font = lambda size: ImageFont.truetype(os.path.join(ROOT, "tools/fonts/treesans/TreeSansDisplay-SemiBold.ttf"), size)

def card(lines, glyph=False):
    """A full-frame transparent PNG: centred white lines over a soft navy shadow, optionally the tree glyph above."""
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    ys, y = [], int(H * 0.40)
    if glyph:
        g = Image.open(os.path.join(ROOT, "docs/brand/glyph.png")).convert("RGBA").resize((132, 132), Image.LANCZOS)
        white = Image.new("RGBA", g.size, (255, 255, 255, 255)); white.putalpha(g.getchannel("A"))
        im.alpha_composite(white, ((W - 132) // 2, y - 190))
    for text, size, alpha in lines:
        f = font(size); b = d.textbbox((0, 0), text, font=f)
        ys.append(((W - (b[2] - b[0])) // 2 - b[0], y - (b[3] - b[1]) // 2 - b[1], text, f, alpha)); y += int(size * 1.15)
    sh = Image.new("RGBA", (W, H), (0, 0, 0, 0)); sd = ImageDraw.Draw(sh)
    for x, y, t, f, al in ys: sd.text((x, y + 4), t, font=f, fill=(12, 24, 60, 150))
    im = Image.alpha_composite(sh.filter(ImageFilter.GaussianBlur(14)), im); d = ImageDraw.Draw(im)
    for x, y, t, f, al in ys: d.text((x, y), t, font=f, fill=(255, 255, 255, al))
    p = os.path.join(tmp, "card%d.png" % len(os.listdir(tmp))); im.save(p); return p

def busiest(clip):
    """Start (s) of the busiest SHOT-long stretch (most change between frames) in the clip's later half."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", clip, "-vf", "fps=15,scale=64:30", "-f", "rawvideo", "-pix_fmt", "gray", "-"],
                         capture_output=True, check=True).stdout
    fr = [Image.frombytes("L", (64, 30), raw[i:i + 1920]) for i in range(0, len(raw) - 1919, 1920)]
    diff = [0] + [sum(ImageChops.difference(fr[i], fr[i - 1]).getdata()) for i in range(1, len(fr))]
    n, lo = int(SHOT * 15), int(len(fr) * 0.45)   # the second half: the open redraw is big but empty; content builds later
    if len(fr) <= lo + n: return 0.0
    best = max(range(lo, len(fr) - n), key=lambda s: sum(diff[s:s + n]))
    return best / 15.0

desk = Image.open(a.desktop).convert("RGB").resize((W, H), Image.LANCZOS)
# The still has the pointer resting on the wallpaper (landing-shots moves it there); a pointer that never moves reads
# as a frozen frame, so cover it with the smooth wallpaper just right of it.
px, py = 1920 * 34 // 960, 1080 * 466 // 540
desk.paste(desk.crop((px + 70, py, px + 70 + 44, py + 56)), (px, py))
desk_png = os.path.join(tmp, "desk.png"); desk.save(desk_png)
tag_png = card([("A computer, from scratch.", 104, 255)])
end_png = card([("Joshua Tree %s" % major, 120, 255), ("joshuatree.jaybulb.com", 44, 220)], glyph=True)

clips = [c for c in (os.path.join(a.clips, "app-%s.mp4" % n) for n in a.apps) if os.path.exists(c)]
# Cuts on beats 4, 6, 8, ...: the intro is four beats, each app two; frame-rounded so nothing drifts.
cut = [round((BEAT0 + (4 + 2 * k) * BEAT) * FPS) for k in range(len(clips) + 1)]
INTRO = cut[0] / FPS
DUR = [(cut[k + 1] - cut[k]) / FPS for k in range(len(clips))]
inputs = ["-i", desk_png, "-loop", "1", "-t", str(INTRO), "-i", tag_png]
for c in clips:
    inputs += ["-loop", "1", "-t", "%.4f" % DUR[clips.index(c)], "-i", desk_png, "-ss", "%.3f" % busiest(c), "-t", "%.4f" % DUR[clips.index(c)], "-i", c]
inputs += ["-loop", "1", "-t", str(OUTRO), "-i", desk_png, "-loop", "1", "-t", str(OUTRO), "-i", end_png]
inputs += ["-i", os.path.join(ROOT, "tools/film/music.m4a")]

f, segs = [], []
f.append("[0]scale=%d:%d,zoompan=z='1+0.05*on/%d':x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)':d=%d:s=%dx%d:fps=%d,setsar=1[i0]"
         % (W * 2, H * 2, int(INTRO * FPS), int(INTRO * FPS), W, H, FPS))
f.append("[1]format=rgba,fade=in:st=0.25:d=0.5:alpha=1,fade=out:st=%.2f:d=0.35:alpha=1,fps=%d[it]" % (INTRO - 0.45, FPS))
f.append("[i0][it]overlay=0:0:shortest=1,setsar=1[s0]"); segs.append("[s0]")
i = 2
for k in range(len(clips)):
    f.append("[%d:v]setpts=PTS-STARTPTS,fps=%d,scale=%d:-2:flags=lanczos,format=rgba,fade=in:d=%.2f:alpha=1[w%d]" % (i + 1, FPS, WIN_W, RISE, k))
    f.append("[%d]setpts=PTS-STARTPTS,fps=%d,setsar=1[b%d]" % (i, FPS, k))
    f.append("[b%d][w%d]overlay=x=(W-w)/2:y='(H-h)/2-30+24*max(0,1-t/%.2f)':shortest=1,setsar=1[s%d]" % (k, k, RISE, k + 1))
    segs.append("[s%d]" % (k + 1)); i += 2
f.append("[%d]fps=%d,setsar=1[ob]" % (i, FPS))
f.append("[%d]format=rgba,fade=in:st=0.2:d=0.6:alpha=1,fps=%d[ot]" % (i + 1, FPS))
f.append("[ob][ot]overlay=0:0:shortest=1,fade=out:st=%.2f:d=0.5,setsar=1[se]" % (OUTRO - 0.5)); segs.append("[se]")
total = INTRO + sum(DUR) + OUTRO
f.append("%sconcat=n=%d:v=1:a=0,format=yuv420p[v]" % ("".join(segs), len(segs)))
f.append("[%d:a]atrim=0:%.2f,afade=in:d=0.3,afade=out:st=%.2f:d=1.5,treble=g=-3:f=6000,volume=-4dB,alimiter=limit=0.75:level=false[a]" % (i + 2, total, total - 1.5))
subprocess.run(["ffmpeg", "-v", "error", "-y", *inputs, "-filter_complex", ";".join(f), "-map", "[v]", "-map", "[a]",
                "-c:v", "libx264", "-preset", "slow", "-crf", "22", "-r", str(FPS), "-c:a", "aac", "-b:a", "128k",
                "-movflags", "+faststart", a.out], check=True)
sha = hashlib.sha256(open(a.out, "rb").read()).hexdigest()
if os.path.abspath(a.out) == os.path.join(ROOT, "landing/joshua-tree-ad.mp4"):
    open(os.path.join(ROOT, "landing/film-major.txt"), "w").write("%s %s\n" % (major, sha))
print("film: %.1f s, %d clips, ends on Joshua Tree %s -> %s" % (total, len(clips), major, a.out))
