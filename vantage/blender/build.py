"""Run in Blender 5 with --background --factory-startup --python vantage/blender/build.py."""

import json
import math
import os
from pathlib import Path

import bpy
from mathutils import Vector

root = Path(__file__).resolve().parents[2]
assets = root / "vantage/assets"
renders = root / "vantage/renders"
renders.mkdir(exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 12
scene.cycles.max_bounces = 3
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = 2560, 1600
scene.render.resolution_percentage = int(os.getenv("VANTAGE_SCALE", "100"))
scene.render.image_settings.file_format = "PNG"
scene.view_settings.view_transform = "AgX"
scene.view_settings.look = "AgX - Medium High Contrast"
scene.world = bpy.data.worlds.new("Graphite")
scene.world.use_nodes = True
scene.world.node_tree.nodes.get("Background").inputs["Color"].default_value = (
    0.009,
    0.016,
    0.027,
    1,
)
scene.render.fps = 24
scene.frame_end = 120


def material(name, rgb, glow=0, alpha=1):
    m = bpy.data.materials.new(name)
    m.diffuse_color = (*rgb, alpha)
    m.use_nodes = True
    p = m.node_tree.nodes.get("Principled BSDF")
    p.inputs["Base Color"].default_value = (*rgb, 1)
    p.inputs["Roughness"].default_value = 0.37
    p.inputs["Metallic"].default_value = 0.22
    p.inputs["Emission Color"].default_value = (*rgb, 1)
    p.inputs["Emission Strength"].default_value = glow
    p.inputs["Alpha"].default_value = alpha
    return m


slate = material("Graphite", (0.018, 0.029, 0.045))
rim = material("Edge", (0.11, 0.18, 0.24))
wire = material("Etched grid", (0.115, 0.18, 0.23), 0.35)
bid = material("Bid • resting", (0.008, 0.51, 0.40), 0.31, 0.70)
ask = material("Ask • resting", (0.95, 0.105, 0.102), 0.30, 0.70)
gold = material("Executed", (1, 0.43, 0.05), 2)
white = material("Midpoint", (1, 0.91, 0.59), 4)
typeface = material("Labels", (0.55, 0.74, 0.85), 0.95)


def collection(name):
    c = bpy.data.collections.new(name)
    scene.collection.children.link(c)
    return c


def link(name, data, loc, c):
    ob = bpy.data.objects.new(name, data)
    c.objects.link(ob)
    ob.location = loc
    return ob


def cube(name, size, bevel, mat):
    bpy.ops.mesh.primitive_cube_add(size=1)
    ob = bpy.context.object
    ob.name = name
    ob.dimensions = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    b = ob.modifiers.new("Machined edges", "BEVEL")
    b.width, b.segments = bevel, 3
    bpy.ops.object.modifier_apply(modifier=b.name)
    ob.data.materials.append(mat)
    return ob


def line(name, pts, radius, mat, group):
    data = bpy.data.curves.new(name, "CURVE")
    data.dimensions = "3D"
    data.bevel_depth = radius
    data.bevel_resolution = 2
    path = data.splines.new("POLY")
    path.points.add(len(pts) - 1)
    for pt, co in zip(path.points, pts):
        pt.co = (*co, 1)
    data.materials.append(mat)
    return link(name, data, (0, 0, 0), group)


def camera(name, pos, top=False):
    c = link(name, bpy.data.cameras.new(name), pos, scene.collection)
    if top:
        c.data.type = "ORTHO"
        c.data.ortho_scale = 20.5
    else:
        c.data.lens = 42
        c.data.shift_y = -0.088
        c.rotation_euler = (
            (Vector((0, 0, 1.1)) - c.location).to_track_quat("-Z", "Y").to_euler()
        )
    return c


perspective = camera("Perspective", (10, -19, 19))
ortho = camera("Orthographic • price and time", (0, 0, 25), True)
scene.camera = perspective
grid = collection("Calibration")
labels = collection("Axis labels")
bars = collection("Displayed shares • AAPL simulation")
fills = collection("Executed shares • orange")
base = cube("Graphite deck", (15.7, 11.5, 0.21), 0.09, slate)
base.location.z = -0.13
edge = cube("Chamfered edge", (15.73, 11.53, 0.14), 0.06, rim)
edge.location.z = -0.23
unit = cube("Liquidity unit", (1, 1, 1), 0.043, bid)
unit.location.z = -2
# Only reusable geometry is exported. Blender's +Z becomes glTF's +Y.
bpy.ops.object.select_all(action="DESELECT")
for ob in (base, edge, unit):
    ob.select_set(True)
bpy.ops.export_scene.gltf(
    filepath=str(assets / "desk.glb"),
    export_format="GLB",
    use_selection=True,
    export_animations=False,
    export_yup=True,
)
buy_mesh = unit.data
sell_mesh = buy_mesh.copy()
sell_mesh.materials[0] = ask
bpy.data.objects.remove(unit, do_unlink=True)

for j in range(31):
    x = -7 + 14 * j / 30
    line(
        "Time division",
        [(x, -5, 0), (x, 5, 0)],
        0.009 if j % 5 == 0 else 0.004,
        wire,
        grid,
    )
for k in range(-16, 17):
    y = k * 0.3125
    line(
        "Price division",
        [(-7, y, 0), (7, y, 0)],
        0.009 if k % 4 == 0 else 0.004,
        wire,
        grid,
    )
line("Shares", [(-7, -5, 0), (-7, -5, 3)], 0.018, typeface, grid)
for k in range(1, 5):
    z = 0.75 * k
    line("Scale", [(-7.13, -5, z), (-7, -5, z)], 0.014, typeface, grid)


def label(txt, loc, size=0.20, color=typeface, angle=0):
    data = bpy.data.curves.new("Text", "FONT")
    data.body, data.size, data.align_x = txt, size, "CENTER"
    data.materials.append(color)
    ob = link(txt, data, loc, labels)
    ob.rotation_euler.z = angle
    return ob


for i in range(6):
    label(f"{22.4 + 2 * i:.1f}s", (-7 + (5 * i + 0.5) * 14 / 30, -5.38, 0.01))
for k in range(-16, 17, 4):
    label(f"{228.40 + k * 0.01:.2f}", (7.42, k * 0.3125, 0.01), 0.165)
label("TIME   /   0.4 s", (6, -5.4, 0.01), 0.18)
label("PRICE   /   USD", (-7.38, 2, 0.01), 0.20, typeface, math.pi / 2)
label(
    "FULCRUM    /    VANTAGE     +     AAPL     /     SIMULATION",
    (-3.8, 5.22, 0.01),
    0.23,
)
label("BID", (1.0, 5.22, 0.01), 0.23, bid)
label("ASK", (2.0, 5.22, 0.01), 0.23, ask)
label("MID", (3.0, 5.22, 0.01), 0.23, white)
label("EXECUTION", (4.65, 5.22, 0.01), 0.23, gold)
volume = label("1,000 SHARES", (-7, -5, 3.2), 0.19)
volume.rotation_euler = perspective.rotation_euler

# Retain the original per-event coordinates of trades even between depth samples.
records = [json.loads(l) for l in (assets / "sample.ndjson").read_text().splitlines()]
state, mid = {}, []
for row in records:
    n = row["n"]
    if row["s"] != 0 or n > 340:
        continue
    for side, p, q in row.get("d", []):
        state[side, p] = q
    if n < 224:
        continue
    x = -7 + ((n - 224) / 4 + 0.5) * 14 / 30
    frame = n - 223
    for maker, p, q in row.get("fills", []):
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1)
        ob = bpy.context.object
        mesh = ob.data
        mesh.materials.append(gold)
        ball = link("Maker " + maker, mesh, (x, (p - 2284000) / 320, 3.28), fills)
        bpy.data.objects.remove(ob, do_unlink=True)
        ball["shares"] = q
        for t, r in [
            (frame - 1, 0),
            (frame, 0.16),
            (frame + 3, 0.042 + 0.06 * math.sqrt(q / 1000)),
        ]:
            ball.scale = (r,) * 3
            ball.keyframe_insert("scale", frame=t)
    if n % 4:
        continue
    prices = {s: [p for (a, p), q in state.items() if a == s and q] for s in [-1, 1]}
    if all(prices.values()):
        mid.append((x, ((max(prices[1]) + min(prices[-1])) / 2 - 2284000) / 320, 3.48))
    for (side, p), q in state.items():
        if not q:
            continue
        h = q * 0.003
        ob = link(
            f"{n} / {p} / {q}",
            buy_mesh if side == 1 else sell_mesh,
            (x, (p - 2284000) / 320, 0),
            bars,
        )
        ob["shares"], ob["tick_price"], ob["sequence"] = q, p, n
        for t, z in [(frame - 1, 0), (frame + 2, h)]:
            ob.scale = (0.375, 0.245, z)
            ob.location.z = z / 2
            ob.keyframe_insert("scale", frame=t)
            ob.keyframe_insert("location", frame=t)
