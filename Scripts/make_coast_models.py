"""The houses of the island coast (106.18): whitewashed Mediterranean houses with Aegean-blue or
bougainvillea-rose shutters and doors, pale pink plaster now and then, a terracotta tile roof or a
whitewashed Cycladic lime roof, two storeys, no balcony. They replace the cube facades of the coast
towns (`facades("Plaster_White", ...)` in `build_maps.py`), which read as grey boxes with painted windows.

The geometry reuses the farmhouse builder of the Sella houses (`make_sella_models.py`): the same boxes,
roofs, windows and shutters, so the town rows keep the triangle budget of the rest of the world. The rear
wall and both gable walls get window rows of their own, so every face of a house turned any way towards
the road is dressed as the cubes were.

Usage (headless):
  blender -b --python Scripts/make_coast_models.py -- --out RawAssets/Models/Coast [--render DIR]
  python3 -I Scripts/make_coast_models.py --selftest      # geometry only, no Blender needed
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_sella_models import (  # noqa: E402  (the path above has to come first)
    GROUND_H, MATERIALS, SHUTTER_W, UPPER_SILL, WINDOW_W, WINDOW_Z, Mesh, add_box, add_chimney, add_quad, add_roof, add_side_window,
    add_slab, add_window, bpy, build, ground_window_xs, render_sheet, upper_window_height, window_xs)
from make_village_models import add_dome, export as export_mesh  # noqa: E402

MATERIALS.update(dome_blue=((0.02, 0.10, 0.36), 0.35), awning_teal=((0.02, 0.22, 0.23), 0.8), awning_coral=((0.52, 0.11, 0.09), 0.8),
                 awning_navy=((0.02, 0.05, 0.16), 0.8), awning_pale=((0.72, 0.73, 0.74), 0.8), coast_stone=((0.46, 0.45, 0.44), 0.9))

# 125.3: slots setup_materials.py (coast_materials) gives a photo: texture, tint. One repeat per 2 m (make_village_models.face_uv)
SKIN = {"tile_coast": ("clay_roof_tiles", (1.9, 2.2, 3.8))}

# The five house rows of the coast towns: white with blue shutters twice (a tall house and a low Cycladic
# one with a whitewashed roof), white with rose shutters, pale pink with blue shutters and pale pink with
# rose shutters. All of them are the Sella farmhouse builder with plaster on both floors, no balcony.
COAST = (
    dict(name="coast_white_blue_a", style="farmhouse", width=9.0, depth=7.0, wall=2.9, upper=2.4,
         pitch=24.0, overhang=0.7, windows=3, balcony=False, wall_mat="plaster_white",
         upper_mat="plaster_white", roof_mat="tile_coast", shutter_mat="shutter_blue",
         door_mat="shutter_blue"),
    dict(name="coast_white_blue_b", style="farmhouse", width=8.2, depth=6.6, wall=2.7, upper=2.0,
         pitch=20.0, overhang=0.6, windows=3, balcony=False, wall_mat="plaster_white",
         upper_mat="plaster_white", roof_mat="lime_roof", shutter_mat="shutter_blue",
         door_mat="shutter_blue"),
    dict(name="coast_white_rose", style="farmhouse", width=7.6, depth=6.6, wall=2.8, upper=2.2,
         pitch=26.0, overhang=0.6, windows=3, balcony=False, wall_mat="plaster_white",
         upper_mat="plaster_white", roof_mat="tile_coast", shutter_mat="shutter_rose",
         door_mat="shutter_rose"),
    dict(name="coast_pink_blue", style="farmhouse", width=8.6, depth=6.8, wall=2.9, upper=2.3,
         pitch=23.0, overhang=0.7, windows=3, balcony=False, wall_mat="plaster_pink",
         upper_mat="plaster_pink", roof_mat="tile_coast", shutter_mat="shutter_blue",
         door_mat="shutter_blue"),
    dict(name="coast_pink_rose", style="farmhouse", width=7.4, depth=6.2, wall=2.8, upper=2.1,
         pitch=22.0, overhang=0.6, windows=3, balcony=False, wall_mat="plaster_pink",
         upper_mat="plaster_pink", roof_mat="tile_coast", shutter_mat="shutter_rose",
         door_mat="shutter_rose"),
)


# 125.3: three more kinds of house, so a row does not repeat after the fifth, and the churches of the squares
EXTRA = (
    dict(name="coast_pergola", kind="pergola", width=10.0, depth=6.6, wall=3.1, wall_mat="plaster_white", shutter_mat="shutter_blue", stripes=None),
    dict(name="coast_balcony", kind="balcony", style="farmhouse", width=9.4, depth=7.0, wall=3.0, upper=2.5, pitch=23.0, overhang=0.9,
         windows=3, balcony=True, wall_mat="plaster_white", upper_mat="plaster_white", roof_mat="tile_coast", shutter_mat="shutter_rose",
         door_mat="shutter_rose", stripes="awning_coral"),
    dict(name="coast_terrace", kind="terrace", width=9.0, depth=7.2, wall=3.0, wall_mat="plaster_pink", shutter_mat="shutter_blue", stripes="awning_teal"),
    dict(name="coast_church", kind="church", width=11.0, depth=16.0, wall=7.0, wall_mat="plaster_white"),
    dict(name="coast_chapel", kind="chapel", width=5.0, depth=7.4, wall=3.6, wall_mat="plaster_white"),
)


def add_awning(mesh, x, width, y, z, mat, reach=1.3):
    """Striped awning over a shop window: strips of 40 cm, every other one pale, a short valance in front."""
    count = max(3, int(round(width / 0.4)) | 1)
    step = width / count
    for i in range(count):
        x0 = x - width / 2 + i * step
        colour = mat if i % 2 == 0 else "awning_pale"
        add_quad(mesh, [(x0, y, z), (x0, y + reach, z - 0.45), (x0 + step, y + reach, z - 0.45), (x0 + step, y, z)], colour, "awning")
        add_quad(mesh, [(x0, y + reach, z - 0.45), (x0, y + reach, z - 0.65), (x0 + step, y + reach, z - 0.65), (x0 + step, y + reach, z - 0.45)], colour, "awning")


def add_flat_top(mesh, x0, x1, y0, y1, z, mat, parapet=0.9, thick=0.22):
    """Flat roof with a parapet all round and a pale floor."""
    add_box(mesh, ((x0 + x1) / 2, (y0 + y1) / 2, z + 0.04), (x1 - x0 - 2 * thick, y1 - y0 - 2 * thick, 0.08), "coast_stone", "body")
    for y in (y0 + thick / 2, y1 - thick / 2):
        add_box(mesh, ((x0 + x1) / 2, y, z + parapet / 2), (x1 - x0, thick, parapet), mat, "body")
    for x in (x0 + thick / 2, x1 - thick / 2):
        add_box(mesh, (x, (y0 + y1) / 2, z + parapet / 2), (thick, y1 - y0 - 2 * thick, parapet), mat, "body")


def add_door(mesh, x, y, w, h, mat, z=0.0):
    add_quad(mesh, [(x - w / 2, y, z), (x - w / 2, y, z + h), (x + w / 2, y, z + h), (x + w / 2, y, z)], mat, "door")


def arched(mesh, x, y, z, w, h, mat, part):
    """Opening with a round top on the front plane y: a rectangle under a half circle, h up to the crown."""
    r, n = w / 2, 8
    pts = [(x - r, y, z)] + [(x - r * math.cos(math.pi * i / n), y, z + h - r + r * math.sin(math.pi * i / n)) for i in range(n + 1)] + [(x + r, y, z)]
    mesh.add(pts, [(0, i, i + 1) for i in range(1, len(pts) - 1)], mat, part)


def build_extra(v):
    mesh, kind = Mesh(), v["kind"]
    if kind == "balcony":
        mesh = build_coast(v)
        for x in (-v["width"] * 0.3, v["width"] * 0.3):
            add_awning(mesh, x, 2.4, v["depth"] / 2 + 0.03, 2.75, v["stripes"])
        return mesh
    w, d, h, wall, front = v["width"], v["depth"], v["wall"], v["wall_mat"], v["depth"] / 2
    add_box(mesh, (0, 0, h / 2), (w, d, h), wall, "body")
    if kind in ("pergola", "terrace"):
        shutter = v["shutter_mat"]
        door = -1.2 if kind == "pergola" else 1.4
        for x in (-w * 0.36, w * 0.16, w * 0.38) if kind == "pergola" else (-w * 0.33, -w * 0.08):
            add_window(mesh, x, front + 0.02, WINDOW_Z, WINDOW_W, GROUND_H, "glass", shutter)
        for x in (-w * 0.3, 0.0, w * 0.3):
            rear_window(mesh, -front - 0.02, x, WINDOW_Z, WINDOW_W, GROUND_H, shutter)
        for side in (-1, 1):
            if kind == "pergola" or side < 0:                     # the stairs of the terrace run along the other wall
                for turn in (-1, 1):
                    side_window(mesh, side * w / 2, side, turn * d * 0.22, WINDOW_Z, WINDOW_W, GROUND_H, shutter)
        add_door(mesh, door, front + 0.02, 1.1, 2.2, shutter)
    if kind == "pergola":
        add_flat_top(mesh, -w / 2, w / 2, -front, front, h, wall, 0.45)
        for x in (-4.4, -1.5, 1.5, 4.4):
            add_box(mesh, (x, front + 2.6, 1.25), (0.26, 0.26, 2.5), wall, "body")
        for y in (front + 0.12, front + 2.6):
            add_box(mesh, (0, y, 2.58), (9.4, 0.14, 0.16), "wood_mid", "beam")
        for i in range(15):
            add_box(mesh, (-4.55 + 0.65 * i, front + 1.4, 2.72), (0.09, 3.1, 0.12), "wood_mid", "beam")
        # vine on half of the beams
        for i in range(7):
            add_box(mesh, (-3.9 + 0.55 * i, front + 1.5 + 0.3 * math.sin(i * 2.0), 2.86 + 0.03 * (i % 3)), (0.7, 1.9 + 0.4 * math.cos(i), 0.14), "shutter_green", "vine")
    elif kind == "terrace":
        # a smaller upper room, the terrace before it, the stairs outside on the right
        add_flat_top(mesh, -w / 2, w / 2, -front, front, h, wall)
        add_box(mesh, (-1.6, -front + 1.9, h + 1.3), (5.6, 3.6, 2.6), wall, "body")
        add_box(mesh, (-1.6, -front + 1.9, h + 2.7), (6.0, 4.0, 0.2), "lime_roof", "roof")
        top = -front + 3.7 + 0.02
        add_door(mesh, -0.4, top, 1.0, 2.1, shutter, h + 0.1)
        add_window(mesh, -2.8, top, h + 0.9, WINDOW_W, GROUND_H, "glass", shutter)
        steps = 12
        for i in range(steps):
            z = h * (i + 1) / steps
            add_box(mesh, (w / 2 + 0.5, front - 0.4 - 0.36 * i, z / 2), (1.0, 0.36, z), wall, "body")
        add_awning(mesh, -w * 0.205, 3.9, front + 0.03, 2.75, v["stripes"])
    elif kind == "chapel":
        add_flat_top(mesh, -w / 2, w / 2, -front, front, h, wall, 0.35)
        add_box(mesh, (0, -0.6, h + 0.55), (3.5, 3.5, 0.95), wall, "body")
        add_dome(mesh, (0, -0.6, h + 1.02), 1.65, 1.6, 16, 6, "dome_blue", "dome")
        add_box(mesh, (0, -0.6, h + 3.0), (0.07, 0.07, 0.9), "plaster_white", "cross")
        add_box(mesh, (0, -0.6, h + 3.15), (0.42, 0.07, 0.07), "plaster_white", "cross")
        # bell gable over the door: two piers and a lintel, the opening is open
        for x in (-0.62, 0.62):
            add_box(mesh, (x, front - 0.2, h + 0.95), (0.36, 0.4, 1.5), wall, "body")
        add_box(mesh, (0, front - 0.2, h + 1.85), (1.6, 0.4, 0.3), wall, "body")
        add_box(mesh, (0, front - 0.2, h + 1.35), (0.34, 0.3, 0.42), "metal", "bell")
        arched(mesh, 0, front + 0.02, 0.0, 1.3, 2.5, "shutter_blue", "door")
        for side in (-1, 1):
            for y in (-1.6, 1.2):
                add_side_window(mesh, side * (w / 2 + 0.02), y, 1.7, 0.5, 1.1, "glass", side)
    elif kind == "church":
        add_roof(mesh, d, w, h, math.radians(22.0), 0.25, "lime_roof", wall)  # its ridge runs along X: turned below
        mesh.verts[8:] = [(-y, x, z) for x, y, z in mesh.verts[8:]]
        # the dome over the crossing, on a drum with windows
        base = h + 1.0
        add_box(mesh, (0, -2.8, base + 0.75), (6.6, 6.6, 2.7), wall, "body")
        add_box(mesh, (0, -2.8, base + 2.2), (7.0, 7.0, 0.2), "coast_stone", "body")
        add_dome(mesh, (0, -2.8, base + 2.3), 3.2, 3.0, 20, 8, "dome_blue", "dome")
        add_box(mesh, (0, -2.8, base + 5.9), (0.1, 0.1, 1.4), "plaster_white", "cross")
        add_box(mesh, (0, -2.8, base + 6.2), (0.7, 0.1, 0.1), "plaster_white", "cross")
        add_box(mesh, (0, -front - 1.4, 2.6), (5.0, 2.8, 5.2), wall, "body")  # apse
        add_box(mesh, (0, -front - 1.4, 5.3), (5.3, 3.1, 0.2), "lime_roof", "roof")
        # front: portal in a stone frame, a round window, steps
        arched(mesh, 0, front + 0.03, 0.3, 2.7, 4.0, "coast_stone", "door_frame")
        arched(mesh, 0, front + 0.05, 0.3, 2.1, 3.6, "shutter_blue", "door")
        arched(mesh, 0, front + 0.03, 5.2, 1.5, 1.5, "glass", "windows")
        for i in range(2):
            add_box(mesh, (0, front + 0.75 - 0.3 * i, 0.075 + 0.15 * i), (4.4 - 0.6 * i, 1.5 - 0.6 * i, 0.15), "coast_stone", "body")
        for side in (-1, 1):
            for y in (-6.0, 0.8, 3.6, 6.2):
                add_side_window(mesh, side * (w / 2 + 0.02), y, 2.4, 0.9, 2.6, "glass", side)
        # the bell tower stands beside the front, its belfry open to all sides
        tx, ty, s = w / 2 + 2.4, front - 1.8, 3.4
        add_box(mesh, (tx, ty, 5.6), (s, s, 11.2), wall, "body")
        add_box(mesh, (tx, ty, 11.3), (s + 0.4, s + 0.4, 0.2), "coast_stone", "body")
        for a in (-1, 1):
            for b in (-1, 1):
                add_box(mesh, (tx + a * (s / 2 - 0.4), ty + b * (s / 2 - 0.4), 12.8), (0.8, 0.8, 2.8), wall, "body")
        add_box(mesh, (tx, ty, 14.6), (s, s, 0.8), wall, "body")
        add_box(mesh, (tx, ty, 15.1), (s + 0.4, s + 0.4, 0.2), "coast_stone", "body")
        add_box(mesh, (tx, ty, 13.4), (0.9, 0.9, 1.1), "metal", "bell")
        add_box(mesh, (tx, ty, 14.1), (0.12, s - 0.6, 0.12), "wood_dark", "bell")
        add_dome(mesh, (tx, ty, 15.2), 1.6, 1.7, 14, 6, "dome_blue", "dome")
        add_box(mesh, (tx, ty, 17.6), (0.08, 0.08, 1.6), "plaster_white", "cross")
        add_box(mesh, (tx, ty, 17.9), (0.6, 0.08, 0.08), "plaster_white", "cross")
        for y in (ty + s / 2 + 0.02,):
            add_window(mesh, tx, y, 6.5, 0.6, 1.6, "glass")
    return mesh


def side_window(mesh, x_face, side, y, z, w, h, mat_shutter):
    """A window and its two shutters on a gable side wall (the plane x = x_face, facing +-X). The glass
    stands 2 cm proud of the plaster like the front windows of the Sella builder, or it z-fights the wall."""
    x_glass = x_face + side * 0.02
    if side > 0:
        corners = [(x_glass, y + w / 2, z), (x_glass, y + w / 2, z + h), (x_glass, y - w / 2, z + h),
                   (x_glass, y - w / 2, z)]
    else:
        corners = [(x_glass, y - w / 2, z), (x_glass, y - w / 2, z + h), (x_glass, y + w / 2, z + h),
                   (x_glass, y + w / 2, z)]
    add_quad(mesh, corners, "glass", "windows")
    if mat_shutter:
        for turn in (-1, 1):
            cy = y + turn * (w / 2 + SHUTTER_W / 2 + 0.02)
            add_box(mesh, (x_face + side * 0.03, cy, z + h / 2), (0.06, SHUTTER_W, h), mat_shutter,
                    "shutters")


def rear_window(mesh, y_face, x, z, w, h, mat_shutter):
    """A window and its two shutters on the rear eave wall (the plane y = y_face, facing -Y); the front
    rows come from the Sella builder, the rear ones keep a house turned with its back to the road dressed."""
    add_quad(mesh, [(x + w / 2, y_face, z), (x + w / 2, y_face, z + h), (x - w / 2, y_face, z + h),
                    (x - w / 2, y_face, z)], "glass", "windows")
    if mat_shutter:
        for turn in (-1, 1):
            cx = x + turn * (w / 2 + SHUTTER_W / 2 + 0.02)
            add_box(mesh, (cx, y_face - 0.03, z + h / 2), (SHUTTER_W, 0.06, h), mat_shutter, "shutters")


def build_coast(variant):
    """One coast house: the Sella builder's body, roof and front row plus a chimney, the rear row and the
    side windows, so no face of a house turned any way towards the road is blank plaster."""
    mesh = build(variant)
    add_chimney(mesh, variant, -variant["width"] * 0.28)
    # the farmhouse upper floor stands 8 cm proud of the ground floor on every side
    rows = [(0.0, WINDOW_Z, GROUND_H),
            (0.08, variant["wall"] + UPPER_SILL, upper_window_height(variant))]
    for proud, z, h in rows:
        y_rear = -(variant["depth"] / 2.0 + proud) - 0.02
        for x in ground_window_xs(variant) if z == WINDOW_Z else window_xs(variant["width"], variant["windows"]):
            rear_window(mesh, y_rear, x, z, WINDOW_W, h, variant["shutter_mat"])
    for side in (-1, 1):
        for proud, z, h in rows:
            x_face = side * (variant["width"] / 2.0 + proud)
            for turn in (-1, 1):
                side_window(mesh, x_face, side, turn * variant["depth"] * 0.22, z, WINDOW_W, h,
                            variant["shutter_mat"])
    return mesh


def make(variant):
    return build_extra(variant) if "kind" in variant else build_coast(variant)


def selftest():
    total = 0
    for v in COAST:
        m = build_coast(v)
        tris = m.tris()
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert tris < 4000, "%s: %d triangles, too heavy for the town rows" % (v["name"], tris)
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert 3.0 <= z1 <= 9.0, "%s: height %.2f m" % (v["name"], z1)
        assert 15.0 <= v["pitch"] <= 32.0, "%s: pitch %.0f deg is not a coast roof" % (v["name"], v["pitch"])
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for f in m.faces:
            assert 3 <= len(f) <= 4, "%s: face with %d corners" % (v["name"], len(f))
        for part, first, last in m.spans:
            if part in ("body", "base", "roof", "gable", "shutters", "chimney"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        xs = window_xs(v["width"], v["windows"])
        ground = ground_window_xs(v)
        # front and rear rows plus 8 side windows: two per gable wall and storey
        expected = 2 * (len(xs) + len(ground)) + 8
        assert m.parts.get("windows", 0) == expected, "%s: %d windows, expected %d" % (
            v["name"], m.parts.get("windows", 0), expected)
        assert m.parts.get("shutters", 0) == 2 * expected, "%s: %d shutters, expected %d" % (
            v["name"], m.parts.get("shutters", 0), 2 * expected)
        assert m.parts.get("chimney", 0) == 2, "%s: chimney missing" % v["name"]
        # the windows of both eave walls and both gable walls stand proud of the plaster, not in its plane
        window_verts = [m.verts[i] for p, first, last in m.spans if p == "windows"
                        for f in m.faces[first:last] for i in f]
        wall_y = v["depth"] / 2.0
        assert max(p[1] for p in window_verts) > wall_y + 0.015 and \
            min(p[1] for p in window_verts) < -wall_y - 0.015, \
            "%s: no window on the rear wall" % v["name"]
        side_x = [abs(p[0]) for p in window_verts if abs(p[0]) > v["width"] / 2.0]
        assert len(side_x) == 32, "%s: %d side-window vertices, expected 32" % (v["name"], len(side_x))
        assert min(side_x) > v["width"] / 2.0 + 0.015, \
            "%s: a side window lies in the wall plane (x %.3f)" % (v["name"], min(side_x))
        total += tris
        print("WL coast %-19s %4d tris, %.1f x %.1f m, %.1f m high, pitch %.0f deg" % (
            v["name"], tris, x1 - x0, y1 - y0, z1, v["pitch"]))
    for v in EXTRA:  # 125.3
        m = build_extra(v)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        high = {"church": 22.0, "chapel": 8.0}.get(v["kind"], 9.0)
        assert m.tris() < 4000 and abs(z0) < 1e-6 and 3.0 <= z1 <= high, "%s: %d triangles, %.2f to %.2f m" % (v["name"], m.tris(), z0, z1)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for part, first, last in m.spans:
            if part in ("body", "roof", "gable", "dome", "bell", "beam", "vine", "cross", "shutters"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        total += m.tris()
        print("WL coast %-19s %4d tris, %.1f x %.1f m, %.1f m high" % (v["name"], m.tris(), x1 - x0, y1 - y0, z1))
    print("WL coast selftest: %d houses, %d triangles together" % (len(COAST) + len(EXTRA), total))


def main():
    argv = sys.argv[1:]
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Coast")
    parser.add_argument("--render", default=None)
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    selftest()
    if args.selftest:
        return
    if bpy is None:
        raise SystemExit("Blender module bpy missing: run this script with blender -b --python")
    for variant in COAST + EXTRA:
        export_mesh(variant["name"], make(variant), args.out)
    if args.render:
        for name, variants in (("coast_houses.png", COAST), ("coast_houses_new.png", EXTRA)):
            render_sheet(args.render, name, variants, make, 3000, 1000, "WL coast render:", yaw=math.radians(30.0))


if __name__ == "__main__":
    main()
