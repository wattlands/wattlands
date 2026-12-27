"""Landmarks and stepped towers of the City (113.4, CT15 and CT17).

Real size in metres, ground at z 0, origin in the middle of the footprint:
  landmark_tower_trim  pilasters, cornices, ground floor and the 70 m spire of the 400 m tower (its walls are tower_crown)
  water_tower          brick water tower, 41 m
  wheel_stand          the two A-frames, platform and ticket booth of the big wheel, axle along Y
  wheel_rotor          the wheel itself, 54 m across, origin in the hub: AWLRoad::PoseLife turns it
  wheel_gondola        one cabin, origin in the axle it hangs from

Shapes in a cube of 1 m like the engine cube of the glass towers; the scatter stretches them to size and M_Facade
draws the storeys from the size, so a setback costs 10 triangles and no texture:
  tower_step_*   three tiers, each narrower than the one below
  tower_shift_*  a podium with two slabs of different height side by side
  tower_crown    the walls of the landmark tower (stretched by TOWER_M)

No file carries a texture: brick and stone are the materials of the city blocks, set by setup_materials.py.

Usage (headless):
  blender -b --python Scripts/make_landmarks.py -- --out RawAssets/Models/Landmarks
  blender -b --python Scripts/make_landmarks.py -- --render <folder>       # pictures only
  python3 -I Scripts/make_landmarks.py --selftest                          # geometry only, no Blender needed
"""
import argparse
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_sella_models import MATERIALS, Mesh, add_box, add_cone, add_cylinder, bpy, setup_render_scene, to_blender  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MATERIALS.update(brick=((0.30, 0.12, 0.08), 0.9), lightstone=((0.44, 0.44, 0.44), 0.85),
                 steel_white=((0.72, 0.74, 0.76), 0.4), steel_dark=((0.06, 0.065, 0.07), 0.4),
                 copper=((0.13, 0.29, 0.25), 0.6), petrol=((0.0, 0.107, 0.138), 0.4),
                 pane=((0.02, 0.03, 0.04), 0.12), bulb=((1.0, 1.0, 1.0), 0.4),
                 deck=((0.16, 0.16, 0.165), 0.8), facade=((0.4, 0.4, 0.4), 0.6))

# The landmark tower: walls (z from, z to, half width, half depth). Everything lies on the 3 m window grid of M_Facade.
TOWER_M = (48.0, 48.0, 330.0)
CROWN = ((0, 18, 24, 24),
         (18, 84, 21, 15), (18, 90, 15, 21),
         (84, 180, 18, 12), (90, 186, 12, 18),
         (180, 255, 12, 9), (186, 261, 9, 12),
         (255, 291, 9, 9), (291, 315, 6, 6), (315, 330, 3, 3))
SPIRE_M = 70.0

WHEEL_R, WHEEL_HUB, GONDOLAS = 27.0, 32.0, 20

# Tiers in shares of the cube: (z from, z to, x from, x to, y from, y to)
STEP = ((0.0, 0.52, 0.0, 1.0, 0.0, 1.0), (0.52, 0.8, 0.125, 0.875, 0.125, 0.875), (0.8, 1.0, 0.25, 0.75, 0.25, 0.75))
SHIFT = ((0.0, 0.16, 0.0, 1.0, 0.0, 1.0), (0.16, 0.84, 0.04, 0.52, 0.08, 0.92), (0.16, 1.0, 0.52, 0.96, 0.2, 0.8))


def add_beam(mesh, a, b, w, h, mat, part=None):
    """Square bar from a to b: w across (horizontal), h in the plane of the bar and the vertical."""
    d = [b[k] - a[k] for k in range(3)]
    n = math.sqrt(sum(c * c for c in d))
    d = [c / n for c in d]
    flat = math.hypot(d[0], d[1])
    s = (-d[1] / flat, d[0] / flat, 0.0) if flat > 1e-6 else (1.0, 0.0, 0.0)
    u = (d[1] * s[2] - d[2] * s[1], d[2] * s[0] - d[0] * s[2], d[0] * s[1] - d[1] * s[0])
    verts = [tuple(p[k] + s[k] * i * w / 2 + u[k] * j * h / 2 for k in range(3))
             for p in (a, b) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    mesh.add(verts, [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], mat, part)


def add_block(mesh, x0, x1, y0, y1, z0, z1, mat, part=None):
    add_box(mesh, ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2), (x1 - x0, y1 - y0, z1 - z0), mat, part)


