# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# The Nimbus keyboard: 64 keys (a 60 percent layout with arrows), low-profile switches wired by hand, and one Pro Micro size
# board with USB-C: an RP2040 one for a cable, or a nice!nano for Bluetooth. A silver slab with the body's roll-over, the keys in a
# shallow well, blue modifiers, an ochre Return and an orange Esc. The slab is wider than a 256 mm bed, so it prints in two halves; the top's seam zigzags between
# the keys and the base's sits 105 mm away from it, so each half of one part ties the other's seam.
#   uv run --with manifold3d --with numpy --with shapely --with fonttools --with brotli python docs/hardware/keyboard_cad.py docs/hardware
# Writes keyboard/*.stl (print orientation) and keyboard/info.json. With NIMBUS_MESH=dir also the assembled meshes for render_family.py.
# mm throughout. Plate frame: X right, Y to the back, Z up off the plate (its top at z = 0). Desk frame: the same, leaned by TILT, desk at z 0.
# Stand-in numbers, to check on the fit coupon before printing the rest: the switch (Gateron low profile, KS-33) and its stabilisers.
import math, os, sys, json
import numpy as np
from shapely import affinity
from shapely.geometry import LineString, Polygon
from shapely.ops import unary_union
from solid_kit import *
import solid_kit as kit

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
MESH = os.environ.get("NIMBUS_MESH")
U = 19.05
# ---- the layout: (legend, width in units[, kind]) ----
ROWS = [
    [("esc", 1, "esc")] + [(c, 1) for c in ("1!", "2@", "3#", "4$", "5%", "6^", "7&", "8*", "9(", "0)", "-_", "=+")] + [("delete", 2, "mod")],
    [("tab", 1.5, "mod")] + [(c, 1) for c in "QWERTYUIOP"] + [("[{", 1), ("]}", 1), ("\\|", 1.5)],
    [("caps", 1.75, "mod")] + [(c, 1) for c in "ASDFGHJKL"] + [(";:", 1), ("'\"", 1), ("return", 2.25, "go")],
    [("shift", 2, "mod")] + [(c, 1) for c in "ZXCVBNM"] + [(",<", 1), (".>", 1), ("/?", 1), ("shift", 1, "mod"), ("up", 1, "mod"), ("`~", 1, "mod")],
    [("ctrl", 1.25, "mod"), ("alt", 1.25, "mod"), ("tree", 1.25, "mod"), ("", 6.25), ("alt", 1, "mod"), ("fn", 1, "mod"), ("left", 1, "mod"), ("down", 1, "mod"), ("right", 1, "mod")],
]
SEAM = [10, 9.5, 9.75, 10, 10]    # where the top splits in each row, in units from the left: always between two keys
W, H = 15 * U, 5 * U
KEYS = []
for r, row in enumerate(ROWS):
    x = 0.0
    for key in row:
        KEYS.append({"legend": key[0], "u": key[1], "kind": key[2] if len(key) > 2 else "key", "x": (x + key[1] / 2) * U - W / 2, "y": H / 2 - (r + 0.5) * U, "row": r, "x0": x}); x += key[1]
    assert abs(x - 15) < 1e-9 and any(abs(k["x0"] - SEAM[r]) < 1e-9 for k in KEYS if k["row"] == r), "row %d is %.2f units, or its seam cuts a key" % (r, x)
# ---- the slab ----
TILT = 3.5
EDGE, WELL = 6.6, 0.8             # from the keys to the outside; from the keys to the well's wall
OW, OH, CORNER = W + 2 * EDGE, H + 2 * EDGE, 17.0
RIM, RR = 4.2, 3.6                # the rim above the plate, and how far it rolls over
PLATE, CLIP = 3.0, 1.2            # the plate, thinned to 1.2 round each switch, where its clips catch
WALL, FLOOR, GAP, FIT = 2.4, 2.0, 0.4, 0.2
H0 = 13.4                         # the plate's middle above the desk
# ---- the switch (stand-ins) ----
CUTOUT, CLEAR = 14.0, 15.3
SW_DEEP = 6.4                     # housing, pins and wiring below the plate's top
CAP_LOW, CAP_TOP, TRAVEL = 3.5, 8.6, 3.0
STAB = {2: 11.938, 2.25: 11.938, 6.25: 50.0}
# ---- the board: Pro Micro size, USB-C at one end ----
MCU_W, MCU_L, PCB, USB_W, USB_H = 18.2, 33.6, 1.6, 9.0, 3.2
tan = math.tan(math.radians(TILT))
def lean(s): return s.rotate((TILT, 0, 0)).translate((0, 0, H0))         # plate frame to desk frame
def plane(y, z): return H0 + y * tan + z / math.cos(math.radians(TILT))  # the height above the desk of plate level z, at depth y
def outline(inset): return soft_rect(OW - 2 * inset, OH - 2 * inset, CORNER - inset * 0.9)

