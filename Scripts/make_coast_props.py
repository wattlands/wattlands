"""Plants, walls, boats, birds and small things of the island coast (125). Own models, so no login is needed.

Metres, Z up, origin on the ground; Blender +Y is Unreal -Y. Fronts look along +Y like the houses, animals and the bow of
the boat along +X (the right side of a bird lies at -Y). Every leaf is a small polygon, not a card with a mask: Nanite draws
them, no masked material, and nothing turns bald on small mips. Rows of vines and walls are pieces of exactly 4 m along X
that reach below the ground, for scatter layers with run and follow_slope.

Colours are plain, except the slots in SKIN, which setup_materials.py (coast_materials) gives a photo that is imported already.
Imported to /Game/Coast/Props; AWLRoad finds the names in WildProps and HarborProps (WLRoadCoast.cpp).

Usage (headless):
  blender -b --python Scripts/make_coast_props.py -- --out RawAssets/Models/CoastProps
  blender -b --python Scripts/make_coast_props.py -- --render <folder>     # pictures only
  python3 -I Scripts/make_coast_props.py --selftest                        # geometry only, no Blender needed
"""
import argparse
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_sella_models import MATERIALS, Mesh, add_box, add_cylinder, bpy, render, setup_render_scene, to_blender  # noqa: E402
from make_transit_models import solid, strut  # noqa: E402
from make_village_models import face_uv  # noqa: E402
from village_props import ball  # noqa: E402

# Linear colours; nothing yellow
MATERIALS.update(
    pine_leaf=((0.035, 0.085, 0.035), 0.8), pine_light=((0.06, 0.125, 0.05), 0.8), pine_dark=((0.016, 0.036, 0.018), 0.9),
    pine_bark=((0.17, 0.10, 0.075), 0.9), cypress_leaf=((0.022, 0.055, 0.028), 0.85), cypress_dark=((0.01, 0.024, 0.014), 0.9),
    vine_leaf=((0.055, 0.14, 0.04), 0.7), vine_light=((0.085, 0.18, 0.06), 0.7), vine_wood=((0.10, 0.07, 0.055), 0.9),
    grape=((0.06, 0.015, 0.075), 0.45), wire=((0.3, 0.3, 0.31), 0.5), agave=((0.13, 0.22, 0.19), 0.6), agave_edge=((0.22, 0.30, 0.27), 0.6),
    board_white=((0.75, 0.76, 0.77), 0.35), rack_wood=((0.22, 0.17, 0.13), 0.85), flamingo=((0.72, 0.27, 0.28), 0.8),
    flamingo_leg=((0.55, 0.22, 0.22), 0.7), black=((0.02, 0.02, 0.022), 0.6), gull_white=((0.74, 0.75, 0.77), 0.8),
    gull_grey=((0.32, 0.34, 0.37), 0.8), gull_leg=((0.45, 0.20, 0.17), 0.7), salt=((0.80, 0.81, 0.82), 0.6),
    drystone=((0.36, 0.35, 0.33), 0.95), drystone_dark=((0.17, 0.165, 0.16), 0.95), square_coast=((0.40, 0.40, 0.40), 0.9),
    hull=((0.78, 0.79, 0.80), 0.25), hull_blue=((0.03, 0.10, 0.28), 0.3), teak=((0.24, 0.16, 0.11), 0.7),
    cabin_glass=((0.02, 0.03, 0.04), 0.12), mast=((0.62, 0.64, 0.66), 0.35), sail=((0.80, 0.81, 0.82), 0.8),
    sail_cover=((0.03, 0.10, 0.28), 0.8))

# Slot: (Poly Haven texture, tint). One repeat per 2 m (face_uv)
SKIN = {"drystone": ("cobblestone_pavement", (2.1, 2.35, 2.75)), "square_coast": ("seaworn_stone_tiles", (1.7, 2.08, 2.75))}

ROW_M = 4.0           # length of a piece of wall or vines
SQUARE_M = 24.0       # the squares of the churches
LAYBY_M = (18.0, 5.0)
SKIRT_M = 1.6         # how deep the slabs reach into the ground, so a slope never shows below them


