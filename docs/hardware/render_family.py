# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# Nimbus, its keyboard and its mouse, rendered from the real CAD meshes in Cycles with no window. The computer and the mouse
# are the brand's silver; the colour is on the keys (COLOURS picks a set, all of it brand tokens).
#   python render_family.py MESHDIR OUT.png VIEW [WIDTH] [SAMPLES]      (a Python with Blender's bpy module)
# MESHDIR holds what the three CAD scripts write with NIMBUS_MESH=dir.
# VIEW desk is the landing's hero (also needs Pillow): SCREEN=(landing/hero/desktop.webp as a PNG) ... desk 2400 64 writes
# OUT.webp, the page's landing/hero/desk.webp. The page places its film on the screen by the SCREEN numbers it prints.
import json, math, os, re, sys
import bpy
from mathutils import Vector, Matrix
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from render_kit import lin
mesh_dir, out, view = sys.argv[1:4]; W = int(sys.argv[4]) if len(sys.argv) > 4 else 960; SAMPLES = int(sys.argv[5]) if len(sys.argv) > 5 else 32
S = 0.01                          # 1 unit = 100 mm
VIEWS = {  # camera, target (mm), lens, height over width
    "family": ((-400, -1000, 560), (42, -84, 62), 68, 0.625), "front": ((0, -1050, 300), (30, -60, 80), 75, 0.6), "rear": ((-470, 760, 430), (0, 20, 85), 75, 0.7),
    "desk": ((0, -1000, 520), (0, -84, 70), 64, 0.64),
    "keyboard": ((-210, -620, 370), (2, -168, 4), 60, 0.6), "mouse": ((60, -400, 190), (222, -165, 14), 80, 0.7), "foot": ((-470, -1050, 520), (0, 4, 82), 54, 1 / 3), "top": ((20, -110, 1300), (20, -80, 0), 75, 0.7)}
