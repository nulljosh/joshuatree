# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# The print pack for Nimbus, its keyboard and its mouse, all drawn from the CAD: every STL checked closed and within the bed, the 1:1
# blueprint (A3, plus A4 and Letter tiles), the bills of materials, the print sheet, the assembly drawings and the print-shop page.
#   1. NIMBUS_PACK=docs/hardware/nimbus/pack uv run ... docs/hardware/nimbus_cad.py docs/hardware, then keyboard_cad.py and mouse_cad.py (see their headers)
#   2. the same three with NIMBUS_MESH=dir, for the assembled meshes the drawings are made from
#   3. uv run --python 3.12 --with numpy --with shapely --with trimesh --with networkx --with scipy --with pymupdf==1.24.14 --with pillow python docs/hardware/nimbus_pack.py docs/hardware MESHDIR
# Sizes come from the CAD. Time, filament and cost are estimates and say so. Also writes the two blueprint pictures on the landing page.
import csv, glob, json, math, os, shutil, sys
import numpy as np
import pymupdf, shapely, trimesh
from shapely import affinity
from shapely.ops import unary_union

OUT, MESH = sys.argv[1], sys.argv[2]
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, "..", "..")
PACK = os.path.join(OUT, "nimbus", "pack"); SHEETS = os.path.join(PACK, "sheets"); ASM = os.path.join(PACK, "assembly")
NB, KB, MS = (json.load(open(os.path.join(OUT, d, "info.json"))) for d in ("nimbus", "keyboard", "mouse"))
for d in (SHEETS, ASM): shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
INK, SOFT, BLUE, PAPER, SHELL = "#1C1C1E", "#66707C", "#0062CC", "#FFFFFF", "#E9EBEE"
BED = NB["bed"]

# ---- 1. every print file: closed, the right way out, within the bed ----
FILES = [(dev, f) for dev, pat in (("Nimbus", os.path.join(PACK, "*.stl")), ("Keyboard", os.path.join(OUT, "keyboard", "*.stl")), ("Mouse", os.path.join(OUT, "mouse", "*.stl"))) for f in sorted(glob.glob(pat))]
check = {}
for dev, f in FILES:
    m = trimesh.load(f); m.merge_vertices(); name = dev.lower() + "/" + os.path.basename(f)
    if not m.is_watertight:       # OCC leaves a piece out of a long flat rim now and then: put it back, and only a hole that is flat
        lone = m.edges[trimesh.grouping.group_rows(m.edges_sorted, require_count=1)]; back = {int(b): int(a) for a, b in lone}; extra = []; assert len(lone) <= 12, "%s has %d open edges" % (name, len(lone))
        while back:               # walk each hole's rim the other way round, then cut ears off it until it is filled
            a0, b0 = back.popitem(); rim = [a0, b0]
            while rim[-1] in back: rim.append(back.pop(rim[-1]))
            rim = rim[:-1] if rim[-1] == rim[0] else rim
            P = m.vertices[rim]; flat = int(np.argmin(np.ptp(P, axis=0))); assert np.ptp(P, axis=0)[flat] < 1e-3, name + " has a hole that is not flat"
            xy = dict(zip(rim, np.delete(P, flat, axis=1))); cross = lambda a, b: float(a[0] * b[1] - a[1] * b[0]); turn = lambda i, j, k: cross(xy[j] - xy[i], xy[k] - xy[i])
            way = np.sign(sum(cross(xy[rim[i - 1]], xy[rim[i]]) for i in range(len(rim))))
            while len(rim) > 2:
                for i in range(len(rim)):
                    t = (rim[i - 1], rim[i], rim[(i + 1) % len(rim)])
                    if turn(*t) * way > 0 and not any(all(turn(*e, v) * way > 0 for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))) for v in rim if v not in t): break
                extra.append(t); rim.pop(i)
        print("   filled %.1f mm2 of flat rim in %s" % (trimesh.triangles.area(m.vertices[np.array(extra)]).sum(), name))
        m = trimesh.Trimesh(m.vertices, np.vstack([m.faces, extra]), process=False); m.export(f)
    closed = bool(m.is_watertight and m.is_winding_consistent)
    check[name] = {"closed": closed, "volume_cm3": round(abs(m.volume) / 1000, 2), "size_mm": [round(float(v), 1) for v in m.extents], "mb": round(os.path.getsize(f) / 1e6, 2)}
    print("%-30s closed=%s %s %.1f cm3 %.1f MB" % (name, closed, check[name]["size_mm"], check[name]["volume_cm3"], check[name]["mb"]))
    assert closed, name + " has a hole in its surface"
    assert max(check[name]["size_mm"]) <= BED and check[name]["mb"] < 5.0, name + " is too big"