def turned(mesh, quarter, build):
    """build(part) made once, then turned by quarter * 90 degrees about Z: the four sides of a tower."""
    side = Mesh()
    build(side)
    c, s = ((1, 0), (0, 1), (-1, 0), (0, -1))[quarter]
    mesh.add([(x * c - y * s, x * s + y * c, z) for x, y, z in side.verts], side.faces, side.mats)


def cube_shape(tiers):
    """Tiers in shares of the cube, centred on the origin like /Engine/BasicShapes/Cube."""
    def build(variant=None):
        m = Mesh()
        for z0, z1, x0, x1, y0, y1 in tiers:
            add_block(m, x0 - 0.5, x1 - 0.5, y0 - 0.5, y1 - 0.5, z0 - 0.5, z1 - 0.5, "facade", "tier")
        return m
    return build


def crown_tiers():
    w, d, h = TOWER_M
    return [(z0 / h, z1 / h, 0.5 - hx / w, 0.5 + hx / w, 0.5 - hy / d, 0.5 + hy / d) for z0, z1, hx, hy in CROWN]


def build_tower_trim(variant=None):
    m = Mesh()
    for z0, z1, hx, hy in CROWN[1:]:
        tall = z1 + (1.8 if hx > 3 else 1.0)
        for quarter in range(4):
            half, out = (hx, hy) if quarter % 2 == 0 else (hy, hx)
            if out < max(t[2 + (quarter + 1) % 2] for t in CROWN if t[0] < z1 and t[1] > z0):
                continue                         # this side stands in the notch behind the crossing slab

            def side(p):
                # pilasters on the grid between the windows, the outer ones as corner piers above the parapet
                for i in range(int(2 * half / 3) + 1):
                    x = -half + 3.0 * i
                    corner = abs(x) > half - 0.1
                    w, deep = (1.1, 0.6) if corner else (0.62, 0.42)
                    add_block(p, x - w / 2, x + w / 2, -out - deep, -out + 0.3, z0, tall if corner or i % 2 else z1 + 0.6,
                              "lightstone", "pier")
                add_block(p, -half, half, -out - 0.3, -out + 0.3, z1 - 1.0, z1 + 0.9, "lightstone", "cornice")
                if z0 >= 84:                     # a line of light under every upper cornice
                    add_block(p, -half + 0.6, half - 0.6, -out - 0.5, -out - 0.28, z1 - 1.5, z1 - 1.2, "bulb", "light")
            turned(m, quarter, side)

    def ground_floor(p):
        out = 24.0
        for i in range(9):                       # piers every 6 m, shop windows and a stone lintel between them
            x = -out + 6.0 * i
            add_block(p, x - 0.75, x + 0.75, -out - 0.8, -out + 0.3, -1.0, 19.2, "lightstone", "pier")
            add_block(p, x - 0.95, x + 0.95, -out - 1.0, -out + 0.3, -1.0, 1.0, "steel_dark", "plinth")
        add_block(p, -out, out, -out - 0.55, -out + 0.3, 17.0, 18.9, "lightstone", "cornice")
        add_block(p, -out, out, -out - 0.35, -out + 0.3, 11.4, 15.0, "lightstone", "cornice")
        add_block(p, -out, out, -out - 0.3, -out + 0.3, -1.0, 0.6, "lightstone", "plinth")
        for i in range(8):
            x = -21.0 + 6.0 * i
            add_block(p, x - 2.25, x + 2.25, -out - 0.08, -out + 0.2, 0.6, 11.4, "pane", "shop")
            for dx in (-0.75, 0.75):
                add_block(p, x + dx - 0.05, x + dx + 0.05, -out - 0.16, -out, 0.6, 11.4, "steel_dark", "mullion")
            for z in (4.2, 7.8):
                add_block(p, x - 2.25, x + 2.25, -out - 0.14, -out, z - 0.09, z + 0.09, "steel_dark", "mullion")
        # The portal in the middle: a frame of its own, three pairs of doors, a canopy with light from below
        add_block(p, -6.4, -4.6, -out - 1.5, -out, -1.0, 13.4, "lightstone", "portal")
        add_block(p, 4.6, 6.4, -out - 1.5, -out, -1.0, 13.4, "lightstone", "portal")
        add_block(p, -6.4, 6.4, -out - 1.5, -out, 13.4, 16.2, "lightstone", "portal")
        add_block(p, -4.6, 4.6, -out - 0.9, -out, 0.0, 13.4, "pane", "portal")
        for x in (-4.5, -3.0, -1.5, 0.0, 1.5, 3.0, 4.5):
            add_block(p, x - 0.08, x + 0.08, -out - 1.02, -out - 0.85, 0.0, 13.4, "steel_dark", "door")
        for z in (0.12, 2.7, 6.3, 9.9):
            add_block(p, -4.6, 4.6, -out - 1.0, -out - 0.85, z - 0.1, z + 0.1, "steel_dark", "door")
        for x in (-3.15, -2.85, -0.15, 0.15, 2.85, 3.15):
            add_block(p, x - 0.03, x + 0.03, -out - 1.14, -out - 1.08, 0.8, 1.7, "steel_white", "handle")
        add_block(p, -5.6, 5.6, -out - 4.4, -out - 0.9, 3.5, 3.85, "steel_dark", "canopy")
        add_block(p, -5.2, 5.2, -out - 4.0, -out - 1.6, 3.44, 3.5, "bulb", "light")
        for x in (-5.0, 5.0):
            add_beam(p, (x, -out - 4.0, 3.8), (x, -out - 1.4, 7.4), 0.08, 0.08, "steel_dark", "canopy")
        add_block(p, -7.6, 7.6, -out - 5.0, -out, -1.0, 0.1, "lightstone", "step")
    for quarter in range(4):
        turned(m, quarter, ground_floor)
    # Crown: a fin on every side of the last tiers, then the spire
    for quarter in range(4):
        def fins(p):
            for z0, z1, reach in ((291.0, 312.0, 8.6), (312.0, 327.0, 5.4)):
                add_block(p, -0.5, 0.5, -reach, 0.0, z0, z1, "lightstone", "fin")
                add_block(p, -0.35, 0.35, -reach + 0.9, 0.0, z1, z1 + 3.0, "lightstone", "fin")
        turned(m, quarter, fins)
    top = TOWER_M[2]
    add_cylinder(m, (0, 0, top - 1.0), 2.6, 5.0, 12, "steel_white", "spire", radius_top=1.5)
    add_cylinder(m, (0, 0, top + 4.0), 1.1, 26.0, 12, "steel_white", "spire", radius_top=0.8)
    add_cylinder(m, (0, 0, top + 30.0), 0.7, 22.0, 10, "steel_white", "spire", radius_top=0.45)
    add_cylinder(m, (0, 0, top + 52.0), 0.3, SPIRE_M - 53.0, 8, "steel_white", "spire", radius_top=0.1)
    for z, r in ((4.0, 1.9), (17.0, 1.35), (30.0, 1.1), (52.0, 0.7)):
        add_cylinder(m, (0, 0, top + z - 0.3), r, 0.6, 12, "bulb" if z > 4 else "lightstone", "spire")
    add_cylinder(m, (0, 0, top + SPIRE_M - 1.0), 0.4, 1.0, 8, "bulb", "spire")
    return m


