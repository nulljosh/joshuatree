# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# Nimbus, its keyboard and its mouse, rendered from the real CAD meshes in Cycles with no window. The computer and the mouse
# are the brand's silver; the colour is on the keys (COLOURS picks a set, all of it brand tokens).
#   python render_family.py MESHDIR OUT.png VIEW [WIDTH] [SAMPLES]      (a Python with Blender's bpy module)
# MESHDIR holds what the three CAD scripts write with NIMBUS_MESH=dir.
import json, math, os, re, sys
import bpy
from mathutils import Vector, Matrix
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from render_kit import lin
mesh_dir, out, view = sys.argv[1:4]; W = int(sys.argv[4]) if len(sys.argv) > 4 else 960; SAMPLES = int(sys.argv[5]) if len(sys.argv) > 5 else 32
S = 0.01                          # 1 unit = 100 mm
VIEWS = {  # camera, target (mm), lens, height over width
    "family": ((-400, -1000, 560), (42, -84, 62), 68, 0.625), "front": ((0, -1050, 300), (30, -60, 80), 75, 0.6), "rear": ((-470, 760, 430), (0, 20, 85), 75, 0.7),
    "keyboard": ((-210, -620, 370), (2, -168, 4), 60, 0.6), "mouse": ((60, -400, 190), (222, -165, 14), 80, 0.7), "foot": ((-470, -1050, 520), (0, 4, 82), 54, 1 / 3), "top": ((20, -110, 1300), (20, -80, 0), 75, 0.7)}
PLACE = {"kb_": ((0, -165, 0), 0), "ms_": ((216, -165, 0), 0)}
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
def area(size, power, loc, target, col=(1, 1, 1)):
    d = bpy.data.lights.new("a", "AREA"); d.shape = "RECTANGLE"; d.size, d.size_y = size; d.energy = power; d.color = col; o = bpy.data.objects.new("a", d); sc.collection.objects.link(o)
    o.location = loc; o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
area((4.5, 3.5), 640, (-6, flip * -3.0, 9), (0, flip * -0.5, 0.5), (1.0, 0.985, 0.965)); area((9, 5), 90, (1, flip * -9, 5), (0, 0, 0.8), (0.97, 0.98, 1.0)); area((14, 5), 620 if view == "rear" else 430, (2, flip * 6, 9), (1, flip * 8, 0)); area((3, 7), 190, (9, flip * -2, 4.5), (0, 0, 0.6), (0.93, 0.96, 1.0)); area((8, 2), 160, (0, flip * 5, 6), (0, 0, 1))
wd = bpy.data.worlds.new("w"); wd.use_nodes = True; sc.world = wd; bg = next(n for n in wd.node_tree.nodes if n.type == "BACKGROUND"); bg.inputs["Color"].default_value = (0.86, 0.9, 0.96, 1); bg.inputs["Strength"].default_value = 0.32
loc, target, lens, hw = VIEWS[view]
cd = bpy.data.cameras.new("c"); cd.lens = lens; cd.clip_end = 200; cam = bpy.data.objects.new("c", cd); sc.collection.objects.link(cam); sc.camera = cam
cam.location = Vector(loc) * S; cam.rotation_euler = (Vector(target) * S - cam.location).to_track_quat("-Z", "Y").to_euler()
sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = SAMPLES; bpy.context.view_layer.update(); sc.cycles.use_denoising = True; sc.cycles.max_bounces = 6
sc.render.threads_mode = "FIXED"; sc.render.threads = int(os.environ.get("THREADS", 3)); sc.render.resolution_x, sc.render.resolution_y = W, round(W * hw)
sc.view_settings.view_transform = "Khronos PBR Neutral"; sc.view_settings.exposure = float(os.environ.get("EXPOSURE", 0.0))      # keeps a brand colour the colour it is
sc.render.filepath = os.path.abspath(out); bpy.ops.render.render(write_still=True)
