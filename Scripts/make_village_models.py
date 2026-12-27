"""The buildings of the villages world: Bavarian houses (79.1), the clay village (79.2) and the Chinese
village (79.3).

The Bavarian set: white plastered gable houses with a steep tiled roof, dark half-timber on the gable,
green or brown shutters and a balcony with a turned rail under the gable: the farmhouse, the inn with its
raised lift gable and the small retirement house. The clay set: sun-dried earth under a thatched dome or a
flat roof of packed clay, small deep-set windows in a fieldstone frame, and the yard wall with its wooden
gate. The Chinese set: one-storey plastered houses around a courtyard, red lacquer columns under the
eave, a hip roof of grey tiles whose cross-section is a guided curve (concave, with the eave pulled up),
a raised ridge with ornaments at both ends, lattice windows built from real bars, and a courtyard wall
under a tiled coping; a compound, a single house and a small gate house. The geometry reuses the builders
of the Sella houses (`make_sella_models.py`): boxes, roofs, windows and shutters are the same code, so a
village of these buildings keeps the triangle budget of the rest of the world.

Coordinates in Blender: meters, X = along the ridge, Y = across (the front faces +Y), Z = up, origin on
the ground in the middle of the footprint. Unreal imports that with X lateral and -Y forward.

Usage (headless):
  blender -b --python Scripts/make_village_models.py -- --out RawAssets/Models/Villages [--render DIR]
  python3 -I Scripts/make_village_models.py --selftest      # geometry only, no Blender needed
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_sella_models import (  # noqa: E402  (the path above has to come first)
    BALCONY_RAIL, GABLE_THICKNESS, GROUND_H, MATERIALS, ROOF_THICKNESS, UPPER_SILL, WINDOW_W,
    WINDOW_Z, Mesh, add_box, add_cylinder, add_quad, add_roof, add_slab, add_window, bpy,
    ground_window_xs, setup_render_scene, aim, render, to_blender, upper_window_height, window_xs)
from make_transit_models import letter  # noqa: E402

# 121.3: the texture on each material and its tint = wanted colour / mean colour of the texture (linear), laid by
# village_materials() in setup_materials.py; the GLBs carry only UVs of one repeat per TILE_M. Colour alone: at the
# distance of the road the relief of a house is its shadow
TILE_M = 2.0
PLASTER, TILES, COBBLE, PLANKS = "painted_plaster_wall", "clay_roof_tiles", "cobblestone_pavement", "weathered_planks"
SKIN = {
    "plaster_white": (PLASTER, (1.9, 2.0, 1.95)),
    "tile": (TILES, (1.9, 2.2, 3.8)), "tile_grey": ("roof_tiles", (0.51, 0.83, 1.5)), "tile_dark": ("roof_tiles", (0.24, 0.39, 0.70)),
    "fieldstone": (COBBLE, (2.0, 2.2, 2.5)), "stone": (COBBLE, (2.1, 2.4, 2.9)),
    "wood_dark": (PLANKS, (2.0, 1.7, 1.4)), "wood_mid": (PLANKS, (4.0, 3.4, 2.6)),
    "clay_plaster": ("clay_plaster", (2.95, 3.7, 6.4)), "clay_block_wall": ("clay_plaster", (2.55, 3.2, 5.5)),
    "clay_flat": ("clay_plaster", (2.75, 3.5, 6.2)), "straw": ("thatch_roof_angled", (3.67, 3.73, 3.56)),
    "square_cobble": ("cobblestone_floor_05", (1.05, 1.2, 1.75)), "square_clay": ("clay_plaster", (2.0, 2.7, 4.9)),
}
# House materials without a texture on purpose
PLAIN = {"glass", "shutter_green", "shutter_brown", "red_lacquer", "metal"}

SILL = 0.25          # the stone sill the plastered house stands on
UPPER_PROUD = 0.10   # the upper floor stands a hand's width proud of the ground floor
DOOR_W = 1.10
DOOR_H = 2.15

CLAY_BASE = 0.40     # the fieldstone base the clay walls stand on
ROUND_SIDES = 16     # the drum of the round hut and the rings of its dome
DOME_RINGS = 4
SMOKE_R = 0.20       # the stone smoke hole at the crown of the dome
YARD_H = 2.20        # the yard wall, high enough that a rider does not look over it
YARD_THICK = 0.35
GATE_POST = 0.44     # the stone gate post either side of the opening

BAVARIAN = (
    {"name": "bauernhaus", "width": 13.0, "depth": 9.4, "wall": 2.9, "upper": 2.5, "pitch": 48.0,
     "overhang": 0.9, "windows": 4, "shutter": "shutter_green", "balcony": True, "lift": False},
    {"name": "gasthaus", "width": 11.0, "depth": 8.6, "wall": 3.0, "upper": 2.6, "pitch": 45.0,
     "overhang": 0.9, "windows": 3, "shutter": "shutter_brown", "balcony": True, "lift": True},
    {"name": "austragshaus", "width": 7.4, "depth": 6.4, "wall": 2.6, "upper": 2.2, "pitch": 52.0,
     "overhang": 0.7, "windows": 2, "shutter": "shutter_green", "balcony": False, "lift": False},
)

CLAY = (
    {"name": "clay_hut_round", "kind": "round", "width": 4.2, "depth": 4.2, "radius": 2.0,
     "wall": 2.45, "dome": 1.35, "windows": 4},
    {"name": "clay_courtyard", "kind": "courtyard", "width": 6.0, "depth": 8.0, "wall": 2.70,
     "yard": 5.0, "gate": 1.5, "windows": 4},
    {"name": "clay_storehouse", "kind": "storehouse", "width": 3.6, "depth": 3.4, "wall": 2.10,
     "stilt": 1.35, "windows": 1},
)


CHINESE = (
    {"name": "chinese_compound", "kind": "compound", "width": 9.0, "depth": 10.4, "hall": 4.2,
     "wing_w": 3.0, "gate": 1.6, "windows": 2},
    {"name": "chinese_house", "kind": "house", "width": 7.2, "depth": 8.6, "hall": 3.8,
     "wing_w": 2.8, "gate": 1.4, "windows": 1},
    {"name": "chinese_gate", "kind": "gate", "width": 4.2, "depth": 2.8, "wall": 2.6, "gate": 1.4},
)


def add_bar(mesh, a, b, thick, normal, mat, part=None):
    """A timber from a to b, `thick` across, lying in the plane with the given normal.

    add_box only builds axis-aligned solids, and a brace of a half-timbered gable or a roof strut is
    not: this makes the eight corners of a beam along the segment. The face table is the one of
    add_box, mapped onto the local frame (p, n, e) — p = n x e, so the frame is right-handed and the
    beam winds outward like every box in the kit."""
    (ax, ay, az), (bx, by, bz) = a, b
    ex, ey, ez = bx - ax, by - ay, bz - az
    length = math.sqrt(ex * ex + ey * ey + ez * ez)
    assert length > 1e-6, "zero-length timber"
    ex, ey, ez = ex / length, ey / length, ez / length
    nx, ny, nz = normal
    nl = math.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / nl, ny / nl, nz / nl
    # p = n x e, the width of the beam inside its plane
    px, py, pz = ny * ez - nz * ey, nz * ex - nx * ez, nx * ey - ny * ex
    h = thick / 2.0

    def at(p, sx, sy):
        return (p[0] + px * sx + nx * sy, p[1] + py * sx + ny * sy, p[2] + pz * sx + nz * sy)

    # the same eight corners in the order of add_box: first the four at the a end, then the four at b
    verts = [at(a, -h, -h), at(a, h, -h), at(a, h, h), at(a, -h, h),
             at(b, -h, -h), at(b, h, -h), at(b, h, h), at(b, -h, h)]
    faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    mesh.add(verts, faces, mat, part)


def add_half_timber(mesh, side, x_face, half_depth, z_eave, rise, mat="wood_dark"):
    """The dark frame of a Bavarian gable: three rails across the triangle, a king post from the eave to
    just below the ridge cap and a brace under each roof plane. The rails span the wall face to 7 cm out,
    the post and the braces are set 4 cm into the plaster and stand 11 cm proud, so the frame reads at the
    distance the villages are seen from."""
    x = side * (x_face + 0.035)  # the frame of the gable end the side names
    for t in (0.0, 0.30, 0.58):  # rails, shorter as the triangle narrows
        width = 2.0 * half_depth * (1.0 - t) - 0.12
        if width > 0.6:
            add_box(mesh, (x, 0.0, z_eave + t * rise - 0.07), (0.07, width, 0.14), mat, "timber")
    add_bar(mesh, (x, 0.0, z_eave - 0.14), (x, 0.0, z_eave + rise - 0.18), 0.15, (1.0, 0.0, 0.0),
            mat, "timber")
    for s in (-1, 1):
        add_bar(mesh, (x, s * (half_depth - 0.22), z_eave + 0.05),
                (x, 0.0, z_eave + rise * 0.52), 0.13, (1.0, 0.0, 0.0), mat, "timber")


def add_gable_balcony(mesh, x_face, side, depth, z_floor, reach=0.75):
    """Balcony on the gable end, where a Bavarian house shows it: floor slab, top rail, a wide board under
    the balusters, balusters every 28 cm, two corner posts and the side rails — the rail of the front
    balcony of the Sella farmhouses, turned a quarter."""
    length = depth - 1.6
    x_out = x_face + side * reach
    z_rail = z_floor + BALCONY_RAIL - 0.04
    add_box(mesh, (x_face + side * reach / 2.0, 0.0, z_floor), (reach, length, 0.10), "wood_mid",
            "balcony")
    add_box(mesh, (x_out, 0.0, z_rail), (0.07, length, 0.08), "wood_mid", "balcony")
    # the board carries the balusters, as on the Sella balcony: 0.05 m higher and they hang in the air
    add_box(mesh, (x_out, 0.0, z_floor + 0.30), (0.05, length, 0.16), "wood_mid", "balcony")
    count = max(2, int(length / 0.28))
    for i in range(1, count):  # the two ends are taken by the corner posts
        y = -length / 2 + i * length / count
        add_box(mesh, (x_out, y, z_floor + 0.62), (0.035, 0.035, 0.74), "wood_mid", "balcony")
    for s in (-1, 1):
        add_box(mesh, (x_out, s * length / 2.0, z_floor + 0.50), (0.07, 0.07, 1.0), "wood_mid",
                "balcony")
        for z in (z_rail, z_floor + 0.58):
            add_box(mesh, (x_face + side * reach / 2.0, s * length / 2.0, z), (reach, 0.07, 0.06),
                    "wood_mid", "balcony")


def add_gable_door(mesh, x_face, side, z0, w=1.0, h=2.05, mat="wood_dark"):
    """The door onto the gable balcony: one dark quad, wound so it faces out of the wall."""
    x = x_face + side * 0.02
    corners = [(x, w / 2.0, z0), (x, w / 2.0, z0 + h), (x, -w / 2.0, z0 + h), (x, -w / 2.0, z0)]
    if side < 0:
        corners.reverse()
    add_quad(mesh, corners, mat, "door")


def add_y_gable(mesh, y_outer, y_inner, half_width, z_top, ridge, mat, part):
    """A triangular gable closing a roof at one Y end. add_gable builds the same in the X plane; the swapped
    axes turn the winding, hence the reverse for the far side."""
    outer = [(-half_width, y_outer, z_top), (half_width, y_outer, z_top), (0.0, y_outer, ridge)]
    inner = [(-half_width, y_inner, z_top), (half_width, y_inner, z_top), (0.0, y_inner, ridge)]
    faces = [(0, 1, 2), (5, 4, 3), (0, 3, 4, 1), (1, 4, 5, 2), (2, 5, 3, 0)]
    if y_outer > y_inner:  # swapped axes turn the winding: the gable at +Y needs it reversed, the one at -Y
        faces = [tuple(reversed(f)) for f in faces]  # not (add_gable reverses for -X instead)
    mesh.add(outer + inner, faces, mat, part)


def add_lift_roof(mesh, width, depth, z_top, pitch, overhang, mat_roof, mat_wall):
    """The small gable roof of the lift box with its ridge along Y, so the gable faces the street. add_roof
    runs the ridge along X: under that roof the lift windows and the winch beam would sit in a wall under a
    slope instead of in a gable, and the box would read as a dormer."""
    ridge = z_top + (width / 2.0) * math.tan(pitch)
    x_eave = width / 2.0 + overhang
    z_eave = z_top - overhang * math.tan(pitch)
    y_side = depth / 2.0 + overhang
    add_slab(mesh, [(0.0, y_side, ridge), (0.0, -y_side, ridge), (x_eave, -y_side, z_eave),
                    (x_eave, y_side, z_eave)], mat_roof, "lift_roof")
    add_slab(mesh, [(0.0, -y_side, ridge), (0.0, y_side, ridge), (-x_eave, y_side, z_eave),
                    (-x_eave, -y_side, z_eave)], mat_roof, "lift_roof")
    add_box(mesh, (0.0, 0.0, ridge - 0.05), (0.16, depth + 2 * overhang - 0.02, 0.14), mat_roof,
            "lift_roof")
    for side in (-1, 1):
        y_outer = side * depth / 2.0
        add_y_gable(mesh, y_outer, y_outer - side * GABLE_THICKNESS, width / 2.0, z_top - 0.02,
                    ridge - 0.02, mat_wall, "lift_roof")


def add_lift_gable(mesh, z_top, rise, pitch, mat_wall="plaster_white", mat_roof="tile"):
    """The Aufzugsgiebel of the inn: a small windowed box riding on the ridge under its own gable roof, with
    the pull-out beam the hay was winched under — the one thing that makes an inn an inn. The box stands
    half inside the main roof, so its windows go above the roof surface at its face: below that they
    would be buried, and the box has to read as a storey and not as a chimney."""
    w, d, h = 2.6, 2.0, 1.8
    z0 = z_top + rise * 0.55
    z_face = z_top + rise - (d / 2.0) * math.tan(pitch)  # the main roof where the box breaks out
    add_box(mesh, (0.0, 0.0, z0 + h / 2.0), (w, d, h), mat_wall, "lift")
    for x in (-0.62, 0.62):
        add_quad(mesh, [(x - 0.28, d / 2.0 + 0.01, z_face + 0.10), (x - 0.28, d / 2.0 + 0.01, z0 + h - 0.16),
                        (x + 0.28, d / 2.0 + 0.01, z0 + h - 0.16), (x + 0.28, d / 2.0 + 0.01, z_face + 0.10)],
                 "glass", "lift_windows")
    add_lift_roof(mesh, w, d, z0 + h, math.radians(42.0), 0.35, mat_roof, mat_wall)
    add_box(mesh, (0.0, d / 2.0 + 0.55, z0 + h - 0.60), (0.20, 1.6, 0.20), "wood_dark", "lift")


def add_chimney(mesh, ridge, x, mat="stone"):
    """A chimney and its cap on the ridge; without one the long white roofs read as cardboard. The box
    reaches 0.8 m down into the roof, or the sloping planes leave a gap under its front and back."""
    add_box(mesh, (x, 0.0, ridge + 0.1), (0.7, 0.7, 1.8), mat, "chimney")
    add_box(mesh, (x, 0.0, ridge + 1.06), (0.9, 0.9, 0.12), mat, "chimney")


def wall_point(radius, angle, t, out, z):
    """A point on (or `out` in front of) the drum of a round hut, t metres round the wall from `angle`."""
    a = angle + t / radius
    return (math.cos(a) * (radius + out), math.sin(a) * (radius + out), z)


def wall_normal(radius, angle, t):
    a = angle + t / radius
    return (math.cos(a), math.sin(a), 0.0)


def add_round_leaf(mesh, radius, angle, z, w, h, mat, part):
    """Glass or door leaf in two halves that follow the wall, 2 cm in front of it."""
    ts = (w / 2.0, 0.0, -w / 2.0)
    mesh.add([wall_point(radius, angle, t, 0.02, zz) for t in ts for zz in (z, z + h)], [(0, 1, 3, 2), (2, 3, 5, 4)], mat, part)


def add_round_frame(mesh, radius, angle, z, w, h):
    """Sill, lintel and two jambs of fieldstone standing 0.12 m out of the round wall, with the glass 2 cm
    off the clay and so 10 cm behind their face: the opening reads as a window set deep into the wall. The
    sill and the lintel stand 1 cm prouder than the jambs, or their overlapping ends meet face to face and
    flicker."""
    # 121.3: sill and lintel in four pieces that follow the wall, the jambs with their back 3 cm in the clay: a straight
    # beam of 1.1 m left 7 cm of air behind its ends. The stones reach 13 (jambs 12) cm out of the wall
    reach = w / 2.0 + 0.14
    for zz in (z - 0.07, z + h + 0.07):
        for k in range(4):
            a, b = -reach + reach * k / 2.0, -reach + reach * (k + 1) / 2.0
            add_bar(mesh, wall_point(radius, angle, a, 0.05, zz), wall_point(radius, angle, b, 0.05, zz), 0.16,
                    wall_normal(radius, angle, (a + b) / 2.0), "fieldstone", "frames")
    for t in (-w / 2.0 - 0.09, w / 2.0 + 0.09):
        add_bar(mesh, wall_point(radius, angle, t, 0.045, z - 0.14),
                wall_point(radius, angle, t, 0.045, z + h + 0.14), 0.15, wall_normal(radius, angle, t), "fieldstone", "frames")


def add_round_window(mesh, radius, angle, z, w, h):
    """A small window on the wall of the drum, its glass 2 cm off the clay."""
    add_round_leaf(mesh, radius, angle, z, w, h, "glass", "windows")
    add_round_frame(mesh, radius, angle, z, w, h)


def add_round_door(mesh, radius, angle, z0, w, h):
    """The door of the round hut: a dark leaf in the same fieldstone frame as its windows."""
    add_round_leaf(mesh, radius, angle, z0, w, h, "wood_dark", "door")
    add_round_frame(mesh, radius, angle, z0, w, h)


def add_dome(mesh, center, radius, height, sides, rings, mat, part=None):
    """A closed dome over a round body, from the wall up to a point. add_cone would give a pointed roof
    of a fairy tale; the flattened dome is what a hut of sun-dried clay carries under its thatch."""
    cx, cy, cz = center
    verts = []
    for k in range(rings):  # the last ring would collapse into one point: that point is its own vertex
        t = k / float(rings)
        r = radius * math.cos(t * math.pi / 2.0)
        z = cz + height * math.sin(t * math.pi / 2.0)
        verts += [(cx + math.cos(2.0 * math.pi * i / sides) * r,
                   cy + math.sin(2.0 * math.pi * i / sides) * r, z) for i in range(sides)]
    apex = len(verts)
    verts.append((cx, cy, cz + height))
    faces = [(k * sides + i, k * sides + (i + 1) % sides, (k + 1) * sides + (i + 1) % sides,
              (k + 1) * sides + i) for k in range(rings - 1) for i in range(sides)]
    last = (rings - 1) * sides
    faces += [(last + i, last + (i + 1) % sides, apex) for i in range(sides)]
    faces += [(0, i + 1, i) for i in range(1, sides - 1)]  # base fan, facing down
    mesh.add(verts, faces, mat, part)


def add_flat_roof(mesh, width, depth, z_top, overhang=0.35, parapet=0.45):
    """The flat roof of a clay house: a slab of packed earth overhanging the wall, with a low parapet.
    A pitched roof of tiles belongs to the mountain villages, not to a house of earth."""
    w, d = width + 2 * overhang, depth + 2 * overhang
    add_box(mesh, (0.0, 0.0, z_top + 0.06), (w, d, 0.12), "clay_flat", "roof")
    z_par = z_top + 0.12 + parapet / 2.0
    for side in (-1, 1):
        add_box(mesh, (0.0, side * (d / 2.0 - 0.14), z_par), (w, 0.28, parapet), "clay_block_wall",
                "parapet")
        add_box(mesh, (side * (w / 2.0 - 0.14), 0.0, z_par), (0.28, d - 0.56, parapet),
                "clay_block_wall", "parapet")


def add_deep_frame(mesh, x, y, z, w, h, side=1):
    """Four fieldstone beams around an opening in a clay wall facing +Y (side 1) or -Y (side -1), standing
    0.12 m proud of it. Sill and lintel stand 1 cm prouder than the jambs, or their overlapping ends meet
    face to face and flicker."""
    for zz in (z - 0.07, z + h + 0.07):
        add_box(mesh, (x, y + side * 0.03, zz), (w + 0.28, 0.20, 0.14), "fieldstone", "frames")
    for s in (-1, 1):
        add_box(mesh, (x + s * (w / 2.0 + 0.09), y + side * 0.02, z + h / 2.0),
                (0.14, 0.20, h + 0.28), "fieldstone", "frames")


def add_deep_window(mesh, x, y, z, w, h, side=1):
    """A small window set into a clay wall facing +Y or -Y; the glass sits on the wall and the stone frame
    stands a hand's width out of it."""
    tx = -side  # along the wall, so the quad winds outward like the windows of the Sella houses
    yg = y + side * 0.02
    add_quad(mesh, [(x + tx * w / 2.0, yg, z), (x + tx * w / 2.0, yg, z + h),
                    (x - tx * w / 2.0, yg, z + h), (x - tx * w / 2.0, yg, z)], "glass", "windows")
    add_deep_frame(mesh, x, y, z, w, h, side)