# ---- the outer form, in the desk frame: plumb walls, a top that slopes with the plate, the body's roll-over ----
def slab(inset, zbot, top, rr, foot):
    rings = []
    for k in range(0, 9):         # tucked under at the desk, so it floats on a shadow line
        t = k / 8 * math.pi / 2; p = outline(inset + foot * (1 - math.sin(t))); rings.append(ring(p, zbot + foot * (1 - math.cos(t))))
    for k in range(0, 13):
        t = k / 12 * math.pi / 2; p = outline(inset + rr * (1 - math.cos(t))); rings.append(ring(p, plane(p[:, 1], top - rr * (1 - math.sin(t)))))
    return loft(rings)
outer = slab(0.0, 0.0, RIM, RR, 4.0)
hollow = slab(WALL, FLOOR, 30.0, 1.0, 2.4)                                # the tray's inside, open at the top
above = lean(box(-400, 400, -200, 200, -PLATE, 200)); below = lean(box(-400, 400, -200, 200, -200, -PLATE - GAP))

# ---- the top: plate, well, switch and stabiliser holes ----
def switch_hole(x, y): return box(x - CUTOUT / 2, x + CUTOUT / 2, y - CUTOUT / 2, y + CUTOUT / 2, -PLATE - 1, 1) + box(x - CLEAR / 2, x + CLEAR / 2, y - CLEAR / 2, y + CLEAR / 2, -PLATE - 1, -CLIP)
def stab_hole(x, y, off):         # Cherry's plate-mount shape, which the low-profile stabilisers share
    out = []
    for s in (-1, 1):
        cx = x + s * off
        out += [box(cx - 3.325, cx + 3.325, y - 6.77, y + 5.53, -PLATE - 1, 1), box(cx - 1.5, cx + 1.5, y - 7.97, y - 6.7, -PLATE - 1, 1),
                box(cx - 4.4, cx + 4.4, y - 7.97, y + 6.6, -PLATE - 1, -CLIP), box(min(cx, cx + s * 4.2), max(cx, cx + s * 4.2), y - 2.3, y + 0.5, -PLATE - 1, 1)]
    if off < 20: out.append(box(x - off, x + off, y - 2.3, y + 2.3, -PLATE - 1, -CLIP))
    return union(out)
holes = [switch_hole(k["x"], k["y"]) for k in KEYS] + [stab_hole(k["x"], k["y"], STAB[k["u"]]) for k in KEYS if k["u"] in STAB]
well = loft([ring(soft_rect(W + 2 * (WELL + e), H + 2 * (WELL + e), 2.6 + e), z) for e, z in ((0, 0), (0, RIM - 0.7), (0.25, RIM - 0.25), (0.8, RIM + 0.01), (0.8, 40))])
top = (outer ^ above) - lean(union([well] + holes))
# ---- screws: self-tapping M2.5 from underneath, through the base into the rim ----
SX, SY = [-110.0, -72.0, -46.0, 34.0, 60.0, 110.0], OH / 2 - 3.9
SCREWS = [(x, s * SY) for x in SX for s in (-1, 1)] + [(s * (OW / 2 - 3.9), 0.0) for s in (-1, 1)]
top = top - lean(union([cyl(x, y, -PLATE - 1, RIM - 1.5, 1.05, seg=24) for x, y in SCREWS]))
# ---- the base: a tray, its posts, the board's cradle, the USB-C hole ----
base = (outer - hollow) ^ below
posts = []
for x, y in SCREWS: posts.append(cyl(x, y, 0.4, 60, 2.7))
# props under the plate where four keys meet, clear of every switch, stabiliser and the board
PROPS = [(x * U - W / 2, H / 2 - r * U) for x, r in ((3, 1), (12, 1), (3.6, 3), (5.6, 3), (11, 3), (12.0, 4), (3.2, 2), (10.6, 2))]
for x, y in PROPS: posts.append(cyl(x, y, 0.4, 60, 1.55, seg=24))
tray = (outer ^ below)
base = base + (union(posts) ^ tray)
bolts = union([cyl(x, y, -1, 60, 1.45, seg=24) + cyl(x, y, -1, 2.0, 2.6, seg=32) for x, y in SCREWS])
base = base - bolts
Y_IN = OH / 2 - WALL                                                      # the back wall's inside
MCU_Y1 = Y_IN - 0.2; MCU_Y0 = MCU_Y1 - MCU_L; ZB = FLOOR + 1.0           # the board's back edge touches the back wall, its underside 1 off the floor
cradle = []
for s in (-1, 1):
    cradle += [box(min(s * (MCU_W / 2 + 0.1), s * (MCU_W / 2 + 1.7)), max(s * (MCU_W / 2 + 0.1), s * (MCU_W / 2 + 1.7)), MCU_Y0 + 2, MCU_Y1 - 1, FLOOR - 0.5, ZB + PCB + 0.8),
               box(min(s * (MCU_W / 2 - 1.2), s * (MCU_W / 2 + 0.2)), max(s * (MCU_W / 2 - 1.2), s * (MCU_W / 2 + 0.2)), MCU_Y0 + 2, MCU_Y1 - 1, FLOOR - 0.5, ZB)]
