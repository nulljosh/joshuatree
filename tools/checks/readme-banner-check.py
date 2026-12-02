#!/usr/bin/env python3
"""The README opens on the landing's headline and one real desktop shot (14.2.1: the 13.24.0 banner, issue #1156,
repeated the shot's park painting, so it went).

Fails if README.md's first image is not docs/brand/readme-banner.png, if the banner is missing or not 1600 x 640
with transparent corners, if the README goes back to a wall of screenshots (landing/shots/), or if the banner's
headline drifts from the landing's <h1>. Regenerate with tools/gen/gen_readme_banner.py.
13.25.0: the README also shows one real Pi screenshot, docs/brand/readme-desktop.png (tools/gen/readme-shots.py): it must
be there, 800 x 600 with rounded corners, and come after the banner.
"""
import os, re, sys
from PIL import Image
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
readme = open(os.path.join(ROOT, "README.md")).read()
landing = open(os.path.join(ROOT, "landing/index.html")).read()
fails = []
imgs = [a or b for a, b in re.findall(r'<img[^>]+src="([^"]+)"|!\[[^\]]*\]\(([^)]+)\)', readme)]
if not imgs or imgs[0] != "docs/brand/readme-desktop.png": fails.append(f"the README's first picture is {imgs[0] if imgs else None}, not the desktop shot")
if "landing/shots/" in readme: fails.append("the README shows landing screenshots again; the desktop shot is its one picture")
if "docs/brand/readme-banner.png" in readme: fails.append("the banner is back: it repeated the desktop shot's park painting")
h1 = re.sub(r"<[^>]+>", "", re.search(r"<h1>(.*?)</h1>", landing).group(1)).strip()
m = re.search(r"<h1[^>]*>(.*?)</h1>", readme)
if not m or re.sub(r"<[^>]+>", "", m.group(1)).strip() != h1: fails.append(f"the README's headline is not the landing's <h1> ({h1!r})")
elif readme.index(m.group(0)) > readme.index("docs/brand/readme-desktop.png"): fails.append("the headline comes after the desktop shot")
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
        if tall < 6: fails.append("the README shot's menu bar clock reads --:--, not a time; rerun tools/gen/readme-shots.py (it sets the clock with SHOT_UTC)")
if fails:
    print("FAIL:"); [print("  - " + f) for f in fails]; sys.exit(1)
print(f"PASS: the README opens on the landing's headline ({h1!r}) and one real desktop shot, its clock showing a time")