json.dump(check, open(os.path.join(PACK, "stl-check.json"), "w"), indent=1)

# ---- 2. the drawings: each part's outline in each view, laid far to near like cut paper ----
tris = {}
def T3(n):
    if n not in tris: m = trimesh.load(os.path.join(MESH, n + ".stl")); tris[n] = np.asarray(m.triangles)
    return tris[n]
PROJ = {"front": lambda t: t[..., [0, 2]], "rear": lambda t: t[..., [0, 2]] * (-1, 1), "side": lambda t: t[..., [1, 2]], "top": lambda t: t[..., [0, 1]], "under": lambda t: t[..., [0, 1]] * (1, -1)}
DEPTH = {"front": (1, -1), "rear": (1, 1), "side": (0, 1), "top": (2, 1), "under": (2, -1)}       # axis and sign that point at the reader
made = {}
def out(n, view):
    if (n, view) not in made:
        p = PROJ[view](T3(n)); d = p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]; area = np.abs(d[0][:, 0] * d[1][:, 1] - d[0][:, 1] * d[1][:, 0])
        g = shapely.union_all(shapely.polygons(p[area > 1e-5]), grid_size=0.001)
        made[n, view] = g.buffer(0.04).buffer(-0.04).simplify(0.03)
    return made[n, view]
def cut(n, x0):                   # where the plane x = x0 crosses a part, as (y, z) segments
    t = T3(n); d = t[:, :, 0] - x0; segs = []
    for tri, e in zip(t[(d.min(1) < 0) & (d.max(1) > 0)], d[(d.min(1) < 0) & (d.max(1) > 0)]):
        q = [tri[i] + (tri[j] - tri[i]) * (e[i] / (e[i] - e[j])) for i, j in ((0, 1), (1, 2), (2, 0)) if e[i] * e[j] < 0]
        if len(q) == 2: segs.append([(p[1], p[2]) for p in q])
    return segs
W, H = 420.0, 297.0
def text(x, y, s, size=3.2, anchor="start", fill=INK, weight=400, turn=None):
    return '<text x="%.2f" y="%.2f" font-size="%.2f" text-anchor="%s" fill="%s" font-weight="%d" font-family="Helvetica"%s>%s</text>' % (x, y, size, anchor, fill, weight, ' transform="rotate(%g %.2f %.2f)"' % (turn, x, y) if turn else "", s)
def line(x1, y1, x2, y2, c=INK, w=0.25): return '<path d="M%.2f %.2fL%.2f %.2f" stroke="%s" stroke-width="%g" fill="none"/>' % (x1, y1, x2, y2, c, w)
def path(g, at, fill, stroke=INK, w=0.35, k=1.0):
    d = ""
    for p in (g.geoms if hasattr(g, "geoms") else [g]):
        for r in [p.exterior, *p.interiors]: d += "M" + "L".join("%.2f %.2f" % (at[0] + x * k, at[1] - y * k) for x, y in r.coords[:-1]) + "Z"
    return '<path d="%s" fill="%s" stroke="%s" stroke-width="%g" stroke-linejoin="round" fill-rule="evenodd"/>' % (d, fill, stroke, w)
def hdim(x1, x2, y, s, off=8):
    y2 = y + off; return line(x1, y, x1, y2 + 1.5, SOFT, 0.15) + line(x2, y, x2, y2 + 1.5, SOFT, 0.15) + line(x1, y2, x2, y2) + "".join(line(x - 1, y2 + 1, x + 1, y2 - 1) for x in (x1, x2)) + text((x1 + x2) / 2, y2 - 1.4, s, 3.2, "middle")
def vdim(x, y1, y2, s, off=8):
    x2 = x + off; return line(x, y1, x2 + 1.5, y1, SOFT, 0.15) + line(x, y2, x2 + 1.5, y2, SOFT, 0.15) + line(x2, y1, x2, y2) + "".join(line(x2 - 1, y + 1, x2 + 1, y - 1) for y in (y1, y2)) + text(x2 - 1.4, (y1 + y2) / 2, s, 3.2, "middle", turn=-90)