SIDES = 12


def polar(r, i, z):
    """Corner i of the twelve-sided water tower (i + 0.5: the middle of the wall behind it)."""
    a = 2.0 * math.pi * i / SIDES
    if i % 1:
        r *= math.cos(math.pi / SIDES)
    return (r * math.cos(a), r * math.sin(a), z)


def add_wall_panel(mesh, r, i, z0, z1, w, out, mat, part=None, arch=False):
    """Panel w wide on wall i, standing out by `out`; arch adds a round top on z1."""
    cx, cy, _ = polar(r, i + 0.5, 0.0)
    n = math.hypot(cx, cy)
    nx, ny = cx / n, cy / n
    outline = [(-w / 2, z0), (w / 2, z0)]
    steps = 8 if arch else 1
    for k in range(steps + 1):
        a = math.pi * k / steps
        outline.append((w / 2 * math.cos(a), z1 + (w / 2 * math.sin(a) if arch else 0.0)))

    def at(u, z, d):
        return (cx + nx * d - ny * u, cy + ny * d + nx * u, z)
    k = len(outline)
    verts = [at(u, z, out) for u, z in outline] + [at(u, z, -0.3) for u, z in outline]
    faces = [tuple(range(k)), tuple(range(2 * k - 1, k - 1, -1))]
    faces += [(j, k + j, k + (j + 1) % k, (j + 1) % k) for j in range(k)]
    mesh.add(verts, faces, mat, part)