def add_deep_door(mesh, x, y, z0, w, h, side=1):
    """The wooden leaf and its fieldstone frame, in the same plane as the windows."""
    tx = -side
    yg = y + side * 0.02
    add_quad(mesh, [(x + tx * w / 2.0, yg, z0), (x + tx * w / 2.0, yg, z0 + h),
                    (x - tx * w / 2.0, yg, z0 + h), (x - tx * w / 2.0, yg, z0)], "wood_dark", "door")
    add_deep_frame(mesh, x, y, z0, w, h, side)


def add_yard_wall(mesh, half_width, y_front, y_end, gate_w, height=YARD_H, thick=YARD_THICK):
    """Three clay walls closing the yard in front of the house. The front wall opens in a gate: two halves
    either side of the fieldstone posts, a timber lintel over them and the wooden leaf closing the gap."""
    length = y_end - y_front
    for side in (-1, 1):
        add_box(mesh, (side * half_width, y_front + length / 2.0, height / 2.0),
                (thick, length, height), "clay_block_wall", "wall")
    gate_half = gate_w / 2.0
    for side in (-1, 1):
        end = gate_half + GATE_POST  # where the wall half ends
        add_box(mesh, (side * (half_width + end) / 2.0, y_end, height / 2.0),
                (half_width - end, thick, height), "clay_block_wall", "wall")
        # the posts end 2 cm inside the lintel: level with it their tops meet it face to face and flicker
        add_box(mesh, (side * (gate_half + GATE_POST / 2.0), y_end, (height + 0.26) / 2.0),
                (GATE_POST, thick + 0.18, height + 0.26), "fieldstone", "gate_post")
    # the lintel stands 2 cm proud of the posts, or their overlapping faces flicker black
    add_box(mesh, (0.0, y_end, height + 0.16), (gate_w + 2 * GATE_POST + 0.10, thick + 0.22, 0.24),
            "wood_dark", "lintel")
    leaf_h = height - 0.25
    add_box(mesh, (0.0, y_end, leaf_h / 2.0 + 0.03), (gate_w - 0.06, 0.09, leaf_h), "wood_mid",
            "gate")
    for z in (0.55, leaf_h - 0.45):  # two rails across the leaf, on its outside
        add_box(mesh, (0.0, y_end + 0.08, z), (gate_w - 0.22, 0.14, 0.12), "wood_dark", "gate")


