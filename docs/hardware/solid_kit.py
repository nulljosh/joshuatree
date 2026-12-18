# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# What keyboard_cad.py and mouse_cad.py share: solids on manifold3d (every boolean comes out watertight, in milliseconds),
# the family's outlines, letters in Tree Sans, and an export that refuses a part that is open, in pieces or off the bed.
import json, math, os
import numpy as np
import manifold3d as m3
from manifold3d import Manifold, CrossSection, Mesh
HERE = os.path.dirname(os.path.abspath(__file__))
BED = 256.0

# ---- outlines: lists of points, counter-clockwise ----
def squircle(a, b, n, k=160):
    t = np.arange(k) * 2 * math.pi / k; c, s = np.cos(t), np.sin(t)
    r = (np.abs(c) ** n / a ** n + np.abs(s) ** n / b ** n) ** (-1 / n)
    return np.stack([r * c, r * s], 1)
def soft_rect(w, h, r, n=2.5, k=12):
    """A rectangle whose corners turn in on a superellipse (n = 2 is a plain arc), so light runs round them without a jump."""
    out = []
    for q, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        for i in range(k + 1):
            t = i / k * math.pi / 2; u, v = max(math.cos(t), 0) ** (2 / n), max(math.sin(t), 0) ** (2 / n)
            if q % 2: u, v = v, u
            out.append((sx * (w / 2 - r + r * u), sy * (h / 2 - r + r * v)))
    return np.array(out)

# ---- solids ----
def mesh(v, f):
    s = Manifold(Mesh(vert_properties=np.asarray(v, np.float32), tri_verts=np.asarray(f, np.uint32)))
    assert s.status() == m3.Error.NoError, "bad mesh: %s" % s.status()
    return s if s.volume() > 0 else mesh(v, np.asarray(f)[:, ::-1])
def loft(rings):
    """Rings of the same number of 3D points, bottom to top, joined and closed with a fan at each end (each end is convex)."""
    n = len(rings[0]); v = np.concatenate([np.asarray(r, float) for r in rings] + [np.mean(rings[0], 0)[None], np.mean(rings[-1], 0)[None]])
    f = []
    for j in range(len(rings) - 1):
        for i in range(n):
            a, b = j * n + i, j * n + (i + 1) % n
            f += [(a, b, b + n), (a, b + n, a + n)]
    lo, hi = len(rings) * n, len(rings) * n + 1; top = (len(rings) - 1) * n
    for i in range(n): f += [(lo, (i + 1) % n, i), (hi, top + i, top + (i + 1) % n)]
    return mesh(v, f)
def ring(pts, z): return np.column_stack([pts, np.full(len(pts), z) if np.isscalar(z) else z])
def box(x0, x1, y0, y1, z0, z1): return Manifold.cube((x1 - x0, y1 - y0, z1 - z0)).translate((x0, y0, z0))
def cyl(x, y, z0, z1, r, r2=None, seg=48): return Manifold.cylinder(z1 - z0, r, r if r2 is None else r2, seg).translate((x, y, z0))
def prism(pts, z0, z1): return Manifold.extrude(CrossSection([np.asarray(pts)]), z1 - z0).translate((0, 0, z0))
def from_shapely(g, z0, z1):
    from shapely.geometry.polygon import orient
    rings = []
    for p in (g.geoms if hasattr(g, "geoms") else [g]):
        p = orient(p, 1.0); rings += [list(p.exterior.coords)[:-1]] + [list(h.coords)[:-1] for h in p.interiors]
    return Manifold.extrude(CrossSection(rings), z1 - z0).translate((0, 0, z0))
def union(parts): return Manifold.batch_boolean([p for p in parts], m3.OpType.Add)
def slot(w, h, depth, seg=12):
    """A w by h stadium, extruded along +Y by depth, centred on the origin in X and Z: a USB-C shaped hole."""
    r = h / 2; a = np.linspace(-math.pi / 2, math.pi / 2, seg)
    p = [(w / 2 - r + r * math.cos(t), r * math.sin(t)) for t in a] + [(-(w / 2 - r) - r * math.cos(t), -r * math.sin(t)) for t in a]
    return prism(p, 0, depth).rotate((90, 0, 0)).translate((0, depth, 0))

