"""Grit's panel, rendered in Blender 5.x (Cycles).

    python tools/panel_paint.py
    blender -b -P tools/render_plates.py -- --all [--draft]
    blender -b -P tools/render_plates.py -- --page main [--page vinyl ...] [--draft]

Writes tools/chassis/plate_<page>.png, plate_<page>_on.png (the same page with every grey key lit) and pointer.json. The
normal build never runs Blender: the plates are checked in. All geometry is original; positions come from panel_geom.py.
"""
import json
import math
import random
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import panel_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
WANT = [p.id for p in G.PAGES] if "--all" in ARGS else [b for a, b in zip(ARGS, ARGS[1:]) if a == "--page"]
OUT = TOOLS / "chassis"
T = math.radians(G.TILT)
ST, CT = math.sin(T), math.cos(T)
Z = G.PANEL_Z
EXPOSURE = 0.50


def wx(px):
    return (px - G.W / 2.0) / G.PPU


def wy(py, z):
    return ((G.H / 2.0 - py) / G.PPU - z * ST) / CT


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def setup_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48 if DRAFT else 96
    scene.cycles.use_denoising = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(dev.type == backend for dev in prefs.devices):
                for dev in prefs.devices:
                    dev.use = dev.type == backend
                scene.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    scene.render.resolution_x, scene.render.resolution_y = G.W, G.H
    scene.render.resolution_percentage = 100
    scene.render.image_settings.color_mode = "RGB"
    scene.world = bpy.data.worlds.new("Studio")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.60, 0.62, 0.66, 1)
    scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = EXPOSURE
    return scene


def material(name, color, metal=0.0, rough=0.4, coat=0.0, spec=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.10
    if spec is not None:
        p.inputs["Specular IOR Level"].default_value = spec
    return m


def grain(m, scale, strength):
    nt = m.node_tree
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = scale
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = 0.01
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], nt.nodes["Principled BSDF"].inputs["Normal"])
    return m