def add_oven(mesh, x, y, radius=0.65):
    """The bread oven in the yard: a low drum of clay blocks under its own small dome, its mouth a dark
    opening in the side — the one dome besides the round hut's thatch."""
    add_cylinder(mesh, (x, y, 0.0), radius, 0.55, 16, "clay_block_wall", "oven")
    add_dome(mesh, (x, y, 0.55), radius, 0.60, 16, 3, "clay_plaster", "oven_dome")
    add_box(mesh, (x, y + radius - 0.04, 0.42), (0.24, 0.12, 0.30), "wood_dark", "oven_mouth")


def add_ladder(mesh, y_front, z_top):
    """A ladder leaning onto the platform of the storehouse: two rails and five rungs. The rails take the
    wall normal, not one of their own: a beam square to the lean would cut its foot into the ground."""
    y_foot, y_head = y_front + 1.05, y_front + 0.12
    for side in (-1, 1):
        add_bar(mesh, (side * 0.32, y_foot, 0.0), (side * 0.32, y_head, z_top), 0.09,
                (0.0, 1.0, 0.0), "wood_mid", "ladder")
    for i in range(1, 6):
        t = i / 6.0
        add_bar(mesh, (-0.32, y_foot + (y_head - y_foot) * t, z_top * t),
                (0.32, y_foot + (y_head - y_foot) * t, z_top * t), 0.07, (0.0, 1.0, 0.0),
                "wood_mid", "ladder")


def build_round_hut(variant):
    """A round hut of sun-dried clay: fieldstone base, a drum of clay plaster under a thatched dome with
    its smoke hole, four small deep-set windows and the door in a fieldstone frame."""
    r, wall, dome_h = variant["radius"], variant["wall"], variant["dome"]
    mesh = Mesh()
    base_h = CLAY_BASE
    add_cylinder(mesh, (0.0, 0.0, 0.0), r + 0.12, base_h, ROUND_SIDES, "fieldstone", "base")
    add_cylinder(mesh, (0.0, 0.0, base_h), r, wall, ROUND_SIDES, "clay_plaster", "body")
    z_top = base_h + wall
    add_dome(mesh, (0.0, 0.0, z_top), r + 0.10, dome_h, ROUND_SIDES, DOME_RINGS, "straw", "dome")
    add_cylinder(mesh, (0.0, 0.0, z_top + dome_h * 0.86), SMOKE_R, 0.42, 8, "fieldstone",
                 "smoke_hole")
    add_round_door(mesh, r, 0.5 * math.pi, base_h, 1.0, 1.75)
    for a in (0.28, 0.72, 1.28, 1.72):  # two either side of the door, two behind
        add_round_window(mesh, r, a * math.pi, base_h + 0.72, 0.55, 0.62)
    return mesh


def build_courtyard_house(variant):
    """A rectangular clay house behind a walled yard: fieldstone base, clay plaster, flat roof with a low
    parapet, two small deep windows on either long side and the yard wall with its gate."""
    width, depth, wall = variant["width"], variant["depth"], variant["wall"]
    mesh = Mesh()
    add_box(mesh, (0.0, 0.0, CLAY_BASE / 2.0), (width + 0.30, depth + 0.30, CLAY_BASE),
            "fieldstone", "base")
    add_box(mesh, (0.0, 0.0, CLAY_BASE + wall / 2.0), (width, depth, wall), "clay_plaster", "body")
    add_flat_roof(mesh, width, depth, CLAY_BASE + wall)
    add_deep_door(mesh, 0.0, depth / 2.0, CLAY_BASE, 1.0, 1.70)
    for x in (-2.0, 2.0):
        # on the yard side the windows sit high and small under the parapet, as the heat keeps them;
        # on the street side they sit low enough to look out of
        add_deep_window(mesh, x, depth / 2.0, CLAY_BASE + 1.98, 0.55, 0.45)
        add_deep_window(mesh, x, -depth / 2.0, CLAY_BASE + 0.75, 0.70, 0.70, side=-1)
    add_yard_wall(mesh, width / 2.0, depth / 2.0, depth / 2.0 + variant["yard"], variant["gate"])
    add_oven(mesh, -1.9, depth / 2.0 + 2.4)
    return mesh


def build_storehouse(variant):
    """A clay storehouse on stilts: four timber posts on fieldstone footings carry the platform, on it the
    small clay block under a flat roof, reached by the ladder. The height keeps the grain off the damp
    ground and away from vermin, which is why a storehouse stands in the fields on its own."""
    width, depth, wall, stilt = variant["width"], variant["depth"], variant["wall"], variant["stilt"]
    mesh = Mesh()
    for sx in (-1, 1):
        for sy in (-1, 1):
            x, y = sx * (width / 2.0 - 0.30), sy * (depth / 2.0 - 0.30)
            add_box(mesh, (x, y, 0.15), (0.46, 0.46, 0.30), "fieldstone", "footing")
            add_box(mesh, (x, y, stilt / 2.0), (0.24, 0.24, stilt), "wood_dark", "posts")
    add_box(mesh, (0.0, 0.0, stilt + 0.09), (width + 0.50, depth + 0.50, 0.18), "wood_mid",
            "platform")
    z_floor = stilt + 0.18
    add_box(mesh, (0.0, 0.0, z_floor + wall / 2.0), (width, depth, wall), "clay_plaster", "body")
    add_flat_roof(mesh, width, depth, z_floor + wall, overhang=0.30, parapet=0.35)
    add_deep_door(mesh, -0.75, depth / 2.0, z_floor + 0.02, 0.90, 1.65)
    add_deep_window(mesh, 0.85, depth / 2.0, z_floor + 0.87, 0.50, 0.55)
    add_ladder(mesh, depth / 2.0, z_floor)
    return mesh


def build_hut(variant):
    """One clay building, chosen by `kind`."""
    if variant["kind"] == "round":
        return build_round_hut(variant)
    if variant["kind"] == "courtyard":
        return build_courtyard_house(variant)
    assert variant["kind"] == "storehouse", variant["kind"]
    return build_storehouse(variant)


