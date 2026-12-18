# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# The Joshua tree as outlines a printer can make: the brand glyph (docs/brand/glyph.png) redrawn clean, its limbs and its three
# spiky heads where the glyph has them, with no bark or stones too small to print, and one short ground line under it.
# nimbus_cad.py cuts it into the back, mouse_cad.py into the palm, keyboard_cad.py into the tree key.
import math
# glyph.png pixels, y down: each limb a run of (x, y, half width); each head (x, y, outer radius, inner radius, first spike's angle)
LIMBS = [[(438, 893, 92), (462, 800, 74), (498, 700, 62), (516, 610, 66)], [(516, 610, 66), (440, 500, 46), (360, 420, 42), (290, 335, 46)],
         [(516, 610, 66), (512, 480, 50), (525, 340, 54), (545, 170, 60)], [(516, 610, 66), (600, 535, 54), (690, 455, 46), (770, 385, 46)]]
HEADS = [(284, 326, 138, 90, 0.10), (546, 166, 144, 96, 0.0), (770, 386, 134, 88, 0.2)]

def geoms(height, cx, cy, mirror=False, fine=0.2, spikes=None):
    """(tree, line): shapely shapes centred together on cx, cy, the tree `height` tall, mirrored to read right from behind.
    fine: nothing narrower than twice this is left, inside or out (a 0.4 mm nozzle). Smaller trees get fewer, bolder spikes."""
    from shapely import affinity
    from shapely.geometry import LineString, Point, Polygon
    from shapely.ops import unary_union
    n = spikes or (17 if height > 25 else 13 if height > 12 else 10); parts = []
    for limb in LIMBS:
        pts = []                  # a smooth run through the points (Catmull-Rom), one disc hull after another
        for i in range(len(limb) - 1):
            p = [limb[max(i - 1, 0)], limb[i], limb[i + 1], limb[min(i + 2, len(limb) - 1)]]
            for k in range(9):
                t = k / 8; pts.append([0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3) for a, b, c, d in zip(*p)])
        parts += [Point(a[0], -a[1]).buffer(a[2], 24).union(Point(b[0], -b[1]).buffer(b[2], 24)).convex_hull for a, b in zip(pts, pts[1:])]
    for x, y, ro, ri, a0 in HEADS:
        q = []
        for i in range(n):        # each spike a narrow blade with a blunt tip, standing clear of its neighbours
            a = a0 + math.pi / 2 + i * math.tau / n; w = math.pi / n
            q += [(x + ri * math.cos(a - w), -y + ri * math.sin(a - w)), (x + ro * math.cos(a - w * 0.16), -y + ro * math.sin(a - w * 0.16)), (x + ro * math.cos(a + w * 0.16), -y + ro * math.sin(a + w * 0.16))]
        parts.append(Polygon(q))
    body = unary_union(parts).intersection(Polygon([(0, 0), (1024, 0), (1024, -896), (0, -896)]))
    x0, y0, x1, y1 = body.bounds; k = height / (y1 - y0)
    g = affinity.scale(affinity.translate(body, -(x0 + x1) / 2, -(y0 + y1) / 2), k, k, origin=(0, 0))
    g = g.buffer(-fine * 0.5).buffer(fine * 0.9).buffer(-fine * 0.4)
    g = max(g.geoms, key=lambda p: p.area) if hasattr(g, "geoms") else g
    g = Polygon(g.exterior).simplify(0.02)
    b = g.bounds; gap, w = height * 0.075, max(height * 0.034, 2 * fine)
    foot = [p[0] for p in g.exterior.coords if p[1] < b[1] + height * 0.04]; fx = (min(foot) + max(foot)) / 2; half = height * 0.34
    line = LineString([(fx - half, b[1] - gap), (fx + half, b[1] - gap)]).buffer(w / 2, 8)
    dy = cy - (line.bounds[1] + b[3]) / 2; m = -1 if mirror else 1
    put = lambda s: affinity.translate(affinity.scale(s, m, 1, origin=(0, 0)), cx, dy)
    return put(g), put(line)