def svg(w, h, body, unit="mm"): return '<svg xmlns="http://www.w3.org/2000/svg" width="%g%s" height="%g%s" viewBox="0 0 %g %g"><rect width="%g" height="%g" fill="%s"/>%s</svg>' % (w, unit, h, unit, w, h, w, h, PAPER, body)
def note(i, s): return text(14, 262 + 5 * i, s, 3.1)
pages = []
def sheet(dev, title, body, scale="Scale 1:1. Print at 100 percent, do not fit to page."):
    n = len(pages) + 1
    ruler = line(14, 283, 114, 283, INK, 0.4) + "".join(line(14 + 10 * i, 281, 14 + 10 * i, 285) for i in range(11)) + text(14, 279.5, "0", 2.6) + text(114, 279.5, "100 mm", 2.6, "end")
    pages.append(svg(W, H, '<rect x="8" y="8" width="%g" height="%g" fill="none" stroke="%s" stroke-width="0.4"/>' % (W - 16, H - 16, INK) + text(14, 19, dev, 7, weight=600) + text(14, 25, title, 3.6, fill=SOFT) + ruler
        + text(W - 14, 280, "Millimetres. Tolerance +/- 0.3 mm. " + scale, 2.6, "end", SOFT) + text(W - 14, 284.5, "Sheet %d of 7. Joshua Tree hardware, CC BY-NC-SA 4.0. Drawn from the CAD." % n, 2.6, "end", SOFT) + body))
def view(layers, v, cx, cy, k=1.0):
    """layers: (part, fill[, line]) far to near. Centred on cx, cy. Gives the drawing, a mapper from CAD to sheet, and the box."""
    gs = [(out(n, v) if isinstance(n, str) else n, f, *r) for n, f, *r in layers]; b = shapely.total_bounds([g[0] for g in gs]); at = (cx - (b[0] + b[2]) / 2 * k, cy + (b[1] + b[3]) / 2 * k)
    return "".join(path(g, at, f, *r, k=k) for g, f, *r in gs), lambda x, y: (at[0] + x * k, at[1] - y * k), (at[0] + b[0] * k, at[1] - b[3] * k, at[0] + b[2] * k, at[1] - b[1] * k)
def trimmed(n, v, along, probe):
    """A part's outline cut off at its seam, so the posts it hides inside the other half are not drawn. The seam runs square to `along`; its place is read where `probe` (a box) meets the outline."""
    g = out(n, v); a = np.array(along, float); a /= np.linalg.norm(a); t = np.array([-a[1], a[0]]); far = (shapely.get_coordinates(g.intersection(shapely.box(*probe))) @ a).max() + 0.01; big = 2000
    return g.intersection(shapely.Polygon([a * far + t * big, a * far - t * big, a * (far - big) - t * big, a * (far - big) + t * big]))
def sized(b, w, h, off=8): return hdim(b[0], b[2], b[3] + 1, "%.1f" % w, off) + vdim(b[2] + 1, b[1], b[3], "%.1f" % h, off)
def section(parts, x0, cx, cy):
    segs = [(n, c, s) for n, c in parts for s in cut(n, x0)]; p = np.array([s for _, _, s in segs]).reshape(-1, 2); lo, hi = p.min(0), p.max(0); m = (lo + hi) / 2
    return "".join('<path d="%s" stroke="%s" stroke-width="0.3" fill="none"/>' % ("".join("M%.2f %.2fL%.2f %.2f" % (cx + a[0] - m[0], cy - a[1] + m[1], cx + b[0] - m[0], cy - b[1] + m[1]) for nn, _, (a, b) in segs if nn == n), c) for n, c in parts)