def build_bavarian(variant):
    """One Bavarian house: stone sill, plastered body with the proud upper floor, steep gable roof,
    half-timbered gable, front windows and shutters, the balcony on the gable, the door onto it."""
    width, depth = variant["width"], variant["depth"]
    wall, upper = variant["wall"], variant["upper"]
    pitch = math.radians(variant["pitch"])
    overhang = variant["overhang"]
    body_w, body_d = width + 2 * UPPER_PROUD, depth + 2 * UPPER_PROUD
    z_top = SILL + wall + upper
    rise = body_d / 2.0 * math.tan(pitch)
    mesh = Mesh()

    add_box(mesh, (0.0, 0.0, SILL / 2.0), (width + 0.30, depth + 0.30, SILL), "stone", "base")
    add_box(mesh, (0.0, 0.0, SILL + wall / 2.0), (width, depth, wall), "plaster_white", "body")
    # the upper floor ends below the underside of the roof slab (the slab is extruded straight down, so
    # 0.14 m are enough at the eave), or its flat top pokes through as a bright line
    drop = ROOF_THICKNESS + 0.02
    add_box(mesh, (0.0, 0.0, SILL + wall + (upper - drop) / 2.0), (body_w, body_d, upper - drop),
            "plaster_white", "body")
    add_roof(mesh, body_w, body_d, z_top, pitch, overhang, "tile", "plaster_white")

    y_front = depth / 2.0
    for x in ground_window_xs(variant):  # the door takes the middle of the ground-floor row
        add_window(mesh, x, y_front + 0.02, SILL + WINDOW_Z, WINDOW_W, GROUND_H, "glass",
                   variant["shutter"])
    for x in window_xs(width, variant["windows"]):
        add_window(mesh, x, y_front + UPPER_PROUD + 0.02, SILL + wall + UPPER_SILL, WINDOW_W,
                   upper_window_height(variant), "glass", variant["shutter"])
    add_quad(mesh, [(-DOOR_W / 2, y_front + 0.02, 0.0), (-DOOR_W / 2, y_front + 0.02, SILL + DOOR_H),
                    (DOOR_W / 2, y_front + 0.02, SILL + DOOR_H), (DOOR_W / 2, y_front + 0.02, 0.0)],
             "wood_dark", "door")

    x_gable = body_w / 2.0
    for side in (-1, 1):
        add_half_timber(mesh, side, x_gable, body_d / 2.0, z_top - 0.02, rise - 0.02)
    if variant["balcony"]:  # one gable only: the street side
        add_gable_balcony(mesh, x_gable, 1, body_d, SILL + wall)
        add_gable_door(mesh, x_gable, 1, SILL + wall + 0.05)
    if variant["lift"]:
        add_lift_gable(mesh, z_top, rise, pitch)
    add_chimney(mesh, z_top + rise, -width * 0.25 if variant["lift"] else width * 0.25)
    return mesh


CHINESE_OVERHANG = 0.85  # the deep eaves a Chinese roof carries on all four sides
CHINESE_RISE = 0.62      # roof height over the eave half-depth, a little over 30 degrees on average
ROOF_STEPS = 4           # rings between the eave and the ridge of the curved roof
COLUMN = 0.22            # square section of a red column under the eave
LATTICE = 0.035          # bar of a window lattice, real geometry and not a texture
CHINESE_BASE = 0.08      # the stone plinth stands this far out of the wall
CHINESE_POST = 0.36      # the stone post either side of a courtyard gate
CHINESE_DOOR_W = 1.20    # the entrance between the two middle columns
CHINESE_WIN_W = 0.85     # a lattice window; two of them fit a bay only if they are this narrow
CHINESE_JOIN = 0.20      # the wings start this far in front of the hall, on both sides of the joint
CHINESE_HALL_WALL = 3.0  # the wall height of the hall, higher than that of the wings
CHINESE_WING_WALL = 2.7


def add_mesh(mesh, other, angle=0.0, dx=0.0, dy=0.0):
    """Append another mesh, turned about the origin and shifted: the wings of a courtyard house are the
    same house, set at right angles to the hall. Rotation keeps the winding, so the solids stay outward."""
    c, s = math.cos(angle), math.sin(angle)
    for part, first, last in other.spans:
        used = sorted({i for f in other.faces[first:last] for i in f})
        index = {v: k for k, v in enumerate(used)}
        verts = [(c * other.verts[v][0] - s * other.verts[v][1] + dx,
                  s * other.verts[v][0] + c * other.verts[v][1] + dy, other.verts[v][2]) for v in used]
        mesh.add(verts, [tuple(index[i] for i in f) for f in other.faces[first:last]],
                 other.mats[first:last], part)


def roof_curve(half_d, rise, steps=ROOF_STEPS):
    """The guided cross-section of a Chinese roof, from the ridge (t = 0) down to the eave (t = 1): a
    quadratic Bézier whose control point lies 0.60 of the rise below the eave. The surface comes out
    concave, and near the eave it turns up again — a lifted eave, not merely a straight slope."""
    c_y, c_z = 0.72 * half_d, -0.60 * rise
    pts = []
    for i in range(steps + 1):
        t = i / float(steps)
        u = 1.0 - t
        pts.append((2.0 * t * u * c_y + t * t * half_d, u * u * rise + 2.0 * t * u * c_z))
    return pts


def curve_z(curve, y):
    """Height of the roof surface at a distance y from the ridge, read off the guided line."""
    for (y0, z0), (y1, z1) in zip(curve, curve[1:]):
        if y <= y1 + 1e-9:
            return z1 if y1 - y0 < 1e-9 else z0 + (z1 - z0) * (y - y0) / (y1 - y0)
    return curve[-1][1]


def add_chinese_roof(mesh, half_w, half_d, z_wall, mat="tile_grey", part="roof"):
    """A hip roof of grey tiles with the curved section above, standing clear of the wall on all four
    sides: rings of rectangles shrink toward the ridge, each ring at the height the guided line gives it.
    The slab is a closed sheet — the outer and inner surfaces join along the eave ring — and a ridge cap
    with an ornament at each end covers the knife edge. Returns the eave height for the columns."""
    a, b = half_w + CHINESE_OVERHANG, half_d + CHINESE_OVERHANG
    rise = CHINESE_RISE * b
    curve = roof_curve(b, rise)                       # ridge first, eave last
    # The wall carries the roof where the underside is lowest over the footprint: at the dip of the curve
    # or at the eave edge, whichever is deeper. The sampled points alone would miss the edge, and the roof
    # would sink into the wall there.
    z_eave = z_wall + ROOF_THICKNESS - min([z for y, z in curve if y <= half_d] +
                                          [curve_z(curve, half_d)])
    z_ridge = z_eave + rise
    rings = [(y, z + z_eave) for y, z in reversed(curve)]  # eave first, ridge last
    outer = []
    for y, z in rings[:-1]:                          # the ridge ring has two points, not four
        ax = (a - b) + y
        outer += [(ax, y, z), (-ax, y, z), (-ax, -y, z), (ax, -y, z)]
    ridge = [(a - b, 0.0, z_ridge), (-(a - b), 0.0, z_ridge)]
    inner = [(x, y, z - ROOF_THICKNESS) for x, y, z in outer + ridge]
    io = len(outer) + len(ridge)
    n = len(rings) - 1
    faces = []
    for i in range(n - 1):
        for j in range(4):
            k = (j + 1) % 4
            faces.append((4 * i + j, 4 * i + k, 4 * (i + 1) + k, 4 * (i + 1) + j))
    base, top = 4 * (n - 1), len(outer)
    faces += [(base + 0, base + 1, top + 1, top + 0),   # the +Y side up to the ridge
              (base + 1, base + 2, top + 1),            # the hip ends close in a triangle
              (base + 2, base + 3, top + 0, top + 1),
              (base + 3, base + 0, top + 0)]
    faces += [tuple(reversed([i + io for i in f])) for f in faces]  # the inner surface
    for j in range(4):                              # the eave strip closes the sheet
        faces.append((j, j + io, (j + 1) % 4 + io, (j + 1) % 4))
    mesh.add(outer + ridge + inner, faces, mat, part)
    add_box(mesh, (0.0, 0.0, z_ridge + 0.03), (2 * (a - b) + 0.22, 0.34, 0.16), "tile_dark", "ridge")
    for side in (-1, 1):                            # the ornament: the raised end of the ridge
        add_box(mesh, (side * (a - b - 0.15), 0.0, z_ridge + 0.16), (0.62, 0.36, 0.42), "tile_dark",
                "ridge_orn")
    return z_eave, curve


def add_lattice_window(mesh, x, y, z, w, h, side=1):
    """A window of the Chinese houses: dark glass behind a red frame and a lattice of real bars — two
    uprights and two crossbars. The bars are geometry, not a texture, as the card asks."""
    tx, yg = -side, y + side * 0.02
    add_quad(mesh, [(x + tx * w / 2.0, yg, z), (x + tx * w / 2.0, yg, z + h),
                    (x - tx * w / 2.0, yg, z + h), (x - tx * w / 2.0, yg, z)], "glass", "windows")
    yf = y + side * 0.06
    for zz in (z - 0.055, z + h + 0.055):           # sill and lintel 1 cm prouder than the jambs
        add_box(mesh, (x, yf + side * 0.01, zz), (w + 0.11, 0.12, 0.07), "red_lacquer", "window_frames")
    for s in (-1, 1):
        add_box(mesh, (x + s * (w / 2.0 + 0.035), yf, z + h / 2.0), (0.07, 0.12, h + 0.18),
                "red_lacquer", "window_frames")
    for f in (-1.0 / 3.0, 1.0 / 3.0):
        add_box(mesh, (x + f * w / 2.0, y + side * 0.045, z + h / 2.0), (LATTICE, 0.05, h),
                "red_lacquer", "lattice")
        # the crossbar sits 1 cm behind the upright, or their front faces are coplanar and flicker
        add_box(mesh, (x, y + side * 0.035, z + h / 2.0 + f * h / 2.0), (w, 0.05, LATTICE),
                "red_lacquer", "lattice")


def add_chinese_door(mesh, x, y, z, w, h, side=1):
    """The entrance between the two middle columns: a dark leaf in a red frame."""
    tx, yg = -side, y + side * 0.02
    add_quad(mesh, [(x + tx * w / 2.0, yg, z), (x + tx * w / 2.0, yg, z + h),
                    (x - tx * w / 2.0, yg, z + h), (x - tx * w / 2.0, yg, z)], "wood_dark", "door")
    yf = y + side * 0.06
    for zz in (z - 0.05, z + h + 0.05):
        add_box(mesh, (x, yf + side * 0.01, zz), (w + 0.14, 0.12, 0.10), "red_lacquer", "door_frames")
    for s in (-1, 1):
        add_box(mesh, (x + s * (w / 2.0 + 0.05), yf, z + h / 2.0), (0.10, 0.12, h + 0.20),
                "red_lacquer", "door_frames")


