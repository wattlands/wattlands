"""Models of the space station (124), real size in metres, length along +X (the direction of the road), no textures.

  cargo_truck      14 m lorry for the inner deck, front +X
  cargo_container  6 m box, drifts beside the third dive; the lorry carries two of them
  start_portal     frame over the start line, 12.8 m clear width, 6 m clear height
  landing_pad      26 m disc with ring and cross of light for the hangar
  ring_frame(_wide)  rings round the first dive, origin in their middle, inner radius 13 m
  tube_glass, tube_rib  5 m of glass tube and the rib over its joint (second dive), inner radius 10 m, origin in the middle
  garden_dome      14 m glass dome with a floor: the kit's dome has no windows to look through
  freighter        160 m ship at the outer deck, origin in the middle of its spine
  repair_drone     0.9 m, origin in the middle
  drink_bottle     0.25 m

Slots: WL_deck, WL_hull, WL_neon, WL_tubeglass, WL_dark; setup_space.py imports the files and dresses them.

Usage (headless):
  blender -b --python Scripts/make_station_models.py -- --out RawAssets/Models/Station
  blender -b --python Scripts/make_station_models.py -- --render <folder>       # pictures only
  python3 -I Scripts/make_station_models.py --selftest                          # geometry only, no Blender needed
"""
import argparse
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_landmarks import ROOT, add_beam, add_block  # noqa: E402
from make_sella_models import MATERIALS, Mesh, add_cylinder, bpy, export  # noqa: E402

MATERIALS.update(deck=((0.13, 0.145, 0.165), 0.5), hull=((0.2, 0.215, 0.24), 0.55), neon=((0.1, 0.9, 1.0), 0.4),
                 tubeglass=((0.35, 0.65, 0.8), 0.1), dark=((0.012, 0.014, 0.018), 0.3))

RING_R, TUBE_R, DOME_R = 13.0, 10.0, 6.6
CONTAINER = (6.0, 2.5, 2.6)


def ring_points(radius, sides, turn=0.5):
    """Corners of a ring in the YZ plane; turn 0.5 puts a flat side at the bottom."""
    return [(radius * math.cos(2 * math.pi * (i + turn) / sides), radius * math.sin(2 * math.pi * (i + turn) / sides))
            for i in range(sides)]


def add_frame(mesh, inner, outer, x0, x1, mat, part, closed=True):
    """The band between two outlines in the YZ plane (counter-clockwise seen from +X), from x0 to x1."""
    n = len(inner)
    verts = [(x, y, z) for x in (x0, x1) for line in (inner, outer) for y, z in line]
    faces = []
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        a, b, c, d = i, j, n + i, n + j  # inner, inner next, outer, outer next at x0; + 2n at x1
        faces += [(a, 2 * n + a, 2 * n + b, b)[::-1], (c, d, 2 * n + d, 2 * n + c)[::-1],
                  (a, b, d, c)[::-1], (2 * n + a, 2 * n + c, 2 * n + d, 2 * n + b)[::-1]]
    if not closed:
        for i in (0, n - 1):
            quad = (i, n + i, 3 * n + i, 2 * n + i)
            faces.append(quad[::-1] if i == 0 else quad)
    # The caller's outline decides the winding; turn the band inside out where needed
    probe = Mesh()
    probe.add(verts, faces, mat)
    if probe.volume(0, len(faces)) < 0:
        faces = [f[::-1] for f in faces]
    mesh.add(verts, faces, mat, part)


def add_container(mesh, cx, cy, z, part="container"):
    length, width, height = CONTAINER
    add_block(mesh, cx - length / 2 + 0.05, cx + length / 2 - 0.05, cy - width / 2 + 0.05, cy + width / 2 - 0.05,
              z + 0.05, z + height - 0.05, "hull", part)
    for sx in (-1, 1):  # frame posts and ribs
        for sy in (-1, 1):
            add_block(mesh, cx + sx * (length / 2 - 0.1) - 0.1, cx + sx * (length / 2 - 0.1) + 0.1,
                      cy + sy * (width / 2 - 0.1) - 0.1, cy + sy * (width / 2 - 0.1) + 0.1, z, z + height, "deck", part)
    for i in range(1, 6):
        x = cx - length / 2 + i * length / 6
        add_block(mesh, x - 0.06, x + 0.06, cy - width / 2, cy + width / 2, z + 0.02, z + height - 0.02, "deck", part)


def build_container(variant=None):
    m = Mesh()
    add_container(m, 0, 0, 0)
    return m