OW, OD, OH = NB["overall"]
# 1 front
d, at, b = view([("back_cover", SHELL), ("front_shell", SHELL), ("glass", INK)], "front", W / 2, 138)
gx, _, gz = NB["glass_center"]; x, y = at(gx, gz); aw, ah = NB["active"]
d += '<rect x="%.2f" y="%.2f" width="%g" height="%.2f" fill="none" stroke="%s" stroke-width="0.3"/>' % (x - aw / 2, y - ah * math.cos(math.radians(NB["lean"])) / 2, aw, ah * math.cos(math.radians(NB["lean"])), PAPER) + text(x, y, "lit area %g x %g" % (aw, ah), 3.4, "middle", PAPER)
sx, sz, sw, sh = NB["sd_slot"]; x, y = at(sx, sz); d += '<rect x="%.2f" y="%.2f" width="%g" height="%g" rx="1.3" fill="%s"/>' % (x - sw / 2, y - sh / 2, sw, sh, INK) + text(x, y + 6, "SD card %g x %g" % (sw, sh), 2.8, "middle")
sheet("Nimbus", "Front", d + sized(b, OW, OH) + note(0, "The face is a superellipse, n = %g, %g x %g, the Joshua Tree icon tile. Glass %g x %g in a %g x %g opening. Every wall %g." % (NB["squircle_n"], *NB["front"], *NB["glass"], *NB["opening"], NB["wall"])))
# 2 side and section
NSIDE = trimmed("front_shell", "side", (math.cos(math.radians(NB["lean"])), -math.sin(math.radians(NB["lean"]))), (-500, OH * 0.4, 500, OH * 0.7))
d, at, b = view([("back_cover", SHELL), (NSIDE, SHELL)], "side", 130, 138); d += sized(b, OD, OH)
d += section([("front_shell", INK), ("back_cover", BLUE), ("bay_plate", SOFT), ("glass", SOFT), ("module", SOFT), ("driver", SOFT), ("board", SOFT), ("ports", SOFT)], 0.3, 290, 138)
sheet("Nimbus", "Side, and a section on the centre line", d + note(0, "The face leans back %g degrees and stands on the foot it was cut to: %.0f mm of foot ahead of its centre of weight, %.0f behind. %d g in all." % (NB["lean"], *NB["tip_margin"], NB["weight_g"])) + note(1, "Section: front shell black, back cover blue; screen, Pi and the bay's plate grey. One gap of %g mm where the shells meet." % NB["reveal"]))
# 3 rear
REAR = [("front_shell", SHELL), ("bay_plate", "#D6D7DB"), ("back_cover", SHELL), ("tree_inlay", INK), ("line_inlay", SOFT, SOFT)]
d, at, b = view(REAR, "rear", W / 2, 138); v, by = NB["vent"], NB["bay"]
x, y = at(0, v["z"] + v["height"] / 2); d += text(x, y - 4, "%d air slots %g x %g, %g apart" % (v["n"], v["width"], v["height"], v["pitch"]), 2.8, "middle")
x, y = at(0, by["top"] / 2); d += text(x, y, "port bay %g wide, %g tall, %.0f deep" % (by["width"], by["height"], by["depth"]), 2.8, "middle") + text(x, y + 5, "two USB blocks, Ethernet and power in its ceiling", 2.8, "middle")
sheet("Nimbus", "Rear", d + sized(b, OW, OH) + note(0, "The tree (%g tall) and its line are inlays 0.8 deep, printed in black and grey. Every cable goes up into the bay and leaves at desk height." % NB["mark_rear"][2]))
# 4 underside
d, at, b = view([("back_cover", SHELL), ("front_shell", SHELL), ("bay_plate", "#D6D7DB")], "under", W / 2, 120); d += sized(b, OW, OD)
for sx, sy in NB["screws_m3"]:
    x, y = at(sx, -sy); d += '<circle cx="%.2f" cy="%.2f" r="1.7" fill="%s" stroke="%s" stroke-width="0.4"/>' % (x, y, PAPER, BLUE) + line(x - 5, y, x + 5, y, BLUE, 0.15) + line(x, y - 5, x, y + 5, BLUE, 0.15) + text(x, y + 9, "M3 x 12", 2.8, "middle")
sheet("Nimbus", "Underside", d + note(0, "Two screws hold it shut, from below: clearance 3.4, head recess 6.2 x 1.2, pilot 2.6 in the front shell's ribs. The bay's plate takes two M2.5 x 6 from inside."))
# 5 taken apart, 1:2, oblique
PROJ["apart"] = lambda t: np.stack([t[..., 0] + 0.5 * t[..., 1], t[..., 2] + 0.28 * t[..., 1]], -1)
d, k = "", 0.62
for n, dy, f in (("back_cover", 150, SHELL), ("bay_plate", 110, "#D6D7DB"), ("board", 60, "#D6D7DB"), ("ports", 60, "#D6D7DB"), ("driver", 10, "#D6D7DB"), ("module", 0, INK), ("front_shell", -80, SHELL), ("glass", -130, INK)):
    d += path(out(n, "apart"), (W / 2 - 10 + 0.5 * dy * k * 1.5, 192 - 0.28 * dy * k * 1.5), f, k=k)
