# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# The Nimbus mouse: the body's squircle, domed for a palm and the same for either hand. Two buttons and a wheel, on one Pro Micro
# size board with USB-C (an RP2040 one for a cable, a nice!nano for Bluetooth), a PMW3360 sensor board, two Omron D2F switches
# and a wheel encoder. Three silver shells and a wheel; the one reveal runs round its widest line, as it does on the body.
#   uv run --with manifold3d --with numpy --with shapely --with pillow --with scikit-image python docs/hardware/mouse_cad.py docs/hardware
# Writes mouse/*.stl (print orientation) and mouse/info.json. With NIMBUS_MESH=dir also the assembled meshes for render_family.py.
# mm throughout. X right, Y to the front (the wheel's end), Z up, the shell's underside at z = 0 (the glide feet lift it 0.8).
# Stand-in numbers, to measure before printing: the sensor board (28 x 21, holes 24 apart) and the encoder's axle height.
import json, math, os, sys
import numpy as np
from solid_kit import *
import mark

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
MESH = os.environ.get("NIMBUS_MESH")
# ---- the form ----
A, B, N = 31.5, 55.0, 2.9         # half width, half length, how square the plan is
Z0 = 9.5                          # its widest line, where the base meets the top
P = 2.6                           # how boxy the dome is (2 is an ellipse)
WALL, FLOOR, GAP = 2.2, 2.2, 0.5
FEET = 0.8
TUCK = 3.2                        # the sides draw in under the widest line, for the fingers that lift it
K = 144
def ridge(v): return 26.0 - 3.2 * (v + 0.2) - 8.2 * (v + 0.2) ** 2        # the spine's height above Z0, v from -1 (palm) to 1 (front)
def dome(grow=0.0):
    """Rings from the widest line to the top: each is the plan drawn in, lifted by the spine under it, then moved out along its normal."""
    base = squircle(A, B, N, K); rings = []
    for j in range(45):
        t = j / 44 * math.pi / 2; c, s = max(math.cos(t), 0) ** (2 / P), max(math.sin(t), 0) ** (2 / P); c = max(c, 0.004)
        p = base * c; rings.append(np.column_stack([p, Z0 + s * ridge(p[:, 1] / B)]))
    return offset(np.array(rings), grow) if grow else rings
def offset(g, d):
    du = np.roll(g, -1, 1) - np.roll(g, 1, 1); dv = np.gradient(g, axis=0); n = np.cross(du, dv); n /= np.linalg.norm(n, axis=2, keepdims=True) + 1e-12
    n[-1] = (0, 0, 1); o = g + d * n; o[0, :, 2] = Z0; return list(o)
def body(d):                      # the whole outside moved in by d, from the floor up
    rings, plan = [], squircle(A + d, B + d, N, K)
    z0 = -d if d else 0.0
    for k in range(13):
        t = k / 12 * math.pi / 2; e = TUCK * (1 - math.sin(t)); rings.append(ring(squircle(A + d - e, B + d - e, N, K), z0 + (Z0 - z0 - 0.6) * (1 - math.cos(t))))
    return loft(rings + dome(d))
outer, inner = body(0.0), body(-WALL)
shell = outer - inner
def top_z(x, y, d=0.0):           # the height of the dome moved in by d, straight above x, y
    b = (body(d) ^ box(x - 0.05, x + 0.05, y - 0.05, y + 0.05, Z0, 60)).bounding_box(); return b[5]

# ---- where it comes apart ----
Y_CUT = 5.0                       # the buttons end here; behind it is the palm
WHEEL_Y, WHEEL_R, WHEEL_W, PROUD = 23.4, 12.5, 7.0, 2.8
low, high = box(-99, 99, -99, 99, -9, Z0 - GAP / 2), box(-99, 99, -99, 99, Z0 + GAP / 2, 99)
front, back = box(-99, 99, Y_CUT + GAP / 2, 99, -9, 99), box(-99, 99, -99, Y_CUT - GAP / 2, -9, 99)
wheel_z = top_z(0, WHEEL_Y) + PROUD - WHEEL_R
well = cyl(0, 0, -WHEEL_W / 2 - 1.1, WHEEL_W / 2 + 1.1, WHEEL_R + 1.1, seg=96).rotate((0, 90, 0)).translate((0, WHEEL_Y, wheel_z))      # the slot follows the wheel
palm = shell ^ high ^ back
click = (shell ^ high ^ front) - box(-GAP / 2, GAP / 2, 0, 99, 0, 99) - well
left, right = click ^ box(-99, 0, -99, 99, 0, 99), click ^ box(0, 99, -99, 99, 0, 99)