PLACE = {"kb_": ((0, -165, 0), 0), "ms_": ((216, -165, 0), 0)}
if view == "desk": PLACE["ms_"] = ((198, -112, 0), 0)   # in beside the computer, so the screen can be drawn large
bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene
def mat(name, rgb, rough, spec=0.5, sss=0.0, coat=0.0, bump=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; b = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    b.inputs["Base Color"].default_value = lin(rgb); b.inputs["Roughness"].default_value = rough; b.inputs["Specular IOR Level"].default_value = spec; b.inputs["Coat Weight"].default_value = coat
    if sss: b.inputs["Subsurface Weight"].default_value = sss; b.inputs["Subsurface Radius"].default_value = (.02, .02, .02); b.inputs["Subsurface Scale"].default_value = 1.0
    if bump:                      # the faint tooth of a bead-blasted or matte-printed surface
        n = nt.nodes.new("ShaderNodeTexNoise"); n.inputs["Scale"].default_value = 260; p = nt.nodes.new("ShaderNodeBump"); p.inputs["Strength"].default_value = bump; p.inputs["Distance"].default_value = 0.002
        nt.links.new(n.outputs["Fac"], p.inputs["Height"]); nt.links.new(p.outputs["Normal"], b.inputs["Normal"])
    return m
# ---- colour: every one is a brand token (docs/brand/tokens.css), named as it is there ----
TOK = {n: tuple(int(h[i:i + 2], 16) for i in (0, 2, 4)) for n, h in re.findall(r"--([a-z-]+):\s*#([0-9a-fA-F]{6})", open(os.path.join(HERE, "..", "brand", "tokens.css")).read().split("@media")[0])}
TOK["night"] = (0x4D, 0xA3, 0xFF)   # the accent on dark
#          shell, light keys, their letters, dark keys, their letters, return, its letters, esc, its letters, wheel, tree, line, sweep
SETS = {"dusk": "silver splash window-ink wallpaper bg ochre fg soil fg window-ink window-ink trunk-quiet splash", "grove": "silver splash window-ink sage bg accent bg ochre fg window-ink window-ink trunk-quiet splash"}     # the computer and the mouse stay silver; the colour is on the keys
C = dict(zip("shell key key_ink mod mod_ink go go_ink esc esc_ink wheel tree line sweep".split(), SETS[os.environ.get("COLOURS", "dusk")].split()))
M = {k: mat(k, TOK[v], 0.46 if k in ("shell", "wheel") else 0.42, 0.42, 0.03 if k == "key" else 0.0, bump=0.05 if k == "shell" else 0.0) for k, v in C.items()}
M.update({"ink": mat("ink", (30, 32, 36), 0.5, 0.4), "glass": mat("glass", (10, 11, 13), 0.05, 0.5, coat=1.0), "dark": mat("dark", (40, 42, 46), 0.6, 0.3), "port": mat("port", (120, 124, 130), 0.35, 0.6)})
USE = {"front_shell": "shell", "back_cover": "shell", "bay_plate": "shell", "tree_inlay": "tree", "line_inlay": "line", "glass": "glass", "module": "ink", "driver": "ink", "sdliner": "ink", "ports": "port", "board": "dark",
       "kb_top_l": "shell", "kb_top_r": "shell", "kb_base_l": "shell", "kb_base_r": "shell", "kb_switches": "dark", **{"kb_" + k: k for k in ("key", "mod", "go", "esc", "key_ink", "mod_ink", "go_ink", "esc_ink")},
       "ms_base": "shell", "ms_palm": "shell", "ms_left": "shell", "ms_right": "shell", "ms_wheel": "wheel", "ms_tree": "tree", "ms_line": "line"}
for f in sorted(os.listdir(mesh_dir)):
    n, ext = os.path.splitext(f)
    if ext != ".stl" or n not in USE: continue
    bpy.ops.wm.stl_import(filepath=os.path.join(mesh_dir, f)); o = bpy.context.selected_objects[0]; o.name = n
    (loc, turn) = next((v for k, v in PLACE.items() if n.startswith(k)), ((0, 0, 0), 0))
    o.data.transform(Matrix.Scale(S, 4) @ Matrix.Translation(loc) @ Matrix.Rotation(math.radians(turn), 4, "Z"))
    o.data.materials.clear(); o.data.materials.append(M[USE[n]]); bpy.context.view_layer.objects.active = o
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(24))
mj = os.path.join(mesh_dir, "meshes.json")
if os.path.exists(mj):            # the desktop on the lit part of the glass
    q = [Vector(c) * S for c in json.load(open(mj))["screen"]]; me = bpy.data.meshes.new("screen"); me.from_pydata(q, [], [(0, 1, 2, 3)]); uv = me.uv_layers.new(name="uv")
    for i, c in enumerate(((0, 0), (1, 0), (1, 1), (0, 1))): uv.data[i].uv = c
    s = bpy.data.objects.new("screen", me); sc.collection.objects.link(s); m = bpy.data.materials.new("screen"); m.use_nodes = True; nt = m.node_tree
    b = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"); t = nt.nodes.new("ShaderNodeTexImage"); t.image = bpy.data.images.load(os.environ.get("SCREEN", os.path.join(HERE, "nimbus", "nimbus-desktop.png")))
    b.inputs["Base Color"].default_value = (0, 0, 0, 1); b.inputs["Roughness"].default_value = 0.08; b.inputs["Coat Weight"].default_value = 0.4
    nt.links.new(t.outputs["Color"], b.inputs["Emission Color"]); b.inputs["Emission Strength"].default_value = 0.95; me.materials.append(m)
# a seamless cool sweep
prof = [(-40, 0), (9, 0)] + [(9 + 7 * math.sin(a), 7 - 7 * math.cos(a)) for a in (k * math.pi / 2 / 16 for k in range(1, 17))] + [(16, 40)]
flip = -1 if view == "rear" else 1
v = [(x, flip * y, z) for y, z in prof for x in (-60, 60)]; me = bpy.data.meshes.new("sweep"); me.from_pydata(v, [], [(2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2) for i in range(len(prof) - 1)]); sw = bpy.data.objects.new("sweep", me); sc.collection.objects.link(sw)
for p in me.polygons: p.use_smooth = True
me.materials.append(mat("floor", TOK[C["sweep"]], 0.75, 0.15))
if view == "foot":                # the landing's footer: the computer alone and its shadow, on transparency
    sw.is_shadow_catcher = True; sc.render.film_transparent = True; sc.render.image_settings.color_mode = "RGBA"
    for o in [o for o in sc.objects if o.name.startswith(("kb_", "ms_"))]: bpy.data.objects.remove(o)