def add_red_columns(mesh, xs, y, z_top):
    """Red columns under the eave, each on a low stone plinth: from the outside the roof seems to rest
    on them, and their colour is what names the style at a distance."""
    for x in xs:
        add_box(mesh, (x, y, 0.10), (0.34, 0.38, 0.20), "stone", "column_base")
        add_box(mesh, (x, y, (z_top + 0.20) / 2.0), (COLUMN, COLUMN, z_top - 0.20), "red_lacquer",
                "columns")


def add_wall_cap(mesh, x0, x1, y, z, over, rise=0.26, mat="tile_grey", part="wall_cap"):
    """The tiled coping of a courtyard wall: a triangular prism along the wall, its ridge over the
    middle, its eaves hanging over both faces."""
    verts = [(x0, y - over, z), (x1, y - over, z), (x1, y + over, z), (x0, y + over, z),
             (x0, y, z + rise), (x1, y, z + rise)]
    faces = [(0, 3, 2, 1), (0, 1, 5, 4), (1, 2, 5), (2, 3, 4, 5), (3, 0, 4)]
    mesh.add(verts, faces, mat, part)


def add_chinese_wall(mesh, half_width, y, gate_w, height=2.20, thick=0.34):
    """The courtyard wall: a plastered half either side of the gate, each under its tiled coping, stone
    posts flanking the opening and a stone threshold across it."""
    for side in (-1, 1):
        end = gate_w / 2.0 + CHINESE_POST
        add_box(mesh, (side * (half_width + end) / 2.0, y, height / 2.0),
                (half_width - end, thick, height), "plaster_white", "wall")
        x_in, x_out = sorted((side * end, side * half_width))
        add_wall_cap(mesh, x_in, x_out, y, height, thick / 2.0 + 0.18)
        # The posts stand a hand above the coping, and their outer face ends level with its end face.
        # Two faces that look at each other do not flicker, as coplanar same-facing ones would.
        add_box(mesh, (side * (gate_w / 2.0 + CHINESE_POST / 2.0), y, (height + 0.34) / 2.0),
                (CHINESE_POST, thick + 0.16, height + 0.34), "stone", "gate_post")
    add_box(mesh, (0.0, y, 0.06), (gate_w, thick, 0.12), "stone", "threshold")


def chinese_columns(half_w):
    """The four red columns of a facade under the eave: the inner pair either side of the door frame, the
    outer pair near the end of the wall."""
    inner = CHINESE_DOOR_W / 2.0 + 0.30
    outer = half_w - 0.28
    return [-outer, -inner, inner, outer]


def chinese_window_xs(half_w, count):
    """Window centres and width in the bay between the inner and the outer column, spread evenly and
    mirrored either side of the door: no lattice is cut by a column, none reaches the door frame. A short
    facade gets narrower windows rather than a window that does not fit."""
    lo = CHINESE_DOOR_W / 2.0 + 0.30 + COLUMN / 2.0 + 0.06
    hi = half_w - 0.28 - COLUMN / 2.0 - 0.06
    w = min(CHINESE_WIN_W, (hi - lo - 0.10 * (count + 1)) / count)
    assert w >= 0.45, "a facade %.1f m wide has no room for %d windows" % (2 * half_w, count)
    gap = (hi - lo - count * w) / (count + 1.0)
    return [lo + gap + w / 2.0 + i * (w + gap) for i in range(count)], w


def chinese_house(width, depth, wall, windows, back=0):
    """One single-storey house of the Chinese village: a stone plinth, white plaster, the grey hip roof
    with its lifted eave, red columns under the eaves, and a door flanked by lattice windows."""
    mesh = Mesh()
    half_w, half_d = width / 2.0, depth / 2.0
    add_box(mesh, (0.0, 0.0, 0.12), (width + 2 * CHINESE_BASE, depth + 2 * CHINESE_BASE, 0.24), "stone",
            "base")
    add_box(mesh, (0.0, 0.0, wall / 2.0), (width, depth, wall), "plaster_white", "body")
    z_eave, curve = add_chinese_roof(mesh, half_w, half_d, wall)
    # the columns stand half a metre in front of the wall, where the roof underside is above them
    z_col = curve_z(curve, half_d + 0.30) + z_eave - ROOF_THICKNESS
    add_red_columns(mesh, chinese_columns(half_w), half_d + 0.30, z_col)
    add_chinese_door(mesh, 0.0, half_d, 0.26, CHINESE_DOOR_W, 2.05)
    xs, win_w = chinese_window_xs(half_w, windows)
    for side in (-1, 1):
        for x in xs:
            add_lattice_window(mesh, side * x, half_d, 1.05, win_w, 1.05)
    for i in range(back):  # the street side carries fewer windows, but it is not blind
        for side in (-1, 1):
            add_lattice_window(mesh, side * half_w * (0.36 + 0.44 * i), -half_d, 1.05, 0.95, 1.05,
                               side=-1)
    return mesh


def chinese_hall(variant):
    """The hall of a courtyard house: built by the compound and checked facing the yard by the self-test,
    which needs the same unturned building."""
    return chinese_house(variant["width"], variant["hall"], CHINESE_HALL_WALL, variant["windows"],
                         back=variant["windows"])


def chinese_wing(variant):
    """One wing of a courtyard house: the same house, shorter and lower. Built by the compound, turned a
    quarter there, and checked unturned by the self-test."""
    y_hall = -variant["depth"] / 2.0 + variant["hall"]
    wing_len = variant["depth"] / 2.0 - y_hall - 2 * CHINESE_JOIN
    return chinese_house(wing_len, variant["wing_w"], CHINESE_WING_WALL, 1, back=1)


def build_chinese_courtyard(variant):
    """A dwelling around a yard: the hall at the back, the two wings at its sides, the wall with its gate
    in front. The wings are the same house turned a quarter and set against the side of the yard."""
    width, depth = variant["width"], variant["depth"]
    y_back = -depth / 2.0
    y_hall = y_back + variant["hall"]        # the front face of the hall
    y_front = depth / 2.0
    wing_y = (y_hall + y_front) / 2.0
    mesh = Mesh()
    add_mesh(mesh, chinese_hall(variant), 0.0, 0.0, y_hall - variant["hall"] / 2.0)
    for side in (-1, 1):                     # turned so the facade looks into the yard
        add_mesh(mesh, chinese_wing(variant), side * math.pi / 2.0,
                 side * (width / 2.0 - variant["wing_w"] / 2.0), wing_y)
    # the wall ends 0.20 m inside the wings: flush ends would meet their inner faces face to face
    add_chinese_wall(mesh, width / 2.0 - 0.20, y_front - 0.17, variant["gate"])
    return mesh


def build_chinese_gate(variant):
    """A small gate house: two piers under one curved roof, the passage open between them, red columns
    and a lattice window in each pier, the ridge ornament above the middle."""
    width, depth, wall, gate = variant["width"], variant["depth"], variant["wall"], variant["gate"]
    half_w, half_d = width / 2.0, depth / 2.0
    mesh = Mesh()
    add_box(mesh, (0.0, 0.0, 0.12), (width + 2 * CHINESE_BASE, depth + 2 * CHINESE_BASE, 0.24), "stone",
            "base")
    pier = (width - gate) / 2.0
    for side in (-1, 1):
        add_box(mesh, (side * (gate / 2.0 + pier / 2.0), 0.0, wall / 2.0), (pier, depth, wall),
                "plaster_white", "body")
    # The band over the passage overlaps the piers by 6 cm a side, stands 2 cm proud of their faces and
    # ends 2 cm under their top: level with them, its faces would meet theirs face to face and flicker.
    add_box(mesh, (0.0, 0.0, (2.35 + wall - 0.02) / 2.0),
            (gate + 0.12, depth + 0.04, wall - 0.02 - 2.35), "plaster_white", "lintel")
    z_eave, curve = add_chinese_roof(mesh, half_w, half_d, wall)
    z_col = curve_z(curve, half_d + 0.30) + z_eave - ROOF_THICKNESS
    add_red_columns(mesh, [-(gate / 2.0 + 0.25), gate / 2.0 + 0.25], half_d + 0.30, z_col)
    for side in (-1, 1):
        add_lattice_window(mesh, side * (gate / 2.0 + pier / 2.0), half_d, 1.05, 0.80, 1.00)
    return mesh


def build_chinese(variant):
    """One building of the Chinese village, chosen by `kind`."""
    if variant["kind"] == "gate":
        return build_chinese_gate(variant)
    return build_chinese_courtyard(variant)


def open_edges(mesh, skip):
    """The edges that do not belong to exactly one face and its opposite: a solid with a hole in it. The
    windows and the door are single quads on purpose, every other part has to be closed."""
    edges = {}
    for part, first, last in mesh.spans:
        if part in skip:
            continue
        for f in mesh.faces[first:last]:
            for i in range(len(f)):
                a, b = f[i], f[(i + 1) % len(f)]
                edges[(a, b)] = edges.get((a, b), 0) + 1
    return [e for e, n in edges.items() if n != 1 or edges.get((e[1], e[0]), 0) != 1]