sheet("Nimbus", "Taken apart", d + note(0, "Front to back: cover glass, front shell, screen and its driver board, the Pi 4 standing upright, the bay's plate, back cover."), "Not to scale.")
# 6 keyboard
TOP = [("kb_base_l", SHELL), ("kb_base_r", SHELL), ("kb_top_l", SHELL), ("kb_top_r", SHELL)] + [("kb_" + n, f) for n, f in (("key", PAPER), ("mod", "#C9D6E6"), ("go", "#EBCFA9"), ("esc", "#E9BC9F"))]
d, at, b = view(TOP, "top", W / 2, 92); d += "".join(path(out("kb_%s_ink" % n, "top"), at(0, 0), INK, "none", 0) for n in ("key", "mod", "go", "esc")) + sized(b, *KB["overall"][:2])
s, _, b = view([(n, f) for n, f in TOP[::-1]], "side", 110, 208); d += s + sized(b, KB["overall"][1], KB["overall"][2]) + text(b[0], b[1] - 4, "Right end", 3)
d += section([("kb_base_r", BLUE), ("kb_top_r", INK), ("kb_switches", SOFT), ("kb_key", INK), ("kb_mod", INK)], 30.0, 290, 208) + text(236, 190, "Section through the keys: top black, base blue, switches grey", 3)
sheet("Keyboard", "64 keys", d + note(0, "Keys %g apart, switch holes %g square in a %g plate, leaning %g degrees. The top and the base each print in two halves whose joins never line up." % (KB["pitch"], KB["cutout"], KB["clip"], KB["tilt"])) + note(1, "%d screws M2.5 from below. Print fit_coupon.stl first: three switches and a stabiliser should click into it." % KB["screws_m25"]))
# 7 mouse
MT = [("ms_base", SHELL), ("ms_wheel", INK), ("ms_left", SHELL), ("ms_right", SHELL), ("ms_palm", SHELL), ("ms_tree", INK), ("ms_line", SOFT, SOFT)]
d, at, b = view(MT, "top", 75, 140); d += sized(b, *MS["overall"][:2])
s, _, b = view([("ms_wheel", INK), ("ms_right", SHELL), ("ms_palm", SHELL), (trimmed("ms_base", "side", (0, 1), (-500, -1, out("ms_base", "side").bounds[0] + 3, 500)), SHELL)], "side", 205, 110); d += s + sized(b, MS["overall"][1], MS["overall"][2]) + text(b[0], b[1] - 6, "Side", 3)
d += section([("ms_base", BLUE), ("ms_palm", INK), ("ms_left", INK), ("ms_wheel", SOFT)], -1.0, 205, 190) + text(150, 166, "Section: top black, base blue, wheel grey", 3)
s, _, b = view([("ms_palm", SHELL), ("ms_left", SHELL), ("ms_right", SHELL), ("ms_base", SHELL)], "under", 345, 140); d += s + hdim(b[0], b[2], b[3] + 1, "%.1f" % MS["overall"][0]) + text(b[0], b[1] - 6, "Underside: four M2.5 screws, the sensor's window, two glide feet", 3)
sheet("Mouse", "Two buttons and a wheel", d + note(0, "The same for either hand. Each button hangs on a %g mm leaf screwed under the palm and presses its switch from %g mm above. The wheel stands %g proud." % (MS["leaf"][1], MS["click"], MS["wheel_proud"])))
assert len(pages) == 7

def pdf_of(s): return pymupdf.open("pdf", pymupdf.open(stream=s.encode(), filetype="svg").convert_to_pdf())
MM = 72 / 25.4
book = pymupdf.open()
for i, s in enumerate(pages, 1):
    open(os.path.join(SHEETS, "sheet%d.svg" % i), "w").write(s); p = book.new_page(width=W * MM, height=H * MM); p.show_pdf_page(p.rect, pdf_of(s), 0)