def build_truck(variant=None):
    m = Mesh()
    add_block(m, -7.0, 6.2, -0.5, 0.5, 0.45, 0.8, "dark", "chassis")
    for x in (-5.4, -3.8, 4.6):
        for side in (-1, 1):
            add_cylinder(m, (x, side * 0.95 - 0.27, 0.5), 0.5, 0.54, 12, "dark", "wheel", axis="y")
            add_cylinder(m, (x, side * 1.2 - 0.05, 0.5), 0.22, 0.1, 10, "deck", "hub", axis="y")
    for x in (-3.95, 1.95 + 0.15):
        add_container(m, x, 0, 0.8)
    # Cab: a block with a slanted front, the window band in it
    front = [(5.3, 0.55), (7.0, 0.55), (7.0, 1.7), (6.3, 3.05), (5.3, 3.05)]
    n = len(front)
    verts = [(x, y, z) for y in (-1.2, 1.2) for x, z in front]
    faces = [tuple(range(n)), tuple(range(2 * n - 1, n - 1, -1))] + [((i + 1) % n, i, n + i, n + (i + 1) % n) for i in range(n)]
    m.add(verts, faces, "hull", "cab")
    add_beam(m, (6.96, 0, 1.85), (6.40, 0, 2.93), 2.1, 0.06, "dark", "window")
    for side in (-1, 1):
        add_block(m, 5.6, 6.35, side * 1.21 - 0.02, side * 1.21 + 0.02, 1.8, 2.7, "dark", "window")
        add_block(m, 7.0, 7.04, side * 0.85 - 0.2, side * 0.85 + 0.2, 0.9, 1.05, "neon", "lamp")
        add_block(m, -6.95, 5.1, side * 1.27 - 0.03, side * 1.27 + 0.03, 3.36, 3.44, "neon", "roof")
    add_block(m, 5.6, 6.2, -0.3, 0.3, 3.05, 3.2, "neon", "beacon")
    return m


def build_portal(variant=None):
    m = Mesh()
    inner = [(-6.4, 0.0), (-6.4, 4.8), (-5.2, 6.0), (5.2, 6.0), (6.4, 4.8), (6.4, 0.0)]
    outer = [(-7.8, 0.0), (-7.8, 5.6), (-6.0, 7.4), (6.0, 7.4), (7.8, 5.6), (7.8, 0.0)]
    add_frame(m, inner, outer, -0.7, 0.7, "deck", "frame", closed=False)
    lip = [(y * 0.99, z * 0.99) for y, z in inner]
    lip[0], lip[-1] = (lip[0][0], 0.0), (lip[-1][0], 0.0)
    add_frame(m, lip, inner, -0.18, 0.18, "neon", "edge", closed=False)
    for side in (-1, 1):
        for x in (-1, 1):  # buttresses and a light in each foot
            add_block(m, x * 0.95 - 0.35, x * 0.95 + 0.35, side * 7.1 - 0.5, side * 7.1 + 0.5, 0.0, 3.4, "hull", "buttress")
            add_block(m, x * 1.31 - 0.02, x * 1.31 + 0.02, side * 7.1 - 0.12, side * 7.1 + 0.12, 0.6, 3.0, "neon", "foot")
    add_block(m, -0.9, 0.9, -3.0, 3.0, 6.5, 8.1, "hull", "sign")
    for x in (-1, 1):
        add_block(m, x * 0.92 - 0.03, x * 0.92 + 0.03, -2.6, 2.6, 7.7, 7.85, "neon", "sign_light")
        add_block(m, x * 0.92 - 0.03, x * 0.92 + 0.03, -2.6, 2.6, 6.75, 6.9, "neon", "sign_light")
    return m


def flat_ring(mesh, r0, r1, z0, z1, sides, mat, part):
    """Flat ring round Z: the frame of the YZ plane laid down."""
    band = Mesh()
    add_frame(band, ring_points(r0, sides), ring_points(r1, sides), z0, z1, mat, part)
    mesh.add([(y, z, x) for x, y, z in band.verts], band.faces, mat, part)  # a cyclic turn keeps the winding


def build_pad(variant=None):
    m = Mesh()
    add_cylinder(m, (0, 0, 0), 13.0, 0.05, 48, "deck", "disc")
    flat_ring(m, 10.6, 11.1, 0.0, 0.06, 48, "neon", "ring")
    for along, across in ((4.5, 0.25), (0.25, 4.5)):
        add_block(m, -along, along, -across, across, 0.01, 0.06 if along > across else 0.058, "neon", "cross")
    return m