def selftest():
    total = 0
    for v in BAVARIAN:
        m = build_bavarian(v)
        tris = m.tris()
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert tris < 4000, "%s: %d triangles, too heavy for a village" % (v["name"], tris)
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert 45.0 <= v["pitch"] <= 55.0, "%s: pitch %.0f deg is not a Bavarian roof" % (
            v["name"], v["pitch"])
        # the ridge of the main roof, not the highest vertex: the chimney cap would hide a wrong pitch, and
        # the lift gable has its own roof part, or its small ridge would pass for the main one
        ridge = m.part_bounds("roof")[1]
        assert 8.0 <= ridge <= 13.5, "%s: ridge at %.2f m" % (v["name"], ridge)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for f in m.faces:
            assert 3 <= len(f) <= 4, "%s: face with %d corners" % (v["name"], len(f))
        # every closed solid winds outward, or it reads black or vanishes in Unreal
        for part, first, last in m.spans:
            if part in ("body", "base", "roof", "gable", "balcony", "timber", "lift", "lift_roof",
                        "shutters", "chimney"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        # a solid with a missing face still has the right volume, so the faces are counted as well
        holes = open_edges(m, {"windows", "door", "lift_windows"})
        assert not holes, "%s: %d open edges, a solid is missing a face" % (v["name"], len(holes))
        xs = window_xs(v["width"], v["windows"])
        ground = ground_window_xs(v)
        assert ground, "%s: no ground-floor window beside the door" % v["name"]
        # the lift gable carries two windows of its own, above the roof surface or they are buried
        assert m.parts.get("windows", 0) == len(xs) + len(ground), \
            "%s: %d windows, expected %d" % (v["name"], m.parts.get("windows", 0),
                                             len(xs) + len(ground))
        assert m.parts.get("lift_windows", 0) == (2 if v["lift"] else 0), "%s: lift windows" % v["name"]
        if v["lift"]:
            tan = math.tan(math.radians(v["pitch"]))
            z_top = SILL + v["wall"] + v["upper"]
            z_face = z_top + (v["depth"] + 2 * UPPER_PROUD) / 2.0 * tan - tan  # roof at the box face
            lift_z = [m.verts[i][2] for part, first, last in m.spans if part == "lift_windows"
                      for f in m.faces[first:last] for i in f]
            assert min(lift_z) > z_face + 0.05, \
                "%s: lift windows start at %.2f m, the roof is at %.2f m" % (
                    v["name"], min(lift_z), z_face)
            # the lift roof sits on the box and rises above it, and above the main ridge as the gable does
            assert m.part_bounds("lift_roof")[1] > m.part_bounds("lift")[1] + 0.5, \
                "%s: the lift roof does not rise over its box" % v["name"]
        assert m.parts.get("shutters", 0) == 2 * (len(xs) + len(ground)), "%s: shutters" % v["name"]
        # the half-timber hangs on both gable ends, outside the plaster
        assert m.parts.get("timber", 0) == 12, "%s: %d timbers, expected 12" % (
            v["name"], m.parts.get("timber", 0))
        wall_face = (v["width"] + 2 * UPPER_PROUD) / 2.0
        timber_x = [m.verts[i][0] for part, first, last in m.spans if part == "timber"
                    for f in m.faces[first:last] for i in f]
        # a beam is half sunk into the plaster: its face stands proud, its back rests against the wall.
        # Each gable end is checked on its own — one merged list would pass with both frames on one side
        for side in (-1, 1):
            face = [side * x for x in timber_x if side * x > 0]
            assert face, "%s: no timber on the gable at side %d" % (v["name"], side)
            assert max(face) > wall_face + 0.01, "%s: no timber stands proud at side %d" % (
                v["name"], side)
            assert min(face) >= wall_face - 0.10, "%s: a timber sinks into the wall at side %d" % (
                v["name"], side)
        # floor, two rails, the board, the balusters, two posts and two rails per end
        rails = max(2, int((v["depth"] + 2 * UPPER_PROUD - 1.6) / 0.28))
        assert m.parts.get("balcony", 0) == (8 + rails if v["balcony"] else 0), \
            "%s: %d balcony pieces, expected %d" % (
                v["name"], m.parts.get("balcony", 0), 8 + rails if v["balcony"] else 0)
        assert m.parts.get("lift", 0) == (2 if v["lift"] else 0), "%s: lift gable" % v["name"]
        assert m.parts.get("chimney", 0) == 2, "%s: chimney missing" % v["name"]
        # the balcony floor must stay under the roof edge it hangs from
        if v["balcony"]:
            balcony_x = [m.verts[i][0] for part, first, last in m.spans if part == "balcony"
                         for f in m.faces[first:last] for i in f]
            reach = max(balcony_x) - wall_face
            assert 0.0 < reach <= v["overhang"], \
                "%s: balcony reaches %.2f m, roof edge is %.2f m" % (
                    v["name"], reach, v["overhang"])
        total += tris
        print("WL village %-13s %4d tris, %.1f x %.1f m, ridge %.1f m, pitch %.0f deg" % (
            v["name"], tris, x1 - x0, y1 - y0, ridge, v["pitch"]))
    print("WL village selftest: %d Bavarian houses, %d triangles together" % (len(BAVARIAN), total))


def part_verts(mesh, part):
    """All vertices the faces of one part use, so the self-test can measure it."""
    return [mesh.verts[i] for p, first, last in mesh.spans if p == part
            for f in mesh.faces[first:last] for i in f]


def selftest_clay():
    total = 0
    for v in CLAY:
        m = build_hut(v)
        tris = m.tris()
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert tris < 4000, "%s: %d triangles, too heavy for a village" % (v["name"], tris)
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (
            v["name"], z0)
        assert z1 > 3.0, "%s: only %.1f m tall" % (v["name"], z1)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for f in m.faces:
            assert 3 <= len(f) <= 4, "%s: face with %d corners" % (v["name"], len(f))
        # every closed solid winds outward, or it reads black or vanishes in Unreal
        for part, first, last in m.spans:
            if part in ("base", "body", "dome", "smoke_hole", "roof", "parapet", "frames", "wall",
                        "gate_post", "lintel", "gate", "posts", "footing", "platform", "ladder",
                        "oven", "oven_dome", "oven_mouth"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        # the door and the glass are single quads on purpose, every other part has to be closed
        holes = open_edges(m, {"windows", "door"})
        assert not holes, "%s: %d open edges, a solid is missing a face" % (v["name"], len(holes))
        assert m.parts.get("windows", 0) == v["windows"], "%s: %d windows, expected %d" % (
            v["name"], m.parts.get("windows", 0), v["windows"])
        assert m.parts.get("door", 0) == 1, "%s: %d doors, expected 1" % (
            v["name"], m.parts.get("door", 0))
        beams = (10 if v["kind"] == "round" else 4) * (v["windows"] + 1)  # 121.3: sill and lintel of the drum in four pieces
        assert m.parts.get("frames", 0) == beams, \
            "%s: %d frame beams, expected %d" % (v["name"], m.parts.get("frames", 0), beams)
        body_top = m.part_bounds("body")[1]
        glass = part_verts(m, "windows") + part_verts(m, "door")

        def outward(p):  # how far a point stands out of the wall: radial for the drum, |y| for the walls
            return math.hypot(p[0], p[1]) if v["kind"] == "round" else abs(p[1])

        # the glass and the door are single quads, so volume() says nothing about them: their own normal
        # has to point out of the wall, or Unreal culls them and the opening goes missing
        for part, first, last in m.spans:
            if part in ("windows", "door"):
                a, b, c = (m.verts[i] for i in m.faces[first][:3])
                n = ((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
                     (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]))
                cx, cy = (a[0] + b[0] + c[0]) / 3.0, (a[1] + b[1] + c[1]) / 3.0
                out = (cx, cy) if v["kind"] == "round" else (0.0, 1.0 if cy > 0 else -1.0)
                assert n[0] * out[0] + n[1] * out[1] > 0, \
                    "%s: a %s quad faces into the wall" % (v["name"], part)
        # every beam of every frame stands proud on its own; measuring the merged list would let a bar
        # sunk into the wall pass because the jambs alone reach far enough
        glass_out = min(outward(p) for p in glass)
        for part, first, last in m.spans:
            if part == "frames":
                assert max(outward(m.verts[i]) for f in m.faces[first:last] for i in f) > \
                    glass_out + 0.05, "%s: a frame beam does not stand out of the wall" % v["name"]
        if v["kind"] != "round":  # the two flat-roofed kinds
            assert m.part_bounds("roof")[1] <= body_top + 0.13, "%s: the roof is not flat" % v["name"]
            assert m.part_bounds("parapet")[0] >= body_top + 0.10, "%s: the parapet floats" % v["name"]
            # the glass lies outside the wall, or the window is buried in it
            assert all(abs(p[1]) > v["depth"] / 2.0 for p in glass), \
                "%s: a window lies inside the wall" % v["name"]
        if v["kind"] == "round":
            body = part_verts(m, "body")
            assert abs(max(p[0] for p in body) - v["radius"]) < 1e-6 and \
                abs(min(p[0] for p in body) + v["radius"]) < 1e-6, "%s: the drum is not round" % v["name"]
            # the base stands proud of the drum, or its rim cuts into the clay
            assert max(math.hypot(p[0], p[1]) for p in part_verts(m, "base")) > v["radius"] + 0.05, \
                "%s: the base is not proud of the drum" % v["name"]
            dome = part_verts(m, "dome")
            assert abs(min(p[2] for p in dome) - body_top) < 1e-6, \
                "%s: the dome starts at %.2f m, the drum ends at %.2f m" % (
                    v["name"], min(p[2] for p in dome), body_top)
            assert abs(max(p[2] for p in dome) - (body_top + v["dome"])) < 1e-6, \
                "%s: the dome does not reach its height" % v["name"]
            assert max(math.hypot(p[0], p[1]) for p in dome) > v["radius"] + 0.05, \
                "%s: the dome has no eave" % v["name"]
            # the smoke hole stands out of the crown, or it is buried in the thatch
            assert m.part_bounds("smoke_hole")[1] > body_top + v["dome"], \
                "%s: the smoke hole does not clear the crown" % v["name"]
            # the glass lies outside the drum, or the window is buried in it
            assert min(math.hypot(p[0], p[1]) for p in glass) > v["radius"] + 0.01, \
                "%s: a window lies inside the drum" % v["name"]
        elif v["kind"] == "courtyard":
            body = part_verts(m, "body")
            assert abs(max(p[0] for p in body) - v["width"] / 2.0) < 1e-6 and \
                abs(max(p[1] for p in body) - v["depth"] / 2.0) < 1e-6, \
                "%s: the body is not %.1f x %.1f m" % (v["name"], v["width"], v["depth"])
            assert m.parts.get("wall", 0) == 4, "%s: %d yard walls, expected 4" % (
                v["name"], m.parts.get("wall", 0))
            assert m.parts.get("gate_post", 0) == 2 and m.parts.get("lintel", 0) == 1 and \
                m.parts.get("gate", 0) == 3, "%s: the gate is incomplete" % v["name"]
            # the wall halves stop at the posts: the opening is really open
            wall_x = [abs(p[0]) for p in part_verts(m, "wall")]
            assert min(wall_x) >= v["gate"] / 2.0 + GATE_POST - 1e-6, \
                "%s: a wall half closes the gate" % v["name"]
            assert abs(max(p[1] for p in part_verts(m, "wall")) -
                       (v["depth"] / 2.0 + v["yard"] + YARD_THICK / 2.0)) < 1e-6, \
                "%s: the yard is not %.1f m deep" % (v["name"], v["yard"])
            # the bread oven stands in the yard, clear of the walls
            assert m.parts.get("oven", 0) == 1 and m.parts.get("oven_dome", 0) == 1 and \
                m.parts.get("oven_mouth", 0) == 1, "%s: the bread oven is incomplete" % v["name"]
            oven = part_verts(m, "oven")
            assert min(p[1] for p in oven) > v["depth"] / 2.0 and \
                max(p[1] for p in oven) < v["depth"] / 2.0 + v["yard"], \
                "%s: the oven stands outside the yard" % v["name"]
            assert max(abs(p[0]) for p in oven) < v["width"] / 2.0 - YARD_THICK / 2.0, \
                "%s: the oven touches the side wall" % v["name"]
        else:
            z_floor = v["stilt"] + 0.18
            assert m.parts.get("posts", 0) == 4 and m.parts.get("footing", 0) == 4, \
                "%s: %d posts on %d footings" % (v["name"], m.parts.get("posts", 0),
                                                 m.parts.get("footing", 0))
            assert abs(m.part_bounds("platform")[0] - v["stilt"]) < 1e-6, \
                "%s: the platform is not on the posts" % v["name"]
            assert abs(body_top - v["wall"] - z_floor) < 1e-6, \
                "%s: the storehouse does not stand on the platform" % v["name"]
            assert abs(m.part_bounds("footing")[0]) < 1e-6 and \
                abs(m.part_bounds("posts")[0]) < 1e-6, \
                "%s: the posts do not stand on the ground" % v["name"]
            # two rails and five rungs
            assert m.parts.get("ladder", 0) == 7, "%s: %d ladder pieces" % (
                v["name"], m.parts.get("ladder", 0))
            assert m.part_bounds("ladder")[0] < 0.01, "%s: the ladder does not reach the ground" % (
                v["name"])
        total += tris
        print("WL clay bldg %-15s %4d tris, %.1f x %.1f m, %.1f m high" % (
            v["name"], tris, x1 - x0, y1 - y0, z1))
    print("WL village selftest: %d clay buildings, %d triangles together" % (len(CLAY), total))


def faces_outward(mesh, label):
    """Every glass or door quad of an unturned house lies on its front or its back face, so the normal of
    the quad has to point the way its y does. A flipped quad reads black from outside."""
    for part, first, last in mesh.spans:
        if part not in ("windows", "door"):
            continue
        for f in mesh.faces[first:last]:
            p = [mesh.verts[i] for i in f]
            ny = ((p[1][2] - p[0][2]) * (p[2][0] - p[0][0]) -
                  (p[1][0] - p[0][0]) * (p[2][2] - p[0][2]))
            assert ny * (1.0 if sum(q[1] for q in p) > 0 else -1.0) > 0, \
                "%s: the %s quad at y %.2f faces into the wall" % (label, part, p[0][1])


def frames_proud(mesh, label, half_d):
    """The glass sits in the wall face and every beam and bar of its frame in front of it, each span for
    itself: one beam sunk into the plaster would be lost, and one glass quad with it."""
    for part in ("window_frames", "door_frames", "lattice"):
        for p, first, last in mesh.spans:
            if p == part:
                out = max(abs(mesh.verts[i][1]) for f in mesh.faces[first:last] for i in f)
                assert out > half_d + 0.05, "%s: a %s beam sits in the wall" % (label, part)
    for part in ("windows", "door"):
        for p, first, last in mesh.spans:
            if p == part:
                near = min(abs(mesh.verts[i][1]) for f in mesh.faces[first:last] for i in f)
                assert near > half_d + 0.005, "%s: the %s sits in the wall" % (label, part)


def openings_clear(mesh, label):
    """The openings of the front face of an unturned house do not overlap: a window reaching into the door
    would put its glass in the same plane as the leaf, and the two would flicker."""
    front = []
    for part in ("windows", "door"):
        for q in [[mesh.verts[i] for i in f] for p, first, last in mesh.spans if p == part
                  for f in mesh.faces[first:last]]:
            if sum(p[1] for p in q) > 0:
                front.append((min(p[0] for p in q), max(p[0] for p in q)))
    front.sort()
    assert all(front[i][1] <= front[i + 1][0] + 1e-9 for i in range(len(front) - 1)), \
        "%s: two openings overlap on the facade" % label


def selftest_chinese():
    # the hall and the wings stand CHINESE_JOIN apart; the plinths of their two buildings must not meet
    # there, or their top faces lie in one plane and flicker
    assert 2 * CHINESE_BASE < CHINESE_JOIN, "the plinths of hall and wing meet at the joint"
    total = 0
    for v in CHINESE:
        m = build_chinese(v)
        tris = m.tris()
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert tris < 4000, "%s: %d triangles, too heavy for a village" % (v["name"], tris)
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert z1 > 4.0, "%s: only %.1f m tall" % (v["name"], z1)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for f in m.faces:
            assert 3 <= len(f) <= 4, "%s: face with %d corners" % (v["name"], len(f))
        for part, first, last in m.spans:
            if part in ("base", "body", "roof", "ridge", "ridge_orn", "columns", "column_base",
                        "window_frames", "lattice", "door_frames", "wall", "wall_cap", "gate_post",
                        "lintel", "threshold"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        holes = open_edges(m, {"windows", "door"})
        assert not holes, "%s: %d open edges, a solid is missing a face" % (v["name"], len(holes))
        # the roof hangs over the walls on all four sides
        body = part_verts(m, "body")
        roof = part_verts(m, "roof")
        assert min(p[0] for p in body) > min(p[0] for p in roof) and \
            max(p[0] for p in body) < max(p[0] for p in roof), \
            "%s: the roof does not overhang in x" % v["name"]
        assert min(p[1] for p in body) > min(p[1] for p in roof) and \
            max(p[1] for p in body) < max(p[1] for p in roof), \
            "%s: the roof does not overhang in y" % v["name"]
        # The hall alone is the unturned building of the set, so y stays its depth there; the gate house is
        # unturned already.
        core, half_d = (m, v["depth"] / 2.0) if v["kind"] == "gate" else \
            (chinese_hall(v), v["hall"] / 2.0)
        top = core.part_bounds("body")[1]
        # The roof rests on the wall top where its underside is deepest over the footprint: neither sunk
        # into the wall nor floating above it. The contact is read off the curve as defined, not off the
        # builder, so a wrong eave height there cannot pass behind the same formula.
        b = half_d + CHINESE_OVERHANG
        rise = CHINESE_RISE * b
        curve = roof_curve(b, rise)
        contact = min([z for y, z in curve if y <= half_d] + [curve_z(curve, half_d)])
        # The eave is really lifted: the guided line turns up over its last stretch, so the eave stands a
        # good part of the rise above the dip of the surface instead of running out a straight slope.
        assert -min(z for _, z in curve) > 0.10 * rise, "%s: the eave is not lifted" % v["name"]
        core_roof = part_verts(core, "roof")
        under_eave = min(p[2] for p in core_roof if abs(p[1] - max(q[1] for q in core_roof)) < 1e-6)
        assert abs(under_eave - (top - contact)) < 1e-6, \
            "%s: the eave sits %.3f m too %s" % (
                v["name"], abs(under_eave - top + contact),
                "high" if under_eave > top - contact else "deep")
        assert min(p[2] for p in core_roof if abs(p[1]) <= half_d + 1e-6) >= top - 1e-6, \
            "%s: the roof cuts into the wall" % v["name"]
        # the glass and the door look away from the wall, and every beam of the frames stands in front of
        # them; the openings of the front face do not reach into each other
        facades = [(core, v["name"], half_d)]
        if v["kind"] != "gate":
            facades.append((chinese_wing(v), v["name"] + " / wing", v["wing_w"] / 2.0))
        for part_mesh, part_label, part_half in facades:
            faces_outward(part_mesh, part_label)
            frames_proud(part_mesh, part_label, part_half)
            openings_clear(part_mesh, part_label)
        # every roof carries its ridge cap and the ornament at each end
        roofs = 1 if v["kind"] == "gate" else 3
        assert m.parts.get("ridge", 0) == roofs and m.parts.get("ridge_orn", 0) == 2 * roofs, \
            "%s: %d ridge caps and %d ornaments, expected %d and %d" % (
                v["name"], m.parts.get("ridge", 0), m.parts.get("ridge_orn", 0), roofs,
                2 * roofs)
        # the red columns stand on their plinths and reach up under the eave, above the wall top
        assert m.parts.get("columns", 0) == m.parts.get("column_base", 0), \
            "%s: %d columns on %d plinths" % (v["name"], m.parts.get("columns", 0),
                                             m.parts.get("column_base", 0))
        assert abs(m.part_bounds("column_base")[0]) < 1e-6, "%s: a plinth floats" % v["name"]
        assert abs(m.part_bounds("columns")[0] - 0.20) < 1e-6, "%s: a column floats" % v["name"]
        # the eave dips just outside the wall, so the column tops sit a few centimetres under the wall top
        assert m.part_bounds("columns")[1] > m.part_bounds("body")[1] - 0.30, \
            "%s: the columns stop well below the eave" % v["name"]
        # every window carries four frame beams and four lattice bars, the door three frame beams
        assert m.parts.get("lattice", 0) == 4 * m.parts.get("windows", 0), \
            "%s: %d lattice bars for %d windows" % (v["name"], m.parts.get("lattice", 0),
                                                    m.parts.get("windows", 0))
        assert m.parts.get("window_frames", 0) == 4 * m.parts.get("windows", 0), \
            "%s: %d frame beams for %d windows" % (v["name"], m.parts.get("window_frames", 0),
                                                   m.parts.get("windows", 0))
        if v["kind"] == "gate":
            assert m.parts.get("body", 0) == 2 and m.parts.get("lintel", 0) == 1, \
                "%s: the gate house has no passage" % v["name"]
            assert m.parts.get("windows", 0) == 2, "%s: %d windows in the piers" % (
                v["name"], m.parts.get("windows", 0))
        else:
            # the hall and the two wings: each has its own door and its windows on the yard side
            assert m.parts.get("windows", 0) == 4 * (v["windows"] + 2), \
                "%s: %d windows, expected %d" % (v["name"], m.parts.get("windows", 0),
                                                 4 * (v["windows"] + 2))
            assert m.parts.get("door", 0) == 3, "%s: %d doors, expected 3" % (
                v["name"], m.parts.get("door", 0))
            assert m.parts.get("door_frames", 0) == 12, "%s: %d door beams, expected 12" % (
                v["name"], m.parts.get("door_frames", 0))
            assert m.parts.get("wall", 0) == 2 and m.parts.get("wall_cap", 0) == 2 and \
                m.parts.get("gate_post", 0) == 2, "%s: the courtyard wall is incomplete" % v["name"]
            # the wall halves stop at the posts: the gate is really open
            wall_x = [abs(p[0]) for p in part_verts(m, "wall")]
            assert min(wall_x) >= v["gate"] / 2.0 + CHINESE_POST - 1e-6, \
                "%s: a wall half closes the gate" % v["name"]
            # The wings reach the side lines of the plot over the depth of the yard. The hall alone also
            # touches them, so only points in front of the hall count.
            y_hall = -v["depth"] / 2.0 + v["hall"]
            edge = [p for p in body if abs(abs(p[0]) - v["width"] / 2.0) < 1e-6]
            assert max(p[1] for p in edge) > y_hall + 0.5, \
                "%s: the wings do not reach the sides" % v["name"]
        total += tris
        print("WL chinese bldg %-17s %4d tris, %.1f x %.1f m, %.1f m high" % (
            v["name"], tris, x1 - x0, y1 - y0, z1))
    print("WL village selftest: %d Chinese buildings, %d triangles together" % (len(CHINESE), total))


def face_uv(mesh, face, mat):
    """UV per corner in repeats: U level along the face, V up its slope; flat faces take X and Y. The grain of wood follows
    the longer side."""
    pts = [mesh.verts[i] for i in face]
    n = [0.0, 0.0, 0.0]  # Newell
    for a, b in zip(pts, pts[1:] + pts[:1]):
        n[0] += (a[1] - b[1]) * (a[2] + b[2])
        n[1] += (a[2] - b[2]) * (a[0] + b[0])
        n[2] += (a[0] - b[0]) * (a[1] + b[1])
    size = math.sqrt(sum(c * c for c in n)) or 1.0
    n = [c / size for c in n]
    flat = math.hypot(n[0], n[1])
    u = (-n[1] / flat, n[0] / flat, 0.0) if flat > 0.05 else (1.0, 0.0, 0.0)
    v = (n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0])
    uv = [(sum(p[k] * u[k] for k in range(3)) / TILE_M, sum(p[k] * v[k] for k in range(3)) / TILE_M) for p in pts]
    if mat in ("wood_dark", "wood_mid"):  # the boards of the texture run along V
        spans = [max(c[k] for c in uv) - min(c[k] for c in uv) for k in range(2)]
        if spans[0] > spans[1]:
            uv = [(b, a) for a, b in uv]
    return uv


def dress(mesh, name, smooth=0):
    """The object in Blender with its UVs (121.3)."""
    letter(mesh)
    obj = to_blender(mesh, name)
    layer = obj.data.uv_layers.new(name="UVMap")
    for poly, face, mat in zip(obj.data.polygons, mesh.faces, mesh.mats):
        for li, uv in zip(poly.loop_indices, face_uv(mesh, face, mat)):
            layer.data[li].uv = uv
    if smooth:
        bpy.context.view_layer.objects.active = obj
        obj.select_set(True)
        bpy.ops.object.shade_smooth_by_angle(angle=math.radians(smooth))
    return obj


def export(name, mesh, out_dir, smooth=0):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj = dress(mesh, name, smooth)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True,
                              export_cameras=False, export_lights=False)
    print("WL village model:", path)


def show_textures():
    """For the pictures only: the textures of SKIN as setup_materials.py lays them in the engine."""
    raw = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "RawAssets", "PolyHaven", "Textures")
    for mat in bpy.data.materials:
        name = mat.name.split(".")[0].removeprefix("WL_")
        if name in SKIN and mat.use_nodes:
            tex, tint = SKIN[name]
            nodes, links = mat.node_tree.nodes, mat.node_tree.links
            image, mul = nodes.new("ShaderNodeTexImage"), nodes.new("ShaderNodeVectorMath")
            image.image = bpy.data.images.load(os.path.join(raw, tex, tex + "_diff_2k.jpg"), check_existing=True)
            mul.operation = "MULTIPLY"
            mul.inputs[1].default_value = tint
            links.new(image.outputs[0], mul.inputs[0])
            links.new(mul.outputs[0], nodes["Principled BSDF"].inputs["Base Color"])


