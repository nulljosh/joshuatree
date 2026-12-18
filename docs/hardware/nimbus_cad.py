# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# Nimbus, second body: a Pi 4 and an 8 inch 16:9 panel in one printed shell whose front is the Joshua Tree icon tile
# (superellipse, SQUIRCLE_N), leaning back on a flat foot. The Pi stands upright behind the panel, so the body is 52 mm deep
# where the first one, with the Pi lying flat, was 94. Its USB and Ethernet open into one bay at the back, power beside them,
# every plug pushed up from below and out of sight from the front. White shells, ink glass, one blue line under the tree.
#   uv run --with build123d --with shapely --with pillow --with scikit-image python docs/hardware/nimbus_cad.py docs/hardware
# Writes nimbus/<part>.stl (print orientation, coarse), nimbus/<part>.step (assembled position) and nimbus/info.json. With
# NIMBUS_MESH=dir also fine meshes of every part in assembled position (Z up, desk at z 0) for render_nimbus.py; with
# NIMBUS_PACK=dir the print pack's finer STLs.
# mm throughout. Face frame: X right, Y up, Z out of the face (face at z = 0, back at z = -D). Assembled frame: Z up, front looks to -Y.
# Stand-in numbers, to measure with calipers before printing: the panel (GLASS_*, ACT_*, MODULE_T, DRIVER_*).
import sys, os, math, json, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from build123d import *
import pi4b, mark

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
STL_DIR = os.path.join(OUT, "nimbus")
MESH = os.environ.get("NIMBUS_MESH")

# ---- the body ----
SQUIRCLE_N = 4.8
A, B = 119.0, 92.0               # half width and half height of the face: 238 x 184
R, R2 = 8.0, 15.0                # the front rolls over tight, the back softer
D, T = 52.0, 2.4                 # depth, wall
LEAN = 10.0                      # degrees the face leans back
CUT = 9.4                        # the foot is cut flat this far above the lowest point, so it runs from under the back to just behind the chin
GAP, FIT = 0.5, 0.2              # the one reveal; a sliding fit
BED = 256.0
D_G = 26.0                       # the parting line, measured from the back: half way
ZG = -D + D_G
# ---- the display (stand-in numbers) ----
GLASS_W, GLASS_H, GLASS_T = 194.0, 110.0, 1.6
ACT_W, ACT_H = 176.0, 99.0
OPEN_W, OPEN_H = GLASS_W + 2 * GAP, GLASS_H + 2 * GAP
LIP = 0.2                        # the glass sits this far behind the face
SHELF_Z0, SHELF_Z1, SHELF_IN = -3.0, -1.8, 2.0
MODULE_T, DRIVER_W, DRIVER_H, DRIVER_T = 4.8, 100.0, 58.0, 12.0
YC = 19.0                        # glass centre height on the face: 17 mm above it, a 55 mm chin below
# ---- the Pi: upright, USB end down, parts facing the back ----
Z_UNDER = SHELF_Z1 - MODULE_T - DRIVER_T - 4.4      # the board's underside (its solder joints stand 3 mm off it)
Z_TOP = Z_UNDER - pi4b.PCB_T
USB_OVER = 2.0
# ---- the bay: open at the back and through the foot; its ceiling holds every port ----
BAY_W, BAY_Y = 80.0, -31.0       # inside width, ceiling height on the face
BAY_Z = Z_UNDER - 0.4            # its front wall, a printed plate, starts here
YP = BAY_Y + T + 0.3 + pi4b.BOARD_L / 2             # board centre: its USB tips end 0.4 mm inside the ceiling
SLOT_W, SLOT_H, SLOT_X, SLOT_Y = 27.0, 2.6, 60.0, -66.0     # the SD card slot in the chin

def sq_pts(a, b, k=40):
    out = []
    for i in range(k):
        t = 2 * math.pi * i / k; c, s = math.cos(t), math.sin(t)
        r = (abs(c) ** SQUIRCLE_N / a ** SQUIRCLE_N + abs(s) ** SQUIRCLE_N / b ** SQUIRCLE_N) ** (-1 / SQUIRCLE_N)
        out.append((r * c, r * s))
    return out