def leaf(m, root, direction, side, length, width, mat):
    """A pointed leaf of two triangles: root, two shoulders, tip."""
    mid = [root[k] + direction[k] * length * 0.45 for k in range(3)]
    m.add([tuple(root), tuple(mid[k] + side[k] * width / 2 for k in range(3)),
           tuple(root[k] + direction[k] * length for k in range(3)), tuple(mid[k] - side[k] * width / 2 for k in range(3))],
          [(0, 1, 2, 3)], mat, "leaves")


def unit(v):
    n = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / n for c in v)


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def tube(m, path, radii, sides, mat):
    """Closed tube along a path."""
    verts = []
    for i, p in enumerate(path):
        d = unit([path[min(i + 1, len(path) - 1)][k] - path[max(i - 1, 0)][k] for k in range(3)])
        s = unit(cross(d, (0.0, 0.0, 1.0)) if abs(d[2]) < 0.95 else cross(d, (0.0, 1.0, 0.0)))
        u = cross(s, d)
        verts += [tuple(p[k] + radii[i] * (s[k] * math.cos(a) + u[k] * math.sin(a)) for k in range(3))
                  for a in (2 * math.pi * j / sides for j in range(sides))]
    faces = [(i * sides + j, i * sides + (j + 1) % sides, (i + 1) * sides + (j + 1) % sides, (i + 1) * sides + j)
             for i in range(len(path) - 1) for j in range(sides)]
    last = (len(path) - 1) * sides
    faces += [(0, j + 1, j) for j in range(1, sides - 1)] + [(last, last + j, last + j + 1) for j in range(1, sides - 1)]
    solid(m, verts, faces, mat)


def build_pine(seed):
    """Stone pine: a bare forked trunk under a flat crown, 11 m."""
    rng, m = random.Random(seed), Mesh()
    lean = rng.uniform(-0.6, 0.6)
    fork = (lean * 0.5, rng.uniform(-0.3, 0.3), 5.4 if seed % 2 else 6.3)
    tube(m, [(0, 0, -0.4), (0, 0, 0.3), (lean * 0.2, 0, 2.6), fork], [0.42, 0.34, 0.27, 0.23], 7, "pine_bark")
    clouds = []
    for k in range(5):
        a = 2 * math.pi * k / 5 + rng.uniform(-0.3, 0.3)
        r = rng.uniform(1.7, 2.9)
        top = (lean + r * math.cos(a), r * math.sin(a), rng.uniform(8.7, 9.4))
        tube(m, [fork, tuple(0.55 * fork[i] + 0.45 * top[i] + (0.35 if i == 2 else 0) for i in range(3)), top], [0.15, 0.10, 0.05], 5, "pine_bark")
        clouds.append((top, rng.uniform(1.7, 2.2), rng.uniform(0.85, 1.1)))
    clouds.append(((lean, 0.0, 10.0), 2.3, 1.1))
    for (cx, cy, cz), r, h in clouds:
        ball(m, (cx, cy, cz), (r * 0.86, r * 0.86, h * 0.7), "pine_dark", 9, 5)
        for _ in range(300):
            a, t = rng.uniform(0, 2 * math.pi), math.asin(rng.uniform(-0.45, 1.0))
            n = (math.cos(t) * math.cos(a), math.cos(t) * math.sin(a), math.sin(t))
            root = (cx + n[0] * r * 0.82, cy + n[1] * r * 0.82, cz + n[2] * h * 0.66)
            d = unit((n[0] + rng.uniform(-0.5, 0.5), n[1] + rng.uniform(-0.5, 0.5), abs(n[2]) * 0.7 + rng.uniform(0.1, 0.7)))
            side = unit(cross(d, (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))))
            leaf(m, root, d, side, rng.uniform(0.35, 0.65), rng.uniform(0.12, 0.24), "pine_light" if n[2] > 0.5 and rng.random() < 0.5 else "pine_leaf")
    return m