def build_water_tower(variant=None):
    m = Mesh()
    add_cylinder(m, (0, 0, -1.0), 5.3, 1.7, SIDES, "lightstone", "plinth")
    add_cylinder(m, (0, 0, 0.7), 5.05, 0.6, SIDES, "lightstone", "plinth", radius_top=4.75)
    shaft0, shaft1 = 4.6, 4.2
    add_cylinder(m, (0, 0, 1.2), shaft0, 20.8, SIDES, "brick", "shaft", radius_top=shaft1)

    def r_at(z):
        return shaft0 + (shaft1 - shaft0) * (z - 1.2) / 20.8
    for i in range(SIDES):                       # lesenes on the corners, tied together by an arch course
        add_beam(m, polar(r_at(1.2) + 0.02, i, 1.2), polar(r_at(20.6) + 0.02, i, 20.6), 0.62, 0.5, "brick", "lesene")
        add_wall_panel(m, r_at(19.6), i, 19.0, 20.8, 2.6, 0.2, "brick", "frieze")
        if i % 3 == 0:
            for z in (5.6, 10.6, 15.6):
                add_wall_panel(m, r_at(z), i, z, z + 1.7, 1.34, 0.12, "lightstone", "surround", arch=True)
                add_wall_panel(m, r_at(z), i, z + 0.1, z + 1.7, 1.0, 0.16, "pane", "window", arch=True)
                add_wall_panel(m, r_at(z), i, z - 0.2, z + 0.05, 1.6, 0.3, "lightstone", "sill")
                add_wall_panel(m, r_at(z), i, z + 0.1, z + 2.2, 0.07, 0.2, "steel_white", "bar")
                add_wall_panel(m, r_at(z), i, z + 1.05, z + 1.12, 1.0, 0.2, "steel_white", "bar")
        if i % 6 == 3:                           # a door on two sides: the tower is seen from the road either way
            add_wall_panel(m, r_at(2.5), i, 1.2, 3.1, 1.7, 0.16, "lightstone", "surround", arch=True)
            add_wall_panel(m, r_at(2.5), i, 1.2, 3.1, 1.3, 0.2, "petrol", "door", arch=True)
    # Corbels carry the wider tank
    for z, h, r in ((20.8, 0.55, 4.75), (21.35, 0.55, 5.25), (21.9, 0.6, 5.75)):
        add_cylinder(m, (0, 0, z), r, h, SIDES, "brick", "corbel")
    add_cylinder(m, (0, 0, 22.5), 6.35, 0.45, SIDES, "lightstone", "band")
    tank = 6.1
    add_cylinder(m, (0, 0, 22.95), tank, 8.0, SIDES, "brick", "tank")
    for i in range(SIDES):
        add_beam(m, polar(tank + 0.02, i, 22.95), polar(tank + 0.02, i, 30.95), 0.7, 0.5, "brick", "lesene")
        add_wall_panel(m, tank, i, 29.4, 30.95, 2.6, 0.2, "brick", "frieze")
        add_wall_panel(m, tank, i, 25.4, 27.4, 1.5, 0.12, "lightstone", "surround", arch=True)
        add_wall_panel(m, tank, i, 25.5, 27.4, 1.16, 0.16, "pane", "window", arch=True)
        add_wall_panel(m, tank, i, 25.15, 25.45, 1.8, 0.3, "lightstone", "sill")
        add_wall_panel(m, tank, i, 25.5, 27.95, 0.07, 0.2, "steel_white", "bar")
    add_cylinder(m, (0, 0, 30.95), 6.5, 0.35, SIDES, "lightstone", "band")
    add_cylinder(m, (0, 0, 31.3), 6.85, 0.3, SIDES, "lightstone", "band")
    add_cylinder(m, (0, 0, 31.6), 6.95, 0.18, SIDES, "steel_dark", "gutter")
    add_cylinder(m, (0, 0, 31.78), 6.8, 4.0, SIDES, "copper", "roof", radius_top=1.5)
    for i in range(SIDES):                       # standing seams on the hips
        add_beam(m, polar(6.82, i, 31.84), polar(1.52, i, 35.82), 0.12, 0.12, "copper", "roof")
    add_cylinder(m, (0, 0, 35.7), 1.7, 0.2, SIDES, "steel_white", "lantern")
    add_cylinder(m, (0, 0, 35.9), 1.15, 1.7, SIDES, "pane", "lantern")
    for i in range(0, SIDES, 2):
        add_beam(m, polar(1.2, i, 35.9), polar(1.2, i, 37.6), 0.16, 0.16, "steel_white", "lantern")
    add_cylinder(m, (0, 0, 37.6), 1.6, 0.14, SIDES, "steel_white", "lantern")
    add_cone(m, (0, 0, 37.74), 1.6, 1.5, SIDES, "copper", "lantern")
    add_cylinder(m, (0, 0, 38.9), 0.06, 2.1, 6, "steel_dark", "finial")
    return m