def sq_wire(inset, z): return Wire([Edge.make_spline([Vector(x, y, z) for x, y in sq_pts(A - inset, B - inset)], periodic=True)])
def in_sq(x, y, inset): return (abs(x) / (A - inset)) ** SQUIRCLE_N + (abs(y) / (B - inset)) ** SQUIRCLE_N <= 1.0
def prism(inset, z0, z1): return Solid.extrude(Face(sq_wire(inset, z0)), Vector(0, 0, z1 - z0))
THS = [math.radians(i * 22.5) for i in range(5)]
def loft(pf, pr, lead):
    """pf(theta), pr(theta) -> (inset, z) along the front and back roll-overs; lead is the straight wall's inset (0 outside, T inside)."""
    front = [pf(t) for t in THS]; rear = [(i, -D - z) for i, z in reversed([pr(t) for t in THS])]
    z0, z1 = front[-1][1], rear[0][1]
    mid = [(lead, z0 + (z1 - z0) * k / 4) for k in (1, 2, 3)]
    return Solid.loft([sq_wire(i, z) for i, z in front + mid + rear], False)
RI, RI2 = R - T, R2 - T
outer = loft(lambda t: (R - R * math.sin(t), -R + R * math.cos(t)), lambda t: (R2 - R2 * math.sin(t), -R2 + R2 * math.cos(t)), 0.0)
cavity = loft(lambda t: (R - RI * math.sin(t), -R + RI * math.cos(t)), lambda t: (R2 - RI2 * math.sin(t), -R2 + RI2 * math.cos(t)), T)

# ---- assembled frame: lean, then Z up, then the foot on the desk ----
RAW = Rot(90, 0, 0) * Rot(-LEAN, 0, 0)
ZOFF = -outer.moved(RAW).bounding_box().min.Z - CUT
ASM = Pos(0, 0, ZOFF) * RAW
INV = ASM.inverse()
def asm(shape): return ASM * shape
def face_of(shape): return INV * shape
def ptf(x, y, z): p = (INV * Pos(x, y, z)).position; return p.X, p.Y, p.Z
def pta(x, y, z): p = (ASM * Pos(x, y, z)).position; return p.X, p.Y, p.Z
def under(z, size=900.0): return face_of(Pos(0, 0, z - size / 2) * Box(size, size, size))    # everything below height z
MIN3 = (Align.CENTER, Align.CENTER, Align.MIN)
shell = (outer - under(0.0)) - (cavity - under(T))