# ---- the buttons: each hangs on a flat leaf that runs back under the palm and is screwed to it there ----
LEAF_T, LEAF_W, LEAF_Z = 1.5, 15.0, top_z(19.0, Y_CUT + 3, -WALL) - 2.6
PIN_X, PIN_Y = 14.5, -11.0        # the leaf's screw, one each side
solid_in = body(-0.6)
def button(s, plate):
    x0, x1 = sorted((s * (PIN_X - LEAF_W / 2), s * (PIN_X + LEAF_W / 2)))
    leaf = box(x0, x1, PIN_Y - 4.5, Y_CUT + 9, LEAF_Z, LEAF_Z + LEAF_T) ^ body(-WALL - 0.4)
    web = box(x0, x1, Y_CUT + 1.2, Y_CUT + 9, LEAF_Z, 60) ^ solid_in       # joins the leaf to the button's underside
    return plate + leaf + web - cyl(s * PIN_X, PIN_Y, LEAF_Z - 1, LEAF_Z + LEAF_T + 1, 1.4, seg=24)
SW_X, SW_Y = 14.8, 38.6           # the D2F switches under the fingertips: 12.8 x 5.8 x 6.5, plunger 0.6 proud
SW_TOP = Z0 + 4.8
def nub(s): return box(s * SW_X - 2.2, s * SW_X + 2.2, SW_Y - 2.2, SW_Y + 2.2, SW_TOP + 0.6 + 0.1, 60) ^ solid_in
left, right = button(-1, left) + nub(-1), button(1, right) + nub(1)
for s in (-1, 1):                 # bosses down from the palm: the leaf screws up into them
    palm = palm + (cyl(s * PIN_X, PIN_Y, LEAF_Z + LEAF_T + 0.05, 60, 3.4) ^ solid_in) - (cyl(s * PIN_X, PIN_Y, LEAF_Z, LEAF_Z + LEAF_T + 7.0, 1.05, seg=24) ^ body(-1.4))

# ---- the base: floor, sensor window, towers for the switches, the wheel's two posts, the board's cradle ----
base = (outer - inner) ^ low
room = body(-0.8)
add, cut = [], []
MCU_W, MCU_L, PCB, USB_W, USB_H = 18.2, 33.6, 1.6, 9.0, 3.2
NOSE = B - WALL - 3.4             # the board's USB end, just behind the nose
MY1, MY0, ZB = NOSE, NOSE - MCU_L, FLOOR + 0.6
for s in (-1, 1):
    a, b = sorted((s * (MCU_W / 2 + 0.1), s * (MCU_W / 2 + 1.4))); add.append(box(a, b, MY0 + 2, MY0 + 14, FLOOR - 0.5, ZB + PCB + 0.8))
    a, b = sorted((s * (MCU_W / 2 - 1.0), s * (MCU_W / 2 + 0.2))); add.append(box(a, b, MY0 + 1, MY1 - 4, FLOOR - 0.5, ZB))
add.append(box(-5, 5, MY0 - 1.6, MY0 - 0.1, FLOOR - 0.5, ZB + PCB + 0.8))
ZU = ZB + PCB + USB_H / 2
cut += [slot(USB_W + 0.8, USB_H + 0.8, 30).translate((0, NOSE - 3, ZU)), slot(12.6, 7.0, 30).translate((0, NOSE + 1.6, ZU))]     # the plug's collar goes right in to the socket
for s in (-1, 1):                 # a switch lies along Y on its tower, held by its own two 2 mm holes and pins
    x = s * SW_X; add.append(box(x - 3.2, x + 3.2, SW_Y - 6.8, SW_Y + 6.8, 1, SW_TOP - 6.5)); add += [cyl(x, SW_Y + q * 3.25, SW_TOP - 7, SW_TOP - 4.2, 0.9, seg=20) for q in (-1, 1)]
    cut += [box(x - 0.9, x + 0.9, SW_Y + q * 5.08 - 1.2, SW_Y + q * 5.08 + 1.2, SW_TOP - 11.5, SW_TOP - 6) for q in (-1, 0, 1)]