def build_ring_frame(variant=None):
    wide = bool(variant and variant.get("wide"))
    half = 0.7 if wide else 0.3
    m = Mesh()
    add_frame(m, ring_points(RING_R, 16), ring_points(RING_R + 0.7, 16), -half, half, "deck", "ring")
    add_frame(m, ring_points(RING_R - 0.03, 16), ring_points(RING_R + 0.02, 16), -0.12, 0.12, "neon", "strip")
    if wide:
        for side in (-1, 1):
            add_block(m, -1.2, 1.2, side * (RING_R + 0.5) - 0.9, side * (RING_R + 0.5) + 0.9, -1.6, 1.6, "hull", "block")
    return m


def build_tube_glass(variant=None):
    m = Mesh()
    n = 32
    points = ring_points(TUBE_R, n)
    verts = [(x, y, z) for x in (-2.5, 2.5) for y, z in points]
    m.add(verts, [(i, n + i, n + (i + 1) % n, (i + 1) % n) for i in range(n)], "tubeglass", "glass")
    a, b, c = (m.verts[k] for k in m.faces[0][:3])
    u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
    ny, nz = u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]
    if ny * a[1] + nz * a[2] > 0:  # the glass faces inward
        m.faces = [f[::-1] for f in m.faces]
    return m


def build_tube_rib(variant=None):
    m = Mesh()
    add_frame(m, ring_points(TUBE_R - 0.12, 32), ring_points(TUBE_R + 0.3, 32), -0.3, 0.3, "deck", "rib")
    return m