def on_wheel(r, a, y):
    return (r * math.cos(a), y, r * math.sin(a))


def add_ring(mesh, r, y, size, segments, mat, part=None):
    """Closed square tube round the hub. Separate bars would overlap at every joint, two faces in one plane."""
    h = size / 2
    verts = [on_wheel(r + dr, 2 * math.pi * i / segments, y + dy)
             for i in range(segments) for dr, dy in ((-h, -h), (h, -h), (h, h), (-h, h))]
    faces = [(4 * i + k, 4 * i + (k + 1) % 4, 4 * ((i + 1) % segments) + (k + 1) % 4, 4 * ((i + 1) % segments) + k)
             for i in range(segments) for k in range(4)]
    mesh.add(verts, faces, mat, part)


def build_wheel_rotor(variant=None):
    m = Mesh()
    segments = GONDOLAS * 3
    step = 2.0 * math.pi / segments
    for y in (-1.6, 1.6):
        for r, size in ((WHEEL_R, 0.42), (WHEEL_R - 2.6, 0.24)):
            add_ring(m, r, y, size, segments, "steel_white", "rim")
        for i in range(segments):
            a, b = i * step, (i + 1) * step      # lattice between outer and inner ring
            add_beam(m, on_wheel(WHEEL_R if i % 2 else WHEEL_R - 2.6, a, y),
                     on_wheel(WHEEL_R - 2.6 if i % 2 else WHEEL_R, b, y), 0.13, 0.13, "steel_white", "lattice")
            out = 1 if y > 0 else -1
            add_box(m, on_wheel(WHEEL_R, a + step / 2, y + out * 0.27), (0.26, 0.14, 0.26), "bulb", "bulb")
        for i in range(GONDOLAS):
            a = i * 3 * step
            add_beam(m, on_wheel(0.9, a, y * 1.3), on_wheel(WHEEL_R - 2.6, a, y), 0.14, 0.14, "steel_white", "spoke")
            for r in (8.0, 13.5, 19.0):          # a star of bulbs on every second spoke
                if i % 2 == 0:
                    f = (r - 0.9) / (WHEEL_R - 3.5)
                    add_box(m, on_wheel(r, a, y * (1.3 - 0.3 * f) + (0.14 if y > 0 else -0.14)), (0.26, 0.12, 0.26),
                            "bulb", "bulb")
    for i in range(GONDOLAS):                    # the axle of every cabin ties the two rims together
        a = i * 3 * step
        add_beam(m, on_wheel(WHEEL_R, a, -1.7), on_wheel(WHEEL_R, a, 1.7), 0.2, 0.2, "steel_dark", "axle")
    add_cylinder(m, (0, -2.5, 0), 1.0, 5.0, 16, "steel_white", "hub", axis="y")
    for y in (-2.62, 2.5):
        add_cylinder(m, (0, y, 0), 1.35, 0.12, 20, "petrol", "hub", axis="y")
    return m


def build_wheel_gondola(variant=None):
    """2.5 m long, 2.2 m deep, 2.4 m high; the axle runs along Y through the origin above the roof."""
    m = Mesh()
    lx, ly, top = 1.25, 1.1, -0.55
    for y in (-0.75, 0.75):
        add_beam(m, (-0.75, y, top), (0, y, 0.0), 0.1, 0.1, "steel_dark", "hanger")
        add_beam(m, (0.75, y, top), (0, y, 0.0), 0.1, 0.1, "steel_dark", "hanger")
    add_block(m, -lx - 0.1, lx + 0.1, -ly - 0.08, ly + 0.08, top - 0.16, top, "steel_white", "roof")
    add_block(m, -lx, lx, -ly, ly, -2.95, -2.05, "petrol", "body")
    add_block(m, -lx - 0.04, lx + 0.04, -ly - 0.04, ly + 0.04, -2.16, -2.05, "steel_white", "body")
    add_block(m, -lx + 0.06, lx - 0.06, -ly + 0.06, ly - 0.06, -2.05, top - 0.16, "pane", "glass")
    for x in (-lx + 0.05, 0.0, lx - 0.05):
        for y in (-ly + 0.05, ly - 0.05):
            add_block(m, x - 0.05, x + 0.05, y - 0.05, y + 0.05, -2.05, top - 0.16, "steel_white", "post")
    add_block(m, -lx * 0.6, lx * 0.6, -ly * 0.6, ly * 0.6, -3.05, -2.95, "steel_dark", "body")
    return m