save = dict(garbage=4, deflate=True); NAME = "nimbus-blueprint-1to1-"
book.save(os.path.join(PACK, NAME + "A3.pdf"), **save)
for label, tw, th in (("A4", 210.0, 297.0), ("Letter", 215.9, 279.4)):        # 1:1 windows on the sheets, 10 mm of overlap, dashed lines to join on
    iw, ih = tw - 16, th - 16; tiles = pymupdf.open(); cols, rows = math.ceil((W - 10) / (iw - 10)), math.ceil((H - 10) / (ih - 10))
    for pi in (0, 1, 2, 3, 5, 6):
        for r in range(rows):
            for c in range(cols):
                x0, y0 = c * (iw - 10), r * (ih - 10); src = pymupdf.Rect(x0, y0, min(x0 + iw, W), min(y0 + ih, H)); p = tiles.new_page(width=tw * MM, height=th * MM)
                p.show_pdf_page(pymupdf.Rect(8 * MM, 8 * MM, (8 + src.width) * MM, (8 + src.height) * MM), book, pi, clip=src * MM)
                p.draw_rect(pymupdf.Rect(8, 8, 8 + iw, 8 + ih) * MM, color=(.4, .44, .49), width=0.5, dashes="[4 4] 0")
                p.insert_text((10 * MM, (th - 3.5) * MM), "Sheet %d, tile %d of %d. Print at 100 percent and join on the dashed lines." % (pi + 1, r * cols + c + 1, rows * cols), fontsize=7)
    tiles.save(os.path.join(PACK, NAME + label + "-tiles.pdf"), **save)

# ---- 3. what to buy ----
HEAD = ["item", "qty", "size or note", "source of the number"]
BOM = {os.path.join(PACK, "bom.csv"): [
    ("Raspberry Pi 4 Model B (any RAM)", 1, "85 x 56 x 17 mm, holes 58 x 49 mm", "CAD (pi4b.py)"),
    ("16:9 HDMI panel, 8 inch class, with touch if wanted", 1, "outline %g x %g mm, lit %g x %g mm, about 5 mm thick plus a driver board 100 x 58 x 12 mm" % (*NB["glass"], *NB["active"]), "stand-in: measure the real panel before printing"),
    ("Cover glass or acrylic sheet", 1, "%g x %g x 1.6 mm, corners 7.5 mm, on the 2 mm ledge" % tuple(NB["glass"]), "CAD (optional: the panel's own glass can sit in the opening)"),
    ("Self-tapping screw M2.5 x 6", 6, "four for the Pi, two for the bay's plate; pilot 2.1 mm", "CAD pilot, length estimated"),
    ("Self-tapping screw M3 x 12", 2, "up through the foot; clearance 3.4, pilot 2.6 mm", "CAD pilot, length estimated"),
    ("microSD to SD card extension cable (short)", 1, "its socket sits behind the %g x %g mm slot in the chin" % (sw, sh), "estimate"),
    ("USB-C panel-mount extension cable", 1, "power: from a 9.8 x 3.6 mm slot in the bay to the Pi", "CAD slot, part estimated"),
    ("Micro-HDMI to HDMI cable, right angle, 20 to 30 cm", 1, "Pi to the panel", "estimate"),
    ("USB-C power supply for the Pi, 5 V 3 A", 1, "into the bay", "Raspberry Pi"),
    ("Double-sided foam tape, 2 mm thick, 6 mm wide", "about 1 m", "holds the glass and the panel", "estimate"),
    ("Super glue", 1, "for the tree and its line in their pockets", "estimate")],
  os.path.join(OUT, "keyboard", "bom.csv"): [
    ("Gateron low-profile switch (KS-33)", KB["keys"], "%g mm square holes in a %g mm plate" % (KB["cutout"], KB["clip"]), "stand-in: check on the fit coupon"),
    ("Low-profile plate stabiliser, 2u", KB["caps"]["2"] + KB["caps"]["2.25"], "delete, shift and return", "stand-in: check on the fit coupon"),
    ("Low-profile plate stabiliser, 6.25u", KB["caps"]["6.25"], "space bar", "stand-in: check on the fit coupon"),
    ("Pro Micro size USB-C board", 1, "33.6 x 18.2 mm, 16 free pins: an RP2040 one for a cable, a nice!nano for Bluetooth", "CAD"),
    ("1N4148 diode", KB["keys"], "one a switch; the 8 x 8 matrix is in keyboard/info.json", "matrix"),
    ("Self-tapping screw M2.5 x 10", KB["screws_m25"], "up through the base into the top", "CAD pilot, length estimated"),
    ("Thin hook-up wire, 30 AWG", "about 5 m", "rows and columns", "estimate"),
    ("Stick-on rubber feet, 8 mm", 4, "under the corners", "estimate"),
    ("USB-C data cable", 1, "to one of the ports in Nimbus's bay", "estimate")],
  os.path.join(OUT, "mouse", "bom.csv"): [
    ("PMW3360 sensor board with its lens", 1, "28 x 21 mm, holes 24 mm apart", "stand-in: measure before printing"),
    ("Omron D2F micro switch", 2, "12.8 x 5.8 x 6.5 mm", "data sheet size"),
    ("Mouse wheel encoder, hex axle", 1, "axle 7.2 mm above its feet", "stand-in: measure before printing"),
    ("Pro Micro size USB-C board", 1, "33.6 x 18.2 mm: an RP2040 one for a cable, a nice!nano for Bluetooth", "CAD"),
    ("Self-tapping screw M2.5 x 6", MS["screws_m25"], "four from below, two for the buttons", "CAD pilot, length estimated"),
    ("PTFE mouse feet, 22 x 5 mm", 2, "in the two shallow recesses", "CAD"),
    ("USB-C data cable", 1, "thin and soft, to Nimbus's bay", "estimate")]}
