#!/usr/bin/env python3
"""25.2.0, toward 26's gate (ten saved pages match their reference shots): the browser engine (drivers/dom.c, css.c,
layout.c, through tools/web/jtlayout.c on the host with the Pi's own fonts) lays out each saved page in tools/web/pages/
at 800 px, and every box and every line of text is compared with where Chrome put it (tools/web/ref/<page>.json, recorded
by tools/web/record-refs.py with the same font bytes). A box matches when its x, y, width and height are each within
2 px; a line of text when its left edge and top are within 2 px and its right edge within 4 px. Then the page is painted
(drivers/paint.c, stb_truetype glyphs) and compared with Chrome's screenshot, both in grey with each 4 x 4 block averaged
(the two rasterizers smooth glyph edges differently below that): a block matches within SHOT_TOL grey levels. A page
passes at GATE of its boxes and lines and SHOT_GATE of its blocks. Prints each page's scores; -v lists what is off.
Discriminating: take margin collapsing out of layout.c and the pages fail.
Usage: tools/checks/browser-ref-check.py [-v] [page ...]
"""
import json, os, shutil, subprocess, sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
GATE = 0.95
TOL, TOL_R = 2.0, 4.0
verbose = "-v" in sys.argv
only = [a for a in sys.argv[1:] if not a.startswith("-")]
if not shutil.which("cc"): print("SKIP: no cc"); sys.exit(0)
sys.path.insert(0, str(root / "tools/checks"))
from scratch import scratch_dir
tmp = Path(scratch_dir("browser-ref"))
exe = tmp / "jtlayout"
r = subprocess.run(["cc", "-O2", "-DTTF_HOST_BUILD", "-I" + str(root / "tools/ttf-host"), "-I" + str(root / "tools/png-host"), "-I" + str(root / "drivers"), "-o", str(exe),
                    str(root / "tools/web/jtlayout.c"), str(root / "drivers/dom.c"), str(root / "drivers/css.c"), str(root / "drivers/layout.c"),
                    str(root / "drivers/paint.c"), str(root / "drivers/webtext.c"), str(root / "drivers/ttf.c"), str(root / "drivers/png.c"), str(root / "drivers/webp.c"), str(root / "drivers/inflate.c"), "-lm"], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: jtlayout did not build"); sys.exit(1)

SHOT_TOL, SHOT_GATE = 24, 0.97
def shot_score(ppm, grey):
    """the share of 4 x 4 blocks whose grey level is within SHOT_TOL of Chrome's"""
    g = grey.read_bytes(); gw, gh = int.from_bytes(g[4:6], "little"), int.from_bytes(g[6:8], "little"); ref = g[8:]
    p = ppm.read_bytes(); parts = p.split(b"\n", 3); w, h = map(int, parts[1].split()); px = parts[3]
    ok = n = 0
    for by in range(min(gh, h // 4)):
        for bx in range(min(gw, w // 4)):
            s = 0
            for y in range(by * 4, by * 4 + 4):
                o = (y * w + bx * 4) * 3
                row = px[o:o + 12]
                for i in range(0, 12, 3): s += (row[i] * 299 + row[i + 1] * 587 + row[i + 2] * 114) // 1000
            n += 1
            if abs(s // 16 - ref[by * gw + bx]) <= SHOT_TOL: ok += 1
    return ok / n if n else 0
def near(a, b, keys, tol=TOL): return all(abs(a[k] - b[k]) <= tol for k in keys)
fails = []
for ref in sorted((root / "tools/web/ref").glob("*.json")):
    name = ref.stem
    if only and name not in only: continue
    page = root / "tools/web/pages" / name / "index.html"
    ppm = tmp / (name + ".ppm")
    out = subprocess.run([str(exe), str(page), "800", "--ppm", str(ppm)], capture_output=True, text=True, timeout=120)
    if out.returncode: print("  FAIL: %s: jtlayout exited %d %s" % (name, out.returncode, out.stderr[-300:])); fails.append(name); continue
    ours, theirs = json.loads(out.stdout), json.loads(ref.read_text())
    tb = {(b["tag"], b["ord"]): b for b in theirs["boxes"]}
    ok = n = 0; off = []
    for b in ours["boxes"]:
        t = tb.get((b["tag"], b["ord"]))
        if not t: continue
        n += 1
        if near(b, t, ("x", "y", "w", "h")): ok += 1
        else: off.append("box %s#%d ours %.1f,%.1f %.1fx%.1f chrome %.1f,%.1f %.1fx%.1f" % (b["tag"], b["ord"], b["x"], b["y"], b["w"], b["h"], t["x"], t["y"], t["w"], t["h"]))
    tl, ol = {}, {}
    for q in theirs["lines"]: tl.setdefault(q["t"], []).append(q)
    for q in ours["lines"]: ol.setdefault(q["t"], []).append(q)
    for t, theirs_l in tl.items():
        mine = ol.get(t, [])
        for i, q in enumerate(theirs_l):
            n += 1
            m = mine[i] if i < len(mine) else None
            if m and near(m, q, ("x", "y")) and abs((m["x"] + m["w"]) - (q["x"] + q["w"])) <= TOL_R: ok += 1
            else: off.append("text %d line %d ours %s chrome %.1f,%.1f w%.1f (%s)" % (t, i, "%.1f,%.1f w%.1f" % (m["x"], m["y"], m["w"]) if m else "none", q["x"], q["y"], q["w"], (mine[0]["text"] if mine else "?")[:20]))
    score = ok / n if n else 0
    shot = shot_score(ppm, ref.with_suffix(".grey")) if ref.with_suffix(".grey").exists() else 0
    good = score >= GATE and shot >= SHOT_GATE
    print("  %s %s: %d of %d boxes and lines match Chrome (%.1f%%), and %.1f%% of its shot" % ("ok:" if good else "FAIL:", name, ok, n, 100 * score, 100 * shot))
    if verbose or not good:
        for o in off[:(40 if verbose else 8)]: print("      " + o)
    if not good: fails.append(name)
if fails: print("FAIL: %d page(s) off Chrome: %s" % (len(fails), " ".join(fails))); sys.exit(1)
print("PASS: every saved page lays out where Chrome puts it, box for box and line for line (%d%% or better), and its render matches Chrome's shot (%d%% of 4 x 4 blocks within %d grey levels)" % (GATE * 100, SHOT_GATE * 100, SHOT_TOL))