def build_dome(variant=None):
    m = Mesh()
    add_cylinder(m, (0, 0, 0), 7.0, 0.35, 32, "deck", "floor")
    flat_ring(m, 6.3, 7.0, 0.35, 0.95, 32, "hull", "wall")
    flat_ring(m, 6.98, 7.03, 0.55, 0.65, 32, "neon", "band")

    def at(level, i):
        """Corner of the dome: 5 levels of 16 corners, every other level turned by half a step."""
        up = math.radians(level * 18.0)
        a = 2 * math.pi * (i + 0.5 * (level % 2)) / 16
        return DOME_R * math.cos(up) * math.cos(a), DOME_R * math.cos(up) * math.sin(a), 0.95 + 0.92 * DOME_R * math.sin(up)

    top = (0.0, 0.0, 0.95 + 0.92 * DOME_R)
    levels = 5
    verts = [at(level, i) for level in range(levels) for i in range(16)] + [top]
    faces, bars = [], set()
    for level in range(levels - 1):
        for i in range(16):
            a, b = level * 16 + i, level * 16 + (i + 1) % 16
            up = (level + 1) * 16
            if level % 2:
                c, d = up + (i + 1) % 16, up + i
                faces += [(a, b, c), (a, c, d)]
            else:
                c, d = up + i, up + (i - 1) % 16
                faces += [(a, b, c), (a, c, d)]
    faces += [((levels - 1) * 16 + i, (levels - 1) * 16 + (i + 1) % 16, len(verts) - 1) for i in range(16)]
    m.add(verts, faces, "tubeglass", "glass")
    for f in faces:
        for i in range(3):
            bars.add(tuple(sorted((f[i], f[(i + 1) % 3]))))
    for a, b in sorted(bars):
        if (a // 16 < 3 or b // 16 < 3) or a % 2 == 0:  # fewer bars where they crowd at the top
            add_beam(m, verts[a], verts[b], 0.12, 0.12, "hull", "bar")
    return m


def build_freighter(variant=None):
    m = Mesh()
    for y in (-3, 3):
        for z in (-3, 3):
            add_block(m, -56, 62, y - 0.4, y + 0.4, z - 0.4, z + 0.4, "deck", "spine")
    for x in range(-55, 62, 9):
        for s in (-1, 1):
            add_block(m, x - 0.3, x + 0.3, s * 3 - 0.3, s * 3 + 0.3, -3, 3, "deck", "truss")
            add_block(m, x - 0.3, x + 0.3, -3, 3, s * 3 - 0.3, s * 3 + 0.3, "deck", "truss")
            if x < 60:
                add_beam(m, (x, s * 3, -3), (x + 9, s * 3, 3), 0.35, 0.35, "deck", "truss")
    add_cylinder(m, (-56, 0, 0), 1.6, 116, 10, "dark", "tank", axis="x")
    for x in (-46.5, -29, -11.5, 11.5, 29, 46.5):
        for s in (-1, 1):
            y0, y1 = sorted((s * 3.6, s * 12.0))
            add_block(m, x - 7.6, x + 7.6, y0, y1, -4, 4, "deck", "cargo")
            for i in range(5):  # ribs over the big boxes
                xx = x - 7.2 + i * 3.6
                add_block(m, xx - 0.25, xx + 0.25, y0 - 0.12, y1 + 0.12, -4.12, 4.12, "hull", "rib")
            add_block(m, x - 7.0, x + 7.0, s * 12.02 - 0.03, s * 12.02 + 0.03, 3.5, 3.7, "neon", "cargo_light")
    # Collar with an airlock in the middle, where the gangway ends (3 to 9 m up, the station's deck is 6 m up)
    add_block(m, -3.0, 3.0, -12.0, 12.0, 3.4, 9.6, "hull", "airlock")
    for s in (-1, 1):
        add_block(m, -1.6, 1.6, s * 12.0 - 0.05, s * 12.0 + 0.05, 5.85, 8.6, "dark", "door")
        for x in (-1.75, 1.75):
            add_block(m, x - 0.12, x + 0.12, s * 12.05 - 0.05, s * 12.05 + 0.05, 5.85, 8.85, "neon", "door_light")
    # Bridge: a tower of three steps, its windows come with the material
    add_block(m, 60, 76, -8, 8, -13, 2, "hull", "bridge")
    add_block(m, 62, 80, -5.5, 5.5, -9, -1, "hull", "bridge")
    add_block(m, 61, 71, -6, 6, 2, 6.5, "hull", "bridge")
    add_block(m, 71.0, 71.08, -5.2, 5.2, 4.2, 5.4, "neon", "bridge_light")
    add_cylinder(m, (65, 0, 6.5), 0.18, 2.5, 6, "deck", "mast")
    # Engine block with four bells
    add_block(m, -72, -56, -8, 8, -8, 8, "hull", "engine")
    for y in (-4.4, 4.4):
        for z in (-4.2, 4.2):
            add_cylinder(m, (-80, y, z), 3.3, 8.0, 16, "dark", "bell", axis="x", radius_top=1.9)
            add_cylinder(m, (-80.02, y, z), 2.7, 0.04, 16, "neon", "glow", axis="x")
    return m


def build_drone(variant=None):
    m = Mesh()
    add_cylinder(m, (0, 0, -0.12), 0.24, 0.24, 12, "hull", "body")
    add_cylinder(m, (0, 0, 0.12), 0.16, 0.08, 10, "dark", "cap")
    add_block(m, 0.2, 0.27, -0.09, 0.09, -0.06, 0.06, "dark", "eye")
    for sx in (-1, 1):
        for sy in (-1, 1):
            add_beam(m, (sx * 0.12, sy * 0.12, 0.02), (sx * 0.32, sy * 0.32, 0.02), 0.05, 0.05, "deck", "arm")
            add_cylinder(m, (sx * 0.34, sy * 0.34, -0.05), 0.11, 0.11, 10, "deck", "jet")
    add_beam(m, (0.18, 0, -0.1), (0.42, 0, -0.3), 0.05, 0.05, "deck", "tool")
    add_cylinder(m, (0.42, 0, -0.36), 0.05, 0.1, 8, "neon", "tip")
    return m


def build_bottle(variant=None):
    m = Mesh()
    add_cylinder(m, (0, 0, 0), 0.037, 0.18, 12, "hull", "body")
    add_cylinder(m, (0, 0, 0.18), 0.037, 0.025, 12, "hull", "shoulder", radius_top=0.024)
    add_cylinder(m, (0, 0, 0.205), 0.03, 0.025, 12, "neon", "cap")
    add_cylinder(m, (0, 0, 0.23), 0.012, 0.02, 8, "dark", "spout")
    return m


# name, builder, variant, (size x, y, z) in m, lowest z, most triangles
MODELS = (
    ("cargo_truck", build_truck, None, (14.04, 2.6, 3.44), 0.0, 1500),
    ("cargo_container", build_container, None, CONTAINER, 0.0, 200),
    ("start_portal", build_portal, None, (2.66, 15.6, 8.1), 0.0, 400),
    ("landing_pad", build_pad, None, (26.0, 26.0, 0.06), 0.0, 700),
    ("ring_frame", build_ring_frame, None, (0.6, 27.4, 27.4), None, 900),
    ("ring_frame_wide", build_ring_frame, dict(wide=True), (2.4, 28.8, 27.4), None, 900),
    ("tube_glass", build_tube_glass, None, (5.0, 20.0, 20.0), None, 64),
    ("tube_rib", build_tube_rib, None, (0.6, 20.6, 20.6), None, 400),
    ("garden_dome", build_dome, None, (14.0, 14.0, 7.1), 0.0, 3500),
    ("freighter", build_freighter, None, (160.0, 24.2, 22.6), None, 8000),
    ("repair_drone", build_drone, None, (0.9, 0.9, 0.56), None, 500),
    ("drink_bottle", build_bottle, None, (0.074, 0.074, 0.25), 0.0, 250),
)


def selftest():
    with open(os.path.join(ROOT, "Scripts", "setup_space.py"), encoding="utf-8") as f:
        slots = set(re.findall(r'"(WL_\w+)": "M_', f.read()))
    for name, builder, variant, size, ground, limit in MODELS:
        m = builder(variant)
        got = [hi - lo for lo, hi in m.bounds()]
        for k in range(3):
            assert abs(got[k] - size[k]) < 0.03 * max(size[k], 1.0), "%s: %s instead of %s" % (name, got, size)
        if ground is not None:
            assert abs(m.bounds()[2][0] - ground) < 1e-6, "%s does not stand on the ground" % name
        assert m.tris() <= limit, "%s: %d triangles" % (name, m.tris())
        assert {"WL_" + mat for mat in m.mats} <= slots, "%s: slots %s" % (name, set(m.mats))
        for part, first, last in m.spans:
            if part != "glass":
                assert m.volume(first, last) > 0, "%s: %s is wound inward" % (name, part)
                edges = {(f[i], f[(i + 1) % len(f)]) for f in m.faces[first:last] for i in range(len(f))}
                assert all((b, a) in edges for a, b in edges), "%s: %s is not closed" % (name, part)
        print("  %-16s %5d tris" % (name, m.tris()))
    glass = build_tube_glass()
    assert glass.volume(0, len(glass.faces)) < 0, "the tube has to be seen from inside"
    dome = build_dome()
    assert all(dome.volume(first, last) > 0 for part, first, last in dome.spans if part == "glass")
    # Nothing of the portal reaches into the opening of 12.8 x 6 m below its slanted corners
    for x, y, z in build_portal().verts:
        assert z >= 5.9 or abs(y) >= 5.1 + (0 if z > 4.7 else 1.2), (x, y, z)
    # What the station loads by text path has to be cooked, and its own models have to be built here
    with open(os.path.join(ROOT, "Source", "Wattlands", "WLRoadStation.cpp"), encoding="utf-8") as f:
        code = f.read()
    with open(os.path.join(ROOT, "Config", "DefaultGame.ini"), encoding="utf-8") as f:
        cooked = set(re.findall(r'^\+DirectoriesToAlwaysCook=\(Path="([^"]+)"\)', f.read(), re.M))
    plants = {"/Game/PolyHaven/Models/" + name for name in re.findall(r'WL_PLANT\("(\w+)"', code)}
    assert plants, "the plants of the tube are loaded another way now"
    for folder in plants | set(re.findall(r'/Game/(?:SpaceKit|PolyHaven/Models)/[^/"]+', code)) - {"/Game/PolyHaven/Models/moon_rock_0"}:
        assert any((folder + "/").startswith(c + "/") for c in cooked), folder + " is not in DefaultGame.ini"
    used = set(re.findall(r'(?:StationModel|OwnPart)\(TEXT\("(\w+)"\)', code))
    assert used == {m[0] for m in MODELS}, used ^ {m[0] for m in MODELS}
    print("make_station_models selftest ok")


def render(out):
    """One picture per model, close and from ahead."""
    from make_sella_models import setup_render_scene, to_blender
    from mathutils import Vector
    os.makedirs(out, exist_ok=True)
    for name, builder, variant, size, ground, _ in MODELS:
        setup_render_scene(900, 600, ground=1000.0)
        for obj in [o for o in bpy.data.objects if o.type == "MESH"]:
            bpy.data.objects.remove(obj)
        to_blender(builder(variant), name)
        reach = max(size)
        data = bpy.data.cameras.new("cam")
        data.lens, data.clip_end = 35, 5000.0
        data.clip_start = reach * 0.01
        cam = bpy.data.objects.new("cam", data)
        middle = Vector((0, 0, 0 if ground is None else size[2] * 0.45))
        cam.location = middle + Vector((1.0, -1.0, 0.45)) * reach * 0.85
        cam.rotation_euler = (middle - cam.location).to_track_quat("-Z", "Y").to_euler()
        bpy.context.scene.collection.objects.link(cam)
        bpy.context.scene.camera = cam
        bpy.context.scene.render.filepath = os.path.join(out, name + ".png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[1:]  # Blender keeps its own flags before "--", a plain python3 run has none
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Station")
    parser.add_argument("--render", metavar="FOLDER")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
    elif args.render:
        render(args.render)
    else:
        for name, builder, variant, *_ in MODELS:
            export(dict(variant or {}, name=name), os.path.join(ROOT, args.out), builder, "WL station model:")
    return 0


if __name__ == "__main__":
    sys.exit(main())