def build_cypress():
    rng, m = random.Random(9), Mesh()

    def r_at(z):
        t = (z - 0.5) / 8.6
        return 0.88 * math.sin(math.pi * min(1.0, 0.12 + 0.88 * t)) ** 0.62 if t < 1 else 0.0
    tube(m, [(0, 0, -0.3), (0, 0, 1.0)], [0.17, 0.14], 6, "vine_wood")
    tube(m, [(0, 0, z) for z in (0.5, 1.5, 3.0, 5.0, 7.0, 8.4, 9.0)], [max(0.03, 0.84 * r_at(z)) for z in (0.5, 1.5, 3.0, 5.0, 7.0, 8.4, 9.0)], 8, "cypress_dark")
    for _ in range(900):
        z, a = rng.uniform(0.5, 8.9), rng.uniform(0, 2 * math.pi)
        out = (math.cos(a), math.sin(a), 0.0)
        root = (out[0] * r_at(z) * 0.8, out[1] * r_at(z) * 0.8, z - 0.2)
        d = unit((out[0] * 0.3 + rng.uniform(-0.12, 0.12), out[1] * 0.3 + rng.uniform(-0.12, 0.12), 1.0))
        leaf(m, root, d, unit((-out[1] + rng.uniform(-0.6, 0.6), out[0] + rng.uniform(-0.6, 0.6), 0.0)), rng.uniform(0.5, 0.8), rng.uniform(0.14, 0.24), "cypress_leaf")
    return m


def build_vine():
    """4 m of a trellis along X: a post at the start (the next piece brings the next one), two wires, four vines in leaf."""
    rng, m = random.Random(3), Mesh()
    half = ROW_M / 2
    add_box(m, (-half + 0.05, 0, 0.65), (0.1, 0.1, 2.1), "vine_wood", "post")
    for z in (0.75, 1.45):
        add_box(m, (0, 0, z), (ROW_M, 0.012, 0.012), "wire", "wire")
    for k in range(4):
        x = -half + 0.5 + k
        tube(m, [(x, 0, -0.35), (x + 0.06, 0.03, 0.4), (x - 0.04, 0, 0.8)], [0.045, 0.04, 0.03], 5, "vine_wood")
        for g in range(2):
            ball(m, (x + rng.uniform(-0.3, 0.3), rng.choice((-1, 1)) * 0.14, rng.uniform(0.68, 0.82)), (0.05, 0.05, 0.09), "grape", 5, 4)
    for _ in range(360):
        side = rng.choice((-1, 1))
        root = (rng.uniform(-half + 0.2, half - 0.2), side * rng.uniform(0.03, 0.2), rng.uniform(0.75, 1.75))
        d = unit((rng.uniform(-0.6, 0.6), side * rng.uniform(0.3, 1.0), rng.uniform(-0.7, 0.35)))
        length = min(rng.uniform(0.2, 0.32), (half - 0.06 - abs(root[0])) / max(abs(d[0]), 0.01))
        leaf(m, root, d, unit(cross(d, (rng.uniform(-0.4, 0.4), 0.0, 1.0))), length, min(length, 0.24) * 0.9, "vine_light" if rng.random() < 0.35 else "vine_leaf")
    return m


def build_agave():
    rng, m = random.Random(5), Mesh()
    for k in range(26):
        a, up = k * 2.4, 0.25 + 1.1 * k / 25                     # the outer leaves lie, the inner ones stand
        length, width = rng.uniform(0.75, 1.0) * (1.0 - 0.15 * k / 25), 0.17
        out, side = (math.cos(a), math.sin(a)), (-math.sin(a), math.cos(a))
        verts = []
        for t, w in ((0.0, 0.7), (0.35, 1.0), (0.7, 0.75)):
            bend = up - 0.35 * t                                   # the tip bows down a little
            r, z = 0.06 + length * t * math.cos(bend), 0.05 + length * t * math.sin(bend)
            for s, lift in ((-1, 0.035), (0, 0.0), (1, 0.035)):
                verts.append((out[0] * r + side[0] * s * w * width / 2, out[1] * r + side[1] * s * w * width / 2, z + lift))
        verts.append((out[0] * (0.06 + length * math.cos(up - 0.4)), out[1] * (0.06 + length * math.cos(up - 0.4)), 0.05 + length * math.sin(up - 0.4)))
        faces = [(0, 3, 4, 1), (1, 4, 5, 2), (3, 6, 7, 4), (4, 7, 8, 5), (6, 9, 7), (7, 9, 8)]
        m.add(verts, faces, ["agave", "agave", "agave", "agave", "agave_edge", "agave_edge"], "leaves")
    ball(m, (0, 0, 0.0), (0.14, 0.14, 0.16), "agave", 7, 4)
    return m