cradle.append(box(-5, 5, MCU_Y0 - 1.8, MCU_Y0 - 0.1, FLOOR - 0.5, ZB + PCB + 0.8))
ZU = ZB + PCB + USB_H / 2
base = base + union(cradle) - box(-MCU_W / 2, MCU_W / 2, MCU_Y1 - 4, MCU_Y1 + 0.1, ZB, ZB + 7) - slot(USB_W + 0.8, USB_H + 0.8, 20).translate((0, Y_IN - 4, ZU)) - slot(USB_W + 0.8, USB_H + 0.8, 9).translate((0, MCU_Y1 - 7, ZU)) - slot(13.0, 7.2, 20).translate((0, OH / 2 - 1.2, ZU))
PADS = [(sx * 130.0, sy * 40.0) for sx in (-1, 1) for sy in (-1, 1)]
base = base - union([cyl(x, y, -1, 1.0, 5.2) for x, y in PADS])          # a stick-on foot sits in each
# ---- the two seams ----
def cut_line(xs, g):              # everything left of a line that steps at each row
    pts = [(-400, 200)]
    for r, x in enumerate(xs): pts += [(x * U - W / 2 - g, H / 2 - r * U if r else 200), (x * U - W / 2 - g, H / 2 - (r + 1) * U if r < 4 else -200)]
    return prism(np.array(pts + [(-400, -200)])[::-1], -50, 90)
left, right = cut_line(SEAM, FIT / 2), cut_line(SEAM, -FIT / 2)
B_SEAM = [(-59.0 + W / 2) / U] * 5
bl, br = cut_line(B_SEAM, FIT / 2), cut_line(B_SEAM, -FIT / 2)
top_l, top_r = top ^ lean(left), top - lean(right)
base_l, base_r = base ^ bl, base - br

# ---- the keycaps ----
def cap_outline(u, inset, r): return soft_rect(u * U - 1.05 - 2 * inset, U - 1.05 - 2 * inset, r, 2.4, 8)
def cap_rings(u, grow=0.0, dz=0.0):
    """The outside: straight for a moment, in by 1.3, a soft shoulder, then a dish (a bar for the space) under the fingertip."""
    out = [ring(cap_outline(u, 0.0 + grow, 2.4), CAP_LOW + dz), ring(cap_outline(u, 0.05 + grow, 2.4), CAP_LOW + 0.7 + dz)]
    for k in range(0, 9):
        t = k / 8 * math.pi / 2; out.append(ring(cap_outline(u, 1.0 + grow + 1.5 * (1 - math.cos(t)), 2.8 + 0.6 * k / 8), CAP_TOP - 1.5 * (1 - math.sin(t)) + dz))
    last = cap_outline(u, 2.5 + grow, 3.4)
    for q in (0.9, 0.75, 0.6, 0.45, 0.3, 0.15, 0.02):
        p = last * (1 - (1 - q) * np.array([min(1, (U - 6) / (u * U - 6)), 1.0])) if u < 3 else last * np.array([1.0, q])
        out.append(ring(p, CAP_TOP + (-0.55 if u < 3 else 0.25) * (1 - q * q) + dz))
    return out