if view == "desk":                # the landing's hero: the whole set and a bare Pi 4, shadows only, on transparency
    sw.is_shadow_catcher = True; sc.render.film_transparent = True; sc.render.image_settings.color_mode = "RGBA"
    alu, pcb, chip = mat("alu", (168, 172, 180), 0.32, 0.5), mat("mesh_", (96, 100, 108), 0.55, 0.4), mat("chip", (34, 36, 40), 0.45, 0.4)
    blue = mat("led", TOK["accent"], 0.4, 0.5)
    def done(o, m, bev=0.0):
        o.data.materials.append(m)
        if bev:
            bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
            mod = o.modifiers.new("b", "BEVEL"); mod.width = bev * S; mod.segments, mod.harden_normals = 10, True   # flat faces stay flat
        bpy.context.view_layer.objects.active = o; bpy.ops.object.shade_smooth_by_angle(angle=math.radians(35)); return o
    def box(x, y, z, w, d, h, m, bev=0.0):     # mm on the desk, sitting at height z
        bpy.ops.mesh.primitive_cube_add(size=1, location=(x * S, y * S, (z + h / 2) * S)); o = bpy.context.object; o.scale = (w * S, d * S, h * S); return done(o, m, bev)
    def rod(x, y, z, r, h, m, bev=0.0, axis="z"):
        rot = {"z": (0, 0, 0), "y": (math.pi / 2, 0, 0), "x": (0, math.pi / 2, 0)}[axis]
        bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=r * S, depth=h * S, location=(x * S, y * S, z * S), rotation=rot); return done(bpy.context.object, m, bev)
    def ball(x, y, z, r, m):
        bpy.ops.mesh.primitive_uv_sphere_add(segments=64, ring_count=32, radius=r * S, location=(x * S, y * S, z * S)); return done(bpy.context.object, m)
    # the Pi 4 in its case, a fan in the lid
    px, py = -190, -80
    box(px, py, 2, 96, 66, 30, M["shell"], 7)
    for dy in (-19, -1, 18): box(px + 47.5, py + dy, 9, 2, 14, 14, chip)
    for dx, w in ((-31, 9), (-16, 7), (-3, 7)): box(px + dx, py - 33, 12, w, 2, 4, chip)
    fx = px - 12
    rod(fx, py, 32.2, 23, 0.6, chip)
    for i in range(7):
        a_ = i * 2 * math.pi / 7; o = box(fx + 11 * math.cos(a_), py + 11 * math.sin(a_), 32.6, 16, 6, 0.8, alu, 0.3); o.rotation_euler = (0, 0, a_ + 0.45)
    rod(fx, py, 34, 6, 2.4, M["shell"], 0.8)
    for r in (15, 23.5):
        bpy.ops.mesh.primitive_torus_add(location=(fx * S, py * S, 35.4 * S), major_radius=r * S, minor_radius=1.0 * S, major_segments=72); done(bpy.context.object, M["shell"])
    box(px + 33, py - 20, 32, 4, 4, 1, blue)
    for i in range(5): box(px + 19 + 5.5 * i, py + 9, 31.6, 2, 26, 0.7, chip, 0.3)      # vents beside the fan
    # two desk speakers
    for x in (-158, 158):
        box(x, 12, 0, 62, 62, 108, M["shell"], 14)
        rod(x, -19.5, 40, 23, 2, alu, 0.8, "y"); rod(x, -21, 40, 18, 2, chip, 0.8, "y"); ball(x, -20, 40, 7, pcb)
        rod(x, -19.5, 83, 12, 2, alu, 0.8, "y"); rod(x, -21, 83, 8, 2, chip, 0.6, "y")
        for z_, R_, r_ in ((40, 18.5, 2.4), (83, 8.6, 1.3)):                   # the rubber rings the cones hang in
            bpy.ops.mesh.primitive_torus_add(location=(x * S, -21.6 * S, z_ * S), rotation=(math.pi / 2, 0, 0), major_radius=R_ * S, minor_radius=r_ * S, major_segments=72); done(bpy.context.object, chip)
    # a Yeti microphone on its yoke, behind the mouse; sized to stay inside the picture
    yx, yy = 232, 4
    yk, ym, yc = mat("yeti", (24, 25, 28), 0.36, 0.5, coat=0.2), mat("yeti_mesh", (60, 63, 70), 0.3, 0.55), mat("yeti_core", (6, 6, 8), 0.6, 0.2)   # it is a black one
    rod(yx, yy, 6, 38, 12, yk, 4)
    rod(yx, yy, 24, 8, 26, yk, 1)
    box(yx, yy, 34, 72, 13, 8, yk, 3)
    for s_ in (-1, 1): box(yx + s_ * 32, yy, 36, 7, 13, 62, yk, 3); rod(yx + s_ * 35, yy, 90, 7, 7, ym, 1.5, "x")
    rod(yx, yy, 80, 26, 74, yk, 3)
    rod(yx, yy, 127, 26, 20, yc, 0.5); ball(yx, yy, 137, 26, yc)          # the dark capsule behind the mesh
    def hoop(x, y, z, R, r, m, rx=0.0, rz=0.0):
        bpy.ops.mesh.primitive_torus_add(location=(x * S, y * S, z * S), rotation=(rx, 0, rz), major_radius=R * S, minor_radius=r * S, major_segments=72, minor_segments=8); done(bpy.context.object, m)
    for z in (117, 122, 127, 132, 137): hoop(yx, yy, z, 27, 0.75, ym)
    for f_ in (20, 39, 57, 73): hoop(yx, yy, 137 + 27 * math.sin(math.radians(f_)), 27 * math.cos(math.radians(f_)), 0.6, ym)
    for i in range(32): rod(yx + 27 * math.cos(i * math.pi / 16), yy + 27 * math.sin(i * math.pi / 16), 127, 0.55, 20, ym)
    for i in range(16): hoop(yx, yy, 137, 27, 0.55, ym, math.pi / 2, i * math.pi / 16)
    hoop(yx, yy, 116, 27, 1.6, ym); hoop(yx, yy, 45, 24.6, 1.6, ym)
    rod(yx, yy - 26, 94, 8, 4, ym, 1.5, "y"); rod(yx, yy - 26, 68, 4.5, 3, ym, 1, "y"); ball(yx, yy - 26, 108, 2.2, blue)