def build_board():
    """Surfboard, 2.1 m along X, lying; the game lays the colour of its rack on it."""
    m, n = Mesh(), 14
    outline = []
    for i in range(n + 1):
        t = i / n
        outline.append((-1.05 + 2.1 * t, 0.27 * math.sin(math.pi * min(1.0, 0.1 + 0.9 * t)) ** 0.55 if t < 1 else 0.0))
    ring = [(x, -w) for x, w in outline] + [(x, w) for x, w in reversed(outline[:-1])]
    lift = lambda x: 0.10 * max(0.0, x / 1.05) ** 3              # the nose turns up
    verts = [(x, y, lift(x)) for x, y in ring] + [(x, y * 0.8, 0.065 + lift(x)) for x, y in ring]
    k = len(ring)
    solid(m, verts, [tuple(range(k))[::-1], tuple(range(k, 2 * k))] + [(i, (i + 1) % k, k + (i + 1) % k, k + i) for i in range(k)], "board_white")
    m.faces = [t for f in m.faces for t in ([(f[0], f[i], f[i + 1]) for i in range(1, len(f) - 1)] if len(f) > 4 else [f])]
    m.mats = ["board_white"] * len(m.faces)
    return m


def build_rack():
    """Stand for seven boards side by side along Y; they lean on its rails from the land side (-X is inland)."""
    m = Mesh()
    for y in (-1.98, 1.98):
        add_box(m, (0.14, y, 0.65), (0.09, 0.09, 1.7), "rack_wood")
        strut(m, (0.14, y, 1.2), (0.75, y, -0.15), 0.07, 0.07, "rack_wood")
        strut(m, (0.14, y, 0.12), (-0.45, y, 0.12), 0.07, 0.07, "rack_wood")
    add_box(m, (0.12, 0, 1.32), (0.07, 4.1, 0.09), "rack_wood")
    add_box(m, (-0.42, 0, 0.12), (0.06, 4.1, 0.07), "rack_wood")
    return m


def build_flamingo(feeding):
    m = Mesh()
    ball(m, (0, 0, 0.92), (0.27, 0.13, 0.15), "flamingo", 9, 6)
    ball(m, (-0.26, 0, 0.89), (0.15, 0.06, 0.07), "flamingo", 6, 4)
    for y in (-0.045, 0.045):
        tube(m, [(0.02, y, -0.12), (-0.02, y, 0.45), (0.02, y, 0.85)], [0.012, 0.014, 0.02], 4, "flamingo_leg")
    if feeding:
        neck, head = [(0.2, 0, 0.97), (0.38, 0, 0.98), (0.5, 0, 0.78), (0.52, 0, 0.45), (0.5, 0, 0.2)], (0.49, 0, 0.16)
        beak = [(0.49, 0, 0.13), (0.45, 0, 0.05), (0.38, 0, 0.03)]
    else:
        neck, head = [(0.2, 0, 0.97), (0.37, 0, 1.03), (0.4, 0, 1.2), (0.3, 0, 1.36), (0.33, 0, 1.5)], (0.37, 0, 1.53)
        beak = [(0.42, 0, 1.53), (0.5, 0, 1.5), (0.52, 0, 1.43)]
    tube(m, neck, [0.05, 0.036, 0.03, 0.027, 0.027], 6, "flamingo")
    ball(m, head, (0.065, 0.04, 0.042), "flamingo", 6, 4)
    tube(m, beak, [0.022, 0.02, 0.008], 5, "black")
    return m


def gull_trunk(m, z):
    ball(m, (0.0, 0, z), (0.24, 0.075, 0.08), "gull_white", 9, 6)
    ball(m, (0.24, 0, z + 0.045), (0.07, 0.048, 0.05), "gull_white", 7, 5)
    tube(m, [(0.29, 0, z + 0.04), (0.37, 0, z + 0.025)], [0.018, 0.005], 5, "gull_leg")
    for s in (-1, 1):
        ball(m, (0.275, s * 0.04, z + 0.06), (0.009, 0.006, 0.009), "black", 5, 4)
    solid(m, [(-0.18, -0.04, z), (-0.18, 0.04, z), (-0.4, 0.085, z + 0.01), (-0.4, -0.085, z + 0.01),
              (-0.18, -0.04, z + 0.02), (-0.18, 0.04, z + 0.02), (-0.4, 0.085, z + 0.018), (-0.4, -0.085, z + 0.018)],
          [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], "gull_white")