def arrow(d):
    p = affinity.translate(LineString([(-1.5, 0.75), (0, -0.75), (1.5, 0.75)]).buffer(0.38, 6), 0, 0)
    return affinity.rotate(p, {"down": 0, "right": 90, "up": 180, "left": 270}[d], origin=(0, 0))
def legend(k):
    s, u = k["legend"], k["u"]
    if not s: return None
    if s in ("up", "down", "left", "right"): return arrow(s)
    if s == "tree":
        import mark
        g, line = mark.geoms(7.6, 0, 0, fine=0.16); return unary_union([g, line])
    if len(s) == 2 and k["kind"] != "mod" or s == "`~": return unary_union([text(s[0], 3.3, 0, -2.6), text(s[1], 3.0, 0, 2.7)])
    if len(s) == 1: return text(s, 4.6)
    half = (u * U - 1.05) / 2 - 3.9
    if u >= 1.25: return text(s, 2.75, half if k["x0"] > 7 else -half, -3.6, align="end" if k["x0"] > 7 else "start")
    return text(s, 2.75, 0, -3.6)
CROSS = box(-2.05, 2.05, -0.67, 0.67, 0, 20) + box(-0.6, 0.6, -2.05, 2.05, 0, 20)
def keycap(k):
    u = k["u"]; solid = loft(cap_rings(u)); ceiling = CAP_TOP - 1.95
    inner = loft([ring(cap_outline(u, 1.35, 1.6), CAP_LOW - 1), ring(cap_outline(u, 1.4, 1.6), CAP_LOW + 1.2), ring(cap_outline(u, 2.6, 1.6), ceiling)])
    stems = [0.0] + ([-STAB[u], STAB[u]] if u in STAB else [])
    body = solid - inner + (union([cyl(x, 0, CAP_LOW + 0.1, CAP_TOP - 1.0, 2.8) for x in stems]) ^ solid)
    body = body - union([CROSS.translate((x, 0, CAP_LOW - 1)) ^ box(-200, 200, -20, 20, 0, ceiling + 0.1) for x in stems])
    g = legend(k); ink = None
    if g is not None:             # letters 0.35 deep that follow the dish: the same depth at the rim and in the middle
        skin = solid - loft(cap_rings(u, dz=-0.35)); ink = from_shapely(g, CAP_LOW + 1, CAP_TOP + 1) ^ skin ^ box(-200, 200, -20, 20, CAP_TOP - 1.2, 20); body = body - ink
    return body, ink
for k in KEYS: k["cap"], k["ink"] = keycap(k)

# ---- everything that shares the space, checked against everything else ----
switches = union([box(k["x"] - 6.95, k["x"] + 6.95, k["y"] - 6.95, k["y"] + 6.95, -SW_DEEP, -0.02) + box(k["x"] - 7.4, k["x"] + 7.4, k["y"] - 7.4, k["y"] + 7.4, 0.02, 2.9) for k in KEYS])
stabs = union([box(k["x"] + s * STAB[k["u"]] - 3.2, k["x"] + s * STAB[k["u"]] + 3.2, k["y"] - 6.6, k["y"] + 5.4, -4.6, 2.2) for k in KEYS if k["u"] in STAB for s in (-1, 1)])
board = box(-MCU_W / 2 + 0.1, MCU_W / 2 - 0.1, MCU_Y0, MCU_Y1, ZB + 0.02, ZB + PCB) + slot(USB_W, USB_H, 7.6).translate((0, MCU_Y1 - 6.5, ZU))
plug = slot(12.4, 6.6, 20).translate((0, OH / 2 - 1.1, ZU))
caps = lean(union([k["cap"].translate((k["x"], k["y"], 0)) for k in KEYS])); pressed = lean(union([k["cap"].translate((k["x"], k["y"], -TRAVEL)) for k in KEYS]))
apart({"top left": top_l, "top right": top_r, "base left": base_l, "base right": base_r, "switches": lean(switches), "the board": board, "a USB plug": plug})
assert clash(pressed, top) < 0.02, "a key pressed home hits the plate or the rim"
assert clash(lean(stabs), base) < 0.02, "a stabiliser hits the base"
kb = union([k["cap"].translate((k["x"], k["y"], -TRAVEL if i % 2 else 0)) for i, k in enumerate(KEYS)])
assert abs(kb.volume() - sum(k["cap"].volume() for k in KEYS)) < 0.5, "two keycaps touch"
for x, y in SCREWS: assert clash(lean(cyl(x, y, -PLATE, RIM - 1.5, 1.8)), lean(well)) < 0.01, "a screw breaks into the well"
# ---- 8 x 8 matrix: 16 pins for 64 keys, each wire a short run ----
for i, k in enumerate(KEYS): k["col"], k["line"] = i % 8, i // 8
assert len(KEYS) == 64 and len({(k["col"], k["line"]) for k in KEYS}) == 64

