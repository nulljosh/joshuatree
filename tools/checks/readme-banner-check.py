#!/usr/bin/env python3
"""The README opens on the name, Joshua Tree, then one moving picture of the system in use: landing/hero/readme.gif, cut from
the landing's own film by tools/film/readme-gif.py (30.12.1, Joshua: "make the screenshot in the readme a gif of using the OS").
The credits live in docs/CREDITS.md and the README links them.

Fails if the README's first picture is not that GIF, if it is missing, still, over 5 MB or not 800 wide, if the title is not the
name or comes after it, if the screenshot wall (landing/shots/) or the old banner is back, or if the credits are not linked.
docs/brand/readme-desktop.png (tools/gen/readme-shots.py) opens docs/GUIDE.md: 800 x 600, rounded corners, a time on its clock.
"""
import os, re, sys
from PIL import Image
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
readme = open(os.path.join(ROOT, "README.md")).read()
fails = []
imgs = [a or b for a, b in re.findall(r'<img[^>]+src="([^"]+)"|!\[[^\]]*\]\(([^)]+)\)', readme)]
if not imgs or imgs[0] != "landing/hero/readme.gif": fails.append(f"the README's first picture is {imgs[0] if imgs else None}, not the demo GIF")
if "landing/shots/" in readme: fails.append("the README shows landing screenshots again; the GIF is its one picture")
if "docs/brand/readme-banner.png" in readme: fails.append("the banner is back: it repeated the desktop shot's park painting")
h1 = "Joshua Tree"
m = re.search(r"<h1[^>]*>(.*?)</h1>", readme)
if not m or re.sub(r"<[^>]+>", "", m.group(1)).strip() != h1: fails.append(f"the README's title is not the name ({h1!r})")
elif readme.index(m.group(0)) > readme.index("landing/hero/readme.gif"): fails.append("the headline comes after the picture")
gif = os.path.join(ROOT, "landing/hero/readme.gif")
if not os.path.exists(gif): fails.append("landing/hero/readme.gif is missing; tools/film/readme-gif.py cuts it")
else:
    g = Image.open(gif)
    if g.size[0] != 800 or getattr(g, "n_frames", 1) < 50 or os.path.getsize(gif) > 5 << 20: fails.append(f"landing/hero/readme.gif is {g.size}, {getattr(g, 'n_frames', 1)} frames, {os.path.getsize(gif) >> 10} KB")
if "docs/CREDITS.md" not in readme or not os.path.exists(os.path.join(ROOT, "docs/CREDITS.md")): fails.append("the README does not link docs/CREDITS.md")
shot = os.path.join(ROOT, "docs/brand/readme-desktop.png")
if not os.path.exists(shot): fails.append("docs/brand/readme-desktop.png is missing; tools/gen/readme-shots.py takes it")
else:
    sh = Image.open(shot)
    if sh.size != (800, 600) or sh.mode != "RGBA" or sh.getpixel((0, 0))[3] != 0: fails.append("readme-desktop.png is not 800 x 600 with transparent corners")
    else:
        # 14.2.1: the menu bar clock shows a time. The 13.27.8 shot read "--:--": dashes and a colon ink at most four
        # rows of any column at the clock's right end, while "AM" has strokes eight or more tall.
        px = sh.convert("RGB").load()
        tall = max(sum(1 for y in range(3, 26) if sum(px[x, y]) < 300) for x in range(760, 788))
        if tall < 6: fails.append("the guide shot's menu bar clock reads --:--, not a time; rerun tools/gen/readme-shots.py (it sets the clock with SHOT_UTC)")
if fails:
    print("FAIL:"); [print("  - " + f) for f in fails]; sys.exit(1)
print(f"PASS: the README opens on its name ({h1!r}) and the demo GIF, and links the credits")