def build_gull_body():
    m = Mesh()
    gull_trunk(m, 0.0)
    return m


def build_gull_wing():
    """The right wing (Unreal +Y), hinged at the origin: grey with a black tip."""
    m = Mesh()
    line = ((-0.04, 0.10, -0.11, 0.0), (-0.36, 0.14, -0.06, 0.05), (-0.66, 0.02, -0.10, 0.03), (-0.80, -0.10, -0.13, 0.015))
    for (y0, f0, b0, z0), (y1, f1, b1, z1), mat in zip(line, line[1:], ("gull_grey", "gull_grey", "black")):
        solid(m, [(f0, y0, z0), (b0, y0, z0), (b1, y1, z1), (f1, y1, z1), (f0, y0, z0 + 0.014), (b0, y0, z0 + 0.006), (b1, y1, z1 + 0.006), (f1, y1, z1 + 0.012)],
              [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], mat)
    return m


def build_gull_sitting():
    m = Mesh()
    gull_trunk(m, 0.21)
    for s in (-1, 1):
        ball(m, (-0.06, s * 0.05, 0.225), (0.24, 0.035, 0.06), "gull_grey", 7, 5)
        ball(m, (-0.32, s * 0.025, 0.23), (0.1, 0.014, 0.018), "black", 5, 4)
        tube(m, [(0.0, s * 0.03, 0.0), (0.0, s * 0.03, 0.15)], [0.007, 0.007], 4, "gull_leg")
    return m


def stones(m, x0, x1, z1, rng, thick=0.5):
    """Courses of rough stones from x0 to x1 up to z1, both ends flush, over a dark core that fills the joints."""
    add_box(m, ((x0 + x1) / 2, 0, z1 / 2 - 0.23), (x1 - x0, thick * 0.72, z1 + 0.34), "drystone_dark", "core")
    z, course = -0.4, 0
    while z < z1 - 0.02:
        h = min(rng.uniform(0.19, 0.27), z1 - z)
        h = z1 - z if z1 - z - h < 0.1 else h
        x = x0
        while x < x1 - 1e-6:
            w = rng.uniform(0.28, 0.62)
            w = x1 - x if x1 - x - w < 0.2 else w
            t = thick * rng.uniform(0.88, 1.06)
            tall = h * (rng.uniform(0.78, 1.12) if 0 < course and z + h < z1 - 0.02 else 1.0) - 0.02   # rough stones, not bricks
            add_box(m, (x + w / 2, rng.uniform(-0.02, 0.02), z + tall / 2), (w - 0.02 if x > x0 and x + w < x1 else w, t, tall), "drystone", "stone")
            x += w
        z += h
        course += 1
    return course


def build_wall(kind):
    """4 m of dry stone wall, 1.1 m high, 40 cm of it in the ground; the gate has two pillars and a wooden leaf between them."""
    m, half = Mesh(), ROW_M / 2
    rng = random.Random({"a": 1, "b": 2, "gate": 3}[kind])
    if kind in "ab":
        stones(m, -half, half, 1.1, rng)
    else:
        for s in (-1, 1):
            stones(m, s * half - (0.6 if s > 0 else 0), s * half + (0.6 if s < 0 else 0), 1.35, rng, 0.62)
        for z in (0.25, 0.6, 0.95):
            add_box(m, (0, 0, z), (2.7, 0.04, 0.12), "rack_wood", "gate")
        for x in (-1.3, 1.3):
            add_box(m, (x, 0.04, 0.6), (0.1, 0.05, 1.0), "rack_wood", "gate")
        strut(m, (-1.25, 0.04, 0.2), (1.25, 0.04, 1.0), 0.05, 0.1, "rack_wood")
    return m


def build_salt():
    m, sides = Mesh(), 14
    rng = random.Random(8)
    rings = [[(r * rng.uniform(0.93, 1.07) * math.cos(2 * math.pi * i / sides), r * rng.uniform(0.93, 1.07) * math.sin(2 * math.pi * i / sides), z)
              for i in range(sides)] for r, z in ((1.75, -0.2), (1.6, 0.05), (0.95, 0.75), (0.35, 1.3))]
    verts = [v for ring in rings for v in ring] + [(0, 0, 1.45)]
    faces = [(k * sides + i, k * sides + (i + 1) % sides, (k + 1) * sides + (i + 1) % sides, (k + 1) * sides + i) for k in range(3) for i in range(sides)]
    faces += [(3 * sides + i, 3 * sides + (i + 1) % sides, 4 * sides) for i in range(sides)] + [(0, i + 1, i) for i in range(1, sides - 1)]
    solid(m, verts, faces, "salt")
    return m


