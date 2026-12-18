#!/usr/bin/env python3
"""26.22.0: the print files for Nimbus, its keyboard and its mouse can be printed, and the CAD still refuses a bad fit.

1. Every STL of the three is a closed solid (each edge shared by two triangles that run it opposite ways), lies on the bed
   and fits 256 x 256 x 256 mm, and is in the print sheet at the size the file really has.
2. Every part each info.json lists is there.
3. With uv and its packages in uv's cache (never downloaded), the keyboard and the mouse build again, every fit assert
   holding; and a mouse whose wheel is 3 mm too wide, or a keyboard whose keys travel 4 mm too far, stops instead.
Fails on a torn mesh, a part too big for the bed, a stale print sheet, or an assert that no longer bites.
Usage: tools/checks/nimbus-family-check.py   (from anywhere)
"""
import csv, json, os, shutil, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

HW = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "docs", "hardware"))
BED, fails = 256.0, []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + str(detail)[:400]))
    if not ok: fails.append(name)

def stl(path):
    """(open edges, lowest z, size) of a binary STL; corners within 0.1 micron count as one"""
    d = open(path, "rb").read(); n = struct.unpack("<I", d[80:84])[0]; ids, edges, lo, hi = {}, {}, [9e9] * 3, [-9e9] * 3
    for i in range(n):
        v = struct.unpack_from("<9f", d, 84 + 50 * i + 12); t = []
        for c in (v[0:3], v[3:6], v[6:9]):
            for a in range(3): lo[a] = min(lo[a], c[a]); hi[a] = max(hi[a], c[a])
            t.append(ids.setdefault(tuple(round(x * 1e4) for x in c), len(ids)))
        if len(set(t)) < 3: continue              # a sliver thinner than the weld
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])): k = (a, b) if a < b else (b, a); edges[k] = edges.get(k, 0) + (1 if a < b else -1)
    return sum(1 for e in edges.values() if e), lo[2], [h - l for l, h in zip(lo, hi)]

sheet = {(r["for"].lower(), r["part"]): [float(x) for x in r["size mm"].split(" x ")] for r in csv.DictReader(open(os.path.join(HW, "nimbus", "pack", "print-sheet.csv")))}
for dev, folder in (("nimbus", "nimbus/pack"), ("keyboard", "keyboard"), ("mouse", "mouse")):
    have = sorted(f[:-4] for f in os.listdir(os.path.join(HW, folder)) if f.endswith(".stl")); want = sorted(json.load(open(os.path.join(HW, dev, "info.json")))["parts"])
    check("%s: every part is there (%d)" % (dev, len(want)), have == want, (have, want)); bad = []
    for n in have:
        gaps, low, size = stl(os.path.join(HW, folder, n + ".stl")); s = sheet.get((dev, n))
        if gaps: bad.append("%s has %d open edges" % (n, gaps))
        if abs(low) > 0.1: bad.append("%s starts %.2f mm off the bed" % (n, low))
        if max(size) > BED: bad.append("%s is %s" % (n, size))
        if not s or max(abs(a - b) for a, b in zip(s, size)) > 0.15: bad.append("%s is %s, the print sheet says %s" % (n, [round(x, 1) for x in size], s))
    check("%s: every file is closed, on the bed, within 256 mm and as the print sheet says" % dev, not bad, "; ".join(bad))

UV = ["uv", "run", "--offline", "--python", "3.12"] + [a for p in ("manifold3d", "numpy", "shapely", "fonttools", "brotli") for a in ("--with", p)]
if not shutil.which("uv") or subprocess.run(UV + ["python", "-c", "import manifold3d"], capture_output=True).returncode:
    print("  SKIP: building them again needs uv with manifold3d in its cache")
else:
    tmp = scratch_dir("nimbus-family-"); work = os.path.join(tmp, "docs", "hardware"); os.makedirs(work)
    for f in os.listdir(HW):
        if f.endswith(".py"): shutil.copy(os.path.join(HW, f), work)
    os.makedirs(os.path.join(tmp, "landing")); shutil.copytree(os.path.join(HW, "..", "..", "landing", "fonts"), os.path.join(tmp, "landing", "fonts"))
    def build(script, old="", new=""):
        p = os.path.join(work, script); src = open(os.path.join(HW, script)).read(); assert old in src, "%s no longer has %r" % (script, old)
        open(p, "w").write(src.replace(old, new, 1) if old else src); r = subprocess.run(UV + ["python", p, os.path.join(tmp, "out")], capture_output=True, text=True); return r.returncode, r.stdout + r.stderr
    for s in ("keyboard_cad.py", "mouse_cad.py"): rc, o = build(s); check(s + " builds, every fit holding", rc == 0 and o.strip().endswith("ok"), o[-400:])
    rc, o = build("mouse_cad.py", "squircle(WHEEL_R - e, WHEEL_R - e,", "squircle(WHEEL_R + 1.6 - e, WHEEL_R + 1.6 - e,"); check("a mouse wheel too big for its slot is refused", rc != 0 and "AssertionError" in o, o[-300:])
    rc, o = build("keyboard_cad.py", "CAP_LOW, CAP_TOP, TRAVEL = 3.5, 8.6, 3.0", "CAP_LOW, CAP_TOP, TRAVEL = 3.5, 8.6, 7.0"); check("a key that travels 4 mm too far is refused", rc != 0 and "AssertionError" in o, o[-300:])

if fails: print("FAIL: %d of the Nimbus family checks" % len(fails)); sys.exit(1)
print("PASS: Nimbus, its keyboard and its mouse are closed, printable parts that match the print sheet")