def picture(out_dir, filename, models, yaw=0.0, gap=2.5, res=(2400, 900)):
    """A row of (name, mesh, smooth) seen from the front, as it looks in the game."""
    _, cam = setup_render_scene(res[0], res[1], 400.0)
    c, s = abs(math.cos(yaw)), abs(math.sin(yaw))
    x, deep, high = 0.0, 0.0, 0.0
    for name, mesh, smooth in models:
        (x0, x1), (y0, y1), (_, z1) = mesh.bounds()
        span, depth = (x1 - x0) * c + (y1 - y0) * s, (y1 - y0) * c + (x1 - x0) * s
        obj = dress(mesh, name, smooth)
        obj.rotation_euler.z = yaw
        obj.location.x = x + span / 2.0
        x += span + gap
        deep, high = max(deep, depth), max(high, z1)
    show_textures()
    x -= gap
    far = max(x / 2.0 + 1.0, high * 0.75 * res[0] / res[1]) / (18.0 / 32.0)
    cam.data.clip_start = 0.05
    cam.location = (x / 2.0, far + deep / 2.0, max(high * 0.55, far * 0.12))
    aim(cam, (x / 2.0, 0.0, high * 0.42))
    render(out_dir, filename, "WL village render:")


def selftest_skin():
    """121.3: every material has its texture or is plain on purpose, every face of a texture has room in its UVs, and the
    frames of the round hut touch the clay."""
    import village_props
    for name, mesh, _ in houses():
        assert set(mesh.mats) <= set(SKIN) | PLAIN, "%s: %s has neither texture nor a place in PLAIN" % (name, set(mesh.mats) - set(SKIN) - PLAIN)
        for face, mat in zip(mesh.faces, mesh.mats):
            pts = [mesh.verts[i] for i in face]
            area = math.sqrt(sum(c * c for c in _area(pts)))
            uv = face_uv(mesh, face, mat)
            texels = abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(uv, uv[1:] + uv[:1]))) / 2.0
            if mat in SKIN and area > 0.01:
                assert abs(texels * TILE_M ** 2 / area - 1.0) < 0.02, "%s: %s stretched, %.3f of %.3f m2" % (name, mat, texels * TILE_M ** 2, area)
    hut = build_round_hut(CLAY[0])
    for part, first, last in hut.spans:
        if part == "frames":
            # the clay is a polygon of ROUND_SIDES corners, its faces lie up to 4 cm inside the circle
            near = min(math.hypot(hut.verts[i][0], hut.verts[i][1]) for f in hut.faces[first:last] for i in f)
            assert near < CLAY[0]["radius"] * math.cos(math.pi / ROUND_SIDES) + 0.01, "a frame hangs %.3f m off the wall" % (near - CLAY[0]["radius"])
    village_props.selftest()