def rrect(w, h, r, z0, z1): return Pos(0, 0, z0) * extrude(RectangleRounded(w, h, r), z1 - z0)
def box(x0, x1, y0, y1, z0, z1): return Pos((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2) * Box(x1 - x0, y1 - y0, z1 - z0)
# ---- the face: the opening, the ledge the glass is glued to, the card slot ----
shell = shell - Pos(0, YC, 0) * rrect(OPEN_W, OPEN_H, R, -T - 0.5, 2.0)
shell = shell + Pos(0, YC, 0) * (rrect(OPEN_W + 4, OPEN_H + 4, R + 2, SHELF_Z0, SHELF_Z1) - rrect(GLASS_W - 2 * SHELF_IN, GLASS_H - 2 * SHELF_IN, R - 2, SHELF_Z0 - 1, SHELF_Z1 + 1))
shell = shell - Pos(SLOT_X, SLOT_Y, 1.0) * extrude(SlotOverall(SLOT_W, SLOT_H), T + 2.0, dir=(0, 0, -1))
sd_liner = Pos(SLOT_X, SLOT_Y, -T - 3.0) * Box(SLOT_W + 6, SLOT_H + 6, 4)

# ---- split: front shell and back cover, half-lap with the reveal between them ----
foot = under(0.0)
front = shell - box(-450, 450, -450, 450, ZG - 400, ZG)
front = front - (prism(1.1, ZG, ZG + 6.0) - prism(T, ZG, ZG + 6.0))
cover = shell - box(-450, 450, -450, 450, ZG - GAP, ZG + 400)
cover = cover + ((prism(1.3, ZG - GAP, ZG + 5.8) - prism(T, ZG - GAP, ZG + 5.8)) - foot)
# the lofted ends bulge a few hundredths past their planes: plane both, so each is one flat face to print on
cover = cover - box(-450, 450, -450, 450, -D - 100, -D + 0.05)
front = front - box(-450, 450, -450, 450, 0, 100)

# ---- the bay ----
BAY_R = 8.0
def arch(half, top, r, z0, z1): return Pos(0, top - 150, z0) * extrude(RectangleRounded(2 * half, 300, r), z1 - z0)      # round shoulders, like the glass
bay = arch(BAY_W / 2, BAY_Y, BAY_R, -D - 50, BAY_Z)
walls = arch(BAY_W / 2 + T, BAY_Y + T, BAY_R + T, -D + 0.5, BAY_Z) - foot
cover = (cover + (walls & outer)) - bay
front = front - box(-BAY_W / 2 - T - FIT, BAY_W / 2 + T + FIT, -200, BAY_Y + T + FIT, -D - 50, BAY_Z + FIT)
USB_W = 54.0
usb_win = box(-USB_W / 2 - 0.25, USB_W / 2 - 0.25, BAY_Y - 1, BAY_Y + T + 1, Z_TOP - pi4b.TOP_PORT - 0.6, Z_TOP + 0.4)
PWR_X, PWR_Z = 33.4, Z_TOP - pi4b.TOP_PORT / 2
pwr_win = Pos(PWR_X, BAY_Y - 1, PWR_Z) * (Rot(-90, 0, 0) * extrude(SlotOverall(9.8, 3.6, rotation=90), T + 2))
cover = cover - usb_win - pwr_win
for s in (-1, 1):                 # air in: five slots in each side wall of the bay, seen by nobody
    for k in range(5): cover = cover - box(s * (BAY_W / 2 + T / 2) - 3, s * (BAY_W / 2 + T / 2) + 3, BAY_Y - 10.4 - 7 * k, BAY_Y - 8 - 7 * k, -D + 8, BAY_Z - 5)
# its front wall: a flat plate, so nothing in the bay needs support, on two bosses outside the walls
PLATE_T, BOSS_X, BOSS_Y = 2.4, BAY_W / 2 + T + 4.6, -52.0
plate = box(-BAY_W / 2 - T, BAY_W / 2 + T, -200, BAY_Y + T, BAY_Z, BAY_Z + PLATE_T) - under(0.3)
for s in (-1, 1):
    tab = Pos(s * BOSS_X, BOSS_Y, BAY_Z) * Cylinder(4.2, PLATE_T, align=MIN3) + box(min(s * BOSS_X, s * (BAY_W / 2)), max(s * BOSS_X, s * (BAY_W / 2)), BOSS_Y - 4.2, BOSS_Y + 4.2, BAY_Z, BAY_Z + PLATE_T)
    plate = plate + tab - Pos(s * BOSS_X, BOSS_Y, BAY_Z - 1) * Cylinder(1.4, PLATE_T + 2, align=MIN3)
    cover = cover + Pos(s * BOSS_X, BOSS_Y, -D + T - 0.5) * Cylinder(3.4, BAY_Z - (-D + T - 0.5), align=MIN3) - Pos(s * BOSS_X, BOSS_Y, BAY_Z - 9) * Cylinder(1.05, 9.5, align=MIN3)

# ---- the Pi on four posts from the cover, parts towards the back, screwed on from the front before the case closes ----
HOLES = [(-hy, YP - hx) for hx, hy in pi4b.HOLES]
for x, y in HOLES:
    cover = cover + Pos(x, y, -D + T - 0.5) * Cylinder(3.0, Z_TOP - (-D + T - 0.5), align=MIN3) - Pos(x, y, Z_TOP - 9) * Cylinder(1.05, 9.5, align=MIN3)
# ---- air out: a row of pills high on the back, the one ornament besides the tree ----
PILL_W, PILL_H, PILL_P, PILL_N, PILL_Y = 2.6, 13.0, 7.2, 13, 65.0
for k in range(PILL_N):
    cover = cover - Pos((k - (PILL_N - 1) / 2) * PILL_P, PILL_Y, -D - 1) * extrude(SlotOverall(PILL_H, PILL_W, rotation=90), T + 2)
# ---- the tree on the back, and its one blue line: shallow pockets, each filled by its own printed inlay ----
MARK_H, MARK_Y, INLAY = 38.0, 10.0, 0.8
tree_g, line_g = mark.geoms(MARK_H, 0.0, MARK_Y, mirror=True)
def poly_solids(geom, z0, depth):
    from shapely.geometry.polygon import orient
    out = []
    for p in (geom.geoms if hasattr(geom, "geoms") else [geom]):
        p = orient(p, 1.0); w = lambda ring: Wire.make_polygon([Vector(x, y, z0) for x, y in list(ring.coords)[:-1]], close=True)
        out.append(Solid.extrude(Face(w(p.exterior), [w(h) for h in p.interiors]), Vector(0, 0, depth)))
    return out
for s in poly_solids(tree_g, -D - 1, 1 + INLAY) + poly_solids(line_g, -D - 1, 1 + INLAY): cover = cover - s
tree_inlay = Compound(poly_solids(tree_g.buffer(-0.1), -D + 0.05, INLAY - 0.05))
line_inlay = Compound(poly_solids(line_g.buffer(-0.1), -D + 0.05, INLAY - 0.05))

# ---- four posts press the panel against the ledge ----
PEG_Z1 = SHELF_Z1 - MODULE_T - FIT
PEGS = [(sx * 84.0, YC + sy * 40.0) for sx in (-1, 1) for sy in (-1, 1)]
for x, y in PEGS: cover = cover + Pos(x, y, -D + T - 0.5) * Cylinder(3.0, PEG_Z1 - (-D + T - 0.5), align=MIN3)
# ---- two ribs and two screws from underneath join the shells ----
V1, V2 = pta(0, 0, -D), pta(0, 1, -D)
def y_back(z): return V1[1] + (V2[1] - V1[1]) / (V2[2] - V1[2]) * (z - V1[2])
RIB_X, RIB_W, RIB_H = 64.0, 9.0, 11.0
Y_FLOOR = lambda dd: y_back(T + 1) - dd
def rib(d0, d1, zb): y0, y1 = Y_FLOOR(d1), Y_FLOOR(d0); return Pos(0, (y0 + y1) / 2, zb + RIB_H / 2) * Box(RIB_W, y1 - y0, RIB_H)
SCREWS = []
for s in (-1, 1):
    front = front + face_of(Pos(s * RIB_X, 0, 0) * (rib(D_G + 1.5, 34.0, T - 0.2) + rib(8.0, D_G + 3.0, T + FIT)))
    sy = Y_FLOOR(13.0); SCREWS.append((s * RIB_X, sy))
    cover = cover - face_of(Pos(s * RIB_X, sy, -1) * Cylinder(1.7, 12, align=MIN3)) - face_of(Pos(s * RIB_X, sy, -1) * Cylinder(3.1, 2.2, align=MIN3))
    front = front - face_of(Pos(s * RIB_X, sy, T + FIT) * Cylinder(1.3, 9.5, align=MIN3))

# ---- stand-ins that are not printed ----
glass = Pos(0, YC, -LIP - GLASS_T) * extrude(RectangleRounded(GLASS_W, GLASS_H, R - GAP), GLASS_T)
module = Pos(0, YC, SHELF_Z1 - MODULE_T) * extrude(RectangleRounded(GLASS_W - 2 * SHELF_IN - 1, GLASS_H - 2 * SHELF_IN - 1, R - 2), MODULE_T)
driver = Pos(0, YC, SHELF_Z1 - MODULE_T - DRIVER_T) * extrude(Rectangle(DRIVER_W, DRIVER_H), DRIVER_T)
board = box(-pi4b.BOARD_S / 2, pi4b.BOARD_S / 2, YP - pi4b.BOARD_L / 2, YP + pi4b.BOARD_L / 2, Z_TOP, Z_UNDER)
yt = YP - pi4b.BOARD_L / 2 - USB_OVER
def jack(x, w, h, z0=0.0): return box(x - w / 2, x + w / 2, yt, yt + 17.0, Z_TOP - z0 - h, Z_TOP - z0)
PORTS = [(-18.75, 15.0, 15.6), (0.25, 15.0, 15.6), (18.5, 16.0, 13.5)]      # two USB blocks and the Ethernet jack, across the board
ports = Compound([jack(x, w, h) for x, w, h in PORTS] + [box(PWR_X - 4.4, PWR_X + 4.4, BAY_Y + 0.6, BAY_Y + 8, PWR_Z - 1.5, PWR_Z + 1.5)])

# ---- every fit is asserted before a file is written ----
k = 1 - 2 ** -0.5
assert in_sq(GLASS_W / 2 - (R + 1) * k, YC + GLASS_H / 2 - (R + 1) * k, T + 1.5), "a display corner touches the inner wall"
assert in_sq(OPEN_W / 2 - R * k, YC + OPEN_H / 2 - R * k, R + 0.5), "the opening runs into the roll-over"
for x, y in PEGS: assert in_sq(x + 3, y + 3 * (1 if y > YC else -1), R2 + 0.5), "a peg is outside the flat of the back"
assert in_sq((PILL_N - 1) / 2 * PILL_P, PILL_Y + PILL_H / 2, R2 + 1), "the air slots run into the back roll-over"
assert all(abs(x) > 56 / 2 - 4 for x, _ in HOLES) and YP + pi4b.BOARD_L / 2 + 4 < B - T - 8, "the Pi or its card touches the top"
assert Z_TOP - pi4b.TOP_PORT > -D + T + 6, "no room for air behind the Pi"
assert PILL_Y - PILL_H / 2 > HOLES[0][1] + 3.5, "a Pi post closes an air slot"
assert tree_g.bounds[3] + 4 < PILL_Y - PILL_H / 2 and line_g.bounds[1] - 4 > BAY_Y, "the tree crowds the slots or the bay"
assert SLOT_X - SLOT_W / 2 - 3 > BAY_W / 2 + T, "the card slot's socket runs into the bay"
assert PWR_X + 4.9 < BAY_W / 2 - BAY_R * 0.2, "the power port runs into the bay's rounded corner"
assert in_sq(SLOT_X + SLOT_W / 2, SLOT_Y, R + 2), "the card slot runs into the roll-over"
bay_h = BAY_Y - ptf(0, y_back(0), 0)[1]
assert bay_h >= 48, "a USB or Ethernet plug needs 48 mm below the ports, the bay has %.0f" % bay_h
# it stands: the centre of weight (printed shells, panel, Pi) sits inside the foot, well back from its front edge
DENS = 1.24e-3                    # PLA, g per mm3, at full density: the walls are solid
mass = [(asm(front), front.volume * DENS), (asm(cover), cover.volume * DENS), (asm(plate), plate.volume * DENS), (asm(module), 230.0), (asm(glass), 60.0), (asm(board), 60.0)]
MASS = sum(m for _, m in mass); CG = [sum(getattr(s.center(CenterOf.MASS), ax) * m for s, m in mass) / MASS for ax in "XYZ"]
slab = [v for p in (asm(front), asm(cover)) for v in p.vertices() if abs(v.Z) < 0.05]
FOOT = (min(v.Y for v in slab), max(v.Y for v in slab))
TIP_F, TIP_B = CG[1] - FOOT[0], FOOT[1] - CG[1]
print("weight %.0f g, centre %.1f mm up; the foot runs %.1f mm ahead of it and %.1f mm behind" % (MASS, CG[2], TIP_F, TIP_B))
assert TIP_F > 12 and TIP_B > 12, "it could tip over"

parts = {"front_shell": front, "back_cover": cover, "bay_plate": plate, "tree_inlay": tree_inlay, "line_inlay": line_inlay}
PRINT = {"front_shell": Rot(180, 0, 0), "back_cover": Pos(0, 0, D), "bay_plate": Pos(0, 0, -BAY_Z), "tree_inlay": Pos(0, 0, D), "line_inlay": Pos(0, 0, D)}
os.makedirs(STL_DIR, exist_ok=True)
report = {}
for name, shp in parts.items():
    p = PRINT[name] * shp; v = p.tessellate(0.5)[0]
    lo, hi = [min(getattr(q, a) for q in v) for a in "XYZ"], [max(getattr(q, a) for q in v) for a in "XYZ"]
    report[name] = [round(h - l, 1) for l, h in zip(lo, hi)]
    assert max(report[name]) <= BED, "%s does not fit the bed: %s" % (name, report[name])
    assert lo[2] > -0.06, "%s dips under the bed by %.3f" % (name, lo[2])
    assert shp.is_valid, name + " is not a valid solid"
    assert len(shp.solids()) == 1 or "inlay" in name, "%s is in %d pieces" % (name, len(shp.solids()))
    export_stl(p, os.path.join(STL_DIR, name + ".stl"), tolerance=float(os.environ.get("NIMBUS_TOL", 0.2)), angular_tolerance=float(os.environ.get("NIMBUS_ANG", 0.5)))
    print("%-12s %s  %.1f cm3" % (name, report[name], shp.volume / 1000))
asm_parts = {k: asm(v) for k, v in parts.items()}
bb = Compound([asm_parts["front_shell"], asm_parts["back_cover"]]).bounding_box()
r1 = lambda p: [round(c, 1) for c in p]
info = {"volumes_cm3": {k: round(v.volume / 1000, 1) for k, v in parts.items()}, "parts": report, "overall": r1((bb.size.X, bb.size.Y, bb.size.Z)), "weight_g": round(MASS), "tip_margin": r1((TIP_F, TIP_B)),
        "wall": T, "lean": LEAN, "reveal": GAP, "bed": BED, "depth": D, "screws_m3": [r1(s) for s in SCREWS], "pi_posts_m25": [r1(pta(x, y, Z_TOP)) for x, y in HOLES],
        "glass": [GLASS_W, GLASS_H], "active": [ACT_W, ACT_H], "glass_center": r1(pta(0, YC, 0)), "opening": [OPEN_W, OPEN_H],
        "bay": {"width": BAY_W, "height": round(bay_h, 1), "depth": round(BAY_Z + D, 1), "top": round(pta(0, BAY_Y, -D)[2], 1)},
        "vent": {"n": PILL_N, "pitch": PILL_P, "width": PILL_W, "height": PILL_H, "z": round(pta(0, PILL_Y, -D)[2], 1)},
        "mark_rear": [0.0, round(pta(0, MARK_Y, -D)[2], 1), MARK_H], "sd_slot": [SLOT_X, round(pta(SLOT_X, SLOT_Y, 0)[2], 1), SLOT_W, SLOT_H], "squircle_n": SQUIRCLE_N, "radius": R, "front": [2 * A, 2 * B]}
json.dump(info, open(os.path.join(STL_DIR, "info.json"), "w"), indent=1)
if not MESH:
    for k_, v_ in asm_parts.items(): export_step(v_, os.path.join(STL_DIR, k_ + ".step"))
else:
    os.makedirs(MESH, exist_ok=True)
    refs = {"sdliner": sd_liner, "glass": glass, "module": module, "driver": driver, "ports": ports, "board": board}
    for name, shp in list(asm_parts.items()) + [(n, asm(s)) for n, s in refs.items()]:
        export_stl(shp, os.path.join(MESH, name + ".stl"), tolerance=0.02, angular_tolerance=0.1)
    json.dump({"meshes": list(parts) + list(refs), "screen": [list(pta(sx * ACT_W / 2, YC + sy * ACT_H / 2, -LIP + 0.05)) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]}, open(os.path.join(MESH, "meshes.json"), "w"))
PACK = os.environ.get("NIMBUS_PACK")
if PACK:      # the finest STL in print orientation under the 5 MB file limit (OCC keeps a finer mesh once made, so coarse to fine)
    import trimesh
    os.makedirs(PACK, exist_ok=True)
    for name, shp in parts.items():
        p = PRINT[name] * shp; best = None; tmp = os.path.join(PACK, name + ".tmp.stl")
        for tol, ang in ((0.2, 0.5), (0.2, 0.35), (0.2, 0.25), (0.15, 0.2), (0.1, 0.15), (0.05, 0.12)):
            export_stl(p, tmp, tolerance=tol, angular_tolerance=ang)
            if os.path.getsize(tmp) > float(os.environ.get("NIMBUS_PACK_MB", 4.8)) * 1e6: break
            wt = bool(trimesh.load(tmp).is_watertight)
            if wt or not (best and best[2]): best = (tol, ang, wt); shutil.copyfile(tmp, os.path.join(PACK, name + ".stl"))
        os.remove(tmp); print("pack mesh", name, best)
print("ok")