def build_wheel_stand(variant=None):
    m = Mesh()
    hub = WHEEL_HUB
    for s in (-1, 1):
        for x in (-12.5, 12.5):
            foot = (x, s * 6.2, 0.35)
            add_beam(m, foot, (0.0, s * 2.95, hub), 0.8, 0.8, "steel_white", "leg")
            add_block(m, x - 1.1, x + 1.1, s * 6.2 - 1.1, s * 6.2 + 1.1, -0.8, 0.45, "deck", "footing")

        def leg(z, x):                           # a point on the leg x at height z
            f = (z - 0.35) / (hub - 0.35)
            return (x * (1 - f), s * (6.2 + (2.95 - 6.2) * f), z)
        for z in (11.0, 20.0):
            add_beam(m, leg(z, -12.5), leg(z, 12.5), 0.36, 0.36, "steel_white", "brace")
        add_beam(m, leg(11.0, -12.5), leg(20.0, 12.5), 0.2, 0.2, "steel_white", "brace")
        add_beam(m, leg(11.0, 12.5), leg(20.0, -12.5), 0.2, 0.2, "steel_white", "brace")
        add_cylinder(m, (0, s * 2.95 - 0.35, hub), 1.0, 0.7, 16, "steel_dark", "bearing", axis="y")
    # Boarding deck under the lowest cabin (its floor passes 0.45 m above), stairs on both ends, a railing round it
    deck = 0.95
    add_block(m, -6.0, 6.0, -3.4, 3.4, -0.3, deck, "deck", "deck")
    add_block(m, -6.0, 6.0, -3.5, -3.4, deck - 0.25, deck, "petrol", "deck")
    add_block(m, -6.0, 6.0, 3.4, 3.5, deck - 0.25, deck, "petrol", "deck")
    for s in (-1, 1):
        for i in range(4):
            x = 6.0 + 0.32 * i
            add_block(m, *sorted((s * x, s * (x + 0.32))), -3.0, 3.0, -0.3, deck - 0.19 * (i + 1), "deck", "stairs")
        for z in (0.45, 0.75, 1.1):
            add_beam(m, (-6.0, s * 3.3, deck + z), (6.0, s * 3.3, deck + z), 0.05, 0.05, "steel_white", "railing")
        for i in range(9):
            add_block(m, -6.03 + 1.5 * i, -5.97 + 1.5 * i, s * 3.3 - 0.03, s * 3.3 + 0.03, deck, deck + 1.1, "steel_white", "railing")
    # Ticket booth beside the stairs
    add_block(m, 9.6, 12.4, -1.3, 1.3, -0.3, 1.05, "petrol", "booth")
    add_block(m, 9.7, 12.3, -1.2, 1.2, 1.05, 2.35, "pane", "booth")
    for x in (9.68, 12.32):
        for y in (-1.22, 1.22):
            add_block(m, x - 0.07, x + 0.07, y - 0.07, y + 0.07, 1.05, 2.35, "steel_white", "booth")
    add_block(m, 9.2, 12.8, -1.7, 1.7, 2.35, 2.6, "steel_white", "booth")
    add_block(m, 9.3, 12.7, -1.75, -1.7, 2.38, 2.57, "bulb", "booth")
    add_block(m, 9.3, 12.7, 1.7, 1.75, 2.38, 2.57, "bulb", "booth")
    return m


MODELS = (("landmark_tower_trim", build_tower_trim), ("water_tower", build_water_tower),
          ("wheel_stand", build_wheel_stand), ("wheel_rotor", build_wheel_rotor), ("wheel_gondola", build_wheel_gondola),
          ("tower_crown", cube_shape(crown_tiers())),
          # one file per material: the scatter keeps a component per mesh, and the material belongs to the mesh
          ("tower_step_brick", cube_shape(STEP)), ("tower_step_grey", cube_shape(STEP)),
          ("tower_shift_glass", cube_shape(SHIFT)), ("tower_shift_dark", cube_shape(SHIFT)))