# the wheel: its axle turns in a notched post on the left and the encoder's hex on the right
ENC_W, ENC_L, ENC_AXLE = 6.4, 12.0, 7.2     # encoder body across, along, and its axle above its feet
PX = WHEEL_W / 2 + 1.0
add.append(box(-PX - 8.9, -PX - 5.6, WHEEL_Y - 4, WHEEL_Y + 4, 1, wheel_z + 2.6)); cut.append(box(-PX - 9.5, -PX - 5, WHEEL_Y - 1.4, WHEEL_Y + 1.4, wheel_z - 1.4, 60))
add.append(box(PX + 5.7, PX + 5.7 + ENC_W, WHEEL_Y - ENC_L / 2 - 0.8, WHEEL_Y + ENC_L / 2 + 0.8, 1, wheel_z - ENC_AXLE))
right = right - box(PX + 5.2, PX + 6.3 + ENC_W, WHEEL_Y - ENC_L / 2 - 0.6, WHEEL_Y + ENC_L / 2 + 0.6, 0, wheel_z + 3.8 + 0.8)     # room over the encoder when the button goes down; 1.4 of shell is left
# the sensor: its lens looks through the floor, the board on two posts
SY, PCB_UNDER = -8.0, 7.4 - FEET  # board's underside above the shell's underside, from the sensor's 2.4 mm lens height
cut += [prism(soft_rect(13.0, 20.0, 3.0, 2.0) + (0, SY), -1, FLOOR + 1)]
for s in (-1, 1): add.append(cyl(s * 12.0, SY, 1, PCB_UNDER, 3.0)); cut.append(cyl(s * 12.0, SY, PCB_UNDER - 5.5, PCB_UNDER + 1, 1.0, seg=24))
# four screws up from below, under nothing the hand feels
BOLTS = [(-19.0, -33.0), (19.0, -33.0), (-25.3, -3.0), (25.3, -3.0)]
for x, y in BOLTS:
    palm = palm + (cyl(x, y, Z0 + GAP / 2, 60, 3.1) ^ solid_in) - (cyl(x, y, Z0, Z0 + 9.0, 1.05, seg=24) ^ body(-1.4))
    add.append(cyl(x, y, 1, Z0 - GAP / 2, 3.1)); cut += [cyl(x, y, -1, 20, 1.45, seg=24), cyl(x, y, -1, 2.4, 2.7, seg=32)]
for y in (-44.5, 44.0): cut.append(prism(soft_rect(22.0, 5.0, 2.4, 2.0) + (0, y), -1, 0.5))     # recesses for the glide feet
base = base + (union(add) ^ room ^ low.trim_by_plane((0, 0, 1), 0.5)) + ((union(add) ^ body(-WALL - 0.6)).trim_by_plane((0, 0, 1), Z0 - GAP / 2 - 0.01)) - union(cut)

# ---- the wheel ----
wheel = loft([ring(squircle(WHEEL_R - e, WHEEL_R - e, 2.0, 96), z) for e, z in ((1.1, 0), (0.35, 0.35), (0, 1.1), (0, WHEEL_W - 1.1), (0.35, WHEEL_W - 0.35), (1.1, WHEEL_W))]).translate((0, 0, -WHEEL_W / 2))
wheel = wheel - union([cyl((WHEEL_R + 0.35) * math.cos(i * math.tau / 36), (WHEEL_R + 0.35) * math.sin(i * math.tau / 36), -9, 9, 0.62, seg=12) for i in range(36)])
wheel = wheel + cyl(0, 0, -PX - 8.6, 0, 1.15, seg=24) + Manifold.cylinder(PX + 8.4, 1.0, 1.0, 6)           # a plain axle to the left, a hex one for the encoder
wheel = wheel.rotate((0, 90, 0)).translate((0, WHEEL_Y, wheel_z))
# ---- the tree in the palm, 0.5 deep, filled by its own inlay ----
tree, line = mark.geoms(15.0, 0.0, -30.0, fine=0.18)
skin = outer - outer.translate((0, 0, -0.5))
tree_in, line_in = from_shapely(tree, Z0, 60) ^ skin, from_shapely(line, Z0, 60) ^ skin
palm = palm - tree_in - line_in