# ---- print: the top on the plate's underside, the base on its floor, the caps on their skirts, all flat with no support outside the ports ----
unlean = lambda s: s.translate((0, 0, -H0)).rotate((-TILT, 0, 0))
same = lambda s: s
def tray_of(pick):                # caps laid out in rows on one bed
    out, inks, x, y = [], [], 0.0, 0.0
    for k in sorted(pick, key=lambda k: -k["u"]):
        w = k["u"] * U
        if x + w > 250: x, y = 0.0, y + U + 1
        out.append(k["cap"].translate((x + w / 2, y, 0))); inks += [k["ink"].translate((x + w / 2, y, 0))] if k["ink"] else []; x += w + 1
    return union(out)
coupon_k = next(k for k in KEYS if k["legend"] == "shift")
coupon = unlean(top) ^ box(coupon_k["x"] - 1.0 * U, coupon_k["x"] + 2.0 * U, coupon_k["y"] - U / 2, coupon_k["y"] + U / 2, -PLATE, 0)
parts = {"top_left": (top_l, unlean), "top_right": (top_r, unlean), "base_left": (base_l, same), "base_right": (base_r, same),
         "caps_light_set": (tray_of([k for k in KEYS if k["kind"] == "key"]), same), "caps_dark_set": (tray_of([k for k in KEYS if k["kind"] == "mod"]), same),
         "cap_esc": (next(k["cap"] for k in KEYS if k["kind"] == "esc"), same),
         "cap_return": (next(k["cap"] for k in KEYS if k["kind"] == "go"), same), "fit_coupon": (coupon, same)}
rep = export(parts, os.path.join(OUT, "keyboard"))
b = (top + base).bounding_box(); cb = caps.bounding_box()
info = {"overall": [round(b[3] - b[0], 1), round(b[4] - b[1], 1), round(cb[5], 1)], "front_height": round(plane(-H / 2, CAP_TOP), 1), "keys": len(KEYS), "pitch": U, "tilt": TILT, "parts": rep,
        "screws_m25": len(SCREWS), "cutout": CUTOUT, "clip": CLIP, "matrix": [[next(k["legend"] or "space" for k in KEYS if k["line"] == l and k["col"] == c) for c in range(8)] for l in range(8)],
        "caps": {str(u): sum(k["u"] == u for k in KEYS) for u in sorted({k["u"] for k in KEYS})}}
json.dump(info, open(os.path.join(OUT, "keyboard", "info.json"), "w"), indent=1)
print("keyboard", info["overall"], "front", info["front_height"])
if MESH:
    os.makedirs(MESH, exist_ok=True)
    pick = lambda kind: lean(union([k["cap"].translate((k["x"], k["y"], 0)) for k in KEYS if k["kind"] == kind]))
    inks = lambda kinds: lean(union([k["ink"].translate((k["x"], k["y"], 0)) for k in KEYS if k["ink"] and k["kind"] in kinds]))
    for n, s in {"kb_top_l": top_l, "kb_top_r": top_r, "kb_base_l": base_l, "kb_base_r": base_r, "kb_key": pick("key"), "kb_mod": pick("mod"), "kb_go": pick("go"), "kb_esc": pick("esc"), "kb_key_ink": inks(("key",)), "kb_mod_ink": inks(("mod",)), "kb_go_ink": inks(("go",)), "kb_esc_ink": inks(("esc",)), "kb_switches": lean(switches)}.items():
        write_stl(s, os.path.join(MESH, n + ".stl"))
print("ok")