def add_uvs(obj, scale=3.0):
    """Every face projected along its own normal, 3 m to the repeat like the modules of the city kits."""
    me = obj.data
    layer = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        n = poly.normal
        flat = math.hypot(n.x, n.y)
        t = (-n.y / flat, n.x / flat, 0.0) if flat > 0.2 else (1.0, 0.0, 0.0)
        b = (n.y * t[2] - n.z * t[1], n.z * t[0] - n.x * t[2], n.x * t[1] - n.y * t[0])
        for loop in poly.loop_indices:
            p = me.vertices[me.loops[loop].vertex_index].co
            layer.data[loop].uv = (sum(p[k] * t[k] for k in range(3)) / scale, sum(p[k] * b[k] for k in range(3)) / scale)


def selftest():
    size = {}
    for name, builder in MODELS:
        m = builder()
        lo = [min(v[k] for v in m.verts) for k in range(3)]
        hi = [max(v[k] for v in m.verts) for k in range(3)]
        size[name] = (lo, hi)
        assert m.volume(0, len(m.faces)) > 0, name + ": faces wind inward"
        for part, first, last in m.spans:
            assert m.volume(first, last) > 0, "%s: %s winds inward" % (name, part)
        if name.startswith("tower_"):
            # the cube of the glass towers, or the storeys of M_Facade and the scatter's offsets are wrong
            assert all(abs(v + 0.5) < 1e-9 for v in lo) and all(abs(v - 0.5) < 1e-9 for v in hi), (name, lo, hi)
    assert abs(size["landmark_tower_trim"][1][2] - TOWER_M[2] - SPIRE_M) < 1e-6
    for z0, z1, hx, hy in CROWN:                 # the walls end between two windows, on every side
        assert all(v % 3 == 0 for v in (z0, z1, hx, hy)), (z0, z1, hx, hy)
    # The lowest cabin clears the deck and passes between the legs
    deck = max(v[2] for v in build_wheel_stand().verts if abs(v[0]) < 6.1 and abs(v[1]) < 3.2 and v[2] < 2)
    assert WHEEL_HUB - WHEEL_R + size["wheel_gondola"][0][2] > deck + 0.3, deck
    assert size["wheel_gondola"][1][1] < 1.6 - 0.21, "cabin touches the rim"
    # The numbers AWLRoad places them by
    with open(os.path.join(ROOT, "Source", "Wattlands", "WLRoad.cpp"), encoding="utf-8") as f:
        source = f.read()
    for line in ("constexpr float WheelRadiusCm = %.0f.f;" % (WHEEL_R * 100), "constexpr float WheelHubCm = %.0f.f;" % (WHEEL_HUB * 100),
                 "constexpr int32 WheelGondolas = %d;" % GONDOLAS,
                 "const FVector TowerM(%.0f.f, %.0f.f, %.0f.f);" % TOWER_M):
        assert re.search(re.escape(line), source), "WLRoad.cpp lacks: " + line
    print("make_landmarks selftest ok")


def export(name, builder, out):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj = to_blender(builder(), name)
    add_uvs(obj)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    path = os.path.join(out, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True,
                              export_cameras=False, export_lights=False)
    print("WL landmark: %s, %d triangles" % (path, sum(len(p.vertices) - 2 for p in obj.data.polygons)))


# --- preview: the materials as setup_materials.py will set them -------------------------------------------------------

HOUSES = os.path.join(ROOT, "RawAssets", "PolyHaven")
PREVIEW = {"brick": (os.path.join(HOUSES, "Models/modular_factory_facade/textures/modular_factory_facade_brick_diff_1k.jpg"), (1, 1, 1)),
           "lightstone": (os.path.join(HOUSES, "Textures/painted_plaster_wall/painted_plaster_wall_diff_2k.jpg"), (1.07, 1.2, 1.24))}


def dress(obj, facade=None, size=(1, 1, 1), tint=(1, 1, 1), tile=18.0, shift=1.5):
    """Textures for the picture only. facade: the photo of a tower, laid on as FACADE_UV of setup_materials.py does."""
    for slot in obj.material_slots:
        name = slot.material.name.split("WL_")[1].split(".")[0]
        path, factor = (facade, tint) if name == "facade" else PREVIEW.get(name, (None, None))
        if not path:
            continue
        nodes, links = slot.material.node_tree.nodes, slot.material.node_tree.links
        image, mix = nodes.new("ShaderNodeTexImage"), nodes.new("ShaderNodeVectorMath")
        image.image = bpy.data.images.load(path, check_existing=True)
        mix.operation = "MULTIPLY"
        mix.inputs[1].default_value = factor
        links.new(image.outputs[0], mix.inputs[0])
        links.new(mix.outputs[0], nodes["Principled BSDF"].inputs["Base Color"])
    if facade:
        me = obj.data
        layer = me.uv_layers.active or me.uv_layers.new(name="UVMap")
        for poly in me.polygons:
            for loop in poly.loop_indices:
                p = me.vertices[me.loops[loop].vertex_index].co
                q = [(p[k] + 0.5) * size[k] for k in range(3)]
                u = q[1] if abs(poly.normal.x) > 0.5 else q[0]
                layer.data[loop].uv = ((u + shift) / tile, (q[2] + shift) / tile)
            if abs(poly.normal.z) > 0.5:
                for loop in poly.loop_indices:
                    layer.data[loop].uv = (0.0, 0.0)
        obj.scale = size
        obj.location.z = size[2] / 2