def projected(m, picture, x0, y0, w, h, z, top_only=None, emit=0.0):
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (G.PPU / w, G.PPU * CT / h, 1)
    mp.inputs["Location"].default_value = ((G.W / 2.0 - x0) / w, 1.0 - (G.H / 2.0 - y0) / h + z * ST * G.PPU / h, 0)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(OUT / picture))
    tex.extension = "EXTEND"
    tex.interpolation = "Cubic"
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
    out = tex.outputs["Color"]
    if top_only is not None:
        sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        top = nt.nodes.new("ShaderNodeMapRange")
        top.inputs["From Min"].default_value, top.inputs["From Max"].default_value = 0.55, 0.90
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value = (*top_only, 1)
        nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
        nt.links.new(sep.outputs["Z"], top.inputs["Value"])
        nt.links.new(top.outputs["Result"], mix.inputs["Factor"])
        nt.links.new(out, mix.inputs["B"])
        out = mix.outputs["Result"]
    nt.links.new(out, bsdf.inputs["Base Color"])
    if emit:
        nt.links.new(out, bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emit
    return m


def finish(o, name, mat, bevel=0.0, segments=4):
    o.name = name
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments = bevel, segments
        normal = o.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return o


def box(name, loc, dims, mat, bevel=0.03, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def slab(name, x0, y0, x1, y1, z1, h, mat, bevel=0.03, segments=4):
    ya, yb = wy(y0, z1), wy(y1, z1)
    return box(name, (wx((x0 + x1) / 2.0), (ya + yb) / 2.0, z1 - h / 2.0),
               ((x1 - x0) / G.PPU, ya - yb, h), mat, bevel, segments)


def lathe(scene, name, x, y, z0, profile, mat, flutes=0, depth=0.0, seg=200):
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.6 if flutes else 0.0
            r = rf * (1.0 - depth * kw * g)
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def lights():
    def area(name, loc, power, color, size, height, aim=(0, 0, 0.3)):
        bpy.ops.object.light_add(type="AREA", location=loc)
        o = bpy.context.object
        o.name = name
        o.rotation_euler = (Vector(aim) - o.location).to_track_quat("-Z", "Y").to_euler()
        o.data.energy, o.data.color = power, color
        o.data.shape = "RECTANGLE"
        o.data.size, o.data.size_y = size, height
    area("Key softbox", (-8, 6, 15), 760, (1.0, 0.985, 0.96), 14, 8)
    area("Front fill", (2, -12, 9), 260, (1.0, 0.99, 0.98), 14, 4)
    area("Right edge", (12, 2, 7), 200, (0.92, 0.96, 1.0), 4, 8)
    area("Back strip", (0, 10, 7), 220, (1.0, 0.98, 0.95), 13, 1.2)


def camera(scene, x, y, z, units):
    bpy.ops.object.camera_add(location=(x, y - ST * 40, z + CT * 40), rotation=(T, 0, 0))
    cam = bpy.context.object
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = units
    cam.data.clip_end = 500
    scene.camera = cam


def render_page(page, lit):
    scene = setup_scene()
    PANEL = srgb(G.PAINT)
    black = material("Knob black", (0.016, 0.016, 0.018), 0.0, 0.36, 0.15)
    captop = material("Knob cap", srgb((30, 30, 33)), 0.0, 0.46, 0.0, 0.35)
    grip = material("Knob grip", srgb((150, 153, 159)), 0.0, 0.42, 0.10)
    collar = material("Collar", (0.55, 0.55, 0.56), 1.0, 0.34)
    bezel = material("Bezel", (0.016, 0.016, 0.018), 0.0, 0.40, 0.15)
    rim = material("Window rim", (0.012, 0.012, 0.013), 0.0, 0.30, 0.3)
    slot = material("Slot", (0.002, 0.002, 0.003), 0.0, 0.8)
    glass = material("Readout glass", (0.004, 0.012, 0.007), 0.0, 0.45, 0.0, 0.10)
    lens = material("LCD glass", (0.004, 0.004, 0.004), 0.0, 0.45, 0.0, 0.05)
    steel = material("Screw", (0.62, 0.62, 0.63), 1.0, 0.30)
    ear = grain(material("Rack ear", srgb((27, 28, 31)), 0.0, 0.55, 0.0, 0.25), 220.0, 0.10)
    bar = material("Handle", (0.52, 0.52, 0.54), 1.0, 0.28)
    base = material("Chassis", (0.010, 0.010, 0.011), 0.0, 0.6)
    R, KH = G.KNOB

    def knob(px, py):
        x, y, h = wx(px), wy(py, Z), KH
        lathe(scene, "Knob skirt", x, y, Z, [
            (0, 0.965 * R, 0), (0.04 * h, R, 0), (0.12 * h, R, 0), (0.18 * h, 0.94 * R, 0), (0.24 * h, 0.80 * R, 0)], black)
        lathe(scene, "Knob grip", x, y, Z, [
            (0.20 * h, 0.80 * R, 0), (0.25 * h, 0.80 * R, 1), (0.88 * h, 0.76 * R, 1), (0.94 * h, 0.745 * R, 0), (0.97 * h, 0.71 * R, 0)],
            grip, flutes=32, depth=0.055, seg=320)
        lathe(scene, "Knob collar", x, y, Z, [(0.94 * h, 0.70 * R, 0), (0.985 * h, 0.695 * R, 0), (1.0 * h, 0.665 * R, 0)], collar)
        lathe(scene, "Knob cap", x, y, Z, [(0.96 * h, 0.655 * R, 0), (1.004 * h, 0.65 * R, 0), (1.014 * h, 0.62 * R, 0), (1.008 * h, 0.02 * R, 0)], captop)

    def window(q):
        x0, y0, x1, y1 = q
        slab("Well", x0 - 2, y0 - 2, x1 + 2, y1 + 2, Z + 0.004, 0.02, slot, 0)
        slab("Glass", x0, y0, x1, y1, Z + 0.012, 0.02, glass, 0)
        w = 4
        for a in ((x0 - w, y0 - w, x1 + w, y0), (x0 - w, y1, x1 + w, y1 + w),
                  (x0 - w, y0 - w, x0, y1 + w), (x1, y0 - w, x1 + w, y1 + w)):
            slab("Rim", *a, Z + 0.045, 0.06, rim, 0.014, 3)

    def big_glass(q):
        x0, y0, x1, y1 = q
        slab("Big well", x0 - 3, y0 - 3, x1 + 3, y1 + 3, Z + 0.005, 0.02, slot, 0)
        slab("Big glass", x0, y0, x1, y1, Z + 0.014, 0.02, lens, 0)
        b = 6
        for a in ((x0 - b, y0 - b, x1 + b, y0), (x0 - b, y1, x1 + b, y1 + b),
                  (x0 - b, y0 - b, x0, y1 + b), (x1, y0 - b, x1 + b, y1 + b)):
            slab("Big bezel", *a, Z + 0.065, 0.09, bezel, 0.020, 4)

    def key(n, k):
        x0, y0, x1, y1 = k["box"]
        on = lit and k["kind"] != "push"
        slab("Key well", x0 - 3, y0 - 3, x1 + 3, y1 + 3, Z + 0.006, 0.02, slot, 0)
        cap = srgb({"toggle": G.YELLOW if on else G.KEY_GREY, "rec": G.KEY_REC if on else G.KEY_RED, "push": G.KEY_CREAM}[k["kind"]])
        m = projected(material("Key %d" % n, cap, 0.0, 0.60, 0.0, 0.2), "keys/%s_%02d%s.png" % (page.id, n, "_on" if on else ""),
                      x0, y0, x1 - x0, y1 - y0, Z + G.KEY_Z, top_only=cap, emit=0.22 if on else 0.0)
        slab("Key cap", x0, y0, x1, y1, Z + G.KEY_Z, 0.14, m, 0.032, 6)
        if k["kind"] == "toggle":
            a0, b0, a1, b1 = G.led(k)
            slab("Lamp well", a0 - 1.6, b0 - 1.6, a1 + 1.6, b1 + 1.6, Z + G.KEY_Z + 0.004, 0.01, slot, 0.003, 2)
            m = material("Lamp %d" % n, srgb((255, 214, 150) if on else (96, 26, 20)), 0.0, 0.30, 0.3)
            if on:
                q = m.node_tree.nodes["Principled BSDF"]
                q.inputs["Emission Color"].default_value = (*srgb((255, 226, 176)), 1)
                q.inputs["Emission Strength"].default_value = 1.1
            slab("Lamp", a0, b0, a1, b1, Z + G.KEY_Z + 0.016, 0.02, m, 0.008, 3)

    def screw(px, py, z, r=0.075, turn=0.6):
        x, y = wx(px), wy(py, z)
        lathe(scene, "Screw", x, y, z, [(0, r, 0), (0.02, r, 0), (0.035, 0.8 * r, 0), (0.04, 0.5 * r, 0), (0.04, 0.01, 0)], steel, seg=48)
        for q in (0, math.pi / 2):
            o = box("Screw slot", (x, y, z + 0.04), (1.3 * r, 0.22 * r, 0.02), slot, 0)
            o.rotation_euler = (0, 0, turn + q)

    def tube(points, r, mat):
        cu = bpy.data.curves.new("Tube", "CURVE")
        cu.dimensions, cu.bevel_depth, cu.bevel_resolution, cu.use_fill_caps = "3D", r, 8, True
        sp = cu.splines.new("POLY")
        sp.points.add(len(points) - 1)
        for q, v in zip(sp.points, points):
            q.co = (*v, 1)
        o = bpy.data.objects.new("Tube", cu)
        scene.collection.objects.link(o)
        cu.materials.append(mat)
        cu.splines[0].use_smooth = True

    def handle(px):
        """a rack handle: a steel bar on two feet"""
        x, z, r = wx(px), Z + 0.36, 0.075
        a, b = wy(196, z), wy(432, z)
        lo, bend = Z + 0.05, 0.10
        pts = [(x, a, lo), (x, a, z - bend)]
        pts += [(x, a - bend + bend * math.cos(t), z - bend + bend * math.sin(t)) for t in [k * math.pi / 16 for k in range(1, 9)]]
        pts += [(x, b + bend - bend * math.sin(t), z - bend + bend * math.cos(t)) for t in [k * math.pi / 16 for k in range(0, 8)]]
        pts += [(x, b, z - bend), (x, b, lo)]
        tube(pts, r, bar)
        for y in (a, b):
            lathe(scene, "Foot", x, y, Z + 0.05, [(0, .125, 0), (.03, .125, 0), (.045, .105, 0)], steel, seg=64)

    def record():
        cx, cy, rad = G.RECORD
        x, y = wx(cx), wy(cy, Z)
        k = rad / G.PPU
        mat = material("Rubber mat", (0.018, 0.018, 0.019), 0.0, 0.8)
        lathe(scene, "Platter", x, y, Z, [(0, k * 1.045, 0), (.05, k * 1.045, 0), (.07, k * 1.03, 0)], bar, flutes=180, depth=0.008, seg=720)
        lathe(scene, "Mat", x, y, Z, [(.07, k * 1.02, 0), (.085, k * 1.015, 0)], mat)
        vinyl = material("Vinyl", (0.006, 0.006, 0.007), 0.0, 0.26, 0.0, 0.5)
        prof, rnd = [(.085, k, 0), (.11, k, 0), (.118, k * .985, 0)], random.Random(5)
        q = .965
        while q > .40:                                              # the grooves, with a quiet band between the songs
            gap = any(abs(q - s) < .008 for s in (.80, .66, .52))
            d = 0.0 if gap else .0035 * rnd.uniform(.5, 1.2)
            prof += [(.118, k * q, 0), (.118 - d, k * (q - .006), 0)]
            q -= .012
        prof += [(.118, k * .385, 0), (.118, .01, 0)]
        lathe(scene, "Record", x, y, Z, prof, vinyl, seg=360)
        label = material("Label", srgb(G.RED), 0.0, 0.6, 0.0, 0.2)
        lathe(scene, "Label", x, y, Z, [(.118, k * .335, 0), (.124, k * .333, 0)], label)
        lathe(scene, "Label ring", x, y, Z, [(.124, k * .30, 0), (.1255, k * .30, 0)], material("Ring", srgb((240, 226, 200)), 0, .6))
        lathe(scene, "Label core", x, y, Z, [(.1255, k * .29, 0), (.127, k * .29, 0)], label)
        lathe(scene, "Spindle", x, y, Z, [(.12, .045, 0), (.24, .045, 0), (.27, .025, 0)], steel, seg=48)
        # the arm: a pivot at the upper right, a bent tube, and the head on the record
        px, py = wx(894), wy(144, Z)
        lathe(scene, "Arm base", px, py, Z, [(0, .30, 0), (.06, .30, 0), (.08, .28, 0)], black)
        lathe(scene, "Arm post", px, py, Z, [(.08, .15, 0), (.34, .15, 0), (.37, .13, 0)], bar)
        zz = Z + .30
        elbow, tip = (wx(882), wy(420, zz)), (wx(812), wy(498, zz))
        tube([(px, py, zz), (elbow[0], elbow[1], zz), (tip[0], tip[1], zz - .05)], .035, bar)
        tube([(px, py, zz), (px + .02, py + .30, zz)], .09, black)
        o = box("Head", (tip[0] - .05, tip[1] - .06, zz - .08), (.15, .30, .08), black, .02)
        o.rotation_euler = (0, 0, math.atan2(tip[1] - elbow[1], tip[0] - elbow[0]) + math.pi / 2)

    slab("Chassis", -120, -120, G.W + 120, G.H + 160, 0.10, 0.4, base, 0)
    paint = grain(projected(material("Paint", PANEL, 0.0, 0.70, 0.0, 0.12), "print_%s.png" % page.id, 0, 0, G.W, G.H, Z, top_only=PANEL), 260.0, 0.04)
    slab("Panel", G.EAR - 1, -60, G.W - G.EAR + 1, G.H + 90, Z, 0.30, paint, 0.02, 3)
    for side in (0, 1):
        x0, x1 = ((-80, G.EAR - 1), (G.W - G.EAR + 1, G.W + 80))[side]
        slab("Ear", x0, -90, x1, G.H + 140, Z + 0.05, 0.30, ear, 0.02, 4)
        cx = G.EAR / 2 if side == 0 else G.W - G.EAR / 2
        handle(cx)
        for y in (60, 568):
            screw(cx, y, Z + 0.05, 0.10, 0.5 + side + y * .01)

    for c in page.cells:
        q = G.parts(c["box"])
        knob(*q["knob"])
        window(q["window"])
    for m in page.menus:
        window(m["window"])
    for q in page.lcds:
        big_glass(q)
    for n, k in enumerate(page.keys):
        key(n, k)
    if ("record",) in page.art:
        record()
    screw(50, G.HEADER_Y, Z, 0.065, 0.4)
    screw(G.W - 50, G.HEADER_Y, Z, 0.065, 1.0)
    lights()
    camera(scene, 0, 0, 0, G.W / G.PPU)
    (OUT / "pointer.json").write_text(json.dumps(dict(
        dy=round(-KH * 1.010 * ST * G.PPU, 2), rx=round(R * G.CAP * G.PPU, 2), ry=round(R * G.CAP * CT * G.PPU, 2)), indent=1) + "\n")
    scene.render.filepath = str(OUT / ("%s_%s%s.png" % ("draft" if DRAFT else "plate", page.id, "_on" if lit else "")))
    bpy.ops.render.render(write_still=True)


for page in G.PAGES:
    if page.id in WANT:
        print("Rendering", page.id, flush=True)
        render_page(page, False)
        if any(k["kind"] != "push" for k in page.keys):
            render_page(page, True)