# ---- letters: Tree Sans, the system's own face ----
_fonts = {}
def text(s, size, x=0.0, y=0.0, weight="Medium", align="middle"):
    """s as a shapely shape, capitals `size` tall, centred on x, y (or starting / ending at x)."""
    from fontTools.ttLib import TTFont
    from fontTools.pens.recordingPen import DecomposingRecordingPen
    from shapely import affinity
    from shapely.geometry import LinearRing, Polygon
    from shapely.ops import unary_union
    if weight not in _fonts:
        f = TTFont(os.path.join(HERE, "..", "..", "landing", "fonts", "TreeSans-%s.woff2" % weight)); _fonts[weight] = (f, f.getGlyphSet(), f.getBestCmap())
    f, gs, cmap = _fonts[weight]; cap = f["OS/2"].sCapHeight or 700; k = size / cap
    adv, shape = 0.0, None
    for ch in s:
        g = gs[cmap[ord(ch)]]; pen = DecomposingRecordingPen(gs); g.draw(pen); rings, cur = [], []
        for op, a in pen.value:
            if op == "moveTo": cur = [a[0]]
            elif op == "lineTo": cur.append(a[0])
            elif op == "qCurveTo":
                pts = list(a)
                if pts[-1] is None: pts = pts[:-1] + [pts[0]]
                p0 = cur[-1]
                for i in range(len(pts) - 1):
                    c = pts[i]; e = pts[i + 1] if i == len(pts) - 2 else ((c[0] + pts[i + 1][0]) / 2, (c[1] + pts[i + 1][1]) / 2)
                    cur += [tuple((1 - t) ** 2 * p0[d] + 2 * t * (1 - t) * c[d] + t * t * e[d] for d in (0, 1)) for t in (.2, .4, .6, .8, 1)]; p0 = e
            elif op == "curveTo":
                p0 = cur[-1]; c1, c2, e = a
                cur += [tuple((1 - t) ** 3 * p0[d] + 3 * t * (1 - t) ** 2 * c1[d] + 3 * t * t * (1 - t) * c2[d] + t ** 3 * e[d] for d in (0, 1)) for t in (.15, .3, .45, .6, .75, .9, 1)]
            elif op in ("closePath", "endPath"): rings.append(cur); cur = []
        solid = [Polygon(r).buffer(0) for r in rings if len(r) > 2 and not LinearRing(r).is_ccw]; holes = [Polygon(r).buffer(0) for r in rings if len(r) > 2 and LinearRing(r).is_ccw]
        if solid:                 # TrueType: clockwise rings are ink and may overlap (a t's bar over its stem), the others are holes
            r = affinity.translate(unary_union(solid).difference(unary_union(holes)), adv, 0); shape = r if shape is None else shape.union(r)
        adv += g.width
    b = shape.bounds
    ox = {"middle": -(b[0] + b[2]) / 2, "start": -b[0], "end": -b[2]}[align]; low = len(s) > 1 and s.islower()
    oy = -(f["OS/2"].sxHeight if low else cap) / 2 if s.isalnum() else -(b[1] + b[3]) / 2
    return affinity.translate(affinity.scale(affinity.translate(shape, ox, oy), k, k, origin=(0, 0)), x, y)

# ---- checks and files ----
def clash(a, b): return (a ^ b).volume()
def apart(named, limit=0.02):
    """Every pair of named solids keeps clear of every other, or the build stops and says which and by how much."""
    names = list(named); bad = []
    for i, p in enumerate(names):
        for q in names[i + 1:]:
            v = clash(named[p], named[q])
            if v > limit: bad.append("%s and %s overlap by %.2f mm3 at %s" % (p, q, v, [round(c, 1) for c in (named[p] ^ named[q]).bounding_box()]))
    assert not bad, "; ".join(bad)
def write_stl(s, path):
    m = s.to_mesh(); v = np.asarray(m.vert_properties)[:, :3].astype("<f4"); f = np.asarray(m.tri_verts); t = v[f]
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]); l = np.linalg.norm(n, axis=1, keepdims=True); n = n / np.where(l == 0, 1, l)
    d = np.zeros(len(f), dtype=[("n", "<f4", 3), ("v", "<f4", (3, 3)), ("a", "<u2")]); d["n"], d["v"] = n, t
    with open(path, "wb") as o: o.write(b"Joshua Tree, CC BY-NC-SA 4.0".ljust(80, b" ")); o.write(np.uint32(len(f)).tobytes()); o.write(d.tobytes())
def export(parts, outdir, whole=True):
    """parts: name -> (solid, print transform). Written lying on the bed; the size and volume of each comes back."""
    os.makedirs(outdir, exist_ok=True); rep = {}
    for name, (s, turn) in parts.items():
        assert s.status() == m3.Error.NoError and s.volume() > 0, name + " is not a closed solid"
        p = turn(s); b = p.bounding_box(); p = p.translate((-(b[0] + b[3]) / 2, -(b[1] + b[4]) / 2, -b[2]))
        size = [round(b[i + 3] - b[i], 1) for i in range(3)]
        assert max(size) <= BED, "%s does not fit the bed: %s" % (name, size)
        if whole: n = len(s.decompose()); assert n == 1 or "set" in name or "inlay" in name, "%s is in %d pieces" % (name, n)
        write_stl(p.simplify(0.01), os.path.join(outdir, name + ".stl")); rep[name] = {"size": size, "cm3": round(s.volume() / 1000, 1)}
        print("%-16s %s  %.1f cm3" % (name, size, s.volume() / 1000))
    return rep