def build_sailboat():
    """Day sailer, 7 m, bow at +X, waterline at z 0, sails furled: it lies at the piers. sails_set goes on top under way."""
    m = Mesh()
    # x, half width at the deck, half width at the water, deck height, depth
    ribs = ((-3.4, 0.95, 0.75, 0.72, 0.10), (-1.8, 1.18, 1.0, 0.68, 0.32), (0.0, 1.2, 0.98, 0.72, 0.42), (1.8, 0.88, 0.58, 0.84, 0.32), (3.0, 0.35, 0.14, 0.98, 0.12), (3.6, 0.03, 0.02, 1.06, 0.0))
    verts, across = [], 7
    for x, deck, water, top, deep in ribs:
        verts += [(x, -deck, top), (x, -(0.7 * deck + 0.3 * water), 0.3 * top), (x, -water, 0.0), (x, 0.0, -deep), (x, water, 0.0), (x, 0.7 * deck + 0.3 * water, 0.3 * top), (x, deck, top)]
    faces, mats = [], []
    for i in range(len(ribs) - 1):
        for j in range(across):                       # the last strip is the deck
            faces.append((i * across + j, i * across + (j + 1) % across, (i + 1) * across + (j + 1) % across, (i + 1) * across + j))
            mats.append("teak" if j == across - 1 else "hull_blue" if j in (2, 3) else "hull")
    for i, turn in ((0, 1), (len(ribs) - 1, -1)):
        cap = [i * across + j for j in range(across)][::turn]
        faces += [(cap[0], cap[k + 1], cap[k]) for k in range(1, across - 1)]
        mats += ["hull"] * (across - 2)
    probe = Mesh()
    probe.add(verts, faces, "hull")
    m.add(verts, [f[::-1] for f in faces] if probe.volume(0, len(faces)) < 0 else faces, mats, "hull")
    # cabin with its windows, cockpit coaming, keel and rudder
    solid(m, [(-0.4, -0.72, 0.68), (-0.4, 0.72, 0.68), (1.7, 0.5, 0.8), (1.7, -0.5, 0.8), (-0.4, -0.62, 1.12), (-0.4, 0.62, 1.12), (1.35, 0.42, 1.12), (1.35, -0.42, 1.12)],
          [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], "hull")
    for s in (-1, 1):
        solid(m, [(-0.1, s * 0.715, 0.84), (1.0, s * 0.60, 0.88), (1.0, s * 0.545, 1.03), (-0.1, s * 0.665, 1.03), (-0.1, s * 0.6, 0.84), (1.0, s * 0.5, 0.88), (1.0, s * 0.45, 1.03), (-0.1, s * 0.55, 1.03)],
              [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], "cabin_glass")
        add_box(m, (-1.75, s * 0.86, 0.80), (2.6, 0.06, 0.24), "hull")
        strut(m, (0.3, s * 1.13, 0.72), (0.62, 0.0, 6.4), 0.02, 0.02, "mast")
        for x in (-3.2, -1.2, 2.0):
            y = s * (0.88 if x < -3 else 1.1 if x < 0 else 0.76)
            add_box(m, (x, y, 1.05), (0.03, 0.03, 0.7), "mast")
    add_box(m, (0.0, 0, -0.75), (1.1, 0.08, 0.8), "hull_blue")
    add_box(m, (-3.45, 0, -0.05), (0.3, 0.05, 1.1), "hull")
    add_cylinder(m, (0.62, 0, 0.7), 0.055, 7.6, 7, "mast", radius_top=0.035)
    strut(m, (0.62, 0, 1.75), (-2.2, 0, 1.75), 0.08, 0.1, "mast")
    tube(m, [(0.5, 0, 1.9), (-0.8, 0, 1.92), (-2.1, 0, 1.86)], [0.13, 0.11, 0.06], 7, "sail_cover")
    strut(m, (3.5, 0, 1.06), (0.66, 0, 7.6), 0.02, 0.02, "mast")
    strut(m, (-3.4, 0, 0.72), (0.6, 0, 8.25), 0.015, 0.015, "mast")
    return m