trail = line("Mid-price • lifted reference plane", mid, 0.023, white, grid)
trail.data.bevel_factor_mapping_end = "SPLINE"
for i in range(len(mid)):
    trail.data.bevel_factor_end = i / (len(mid) - 1)
    trail.data.keyframe_insert("bevel_factor_end", frame=i * 4 + 1)
for x, y, z in mid[::5]:
    line("Midpoint guide", [(x, y, 0), (x, y, z)], 0.006, wire, grid)
for name, loc, energy, size in [
    ("Key", (-3, -5, 12), 1600, 10),
    ("Rim", (5, 7, 9), 1100, 8),
]:
    light = bpy.data.lights.new(name, "AREA")
    light.energy, light.shape, light.size = energy, "DISK", size
    ob = link(name, light, loc, scene.collection)
    ob.rotation_euler = (-ob.location).to_track_quat("-Z", "Y").to_euler()
scene.frame_set(120)
scene["mapping"] = (
    "AAPL simulated, 224–340 step 4, base 228.40, 0.3125 units/cent. Gold fills and midpoint use lifted planes."
)
scene.render.filepath = "//vantage/renders/perspective.png"
bpy.context.preferences.filepaths.save_version = 0
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type == "VIEW_3D":
            space = area.spaces.active
            space.region_3d.view_perspective = "CAMERA"
            space.overlay.show_overlays = False
            space.shading.color_type = "MATERIAL"
            space.shading.show_cavity = True
bpy.ops.wm.save_as_mainfile(filepath=str(root / "vantage.blend"))
for cam, name in [(perspective, "perspective"), (ortho, "orthographic")]:
    scene.camera = cam
    volume.hide_render = cam == ortho
    scene.render.filepath = str(renders / (name + ".png"))
    bpy.ops.render.render(write_still=True)