for f, rows in BOM.items():
    with open(f, "w", newline="") as o: w = csv.writer(o); w.writerow(HEAD); w.writerows(rows)

# ---- 4. how to print each part; time and filament are estimates ----
PLA, FLOW = 1.24, 9.0             # g/cm3; assumed average speed, mm3/s
COLOUR = {"tree_inlay": "black", "line_inlay": "grey #808082", "caps_light_set": "light grey #E5E5E7", "caps_dark_set": "blue #3B6EA5", "cap_esc": "orange #D98A5A", "cap_return": "ochre #DCA872", "wheel": "black", "fit_coupon": "any"}
rows = []
for dev, f in FILES:
    n = os.path.basename(f)[:-4]; c = check[dev.lower() + "/" + n + ".stl"]; v = c["volume_cm3"]
    rows.append([dev, n, 1, "PLA or PETG", COLOUR.get(n, "silver #D6D7DB"), "0.12 mm" if "cap" in n or "inlay" in n else "0.2 mm", "6 walls, 15 percent gyroid", "yes, on the bed only" if dev == "Mouse" and n in ("palm", "button_left", "button_right", "wheel") else "no", "as the file lies", "%g x %g x %g" % tuple(c["size_mm"]), v, round(v * PLA, 1), "%.1f" % (v * 1000 / FLOW / 3600)])
COLS = ["for", "part", "qty", "material", "colour", "layer", "walls and fill", "supports", "orientation", "size mm", "volume cm3", "filament g (estimate)", "print hours (estimate)"]
with open(os.path.join(PACK, "print-sheet.csv"), "w", newline="") as o: w = csv.writer(o); w.writerow(COLS); w.writerows(rows)
json.dump({"rows": [dict(zip(COLS, r)) for r in rows], "assumptions": "PLA at 1.24 g/cm3, 9 mm3/s on average; parts weighed solid, so the true weight is a little less"}, open(os.path.join(PACK, "print-sheet.json"), "w"), indent=1)
g = sum(r[11] for r in rows); hrs = sum(float(r[12]) for r in rows)

# ---- 5. the six steps, drawn ----
def arrow(x1, y1, x2, y2):
    l = math.hypot(x2 - x1, y2 - y1); ux, uy = (x2 - x1) / l, (y2 - y1) / l; bx, by = x2 - 16 * ux, y2 - 16 * uy
    return line(x1, y1, bx, by, BLUE, 3.5) + '<polygon points="%.1f,%.1f %.1f,%.1f %.1f,%.1f" fill="%s"/>' % (x2, y2, bx - 8 * uy, by + 8 * ux, bx + 8 * uy, by - 8 * ux, BLUE)
