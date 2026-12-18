# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# Nimbus, its keyboard and its mouse, rendered from the real CAD meshes in Cycles with no window. Cool white on cool white.
#   python render_family.py MESHDIR OUT.png VIEW [WIDTH] [SAMPLES]      (a Python with Blender's bpy module)
# MESHDIR holds what the three CAD scripts write with NIMBUS_MESH=dir.
import json, math, os, sys
import bpy
from mathutils import Vector, Matrix
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from render_kit import lin
mesh_dir, out, view = sys.argv[1:4]; W = int(sys.argv[4]) if len(sys.argv) > 4 else 960; SAMPLES = int(sys.argv[5]) if len(sys.argv) > 5 else 32
S = 0.01                          # 1 unit = 100 mm
VIEWS = {  # camera, target (mm), lens, height over width
    "family": ((-430, -900, 560), (28, -70, 72), 70, 0.625), "front": ((0, -1050, 300), (30, -60, 80), 75, 0.6), "rear": ((-470, 760, 430), (0, 20, 85), 75, 0.7),
    "keyboard": ((-200, -560, 330), (-6, -165, 8), 70, 0.6), "mouse": ((60, -400, 190), (222, -165, 14), 80, 0.7), "top": ((20, -110, 1300), (20, -80, 0), 75, 0.7)}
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
M = {"white": mat("white", (236, 238, 241), 0.48, 0.4, 0.06, bump=0.05), "cap": mat("cap", (240, 241, 243), 0.42, 0.45, 0.05), "grey": mat("grey", (196, 202, 210), 0.42, 0.45), "blue": mat("blue", (0, 98, 204), 0.38, 0.5),
     "ink": mat("ink", (30, 32, 36), 0.5, 0.4), "glass": mat("glass", (10, 11, 13), 0.05, 0.5, coat=1.0), "paper": mat("paper", (245, 247, 250), 0.5), "dark": mat("dark", (46, 49, 54), 0.6, 0.3), "port": mat("port", (120, 124, 130), 0.35, 0.6)}
USE = {"front_shell": "white", "back_cover": "white", "bay_plate": "white", "tree_inlay": "ink", "line_inlay": "blue", "glass": "glass", "module": "ink", "driver": "ink", "sdliner": "ink", "ports": "port", "board": "dark",
       "kb_top_l": "white", "kb_top_r": "white", "kb_base_l": "white", "kb_base_r": "white", "kb_white": "cap", "kb_grey": "grey", "kb_blue": "blue", "kb_ink": "ink", "kb_paper": "paper", "kb_switches": "dark",
       "ms_base": "white", "ms_palm": "white", "ms_left": "white", "ms_right": "white", "ms_wheel": "dark", "ms_tree": "ink", "ms_line": "blue"}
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
me.materials.append(mat("sweep", (214, 219, 226), 0.7, 0.2))
def area(size, power, loc, target, col=(1, 1, 1)):
    d = bpy.data.lights.new("a", "AREA"); d.shape = "RECTANGLE"; d.size, d.size_y = size; d.energy = power; d.color = col; o = bpy.data.objects.new("a", d); sc.collection.objects.link(o)
    o.location = loc; o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
area((7, 5), 620, (-6, flip * -3.5, 9), (0, flip * -0.5, 0.5), (1.0, 0.985, 0.96)); area((3, 7), 190, (9, flip * -2, 4.5), (0, 0, 0.6), (0.93, 0.96, 1.0)); area((8, 2), 160, (0, flip * 5, 6), (0, 0, 1))
wd = bpy.data.worlds.new("w"); wd.use_nodes = True; sc.world = wd; bg = next(n for n in wd.node_tree.nodes if n.type == "BACKGROUND"); bg.inputs["Color"].default_value = (0.86, 0.9, 0.96, 1); bg.inputs["Strength"].default_value = 0.32
loc, target, lens, hw = VIEWS[view]
cd = bpy.data.cameras.new("c"); cd.lens = lens; cd.clip_end = 200; cam = bpy.data.objects.new("c", cd); sc.collection.objects.link(cam); sc.camera = cam
cam.location = Vector(loc) * S; cam.rotation_euler = (Vector(target) * S - cam.location).to_track_quat("-Z", "Y").to_euler()
sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = SAMPLES; sc.cycles.use_denoising = True; sc.cycles.max_bounces = 6
sc.render.threads_mode = "FIXED"; sc.render.threads = int(os.environ.get("THREADS", 3)); sc.render.resolution_x, sc.render.resolution_y = W, round(W * hw)
sc.view_settings.view_transform = "AgX"; sc.view_settings.look = "AgX - Medium High Contrast"; sc.view_settings.exposure = float(os.environ.get("EXPOSURE", 0.35))
sc.render.filepath = os.path.abspath(out); bpy.ops.render.render(write_still=True)