def build_sails():
    """Main sail and jib, eased to one side and full; same origin as the boat."""
    m = Mesh()

    def cloth(tack, clew, head, belly, rows=7, cols=5):
        verts = []
        for i in range(rows + 1):
            t = i / rows
            a = [tack[k] + (head[k] - tack[k]) * t for k in range(3)]
            b = [clew[k] + (head[k] - clew[k]) * t for k in range(3)]
            for j in range(cols + 1):
                s = j / cols
                fill = belly * math.sin(math.pi * s) * math.sin(math.pi * min(1.0, 0.15 + 0.85 * t)) * (1 - 0.5 * t)
                verts.append((a[0] + (b[0] - a[0]) * s, a[1] + (b[1] - a[1]) * s + fill, a[2] + (b[2] - a[2]) * s))
        w = cols + 1
        m.add(verts, [(i * w + j, i * w + j + 1, (i + 1) * w + j + 1, (i + 1) * w + j) for i in range(rows - 1) for j in range(cols)], "sail", "cloth")
    cloth((0.55, 0, 1.95), (-2.0, 0.75, 1.95), (0.58, 0, 8.3), 0.45)
    cloth((3.4, 0, 1.2), (0.7, 0.75, 1.35), (0.9, 0, 7.2), 0.5)
    return m


def build_slab(w, d, mat, top=0.08):
    """A paved ground: its top 8 cm over the origin, a skirt deep into the slope."""
    m = Mesh()
    add_box(m, (0, 0, (top - SKIRT_M) / 2), (w, d, top + SKIRT_M), mat, "slab")
    return m


# name: (builder, most triangles, size x y z in m, lowest point)
MODELS = {
    "umbrella_pine_a": (lambda: build_pine(1), 5000, (12, 12, 12.0), -0.4),
    "umbrella_pine_b": (lambda: build_pine(2), 5000, (12, 12, 12.0), -0.4),
    "cypress": (build_cypress, 2500, (2.2, 2.2, 10.0), -0.3),
    "vine_row": (build_vine, 1500, (4.0, 1.1, 2.4), -0.4),
    "agave": (build_agave, 500, (2.2, 2.2, 1.4), -0.2),
    "surfboard": (build_board, 200, (2.1, 0.6, 0.2), 0.0),
    "surf_rack": (build_rack, 150, (1.4, 4.2, 1.8), -0.25),
    "flamingo_stand": (lambda: build_flamingo(False), 600, (1.1, 0.35, 1.75), -0.12),
    "flamingo_feed": (lambda: build_flamingo(True), 600, (1.1, 0.35, 1.25), -0.12),
    "gull_body": (build_gull_body, 400, (0.8, 0.2, 0.25), -0.1),
    "gull_wing": (build_gull_wing, 60, (0.35, 0.8, 0.1), 0.0),
    "gull_sitting": (build_gull_sitting, 700, (0.85, 0.25, 0.4), 0.0),
    "drystone_wall_a": (lambda: build_wall("a"), 1000, (4.0, 0.6, 1.6), -0.42),
    "drystone_wall_b": (lambda: build_wall("b"), 1000, (4.0, 0.6, 1.6), -0.42),
    "drystone_gate": (lambda: build_wall("gate"), 700, (4.0, 0.7, 1.9), -0.42),
    "salt_heap": (build_salt, 150, (3.8, 3.8, 1.7), -0.2),
    "sailboat": (build_sailboat, 3000, (7.4, 2.5, 9.5), -1.2),
    "sails_set": (build_sails, 200, (5.5, 1.4, 7.5), 1.2),
    "village_square_coast": (lambda: build_slab(SQUARE_M, SQUARE_M, "square_coast"), 12, (24.0, 24.0, 1.7), -SKIRT_M),
    "parking_layby": (lambda: build_slab(*LAYBY_M, "square_coast", 0.05), 12, (18.0, 5.0, 1.7), -SKIRT_M),
}


