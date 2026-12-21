#!/usr/bin/env python3
"""The README's moving picture, landing/hero/readme.gif: a few seconds each of the landing's own film (landing/hero/demo.mp4,
which tools/film/hero.py takes from the real system), so the two always show the same desktop. Run it again after hero.py cut.
Each cut is named by its cue on the landing (data-cues), so a recut film moves them with it.
Usage: python3 tools/film/readme-gif.py   (needs ffmpeg)"""
import json, os, re, subprocess
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
at = lambda p: os.path.join(ROOT, p)
CUTS = (("open files", .6, 2.4), ("play vancouver vice", .2, 4.4), ("open notes", .8, 4), ("open weather", .8, 2.2), ("open calendar", .8, 4.6), ("play depths", 2, 3), ("open stocks", 1.6, 2.6), ("play chess", 1, 3))   # cue, seconds after it, seconds kept
FPS, WIDTH = 10, 800

cues = {t: s for s, t in json.loads(re.search(r"data-cues='([^']*)'", open(at("landing/index.html"), encoding="utf-8").read())[1])}
parts = "".join("[0:v]trim=%.2f:%.2f,setpts=PTS-STARTPTS[c%d];" % (cues[c] + a, cues[c] + a + n, i) for i, (c, a, n) in enumerate(CUTS))
graph = parts + "".join("[c%d]" % i for i in range(len(CUTS))) + "concat=n=%d,fps=%d,scale=%d:-2:flags=lanczos,split[a][b];[a]palettegen=max_colors=200:stats_mode=full[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle" % (len(CUTS), FPS, WIDTH)
out = at("landing/hero/readme.gif")
subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", at("landing/hero/demo.mp4"), "-filter_complex", graph, "-loop", "0", out], check=True)
print("readme-gif: %.1f s, %.1f MB" % (sum(n for _, _, n in CUTS), os.path.getsize(out) / 1e6))