def _area(pts):
    ax, ay, az = pts[0]
    total = [0.0, 0.0, 0.0]
    for b, c in zip(pts[1:], pts[2:]):
        u, v = (b[0] - ax, b[1] - ay, b[2] - az), (c[0] - ax, c[1] - ay, c[2] - az)
        for k, x in enumerate((u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])):
            total[k] += x / 2.0
    return total


def houses():
    return [(v["name"], builder(v), 0) for variants, builder in ((BAVARIAN, build_bavarian), (CLAY, build_hut), (CHINESE, build_chinese))
            for v in variants]


def main():
    argv = sys.argv[1:]
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Villages")
    parser.add_argument("--render", default=None)
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    selftest()
    selftest_clay()
    selftest_chinese()
    selftest_skin()
    if args.selftest:
        return
    if bpy is None:
        raise SystemExit("Blender module bpy missing: run this script with blender -b --python")
    import village_props
    props = [(name, builder(), smooth) for name, (builder, smooth, _) in village_props.PROPS.items()]
    for name, mesh, smooth in houses() + props:
        export(name, mesh, args.out, smooth)
    if args.render:
        rows = houses()
        for i, style in enumerate(("bavarian", "clay", "chinese")):
            picture(args.render, "villages_%s.png" % style, rows[3 * i:3 * i + 3])
            picture(args.render, "villages_%s_turned.png" % style, rows[3 * i:3 * i + 3], math.radians(34.0))
        named = {name: (name, builder(), smooth) for name, (builder, smooth, _) in village_props.PROPS.items()}
        for file, names in (("big", ("paifang", "maypole", "pavilion", "mill_house", "mill_wheel")),
                            ("small", ("market_stall", "clay_well", "lantern_string", "street_lantern", "tractor", "plough", "bale_wrapped", "maize_block")),
                            ("birds", ("hen", "hen_brown", "rooster", "duck"))):
            picture(args.render, "villages_props_%s.png" % file, [named[n] for n in names], math.radians(20.0), 0.2 if file == "birds" else 1.5)
        picture(args.render, "villages_mill_back.png", [named["mill_house"]], math.radians(200.0))


if __name__ == "__main__":
    main()