# ---- every part and every bought piece, checked against the rest ----
board = box(-MCU_W / 2 + 0.1, MCU_W / 2 - 0.1, MY0, MY1, ZB + 0.02, ZB + PCB) + slot(USB_W, USB_H, 7.7).translate((0, MY1 - 6.5, ZU))
switch = lambda s: box(s * SW_X - 2.9, s * SW_X + 2.9, SW_Y - 6.4, SW_Y + 6.4, SW_TOP - 6.5 + 0.02, SW_TOP) - union([cyl(s * SW_X, SW_Y + q * 3.25, 0, 60, 1.0, seg=24) for q in (-1, 1)]) + box(s * SW_X - 1.2, s * SW_X + 1.2, SW_Y - 1, SW_Y + 1, SW_TOP, SW_TOP + 0.6)
encoder = box(PX + 5.75, PX + 5.65 + ENC_W, WHEEL_Y - ENC_L / 2, WHEEL_Y + ENC_L / 2, wheel_z - ENC_AXLE + 0.02, wheel_z + 3.8) - cyl(0, 0, -20, 20, 1.6, seg=24).rotate((0, 90, 0)).translate((PX + 6, WHEEL_Y, wheel_z))
sensor = box(-14, 14, SY - 10.5, SY + 10.5, PCB_UNDER + 0.02, PCB_UNDER + 1.6) + box(-5.5, 5.5, SY - 8.5, SY + 8.5, PCB_UNDER + 1.6, PCB_UNDER + 4.4) + box(-5.5, 5.5, SY - 9, SY + 9, 2.4 - FEET, PCB_UNDER)
named = {"base": base, "palm": palm, "left button": left, "right button": right, "wheel": wheel, "the board": board, "left switch": switch(-1), "right switch": switch(1), "encoder": encoder, "sensor": sensor}
apart(named)
for s, b in ((-1, left), (1, right)):
    down = b.translate((0, 0, -0.45)); assert clash(down, switch(s)) > 0.01, "a button does not reach its switch"
    for n, other in (("the base", base), ("the encoder", encoder), ("the wheel", wheel), ("the board", board)):
        assert clash(down ^ front, other) < 0.02, "a pressed button hits %s: %s" % (n, [round(c, 1) for c in (down ^ front ^ other).bounding_box()])
assert clash(slot(12.0, 6.4, 20).translate((0, NOSE + 1.7, ZU)), base) < 0.02, "a USB plug does not fit the nose"
spin = [clash(wheel, p) for p in (left, right, base)]; assert max(spin) < 0.02, "the wheel rubs"

bare = (outer - body(-0.4)) ^ outer.trim_by_plane((0, 0, 1), Z0 + 1); whole = palm + left + right + tree_in + line_in
holes = (bare - whole - well - box(-GAP, GAP, 0, 99, 0, 99) - box(-99, 99, Y_CUT - GAP, Y_CUT + GAP, 0, 99)).volume()
assert holes < 0.05, "something inside breaks through the skin: %.2f mm3" % holes
pull = clash(cyl(PIN_X, PIN_Y, LEAF_Z + LEAF_T, LEAF_Z + LEAF_T + 30, 1.0) ^ body(-1.4), body(-WALL)); assert pull / math.pi > 3.0, "the leaf's screw has only %.1f mm to bite" % (pull / math.pi)

up = lambda s: s
parts = {"base": (base, up), "palm": (palm, up), "button_left": (left, up), "button_right": (right, up), "wheel": (wheel, lambda s: s.rotate((0, 90, 0))), "tree_inlay": (tree_in, up), "line_inlay": (line_in, up)}
rep = export(parts, os.path.join(OUT, "mouse"))
b = union([base, palm, left, right]).bounding_box(); t = wheel.bounding_box()[5]
info = {"overall": [round(b[3] - b[0], 1), round(b[4] - b[1], 1), round(max(b[5], t) + FEET, 1)], "parts": rep, "screws_m25": len(BOLTS) + 2, "wheel_proud": PROUD, "click": 0.1, "leaf": [LEAF_W, LEAF_T]}
json.dump(info, open(os.path.join(OUT, "mouse", "info.json"), "w"), indent=1); print("mouse", info["overall"])
if MESH:
    os.makedirs(MESH, exist_ok=True)
    for n, s in {"ms_base": base, "ms_palm": palm, "ms_left": left, "ms_right": right, "ms_wheel": wheel, "ms_tree": tree_in, "ms_line": line_in}.items(): write_stl(s.translate((0, 0, FEET)), os.path.join(MESH, n + ".stl"))
print("ok")