def draw(layers, v, k=1.55, cx=450, cy=330): return view([l + (None, None, INK, 1.2)[len(l):] for l in layers], v, cx, cy, k)[0]
F, GR = SHELL, "#D6D7DB"
STEPS = [("Glue the glass to the ledge", "Front shell face down on a soft cloth. Run the foam tape round the 2 mm ledge and lay the glass in: 0.5 mm of gap all round.", draw([("front_shell", F), ("glass", INK)], "front") + arrow(450, 125, 450, 240)),
    ("Seat the screen", "Tape the screen to the back of the glass with its driver board in the middle. Keep its cables free.", draw([("front_shell", F), ("module", INK), ("driver", GR)], "rear") + arrow(450, 125, 450, 240)),
    ("Screw the Pi to the back cover", "It stands upright on four posts, USB end down into the bay. Four M2.5 x 6. Then the bay's plate, two more.", draw([("back_cover", F), ("ports", GR), ("board", GR), ("bay_plate", GR)], "front") + arrow(450, 125, 450, 190)),
    ("Run the cables", "USB-C power from the slot beside the USB ports to the Pi. HDMI and power to the screen. The card extension to the slot in the chin.", draw([("front_shell", F), ("bay_plate", GR), ("ports", GR), ("back_cover", F)], "rear") + arrow(450, 520, 450, 455)),
    ("Close it", "Slide the back cover's lip into the front shell until one even gap shows. Two M3 x 12 up through the foot.", draw([("back_cover", F), (NSIDE, F)], "side") + arrow(690, 330, 545, 330)),
    ("Set the tree", "A drop of glue in each pocket on the back, then the black tree and its grey line.", draw(REAR, "rear") + arrow(700, 150, 500, 300))]
for i, (t, s, dr) in enumerate(STEPS, 1):
    open(os.path.join(ASM, "step%d-%s.svg" % (i, t.lower().replace(" ", "-"))), "w").write(svg(900, 520, text(40, 56, "%d. %s" % (i, t), 30, weight=600) + text(40, 88, s, 14, fill=SOFT) + dr, ""))

# ---- 6. one page for a print shop ----
big = check["nimbus/front_shell.stl"]["size_mm"]
L = [(80, "Nimbus, its keyboard and its mouse", 30, INK), (112, "Bring this page, print-sheet.csv and the STL files.", 15, SOFT),
     (165, "What to ask for", 20, INK), (192, "%d files, one print of each. PLA or PETG, matte if they have it." % len(rows), 15, INK), (216, "Silver shells (#D6D7DB). The key colours are in print-sheet.csv.", 15, INK), (240, "0.2 mm layers, 6 walls, 15 percent gyroid. The keycaps and inlays at 0.12 mm.", 15, INK), (264, "Every file already lies the way it prints. Only the mouse's top pieces and wheel need supports.", 15, INK), (288, "The biggest is %.0f x %.0f x %.0f mm: a 256 x 256 mm bed (Bambu class). Do not scale anything." % tuple(big), 15, INK),
     (341, "Try these first", 20, INK), (368, "front_shell.stl with your panel in it, and the keyboard's fit_coupon.stl with three switches in it.", 15, INK),
     (421, "How much", 20, INK), (448, "About %.0f g of filament and %.0f hours of printing. These are estimates from the part volumes, not a quote." % (g, hrs), 15, INK),
     (501, "Nobody has printed this version yet. The panel, switch, sensor and encoder sizes are stand-ins to check.", 15, SOFT)]
pdf_of(svg(800, 1035, "".join(text(50, y, s, z, fill=c, weight=600 if z > 15 else 400) for y, s, z, c in L), "")).save(os.path.join(PACK, "print-shop.pdf"), **save)

# ---- 7. the landing page's two prints: the same sheets as white lines on the brand's wallpaper blue ----
from PIL import Image
import io
for n, name in ((1, "front"), (5, "parts")):
    s = pages[n - 1]
    for a, c in ((INK, "@ink"), (PAPER, "@paper"), (SHELL, "#4E7FB5"), (SOFT, "#C9D8EA"), (GR, "#5F8DC0"), (BLUE, "#FFFFFF")): s = s.replace(a, c)
    s = s.replace('fill="@ink" font', 'fill="#FFFFFF" font').replace('stroke="@ink"', 'stroke="#FFFFFF"').replace("@ink", "#24486F").replace('height="%g" fill="@paper"' % H, 'height="%g" fill="#3B6EA5"' % H).replace("@paper", "#FFFFFF")
    pm = pdf_of(s)[0].get_pixmap(matrix=pymupdf.Matrix(1600 / (W * MM), 1600 / (W * MM))); Image.open(io.BytesIO(pm.tobytes("png"))).convert("RGB").resize((1600, 1132), Image.LANCZOS).save(os.path.join(ROOT, "landing", "nimbus-print-%s.webp" % name), quality=90)
sys.path.insert(0, HERE); from nimbus_build import build       # and the landing's build film, from sheet 5
open(os.path.join(ROOT, "landing", "nimbus-build.svg"), "w").write(build(pages[4]))
print("pack ok: %d files, about %.0f g and %.0f h" % (len(rows), g, hrs))