def picture(out, name, camera, target, lens, objects, res=(1300, 1300)):
    from mathutils import Vector
    setup_render_scene(res[0], res[1], ground=2000.0)
    for args in objects:
        builder, where, kw = args
        obj = to_blender(builder(), "preview")
        add_uvs(obj)
        dress(obj, **kw)
        obj.location.x += where[0]
        obj.location.y += where[1]
        obj.location.z += where[2]
    scene = bpy.context.scene
    data = bpy.data.cameras.new("cam")
    data.lens, data.clip_end = lens, 5000.0
    cam = bpy.data.objects.new("cam", data)
    cam.location = camera
    cam.rotation_euler = (Vector(target) - Vector(camera)).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(cam)
    scene.camera = cam
    scene.render.filepath = os.path.join(out, name + ".png")
    bpy.ops.render.render(write_still=True)


def render(out, only=None):
    os.makedirs(out, exist_ok=True)

    def photo(n):
        return os.path.join(ROOT, "RawAssets", "AmbientCG", n, n + "_2K-JPG_Color.jpg")
    crown = (cube_shape(crown_tiers()), (0, 0, 0), dict(facade=photo("Facade018A"), size=TOWER_M, tint=(1.15, 1.35, 1.5)))
    trim = (build_tower_trim, (0, 0, 0), {})
    wheel = [(build_wheel_stand, (0, 0, 0), {}), (build_wheel_rotor, (0, 0, WHEEL_HUB), {})] + [
        (build_wheel_gondola, on_wheel(WHEEL_R, 2 * math.pi * i / GONDOLAS, 0.0)[:2]
         + (WHEEL_HUB + WHEEL_R * math.sin(2 * math.pi * i / GONDOLAS),), {}) for i in range(GONDOLAS)]

    def tower(tiers, x, n, size, tint=(1, 1, 1), tile=18.0, shift=1.5):
        return (cube_shape(tiers), (x, 0, 0), dict(facade=photo(n), size=size, tint=tint, tile=tile, shift=shift))
    views = {
        "tower_far": ((260, -900, 30), (0, 0, 195), 60, [crown, trim]),
        "tower_foot": ((-30, -48, 1.8), (2, -20, 11), 24, [crown, trim]),
        "water": ((-32, -62, 1.8), (0, 0, 19), 40, [(build_water_tower, (0, 0, 0), {})]),
        "water_near": ((-5, -14, 1.8), (0, 0, 8), 24, [(build_water_tower, (0, 0, 0), {})]),
        "wheel": ((-55, -62, 1.8), (0, 0, 28), 28, wheel),
        "wheel_near": ((-10, -17, 1.8), (1, 0, 5.5), 24, wheel),
        "types": ((-60, -330, 2), (62, 0, 75), 32,
                  [tower(STEP, 0, "Facade018A", (28, 28, 120)), tower(STEP, 42, "Facade019A", (30, 30, 165), (1.5, 1.5, 1.55)),
                   tower(SHIFT, 84, "Facade001", (30, 30, 150), (1, 1, 1), 32.0, 0.0),
                   tower(SHIFT, 126, "Facade020A", (28, 28, 110))]),
    }
    for name, (camera, target, lens, objects) in views.items():
        if not only or name in only:
            picture(out, name, camera, target, lens, objects)


def main():
    argv = sys.argv[1:]  # Blender keeps its own flags before "--", a plain python3 run has none
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Landmarks")
    parser.add_argument("--render", metavar="FOLDER")
    parser.add_argument("--only", nargs="*", help="names of the pictures to render")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
    elif args.render:
        render(args.render, args.only)
    else:
        out = os.path.join(ROOT, args.out)
        os.makedirs(out, exist_ok=True)
        for name, builder in MODELS:
            export(name, builder, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