def selftest():
    total = 0
    for name, (builder, most, size, low) in MODELS.items():
        m = builder()
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert m.tris() <= most, "%s: %d triangles" % (name, m.tris())
        for got, limit in zip((x1 - x0, y1 - y0, z1 - z0), size):
            assert got <= limit + 0.02, "%s is %.2f m, not %.2f" % (name, got, limit)
        assert low - 0.02 <= z0 <= max(low + 0.35, 0.02), "%s begins at %.2f m" % (name, z0)
        assert set(m.mats) <= set(MATERIALS), "%s: unknown material" % name
        # No yellow: red and green both well over blue
        for r, g, b in (MATERIALS[mat][0] for mat in set(m.mats)):
            assert not (min(r, g) > 1.6 * b and 0.7 < g / r < 1.35), "%s: a yellow slot (%.2f %.2f %.2f)" % (name, r, g, b)
        for part, first, last in m.spans:
            assert part in ("leaves", "cloth") or m.volume(first, last) > 0, "%s: %s winds inward" % (name, part)
        if name in ("vine_row", "drystone_wall_a", "drystone_wall_b", "drystone_gate"):
            assert abs(x0 + ROW_M / 2) < 1e-6 and abs(x1 - ROW_M / 2) < 1e-6, "%s: %.3f to %.3f m, the row would gape" % (name, x0, x1)
        total += m.tris()
    # A board in its place in the rack touches the upper rail and no post (AddNetworkBeachLife: tilted 76 degrees, middle at 1.06 m)
    under = (1.32 - 1.06) / math.tan(math.radians(76))
    assert abs(under - (0.12 - 0.035)) < 0.04, "the boards float %.2f m before the rail" % (under - 0.085)
    assert 3 * 0.55 + 0.3 < 1.98, "a board stands in the post"
    print("WL coast props selftest: %d models, %d triangles together" % (len(MODELS), total))


def dressed(name, mesh):
    obj = to_blender(mesh, name)
    layer = obj.data.uv_layers.new(name="UVMap")
    for poly, face, mat in zip(obj.data.polygons, mesh.faces, mesh.mats):
        for li, uv in zip(poly.loop_indices, face_uv(mesh, face, mat)):
            layer.data[li].uv = uv
    if name.startswith(("flamingo", "gull", "sail", "salt", "surfboard", "agave")):
        bpy.context.view_layer.objects.active = obj
        obj.select_set(True)
        bpy.ops.object.shade_smooth_by_angle(angle=math.radians(50))
    return obj


def export(name, out):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj = dressed(name, MODELS[name][0]())
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True, export_cameras=False, export_lights=False)
    print("WL coast prop: %s, %d kB" % (path, os.path.getsize(path) // 1024))


def pictures(out):
    from make_sella_models import aim
    sheets = {"trees": ("umbrella_pine_a", "umbrella_pine_b", "cypress"), "rows": ("vine_row", "drystone_wall_a", "drystone_gate", "agave"),
              "beach": ("surf_rack", "surfboard", "salt_heap"), "birds": ("flamingo_stand", "flamingo_feed", "gull_body", "gull_wing", "gull_sitting"),
              "boat": ("sailboat", "sails_set")}
    for sheet, names in sheets.items():
        _, cam = setup_render_scene(1500, 800)
        x, high = 0.0, 0.0
        for name in names:
            mesh = MODELS[name][0]()
            (x0, x1), _, (_, z1) = mesh.bounds()
            obj = dressed(name, mesh)
            for slot in obj.material_slots:
                slot.material.use_backface_culling = False
            if name != "sails_set":
                obj.location.x = x - x0
                x += x1 - x0 + 0.6
            else:
                obj.location.x = -MODELS["sailboat"][0]().bounds()[0][0]
            obj.location.z = 1.2 if sheet == "boat" else 0.0
            high = max(high, z1)
        span = max(x, high * 1.9)
        cam.location = (x / 2 + span * 0.25, span * 1.05, high * 0.6 + span * 0.15)
        aim(cam, (x / 2, 0, high * 0.45))
        render(out, "coast_props_%s.png" % sheet, "WL coast props render:")


def main():
    argv = sys.argv[1:]
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/CoastProps")
    parser.add_argument("--render", default=None)
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    selftest()
    if args.selftest:
        return
    if bpy is None:
        raise SystemExit("Blender module bpy missing: run this script with blender -b --python")
    if args.render:
        pictures(args.render)
        return
    for name in MODELS:
        export(name, args.out)


if __name__ == "__main__":
    main()