# LAYER=rest is the desk without the mouse, LAYER=mouse the mouse and its shadow alone: the page moves it with the cursor
if view == "desk" and os.environ.get("LAYER"):
    for o in [o for o in sc.objects if o.type == "MESH" and o != sw and o.name.startswith("ms_") != (os.environ["LAYER"] == "mouse")]: bpy.data.objects.remove(o)
def area(size, power, loc, target, col=(1, 1, 1)):
    d = bpy.data.lights.new("a", "AREA"); d.shape = "RECTANGLE"; d.size, d.size_y = size; d.energy = power; d.color = col; o = bpy.data.objects.new("a", d); sc.collection.objects.link(o)
    o.location = loc; o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
area((4.5, 3.5), 640, (-6, flip * -3.0, 9), (0, flip * -0.5, 0.5), (1.0, 0.985, 0.965)); area((9, 5), 90, (1, flip * -9, 5), (0, 0, 0.8), (0.97, 0.98, 1.0)); area((14, 5), 620 if view == "rear" else 430, (2, flip * 6, 9), (1, flip * 8, 0)); area((3, 7), 190, (9, flip * -2, 4.5), (0, 0, 0.6), (0.93, 0.96, 1.0)); area((8, 2), 160, (0, flip * 5, 6), (0, 0, 1))
wd = bpy.data.worlds.new("w"); wd.use_nodes = True; sc.world = wd; bg = next(n for n in wd.node_tree.nodes if n.type == "BACKGROUND"); bg.inputs["Color"].default_value = (0.86, 0.9, 0.96, 1); bg.inputs["Strength"].default_value = 0.32
loc, target, lens, hw = VIEWS[view]
cd = bpy.data.cameras.new("c"); cd.lens = lens; cd.clip_end = 200; cam = bpy.data.objects.new("c", cd); sc.collection.objects.link(cam); sc.camera = cam
cam.location = Vector(loc) * S; cam.rotation_euler = (Vector(target) * S - cam.location).to_track_quat("-Z", "Y").to_euler()
if view == "desk":                # square to the leaning screen, so it lands as a plain rectangle; the lens shifts to the set instead
    cam.rotation_euler = (math.radians(80), 0, 0); bpy.context.view_layer.update()
    t = cam.matrix_world.inverted() @ (Vector(target) * S); cd.shift_x, cd.shift_y = t.x / -t.z * lens / 36, t.y / -t.z * lens / 36
sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = SAMPLES; bpy.context.view_layer.update(); sc.cycles.use_denoising = True; sc.cycles.max_bounces = 6
sc.render.threads_mode = "FIXED"; sc.render.threads = int(os.environ.get("THREADS", 3)); sc.render.resolution_x, sc.render.resolution_y = W, round(W * hw)
sc.view_settings.view_transform = "Khronos PBR Neutral"; sc.view_settings.exposure = float(os.environ.get("EXPOSURE", 0.0))      # keeps a brand colour the colour it is
if view == "desk":                # where the screen landed, in fractions of the picture from its top left, for the page
    from bpy_extras.object_utils import world_to_camera_view
    bpy.context.view_layer.update(); p = [world_to_camera_view(sc, cam, c) for c in q]; k = W / 2400
    l, t, r, b = min(v.x for v in p) * W, (1 - max(v.y for v in p)) * sc.render.resolution_y, max(v.x for v in p) * W, (1 - min(v.y for v in p)) * sc.render.resolution_y
    print("SCREEN left %.2f%% top %.2f%% width %.2f%% height %.2f%%" % ((l - 40 * k) / (23.2 * k), (t - 137 * k) / (13.29 * k), (r - l) / (23.2 * k), (b - t) / (13.29 * k)))
if view == "desk" and os.environ.get("LAYER") == "mouse":   # its layer is empty but for one corner: render only that, and its shadow's room
    from bpy_extras.object_utils import world_to_camera_view
    bpy.context.view_layer.update()
    pts = [world_to_camera_view(sc, cam, o.matrix_world @ Vector(c)) for o in sc.objects if o.name.startswith("ms_") for c in o.bound_box]
    sc.render.use_border, sc.render.use_crop_to_border = True, False
    sc.render.border_min_x, sc.render.border_max_x = max(0, min(v.x for v in pts) - .06), min(1, max(v.x for v in pts) + .1)
    sc.render.border_min_y, sc.render.border_max_y = max(0, min(v.y for v in pts) - .06), min(1, max(v.y for v in pts) + .12)
sc.render.filepath = os.path.abspath(out); bpy.ops.render.render(write_still=True)
if view == "desk":                # trimmed to the set, the shadow catcher's faint haze dropped and its sides faded; the hardware never is
    from PIL import Image, ImageChops, ImageDraw, ImageFilter
    im = Image.open(sc.render.filepath); k = im.width / 2400; box = [round(v * k) for v in (40, 137, 2360, 1466)]; im = im.crop(box)
    a = im.getchannel("A").point(lambda v: 0 if v < 14 else v if v > 200 else int((v - 14) * 200 / 186))
    m = Image.new("L", im.size, 0); ImageDraw.Draw(m).rectangle((round(150 * k), 0, im.width - round(151 * k), im.height - 1), fill=255); m = m.filter(ImageFilter.GaussianBlur(50 * k))
    im.putalpha(Image.composite(a, ImageChops.multiply(a, m), a.point(lambda v: 255 if v > 240 else 0)))
    im.save(os.path.splitext(sc.render.filepath)[0] + ".webp", quality=84, method=6)
