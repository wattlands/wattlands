"""Builds the own models of the Jungle in Blender and exports them as glTF/GLB, one file each: lianas, a leaf, and since 119
the pyramid, stone bridge, waterfall, cave, giant tree, two plants, boat and jetty, fire bowl and the animals (models()).

Plain colours per material slot; stone, rock, bark and wood get textures that are in the package already
(setup_materials.py, jungle_materials). Coordinates in Blender: metres, Z up, X stays X in Unreal, Blender's -Y is Unreal's +Y.

Usage (headless):
  blender -b --python Scripts/make_jungle_models.py -- --out RawAssets/Models/Jungle [--selftest]
"""
import argparse
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import jungle_giant  # noqa: E402

STRANDS = 4
SEGMENTS = 6  # around one vine: a hexagon is enough at a 3 cm radius
STEPS = 14  # along one vine


def material(name, color, roughness=0.65):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def new_object(name, verts, faces, mat, smooth=True):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.validate()
    mesh.update()
    if smooth:
        for poly in mesh.polygons:
            poly.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return obj


def add_tube(verts, faces, path, radii, segments=SEGMENTS):
    """Closed ring per path point, joined into a tube without caps: the root end sits in the ground,
    the tip is a 7 mm opening in the canopy that no one ever sees."""
    base = len(verts)
    for i, point in enumerate(path):
        a = Vector(path[max(i - 1, 0)])
        b = Vector(path[min(i + 1, len(path) - 1)])
        tangent = (b - a).normalized()
        ref = Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.9 else Vector((0.0, 1.0, 0.0))
        u = tangent.cross(ref).normalized()
        v = tangent.cross(u).normalized()
        for k in range(segments):
            angle = 2.0 * math.pi * k / segments
            verts.append(tuple(Vector(point) + u * (math.cos(angle) * radii[i]) + v * (math.sin(angle) * radii[i])))
    for i in range(len(path) - 1):
        for k in range(segments):
            a0 = base + i * segments + k
            a1 = base + i * segments + (k + 1) % segments
            faces.append((a0, a1, a1 + segments, a0 + segments))


def add_leaf(verts, faces, root, angle, length, width, droop=0.55):
    """One tapered blade hanging away from the vine: a quad, so two triangles."""
    direction = Vector((math.cos(angle), math.sin(angle), -droop)).normalized()
    side = direction.cross(Vector((0.0, 0.0, 1.0))).normalized() * (0.5 * width)
    base = Vector(root)
    tip = base + direction * length
    i = len(verts)
    verts += [tuple(base + side), tuple(base - side), tuple(tip - side * 0.35), tuple(tip + side * 0.35)]
    faces.append((i, i + 1, i + 2, i + 3))


def build_geometry(seed=7):
    """Verts and faces of all strands; deterministic per seed so the map build repeats. 119.2: they hang from z = 0 (the
    crown of a tree, AWLRoad::HangLianas) down to -5 .. -7 m, thick end on top, leaves on the lower two thirds."""
    rng = random.Random(seed)
    verts, faces = [], []
    for _ in range(STRANDS):
        turn = rng.uniform(0.0, 2.0 * math.pi)
        radius = rng.uniform(0.0, 0.45)
        x0, y0 = math.cos(turn) * radius, math.sin(turn) * radius
        length = rng.uniform(5.0, 7.0)
        sway = rng.uniform(0.1, 0.3)
        path, radii = [], []
        for i in range(STEPS + 1):
            f = i / STEPS
            # One slight bow, no zigzag
            bow = sway * math.sin(math.pi * 0.8 * f)
            path.append((x0 + bow * math.cos(turn + 1.0), y0 + bow * math.sin(turn + 1.0), -length * f))
            radii.append(0.030 * (1.0 - f) + 0.006)
        add_tube(verts, faces, path, radii)
        for _ in range(rng.randint(14, 18)):
            f = rng.uniform(0.33, 1.0)
            add_leaf(verts, faces, path[min(int(f * STEPS), STEPS)], rng.uniform(0.0, 2.0 * math.pi),
                     rng.uniform(0.18, 0.30), rng.uniform(0.07, 0.11))
    return verts, faces


def build_leaf_geometry(length=0.12, width=0.06):
    """One leaf blade, 12 cm long and 6 cm wide, lying in the XY plane with a slight cup. 43.6 built it as
    the falling set of the jungle; since 119.1 it lies in drifts on the road instead (AddLeafLitter). The
    silhouette is what makes it read as a leaf instead of the square plate it was before. Two rows of quads
    along the midrib plus a stem."""
    verts, faces = [], []
    stations = (0.04, 0.22, 0.45, 0.68, 0.9, 1.0)
    for t in stations:
        w = width * math.sin(math.pi * t) ** 0.6 if t < 1.0 else 0.0
        cup = 0.18 * w
        y = length * t
        i = len(verts)
        verts += [(-0.5 * w, y, cup), (0.5 * w, y, cup)]
        if i:
            faces.append((i - 2, i - 1, i + 1, i))
    # stem: a thin quad from the base backwards
    i = len(verts)
    s = 0.012
    verts += [(-0.003, 0.0, 0.0), (0.003, 0.0, 0.0), (-0.003, -s, 0.0), (0.003, -s, 0.0)]
    faces.append((i, i + 1, i + 3, i + 2))
    return verts, faces


class Builder:
    """Collects quads and triangles with a material slot, optional UVs (metres or 0..1) and vertex colour."""

    def __init__(self, name):
        self.name, self.verts, self.faces, self.slots, self.uvs, self.colors = name, [], [], [], {}, {}

    def add(self, verts, faces, slot, uvs=None):
        base = len(self.verts)
        self.verts += [tuple(v) for v in verts]
        for face in faces:
            if uvs is not None:
                self.uvs[len(self.faces)] = [uvs[i] for i in face]
            self.faces.append(tuple(base + i for i in face))
            self.slots.append(slot)
        return base

    def box(self, center, size, slot, turn=0.0, jitter=0.0, rng=None, top=None):
        """Cuboid turned about Z; `top` is the slot of its upper face."""
        c, s = math.cos(turn), math.sin(turn)
        verts = []
        for z in (-0.5, 0.5):
            for x, y in ((-0.5, -0.5), (0.5, -0.5), (0.5, 0.5), (-0.5, 0.5)):
                px, py, pz = x * size[0], y * size[1], z * size[2]
                if jitter:
                    px, py, pz = (v + rng.uniform(-jitter, jitter) for v in (px, py, pz))
                verts.append((center[0] + px * c - py * s, center[1] + px * s + py * c, center[2] + pz))
        self.add(verts, [(0, 3, 2, 1), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], slot)
        self.add(verts[4:], [(0, 1, 2, 3)], top or slot)

    def tube(self, path, radii, slot, segments=6, cap=True, squash=1.0):
        """Round tube along the path; UV in metres. squash < 1 flattens it."""
        verts, uvs = [], []
        way = 0.0
        for i, point in enumerate(path):
            a, b = Vector(path[max(i - 1, 0)]), Vector(path[min(i + 1, len(path) - 1)])
            tangent = (b - a).normalized()
            ref = Vector((0.0, 0.0, 1.0)) if abs(tangent.z) < 0.9 else Vector((1.0, 0.0, 0.0))
            u = tangent.cross(ref).normalized()
            v = u.cross(tangent).normalized()
            way += (Vector(point) - Vector(path[max(i - 1, 0)])).length
            for k in range(segments):
                angle = 2.0 * math.pi * k / segments
                verts.append(Vector(point) + u * (math.cos(angle) * radii[i]) + v * (math.sin(angle) * radii[i] * squash))
                uvs.append((k / segments * 2.0 * math.pi * radii[0], way))
        faces = []
        for i in range(len(path) - 1):
            for k in range(segments):
                a, b = i * segments + k, i * segments + (k + 1) % segments
                faces.append((a, a + segments, b + segments, b))
        if cap:
            faces.append(tuple(range(segments)))
            faces.append(tuple(range(len(path) * segments - 1, (len(path) - 1) * segments - 1, -1)))
        self.add(verts, faces, slot, uvs)

    def triangles(self):
        return sum(len(face) - 2 for face in self.faces)

    def low(self, axis):
        return min(v[axis] for v in self.verts)

    def high(self, axis):
        return max(v[axis] for v in self.verts)

    def object(self, materials, smooth=False):
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata(self.verts, [], self.faces)
        names = sorted(set(self.slots))
        for name in names:
            mesh.materials.append(material(name, *materials[name]))
        for poly, slot in zip(mesh.polygons, self.slots):
            poly.material_index = names.index(slot)
            poly.use_smooth = smooth
        if self.uvs:
            layer = mesh.uv_layers.new(name="UVMap")
            for poly in mesh.polygons:
                # a box brings none: flat from the side it faces, in metres
                along = sorted(range(3), key=lambda axis: abs(poly.normal[axis]))[:2]
                flat = [tuple(self.verts[v][axis] for axis in sorted(along)) for v in poly.vertices]
                for loop, uv in zip(poly.loop_indices, self.uvs.get(poly.index, flat)):
                    layer.data[loop].uv = uv
        if self.colors:
            colors = mesh.color_attributes.new(name="Color", type="FLOAT_COLOR", domain="POINT")
            for i in range(len(mesh.vertices)):
                c = self.colors.get(i, 1.0)
                colors.data[i].color = (c, c, c, 1.0)
        mesh.update()
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.collection.objects.link(obj)
        return obj


# Plain colours (linear) and roughness by slot. Stone, Moss, Rock, Bark, WoodDark, WoodGrey and Fire get their textures or
# their glow in setup_materials.py (jungle_materials); nothing in here is yellow
COLORS = {
    "Stone": ((0.10, 0.10, 0.08), 0.9), "Moss": ((0.035, 0.055, 0.02), 0.95), "Rock": ((0.55, 0.55, 0.55), 0.5),
    "Bark": ((0.8, 0.8, 0.8), 0.9), "WoodDark": ((0.30, 0.24, 0.20), 0.75), "WoodGrey": ((0.6, 0.62, 0.62), 0.85),
    "Fire": ((1.0, 0.32, 0.08), 0.8), "Iron": ((0.03, 0.03, 0.03), 0.6), "Water": ((0.8, 0.85, 0.88), 0.2),
    "Leaf": ((0.035, 0.09, 0.02), 0.45), "Stem": ((0.06, 0.10, 0.03), 0.6),
    "Fur": ((0.13, 0.075, 0.04), 0.9), "Skin": ((0.36, 0.23, 0.16), 0.7), "Capybara": ((0.20, 0.115, 0.06), 0.95),
    "Red": ((0.50, 0.025, 0.015), 0.7), "Blue": ((0.025, 0.11, 0.45), 0.7), "Teal": ((0.02, 0.17, 0.13), 0.7),
    "White": ((0.75, 0.74, 0.72), 0.8), "Beak": ((0.03, 0.03, 0.03), 0.35), "Black": ((0.02, 0.02, 0.022), 0.75),
    "BeakRed": ((0.75, 0.11, 0.02), 0.4), "Snake": ((0.03, 0.09, 0.02), 0.4), "Pattern": ((0.10, 0.055, 0.03), 0.4),
    "Wing": ((0.03, 0.16, 0.55), 0.6)}

# Undistorted part of the scans' texture atlases that Bark and Rock use (u0, u1, v0, v1, v from the top): mirrored back and
# forth over the surface, so no seam shows
BARK_CHART = (0.23, 0.37, 0.57, 0.90)
ROCK_CHART = (0.30, 0.47, 0.56, 0.92)


def chart_uv(chart, across, along):
    """across, along in chart widths; mirrored at every border."""
    def fold(t):
        t = t % 2.0
        return t if t <= 1.0 else 2.0 - t
    return (chart[0] + (chart[1] - chart[0]) * fold(across), 1.0 - (chart[2] + (chart[3] - chart[2]) * fold(along)))


def build_waterfall():
    """Three ribbons of water, 8.5 m high at most, with a lip and a step; face to -Y (Unreal +Y), UV in metres, vertex colour
    0 at the side edges."""
    b = Builder("waterfall_sheet")
    # behind the front (m), share of the height; the lip is curved over 0.6 m, at 45 % the water jumps 0.5 m forward
    profile = ((1.8, 1.0), (0.9, 1.0), (0.42, 0.985), (0.14, 0.95), (0.0, 0.89), (0.0, 0.7), (0.0, 0.52), (-0.12, 0.475),
               (-0.42, 0.45), (-0.5, 0.40), (-0.52, 0.27), (-0.54, 0.13), (-0.56, 0.0))
    # the last number: how far the lip runs back into the rock, whose wall leans away from the front (measured on mountainside)
    for index, (x, width, height, back) in enumerate(((0.0, 3.2, 8.5, 5.0), (3.5, 1.6, 7.6, 6.2), (-3.2, 1.0, 6.9, 2.2))):
        columns = 7 if index == 0 else 5
        verts, uvs, edge = [], [], []
        for depth, share in ((back, 1.0),) + profile[1:]:
            for k in range(columns):
                f = k / (columns - 1)
                spread = 1.0 + 0.12 * (1.0 - share)
                bulge = 0.12 * math.sin(f * 7.0 + index)
                verts.append((x + (f - 0.5) * width * spread, depth + bulge * (depth < 0.9), share * height))
                uvs.append((f * width + 5.0 * index, share * height + 0.5 * max(depth, 0.0)))
                edge.append(0.0 if k in (0, columns - 1) else 1.0)
        faces = [(i * columns + k, (i + 1) * columns + k, (i + 1) * columns + k + 1, i * columns + k + 1)
                 for i in range(len(profile) - 1) for k in range(columns - 1)]
        base = b.add(verts, faces, "Water", uvs)
        for i, value in enumerate(edge):
            b.colors[base + i] = value
    return b


# Stepped pyramid: half width of the lowest tier, tiers, height and tread of one, half width of the stairs
PYRAMID_HALF, TIERS, TIER_H, TREAD, STAIR_HALF = 17.0, 9, 1.72, 1.4, 2.5


def build_pyramid(seed=11):
    """34 m wide, 15.5 m to the platform, shrine with roof comb; symmetric, the shrine's doors look to +X. Fronts and steps
    are Stone, everything that lies flat is Moss."""
    b = Builder("pyramid")
    rng = random.Random(seed)
    segments = 12
    broken = {(rng.randrange(TIERS), rng.randrange(4)) for _ in range(14)}
    # height share of the tier, inset (m): plinth, recessed band with panels, cornice; the front leans back a little
    bands = ((0.0, 0.0), (0.20, 0.03), (0.21, 0.16), (0.74, 0.2), (0.75, 0.06), (1.0, 0.1))
    for tier in range(TIERS):
        half, z0 = PYRAMID_HALF - TREAD * tier, TIER_H * tier
        for side in range(4):
            c, s = [(1, 0), (0, 1), (-1, 0), (0, -1)][side]

            def corner_drop(t):
                """How far a broken corner is worn away at place t (-1 .. 1) along the side."""
                drop = 0.0
                for end in (-1, 1):
                    corner = (side + (0 if end < 0 else 1)) % 4
                    if (tier, corner) in broken:
                        drop = max(drop, 1.0 - (1.0 - end * t) * half / 1.6)
                return max(drop, 0.0)

            verts = []
            for share, inset in bands:
                z = z0 + share * TIER_H if (tier or share) else -3.0
                for k in range(segments + 1):
                    t = 2.0 * k / segments - 1.0
                    drop = corner_drop(t) * share
                    panel = 0.0 if share in (0.0, 1.0) or k % 2 else 0.05
                    out = half - inset - panel - 0.7 * drop - (rng.uniform(0.0, 0.05) if 0 < k < segments else 0.0)
                    along = t * (half - inset - 0.7 * drop)
                    verts.append((out * c - along * s, out * s + along * c, z - 0.55 * drop))
            w = segments + 1
            b.add(verts, [(r * w + k, r * w + k + 1, (r + 1) * w + k + 1, (r + 1) * w + k)
                          for r in range(len(bands) - 1) for k in range(segments)], "Stone")
            # The tread from the cornice to 40 cm inside the next tier
            rim = verts[-w:]
            inner = half - TREAD - 0.4 if tier < TIERS - 1 else 0.0
            inner_row = [(inner * c - (2.0 * k / segments - 1.0) * inner * s, inner * s + (2.0 * k / segments - 1.0) * inner * c,
                          z0 + TIER_H) for k in range(w)]
            b.add(rim + inner_row, [(k, k + 1, w + k + 1, w + k) for k in range(segments)], "Moss")
    # Stairs on all sides just in front of the tiers' edges, with a ramp on both sides
    steps = 40
    top = TIERS * TIER_H
    foot = PYRAMID_HALF + TREAD
    run = TREAD * TIERS / steps
    rise = top / steps
    for side in range(4):
        c, s = [(1, 0), (0, 1), (-1, 0), (0, -1)][side]

        def at(out, along, z):
            return (out * c - along * s, out * s + along * c, z)

        for i in range(steps):
            worn = rng.uniform(-0.03, 0.03)
            r0, r1, z0, z1 = foot - i * run, foot - (i + 1) * run, i * rise if i else -3.0, (i + 1) * rise + worn
            verts = [at(r0 + worn, -STAIR_HALF, z0 - 0.05), at(r0 + worn, STAIR_HALF, z0 - 0.05), at(r0 + worn, STAIR_HALF, z1),
                     at(r0 + worn, -STAIR_HALF, z1), at(r1 - 0.05, STAIR_HALF, z1), at(r1 - 0.05, -STAIR_HALF, z1)]
            b.add(verts, [(0, 1, 2, 3)], "Stone")
            b.add(verts, [(3, 2, 4, 5)], "Moss" if i % 7 == 3 else "Stone")
        for way in (-1.0, 1.0):
            near, far = way * STAIR_HALF, way * (STAIR_HALF + 0.7)
            pieces = 8
            for i in range(pieces):
                f0, f1 = i / pieces, (i + 1) / pieces
                r0, r1 = foot + 0.35 - f0 * TREAD * TIERS, foot + 0.35 - f1 * TREAD * TIERS
                h0, h1 = f0 * top + 0.45, f1 * top + 0.45
                low = -3.0 if i == 0 else h0 - 2.6
                verts = [at(r0, near, low), at(r0, far, low), at(r0, far, h0), at(r0, near, h0),
                         at(r1, near, low), at(r1, far, low), at(r1, far, h1), at(r1, near, h1)]
                faces = [(0, 1, 2, 3), (3, 2, 6, 7), (1, 5, 6, 2), (4, 0, 3, 7), (5, 4, 7, 6)]
                if way < 0:
                    faces = [tuple(reversed(f)) for f in faces]
                b.add(verts, faces, "Stone")
    # Shrine 6 x 8 m: walls, four piers with three doors between them, roof and comb
    b.box((-2.6, 0, top + 1.8), (0.8, 8, 3.6), "Stone", 0.0, 0.03, rng)
    for y in (-3.6, 3.6):
        b.box((0, y, top + 1.8), (6, 0.8, 3.6), "Stone", 0.0, 0.03, rng)
    for y in (-3.4, -1.25, 1.25, 3.4):
        b.box((2.6, y, top + 1.35), (0.8, 1.0, 2.7), "Stone", 0.0, 0.03, rng)
    b.box((2.6, 0, top + 3.15), (0.9, 8, 0.9), "Stone", 0.0, 0.03, rng)
    b.box((0, 0, top + 3.8), (6.6, 8.6, 0.45), "Stone", 0.0, 0.03, rng, "Moss")
    b.box((0, 0, top + 4.2), (5.4, 7.4, 0.4), "Stone", 0.0, 0.03, rng, "Moss")
    for k in range(5):
        b.box((-0.4, -2.8 + 1.4 * k, top + 5.1 - 0.12 * abs(k - 2)), (0.8, 1.05, 1.5 - 0.24 * abs(k - 2)), "Stone", 0.0, 0.05, rng, "Moss")
    # Blocks that broke off, at the foot and on the lower treads
    for _ in range(20):
        side, size = rng.randrange(4), rng.uniform(0.5, 1.1)
        c, s = [(1, 0), (0, 1), (-1, 0), (0, -1)][side]
        out, along = PYRAMID_HALF + rng.uniform(0.9, 3.6), rng.choice((-1, 1)) * rng.uniform(4.5, 15.5)
        b.box((out * c - along * s, out * s + along * c, size * 0.28), (size, size * rng.uniform(1.0, 1.6), size * 0.8), "Stone",
              rng.uniform(0, 3.1), 0.06, rng, "Moss")
    return b


BRIDGE_LEN = 29.5


def build_bridge(seed=5):
    """Old stone bridge along +X from the road side end; z = 0 is the road, the water lies at -0.4, the deck at 1.3."""
    b = Builder("stone_bridge")
    rng = random.Random(seed)
    half, deck, foot, span, pier = 1.4, 1.3, -4.5, 7.5, 1.5
    end = (BRIDGE_LEN - 3 * span - 2 * pier) / 2
    # Lower edge of the wall over x: down to the foot at ends and piers, a segment of a circle in the arches
    outline = [(0.0, foot), (end, foot)]
    spring, crown = -1.3, -0.05
    for arch in range(3):
        x0 = end + arch * (span + pier)
        sag = crown - spring
        radius = (span * span / 4 + sag * sag) / (2 * sag)
        for k in range(13):
            x = span * k / 12
            outline.append((x0 + x, crown - radius + math.sqrt(radius * radius - (x - span / 2) ** 2)))
        outline += [(x0 + span, foot), (x0 + span + (pier if arch < 2 else end), foot)]
    for (x0, z0), (x1, z1) in zip(outline, outline[1:]):
        if x1 - x0 < 1e-6:  # the upright side of a pier
            low, high = sorted((z0, z1))
            face = [(x0, -half, low), (x0, half, low), (x0, half, high), (x0, -half, high)]
            b.add(face, [(0, 1, 2, 3) if z1 < z0 else (3, 2, 1, 0)], "Stone")
            continue
        pieces = max(1, round((x1 - x0) / 1.5))
        for i in range(pieces):
            a0, a1 = x0 + (x1 - x0) * i / pieces, x0 + (x1 - x0) * (i + 1) / pieces
            b0, b1 = z0 + (z1 - z0) * i / pieces, z0 + (z1 - z0) * (i + 1) / pieces
            b.add([(a0, -half, b0), (a1, -half, b1), (a1, -half, deck), (a0, -half, deck)], [(0, 1, 2, 3)], "Stone")
            b.add([(a0, half, b0), (a1, half, b1), (a1, half, deck), (a0, half, deck)], [(3, 2, 1, 0)], "Stone")
            b.add([(a0, -half, deck), (a1, -half, deck), (a1, half, deck), (a0, half, deck)], [(0, 1, 2, 3)], "Moss")
            if b0 > foot + 0.01 or b1 > foot + 0.01:
                b.add([(a0, -half, b0), (a1, -half, b1), (a1, half, b1), (a0, half, b0)], [(3, 2, 1, 0)], "Stone")
    for x in (0.0, BRIDGE_LEN):
        face = [(x, -half, foot), (x, half, foot), (x, half, deck), (x, -half, deck)]
        b.add(face, [(3, 2, 1, 0) if x == 0.0 else (0, 1, 2, 3)], "Stone")
    # Voussoirs: a ring of single stones round every arch, 6 cm proud of the wall
    for arch in range(3):
        x0 = end + arch * (span + pier)
        sag = crown - spring
        radius = (span * span / 4 + sag * sag) / (2 * sag)
        reach = math.asin(span / 2 / radius)
        for way in (-1, 1):
            for k in range(11):
                a0, a1 = (-reach + 2 * reach * (k + g) / 11 for g in (0.04, 0.96))
                verts = []
                for y in (way * half, way * (half + 0.06)):
                    for a, r in ((a0, radius), (a1, radius), (a1, radius + 0.42), (a0, radius + 0.42)):
                        verts.append((x0 + span / 2 + r * math.sin(a), y, crown - radius + r * math.cos(a)))
                faces = [(4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
                b.add(verts, faces if way < 0 else [tuple(reversed(f)) for f in faces], "Stone")
    # Pointed cutwaters at both piers
    for i in range(2):
        x0 = end + span + i * (span + pier)
        for way in (-1, 1):
            low = [(x0, way * half, foot), (x0 + pier, way * half, foot), (x0 + pier / 2, way * (half + 0.95), foot)]
            high = [(v[0], v[1], 0.35) for v in low]
            tip = (x0 + pier / 2, way * half, 0.95)
            faces = [(0, 2, 5, 3), (2, 1, 4, 5), (3, 5, 6), (5, 4, 6)]
            b.add(low + high + [tip], [tuple(reversed(f)) for f in faces] if way > 0 else faces, "Stone")
    # Parapet of single blocks, three of them gone, a few turned
    for way in (-1, 1):
        x, index = 0.05, 0
        while x < BRIDGE_LEN - 0.4:
            length = min(rng.uniform(0.8, 1.15), BRIDGE_LEN - 0.05 - x)
            if (way, index) not in ((-1, 9), (1, 5), (1, 19)):
                height = 0.6 + rng.uniform(-0.05, 0.05)
                b.box((x + length / 2, way * (half - 0.17), deck + height / 2 - 0.03), (length - 0.03, 0.32, height), "Stone",
                      rng.uniform(-0.12, 0.12) if rng.random() < 0.2 else 0.0, 0.015, rng, "Moss" if rng.random() < 0.6 else "Stone")
            x += length
            index += 1
    return b


def build_cave_ring(seed=3):
    """Piece of cave 4.2 m long along X, road surface at z = 0, open below. Inside free for 4.1 m to each side and 4.8 m
    high; the plain walls of the tunnel (from 4.4 m, ceiling 5.1 m) disappear between its inner and outer face."""
    b = Builder("cave_ring")
    rng = random.Random(seed)
    around, along = 24, 7

    def profile(f, width, height, corner):
        """Point of the horseshoe at share f of its way, up one side, over and down the other."""
        up = height - corner + 0.5  # from 0.5 m below the road
        arc = 0.5 * math.pi * corner
        flat = 2.0 * (width - corner)
        way = f * (2 * up + 2 * arc + flat)
        if way < up:
            return -width, way - 0.5, -1.0, 0.0
        way -= up
        if way < arc:
            a = way / corner
            return -(width - corner) - corner * math.cos(a), height - corner + corner * math.sin(a), -math.cos(a), math.sin(a)
        way -= arc
        if way < flat:
            return -(width - corner) + way, height, 0.0, 1.0
        way -= flat
        if way < arc:
            a = way / corner
            return (width - corner) + corner * math.sin(a), height - corner + corner * math.cos(a), math.sin(a), math.cos(a)
        return width, height - corner - (way - arc), 1.0, 0.0

    inner, uvs = [], []
    for i in range(along):
        x = -2.1 + 4.2 * i / (along - 1)
        for k in range(around + 1):
            y, z, ny, nz = profile(k / around, 4.1, 4.8, 1.0)
            out = rng.uniform(0.0, 0.26)
            inner.append((x + (rng.uniform(-0.2, 0.2) if 0 < i < along - 1 else 0.0), y + ny * out, z + nz * out))
            uvs.append(chart_uv(ROCK_CHART, x / 2.6 + 1.0, 14.0 * k / around / 4.0))
    w = around + 1
    b.add(inner, [(i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k) for i in range(along - 1) for k in range(around)],
          "Rock", uvs)
    outer, uvs = [], []
    for i in range(3):
        x = -2.1 + 2.1 * i
        for k in range(around // 2 + 1):
            y, z, ny, nz = profile(2.0 * k / around, 5.3, 6.1, 1.6)
            out = rng.uniform(0.0, 0.28)
            outer.append((x, y + ny * out, z + nz * out))
            uvs.append(chart_uv(ROCK_CHART, x / 2.6 + 1.0, 16.0 * k / around * 2 / 4.0))
    v = around // 2 + 1
    b.add(outer, [(i * v + k, (i + 1) * v + k, (i + 1) * v + k + 1, i * v + k + 1) for i in range(2) for k in range(v - 1)], "Rock", uvs)
    # Both ends closed between inside and outside, so no light and no wall shows at the portals
    for ring, first in ((inner[:w], outer[:v]), (inner[-w:], outer[-v:])):
        verts = list(ring) + list(first)
        faces = []
        for k in range(v - 1):
            faces += [(2 * k, 2 * k + 1, w + k), (2 * k + 1, w + k + 1, w + k), (2 * k + 1, 2 * k + 2, w + k + 1)]
        if ring[0][0] > 0:
            faces = [tuple(reversed(f)) for f in faces]
        b.add(verts, faces, "Rock", [chart_uv(ROCK_CHART, p[1] / 3.0, p[2] / 3.0) for p in verts])
    return b


def build_giant_trunk(seed=17):
    """Trunk of the giant tree with seven buttress roots, limbs that carry the crowns (jungle_giant.py) and hanging roots."""
    b = Builder("giant_trunk")
    rng = random.Random(seed)
    segments = 56
    heights = (-1.2, 0.0, 0.35, 0.8, 1.3, 1.9, 2.6, 3.5, 5.0, 7.0, 9.0, 11.0, 13.0, 15.0, jungle_giant.TRUNK_TOP)
    roots = [(2.0 * math.pi * (k + rng.uniform(-0.25, 0.25)) / 7, rng.uniform(1.9, 2.7)) for k in range(7)]
    verts, uvs = [], []
    for z in heights:
        base = 1.45 - 0.15 * min(max(z, 0.0), 2.0) / 2.0 - 0.55 * max(z - 2.0, 0.0) / 13.0
        spread = max(0.0, 1.0 - max(z, 0.0) / 3.5) ** 1.7
        for k in range(segments + 1):
            angle = 2.0 * math.pi * (k % segments) / segments
            fin = max(length * max(0.0, math.cos(angle - at)) ** 26 for at, length in roots)
            groove = 0.07 * math.sin(5 * angle + 0.35 * z) + 0.05 * math.sin(11 * angle - 0.2 * z)
            r = base + fin * spread + groove * min(1.0, 0.4 + z / 4.0 if z > 0 else 0.4)
            bend = 0.35 * math.sin(max(z, 0.0) / 9.0)
            verts.append((r * math.cos(angle) + bend, r * math.sin(angle), z))
            uvs.append(chart_uv(BARK_CHART, 6.0 * k / segments, z / 3.4 + 1.0))
    w = segments + 1
    b.add(verts, [(i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k) for i in range(len(heights) - 1) for k in range(segments)],
          "Bark", uvs)

    def limb(path, radii, sides):
        """Tube with the bark's chart folded round it."""
        part = Builder("limb")
        part.tube(path, radii, "Bark", sides, False)
        folded = [None] * len(part.verts)
        for index in range(len(part.verts)):
            ring, k = divmod(index, sides)
            folded[index] = chart_uv(BARK_CHART, 2.0 * k / sides, ring * 0.4)
        b.add(part.verts, part.faces, "Bark", folded)

    ends = []
    for number in range(len(jungle_giant.LIMBS)):
        # Unreal's +Y is Blender's -Y
        path = [Vector((x, -y, z)) for x, y, z in (jungle_giant.limb_point(number, f) for f in (0, 0.18, 0.36, 0.54, 0.72, 0.88, 1.0))]
        limb(path, [0.62, 0.52, 0.46, 0.42, 0.40, 0.38, 0.36], 10)
        ends.append(path)
    for k in range(8):
        path = ends[k % 4]
        top = path[2 + (k // 4) * 2] + Vector((rng.uniform(-0.2, 0.2), rng.uniform(-0.2, 0.2), 0.0))
        low = rng.uniform(5.2, 8.0)
        hang = [Vector((top.x + 0.12 * math.sin(2.2 * f + k), top.y + 0.12 * math.cos(1.7 * f + k), top.z + (low - top.z) * f)) for f in (0, 0.25, 0.5, 0.75, 1.0)]
        limb(hang, [0.07, 0.06, 0.05, 0.04, 0.015], 5)
    return b


def build_banana(seed=2):
    """Banana plant, 3.2 m: a stem of leaf sheaths and eight arched leaves, torn along the veins."""
    b = Builder("banana")
    rng = random.Random(seed)
    b.tube([(0, 0, -0.1), (0.02, 0, 0.5), (0.05, 0.01, 1.0), (0.05, 0.02, 1.45)], [0.13, 0.11, 0.09, 0.06], "Stem", 8, False)
    for leaf in range(8):
        turn = 2.0 * math.pi * leaf * 0.382 + rng.uniform(-0.2, 0.2)
        length = rng.uniform(1.7, 2.2)
        rise = 1.0 - 0.09 * leaf
        c, s = math.cos(turn), math.sin(turn)
        rib = []
        stations = 11
        for i in range(stations):
            f = i / (stations - 1)
            out = length * (f - 0.18 * f * f) * (1.05 - 0.35 * rise)
            rib.append(Vector((0.05 + out * c, 0.02 + out * s, 1.35 + length * (rise * 1.25 * f - (0.55 + 0.3 * rise) * f * f))))
        b.tube(rib, [0.03 - 0.024 * i / (stations - 1) for i in range(stations)], "Stem", 3, False)
        side = Vector((-s, c, 0.0))
        for i in range(2, stations - 1):
            f0, f1 = i / (stations - 1), (i + 1) / (stations - 1)
            for way in (-1.0, 1.0):
                w0, w1 = (0.37 * math.sin(math.pi * min(1.0, (f - 0.14) * 1.1)) ** 0.55 if f < 0.99 else 0.02 for f in (f0, f1))
                tear = rng.uniform(0.0, 0.32)
                droop = rng.uniform(0.05, 0.22)
                a, d = rib[i], rib[i + 1]
                along = (d - a)
                p0 = a + side * way * w0 + along * 0.3 - Vector((0, 0, droop * w0 / 0.37))
                p1 = d + side * way * w1 + along * (0.3 - tear) - Vector((0, 0, droop * w1 / 0.37))
                mid0, mid1 = a.lerp(p0, 0.5) + Vector((0, 0, 0.03)), d.lerp(p1, 0.5) + Vector((0, 0, 0.03))
                face = [(0, 1, 2, 3), (3, 2, 5, 4)]
                b.add([a, d, mid1, mid0, p0, p1], face if way < 0 else [tuple(reversed(q)) for q in face], "Leaf")
    top = max(v[2] for v in b.verts)
    b.verts = [(v[0], v[1], v[2] * 3.2 / top if v[2] > 0 else v[2]) for v in b.verts]
    return b


def build_elephant_ear(seed=4):
    """Seven heart-shaped leaves on arched stems, 1.4 m tall."""
    b = Builder("elephant_ear")
    rng = random.Random(seed)
    for leaf in range(7):
        turn = 2.0 * math.pi * leaf * 0.382
        height = rng.uniform(0.75, 1.25)
        out = rng.uniform(0.25, 0.6)
        c, s = math.cos(turn), math.sin(turn)
        root = Vector((0.06 * c, 0.06 * s, -0.05))
        top = Vector((out * c, out * s, height))
        path = [root.lerp(top, f) + Vector((0, 0, 0.16 * math.sin(math.pi * f))) for f in (0, 0.35, 0.7, 1.0)]
        b.tube(path, [0.022, 0.018, 0.014, 0.010], "Stem", 4, False)
        size = rng.uniform(0.38, 0.52)
        forward = Vector((c * 0.75, s * 0.75, -0.66))
        side = Vector((-s, c, 0.0))
        normal = forward.cross(side).normalized()
        if normal.z < 0:
            normal = -normal
        # Outline of a heart round the end of the stem: the two lobes lie behind it, the tip in front
        outline = []
        for k in range(16):
            a = 2.0 * math.pi * k / 16
            r = size * (0.62 + 0.38 * math.cos(a)) * (1.0 + 0.55 * max(0.0, -math.cos(a)) ** 0.8) if abs(math.cos(a)) < 0.99 else size * (1.05 if math.cos(a) > 0 else 0.12)
            r = max(r, 0.12 * size)
            outline.append(top + forward * r * math.cos(a) + side * r * math.sin(a) * 1.25)
        middle = [top + (p - top) * 0.55 + normal * 0.045 for p in outline]
        edge = [p - normal * 0.05 * (1 + 0.6 * math.sin(3 * k)) for k, p in enumerate(outline)]
        faces = [(0, 1 + k, 1 + (k + 1) % 16) for k in range(16)]
        faces += [(1 + k, 17 + k, 17 + (k + 1) % 16, 1 + (k + 1) % 16) for k in range(16)]
        b.add([top] + middle + edge, faces, "Leaf")
    top = b.high(2)
    b.verts = [(v[0], v[1], v[2] * 1.4 / top if v[2] > 0 else v[2]) for v in b.verts]
    return b


def build_dugout():
    """Canoe out of one trunk, 5.2 x 0.75 m along X, waterline at z = 0, with a paddle lying in it."""
    b = Builder("dugout")
    stations, section = 13, 9
    outer, inner = [], []
    for i in range(stations):
        f = 2.0 * i / (stations - 1) - 1.0
        x = 2.6 * f
        full = max(1.0 - abs(f) ** 3.2, 0.03)
        lift = 0.22 * abs(f) ** 4
        for ring, shrink, floor in ((outer, 1.0, -0.17), (inner, 0.86, -0.10)):
            for k in range(section):
                a = math.pi * k / (section - 1)
                y = -0.375 * full * shrink * math.cos(a)
                z = 0.24 + lift + (floor - 0.24) * math.sin(a) ** 0.8 * (0.35 + 0.65 * full)
                ring.append((x * (1.0 if ring is outer else 0.95), y, z))
    uv = [(p[0] / 1.5, (k % section) * 0.13) for k, p in enumerate(outer)]
    faces = [(i * section + k, (i + 1) * section + k, (i + 1) * section + k + 1, i * section + k + 1) for i in range(stations - 1) for k in range(section - 1)]
    b.add(outer, [tuple(reversed(f)) for f in faces], "WoodDark", uv)
    b.add(inner, faces, "WoodDark", uv)
    for k in (0, section - 1):  # the rim
        strip = [r[i * section + k] for i in range(stations) for r in (outer, inner)]
        b.add(strip, [(2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2) if k else (2 * i + 2, 2 * i + 3, 2 * i + 1, 2 * i) for i in range(stations - 1)],
              "WoodDark", [(p[0] / 1.5, 0.05 * (j % 2)) for j, p in enumerate(strip)])
    for x in (-0.9, 1.0):  # thwarts
        b.box((x, 0.0, 0.17), (0.2, 0.66, 0.035), "WoodGrey")
    b.tube([(-0.75, 0.14, 0.22), (0.75, 0.05, 0.22)], [0.018, 0.018], "WoodGrey", 5)
    b.box((1.0, 0.035, 0.22), (0.55, 0.15, 0.02), "WoodGrey", -0.06)
    return b


def build_jetty(seed=6):
    """Landing stage 6 m along X and 2 m wide, z = 0 on the water, planks at 0.55, posts down to -3."""
    b = Builder("jetty")
    rng = random.Random(seed)
    x = -3.0
    while x < 2.9:
        width = rng.uniform(0.17, 0.23)
        length = 2.0 + rng.uniform(-0.12, 0.12)
        b.box((x + width / 2, rng.uniform(-0.04, 0.04), 0.53 + rng.uniform(-0.008, 0.008)), (width - 0.02, length, 0.05), "WoodGrey",
              rng.uniform(-0.02, 0.02))
        x += width
    for y in (-0.7, 0.7):
        b.box((0.0, y, 0.43), (5.9, 0.12, 0.15), "WoodDark")
    for x in (-2.7, -0.9, 0.9, 2.7):
        for y in (-0.85, 0.85):
            top = 0.5 if abs(x) < 2 else rng.uniform(0.95, 1.25)
            b.tube([(x, y, -3.0), (x + rng.uniform(-0.04, 0.04), y, top)], [0.09, 0.075], "WoodDark", 7)
    return b


def build_fire_bowl():
    """Stone pillar with an iron bowl of fire, 1.9 m with the flames."""
    b = Builder("fire_bowl")
    b.box((0, 0, -0.1), (0.9, 0.9, 0.7), "Stone")
    b.box((0, 0, 0.6), (0.6, 0.6, 0.8), "Stone")
    b.box((0, 0, 1.05), (0.75, 0.75, 0.14), "Stone")
    b.tube([(0, 0, 1.1), (0, 0, 1.2), (0, 0, 1.38), (0, 0, 1.45), (0, 0, 1.36)], [0.12, 0.34, 0.5, 0.52, 0.42], "Iron", 12)
    for x, y, height, thick in ((0, 0, 0.62, 0.2), (0.16, 0.08, 0.42, 0.14), (-0.14, 0.12, 0.46, 0.14), (0.02, -0.17, 0.38, 0.13)):
        b.tube([(x, y, 1.36), (x * 1.2, y * 1.2, 1.36 + 0.3 * height), (x * 0.8, y * 0.8, 1.36 + 0.7 * height), (x * 0.5, y * 0.5, 1.36 + height)],
               [thick * 0.8, thick, thick * 0.5, 0.01], "Fire", 6)
    return b


def build_wing():
    """Wing of a macaw from the shoulder to -Y (Unreal +Y), 0.42 m: three rows of feathers, leading edge at +X."""
    b = Builder("macaw_wing")

    def feather(root, tip, width, lift, slot):
        root, tip = Vector((root[0], root[1], lift)), Vector((tip[0], tip[1], lift - 0.006))
        side = (tip - root).cross(Vector((0, 0, 1))).normalized() * width * 0.5
        mid = root.lerp(tip, 0.7)
        b.add([root - side * 0.7, root + side * 0.7, mid + side, mid - side, tip + side * 0.25, tip - side * 0.25],
              [(0, 1, 2, 3), (3, 2, 4, 5)], slot)

    for k in range(16):  # flight feathers, the outer ones point outwards
        f = k / 15
        root = (0.045 - 0.02 * f, -0.03 - 0.24 * f)
        angle = math.radians(-172 + 82 * f ** 1.4)
        length = 0.15 + 0.05 * f
        feather(root, (root[0] + length * math.cos(angle), root[1] + length * math.sin(angle)), 0.032, 0.0, "Blue")
    for k in range(13):
        f = k / 12
        root = (0.05 - 0.018 * f, -0.02 - 0.23 * f)
        angle = math.radians(-172 + 74 * f ** 1.4)
        length = 0.10 + 0.02 * f
        feather(root, (root[0] + length * math.cos(angle), root[1] + length * math.sin(angle)), 0.032, 0.005, "Teal")
    for k in range(12):
        f = k / 11
        root = (0.056 - 0.012 * f, -0.01 - 0.23 * f)
        angle = math.radians(-168 + 66 * f ** 1.4)
        feather(root, (root[0] + 0.065 * math.cos(angle), root[1] + 0.065 * math.sin(angle)), 0.034, 0.010, "Red")
    b.tube([(0.05, 0.0, 0.004), (0.058, -0.12, 0.006), (0.045, -0.25, 0.004)], [0.013, 0.010, 0.004], "Red", 5)
    return b


def build_butterfly():
    """One wing from the body to -Y (Unreal +Y), 9 cm, four triangles."""
    b = Builder("butterfly_wing")
    b.add([(0, 0, 0), (0.055, -0.075, 0), (0.0, -0.085, 0), (-0.045, -0.055, 0), (-0.03, -0.005, 0)],
          [(0, 2, 1), (0, 3, 2), (0, 4, 3)], "Wing")
    b.add([(0, 0, 0), (0.03, -0.012, 0), (0.055, -0.075, 0)], [(0, 2, 1)], "Wing")
    return b


def build_snake(kind):
    """Pieces of the crossing snake (head, body of 24 cm along X) and one that lies coiled up."""
    b = Builder("snake_" + kind)
    if kind == "coiled":
        path, radii = [], []
        for i in range(61):
            f = i / 60
            angle = 2.0 * math.pi * 2.6 * f
            r = 0.34 - 0.24 * f
            path.append((r * math.cos(angle), r * math.sin(angle), 0.035 + 0.13 * f ** 1.5))
            radii.append(0.012 + 0.03 * min(1.0, 5 * f) - 0.012 * max(0.0, f - 0.85) / 0.15)
        b.tube(path, radii, "Snake", 7, False)
        b.slots = ["Pattern" if (i // 14) % 3 == 1 else "Snake" for i in range(len(b.slots))]
        end = Vector(path[-1])
        way = (end - Vector(path[-3])).normalized()
        b.tube([end, end + way * 0.05, end + way * 0.10 + Vector((0, 0, 0.01)), end + way * 0.15], [0.03, 0.043, 0.035, 0.012], "Snake", 7, True, 0.7)
        return b
    if kind == "head":
        b.tube([(-0.11, 0, 0), (-0.02, 0, 0.002), (0.05, 0, 0.006), (0.10, 0, 0.004), (0.13, 0, 0)], [0.036, 0.034, 0.046, 0.034, 0.012], "Snake", 8, True, 0.7)
        for y in (-0.03, 0.03):
            b.box((0.07, y, 0.026), (0.014, 0.012, 0.012), "Black")
        return b
    for x0, x1, slot in ((-0.12, -0.05, "Snake"), (-0.05, 0.02, "Pattern"), (0.02, 0.12, "Snake")):
        b.tube([(x0, 0, 0), (x1, 0, 0)], [0.043, 0.043], slot, 8, False, 0.75)
    return b


def blob(name, balls, voxel, target, paint):
    """A rounded body: ellipsoids (centre, half axes, turn about Y in degrees) melted into one skin (voxel remesh), smoothed
    and thinned to `target` triangles; paint(centre of a face) names its slot."""
    parts = bpy.data.meshes.new(name)
    work = bmesh.new()
    for center, size, turn in balls:
        matrix = Matrix.Translation(center) @ Matrix.Rotation(math.radians(turn), 4, "Y") @ Matrix.Diagonal((*size, 1.0))
        bmesh.ops.create_uvsphere(work, u_segments=20, v_segments=12, radius=1.0, matrix=matrix)
    work.to_mesh(parts)
    work.free()
    obj = bpy.data.objects.new(name, parts)
    bpy.context.collection.objects.link(obj)
    remesh = obj.modifiers.new("skin", "REMESH")
    remesh.mode, remesh.voxel_size = "VOXEL", voxel
    smooth = obj.modifiers.new("smooth", "SMOOTH")
    smooth.factor, smooth.iterations = 0.5, 4
    thin = obj.modifiers.new("thin", "DECIMATE")
    graph = bpy.context.evaluated_depsgraph_get()
    count = sum(len(p.vertices) - 2 for p in obj.evaluated_get(graph).to_mesh().polygons)
    thin.ratio = min(1.0, target / max(count, 1))
    graph = bpy.context.evaluated_depsgraph_get()
    skin = obj.evaluated_get(graph).to_mesh()
    b = Builder(name)
    verts = [tuple(v.co) for v in skin.vertices]
    b.verts = verts
    for poly in skin.polygons:
        b.faces.append(tuple(poly.vertices))
        b.slots.append(paint(poly.center))
    bpy.data.objects.remove(obj)
    return b


def build_monkey(part):
    """Capuchin-like monkey on all fours, looks to +X. The body stands with its shoulders over z = 0.36; arm and leg hang
    from their joint at the origin (AnimalModels in WLRoadLife.cpp)."""
    if part == "body":
        def paint(p):
            return "Skin" if p.x > 0.29 and 0.49 < p.z < 0.62 else "Fur"
        b = blob("monkey_body", [((-0.12, 0, 0.36), (0.13, 0.10, 0.11), 0), ((0.0, 0, 0.39), (0.17, 0.095, 0.10), -8), ((0.13, 0, 0.41), (0.11, 0.095, 0.11), 0),
                                 ((0.20, 0, 0.50), (0.06, 0.055, 0.08), 30), ((0.25, 0, 0.58), (0.085, 0.078, 0.08), 0), ((0.315, 0, 0.55), (0.045, 0.045, 0.038), 0),
                                 ((0.24, 0.085, 0.60), (0.02, 0.022, 0.03), 0), ((0.24, -0.085, 0.60), (0.02, 0.022, 0.03), 0)], 0.012, 1100, paint)
        path = [(-0.22, 0, 0.38), (-0.34, 0, 0.42), (-0.46, 0, 0.52), (-0.52, 0, 0.64), (-0.50, 0, 0.75), (-0.43, 0, 0.79), (-0.38, 0, 0.74), (-0.40, 0, 0.69)]
        b.tube(path, [0.03, 0.026, 0.023, 0.021, 0.019, 0.017, 0.014, 0.009], "Fur", 7)
        for y in (-0.035, 0.035):
            b.box((0.325, y, 0.595), (0.012, 0.018, 0.018), "Black")
        return b
    length = 0.36 if part == "arm" else 0.34
    thick = 0.036 if part == "arm" else 0.045
    knee = 0.03 if part == "arm" else -0.05
    return blob("monkey_" + part, [((0, 0, -0.03), (thick * 1.25, thick, 0.07), 0), ((-knee * 0.5, 0, -length * 0.3), (thick, thick * 0.85, length * 0.24), 8 if part == "arm" else -14),
                                   ((-knee * 0.4, 0, -length * 0.7), (thick * 0.7, thick * 0.65, length * 0.26), -6 if part == "arm" else 12),
                                   ((0.035, 0, -length + 0.018), (0.052, 0.028, 0.018), 0)], 0.009, 260,
                lambda p: "Skin" if p.z < -length + 0.035 else "Fur")


def build_macaw(sitting):
    """Red macaw. Flying it lies along X with the shoulders at the origin; sitting it is turned upright on z = 0, its wings
    folded. The beak is black (no yellow anywhere)."""
    def paint(p):
        if p.x > 0.215:
            return "Beak"
        if 0.165 < p.x and abs(p.y) > 0.026 and p.z > -0.01:
            return "White"
        return "Blue" if p.x < -0.14 and p.z > 0.0 else "Red"
    b = blob("macaw_sit" if sitting else "macaw_body",
             [((0, 0, 0), (0.13, 0.062, 0.062), 0), ((-0.11, 0, -0.002), (0.09, 0.045, 0.042), 0), ((0.11, 0, 0.018), (0.065, 0.05, 0.05), -15),
              ((0.165, 0, 0.032), (0.052, 0.046, 0.048), 0), ((0.222, 0, 0.028), (0.032, 0.018, 0.028), 0), ((0.243, 0, 0.004), (0.014, 0.012, 0.028), -20)],
             0.0085, 620, paint)
    for k, (y, length, slot) in enumerate(((0.0, 0.42, "Red"), (-0.018, 0.36, "Red"), (0.018, 0.36, "Red"), (-0.034, 0.26, "Blue"), (0.034, 0.26, "Blue"))):
        z = -0.004 - 0.003 * k
        b.add([(-0.15, y - 0.014, z), (-0.15, y + 0.014, z), (-0.15 - length * 0.7, y * 1.5 + 0.015, z - 0.01), (-0.15 - length * 0.7, y * 1.5 - 0.015, z - 0.01),
               (-0.15 - length, y * 1.5 + 0.003, z - 0.016), (-0.15 - length, y * 1.5 - 0.003, z - 0.016)], [(0, 1, 2, 3), (3, 2, 4, 5)], slot)
    for y in (-0.036, 0.036):
        b.box((0.185, y * 1.12, 0.046), (0.011, 0.010, 0.011), "Black")
    if sitting:
        for way in (-1, 1):  # folded wings: three rows along the back
            for start, length, slot, out in ((0.06, 0.13, "Red", 0.062), (0.0, 0.16, "Teal", 0.058), (-0.06, 0.26, "Blue", 0.050)):
                y = way * out
                verts = [(start, y, 0.045), (start, y * 1.08, -0.03), (start - length * 0.6, y * 0.95, -0.02), (start - length * 0.6, y * 0.7, 0.035), (start - length, y * 0.45, 0.005)]
                b.add(verts, [(0, 1, 2, 3), (3, 2, 4)] if way > 0 else [(3, 2, 1, 0), (4, 2, 3)], slot)
        turn = Matrix.Translation((0, 0, 0.19)) @ Matrix.Rotation(math.radians(-62), 4, "Y")
        head = Matrix.Rotation(math.radians(48), 4, "Y")
        pivot = Vector((0.12, 0, 0.02))
        out = []
        for v in b.verts:
            p = Vector(v)
            share = min(max((p.x - 0.09) / 0.06, 0.0), 1.0)  # the head looks ahead again
            p = p.lerp(pivot + head @ (p - pivot), share)
            out.append(tuple(turn @ p))
        b.verts = out
        for y in (-0.025, 0.025):
            b.box((0.01, y, 0.02), (0.06, 0.022, 0.05), "Black")
    return b


def build_toucan():
    """Toucan, black with a white breast and an orange-red beak, sits on z = 0 and looks to +X."""
    def paint(p):
        if p.x > 0.105 and p.z > 0.25:
            return "BeakRed"
        return "White" if p.x > 0.035 and 0.16 < p.z < 0.30 else "Black"
    b = blob("toucan_sit", [((-0.01, 0, 0.14), (0.075, 0.068, 0.12), 25), ((0.04, 0, 0.23), (0.055, 0.052, 0.07), 10), ((0.06, 0, 0.295), (0.052, 0.048, 0.048), 0),
                            ((0.145, 0, 0.30), (0.075, 0.021, 0.03), 0), ((0.215, 0, 0.282), (0.04, 0.017, 0.024), 25)], 0.0085, 700, paint)
    b.box((-0.10, 0, 0.0), (0.05, 0.05, 0.2), "Black")
    for y in (-0.046, 0.046):
        b.box((0.082, y, 0.31), (0.018, 0.008, 0.018), "Blue")
    for y in (-0.025, 0.025):
        b.box((0.03, y, 0.015), (0.06, 0.022, 0.05), "Blue")
    return b


def build_capybara(lying):
    """Capybara, 1.1 m long and 0.6 m at the shoulder, looks to +X; standing or lying."""
    drop = 0.23 if lying else 0.0
    balls = [((-0.28, 0, 0.42), (0.24, 0.18, 0.20), 0), ((0.0, 0, 0.42), (0.32, 0.175, 0.185), 0), ((0.24, 0, 0.46), (0.17, 0.14, 0.16), -20),
             ((0.38, 0, 0.55), (0.13, 0.10, 0.11), -10), ((0.50, 0, 0.545), (0.10, 0.082, 0.088), 0), ((0.575, 0, 0.54), (0.05, 0.07, 0.075), 0),
             ((0.34, 0.075, 0.655), (0.022, 0.016, 0.032), 0), ((0.34, -0.075, 0.655), (0.022, 0.016, 0.032), 0)]
    balls = [((x, y, z - drop), size, turn) for (x, y, z), size, turn in balls]
    for y in (-0.105, 0.105):
        if lying:
            balls += [((0.30, y, 0.05), (0.13, 0.045, 0.045), 0), ((-0.24, y * 1.5, 0.08), (0.16, 0.06, 0.08), 0)]
        else:
            balls += [((0.24, y, 0.20), (0.052, 0.045, 0.20), 0), ((0.26, y, 0.025), (0.075, 0.045, 0.028), 0),
                      ((-0.32, y, 0.26), (0.10, 0.06, 0.14), 10), ((-0.35, y, 0.12), (0.048, 0.042, 0.12), -8), ((-0.33, y, 0.025), (0.085, 0.045, 0.028), 0)]
    b = blob("capybara_lying" if lying else "capybara", balls, 0.02, 1200,
             lambda p: "Black" if p.x > 0.60 or p.z < 0.03 and not lying else "Capybara")
    for y in (-0.085, 0.085):
        b.box((0.455, y, 0.60 - drop), (0.024, 0.016, 0.018), "Black")
    return b


def models():
    """Every model but liana and leaf: name -> (builder, smooth shading)."""
    return {
        "waterfall_sheet": (build_waterfall, True), "pyramid": (build_pyramid, False), "stone_bridge": (build_bridge, False),
        "cave_ring": (build_cave_ring, False), "giant_trunk": (build_giant_trunk, True), "banana": (build_banana, True),
        "elephant_ear": (build_elephant_ear, True), "dugout": (build_dugout, True), "jetty": (build_jetty, False),
        "fire_bowl": (build_fire_bowl, False), "macaw_wing": (build_wing, False), "butterfly_wing": (build_butterfly, False),
        "snake_head": (lambda: build_snake("head"), True), "snake_body": (lambda: build_snake("body"), True),
        "snake_coiled": (lambda: build_snake("coiled"), True),
        "monkey_body": (lambda: build_monkey("body"), True), "monkey_arm": (lambda: build_monkey("arm"), True),
        "monkey_leg": (lambda: build_monkey("leg"), True), "macaw_body": (lambda: build_macaw(False), True),
        "macaw_sit": (lambda: build_macaw(True), True), "toucan_sit": (build_toucan, True),
        "capybara": (lambda: build_capybara(False), True), "capybara_lying": (lambda: build_capybara(True), True)}


# Limits per model: triangles from, to and the extent (low, high) in m on X, Y, Z with 5 % of play
LIMITS = {
    "waterfall_sheet": (250, 600, ((-3.9, 4.6), (-0.8, 6.3), (0.0, 8.5))), "pyramid": (3000, 15000, ((-20.9, 20.9), (-20.9, 20.9), (-3.05, 21.5))),
    "stone_bridge": (800, 5000, ((-0.05, 29.55), (-2.4, 2.4), (-4.5, 2.0))), "cave_ring": (300, 700, ((-2.1, 2.1), (-5.65, 5.65), (-0.6, 6.45))),
    "giant_trunk": (1500, 6000, ((-7.8, 7.8), (-7.8, 7.8), (-1.2, 19.5))), "banana": (400, 1100, ((-2.4, 2.4), (-2.4, 2.4), (-0.1, 3.2))),
    "elephant_ear": (300, 700, ((-1.2, 1.2), (-1.2, 1.2), (-0.1, 1.4))), "dugout": (300, 700, ((-2.6, 2.6), (-0.4, 0.4), (-0.2, 0.5))),
    "jetty": (300, 900, ((-3.0, 3.1), (-1.1, 1.1), (-3.0, 1.3))), "fire_bowl": (100, 500, ((-0.6, 0.6), (-0.6, 0.6), (-0.46, 2.05))),
    "macaw_wing": (120, 260, ((-0.2, 0.1), (-0.5, 0.01), (-0.02, 0.03))), "butterfly_wing": (4, 4, ((-0.05, 0.06), (-0.09, 0.0), (0.0, 0.0))),
    "snake_head": (50, 200, ((-0.12, 0.14), (-0.05, 0.05), (-0.04, 0.05))), "snake_body": (30, 80, ((-0.12, 0.12), (-0.05, 0.05), (-0.04, 0.04))),
    "snake_coiled": (500, 1100, ((-0.42, 0.42), (-0.42, 0.42), (-0.01, 0.26))),
    "monkey_body": (800, 1500, ((-0.56, 0.37), (-0.13, 0.13), (0.22, 0.83))), "monkey_arm": (100, 300, ((-0.08, 0.1), (-0.06, 0.06), (-0.37, 0.07))),
    "monkey_leg": (100, 300, ((-0.09, 0.1), (-0.06, 0.06), (-0.36, 0.07))), "macaw_body": (400, 900, ((-0.6, 0.27), (-0.08, 0.08), (-0.09, 0.09))),
    "macaw_sit": (400, 900, ((-0.36, 0.26), (-0.09, 0.09), (-0.4, 0.5))), "toucan_sit": (400, 900, ((-0.15, 0.27), (-0.08, 0.08), (-0.11, 0.36))),
    "capybara": (700, 1300, ((-0.56, 0.65), (-0.2, 0.2), (-0.02, 0.7))), "capybara_lying": (700, 1300, ((-0.56, 0.65), (-0.23, 0.23), (-0.02, 0.47)))}


def check_model(name, b):
    """Size, triangles and slots of one built model."""
    low, high, extent = LIMITS[name]
    assert low <= b.triangles() <= high, "%s: %d triangles" % (name, b.triangles())
    for axis, (a, z) in enumerate(extent):
        play = 0.05 * (z - a) + 0.001
        assert a - play <= b.low(axis) and b.high(axis) <= z + play, "%s: axis %d runs %.2f .. %.2f" % (name, axis, b.low(axis), b.high(axis))
    assert set(b.slots) <= set(COLORS), "%s: slot without a colour" % name
    if name == "pyramid":
        assert abs(b.low(2) + 3.0) < 0.2, "the foot reaches 3 m into the ground"
    elif name == "cave_ring":
        for y, z in ((v[1], v[2]) for v in b.verts):
            assert abs(y) > 4.09 or z > 4.79 or z < 0.0 or (abs(y) > 3.1 and z > 3.8 and math.hypot(abs(y) - 3.1, z - 3.8) > 0.99), "the cave leaves the road free: %.2f %.2f" % (y, z)
    elif name == "giant_trunk":
        assert max(math.hypot(v[0], v[1]) for v in b.verts if v[2] < 1.0) > 3.5, "buttress roots"


def export(obj, path):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True, export_cameras=False,
                              export_lights=False, export_vertex_color="ACTIVE")


def selftest():
    verts, faces = build_geometry()
    tris = sum(len(face) - 2 for face in faces)
    # Tubes alone are 672 triangles, the leaves add about 130: a bound of 760 also fails if the blades vanish
    assert 760 <= tris <= 900, "liana triangle count: %d" % tris
    height = -min(v[2] for v in verts)
    assert 4.8 <= height <= 7.2, "liana length: %.2f m" % height
    assert abs(max(v[2] for v in verts)) <= 0.02, "the strands must hang from their pivot"
    # Same seed, same mesh: the map build and the screenshots must not drift
    assert build_geometry() == (verts, faces), "geometry must be deterministic"

    # 43.6: the falling leaf is 12 cm long, 6 cm wide at most and stays a closed silhouette
    leaf_verts, leaf_faces = build_leaf_geometry()
    leaf_tris = sum(len(face) - 2 for face in leaf_faces)
    leaf_length = max(v[1] for v in leaf_verts) - min(v[1] for v in leaf_verts)
    leaf_width = max(v[0] for v in leaf_verts) - min(v[0] for v in leaf_verts)
    assert leaf_tris == 12, "leaf triangle count: %d" % leaf_tris
    assert 0.12 <= leaf_length <= 0.14, "leaf length: %.3f m" % leaf_length
    assert 0.05 <= leaf_width <= 0.07, "leaf width: %.3f m" % leaf_width
    assert build_leaf_geometry() == (leaf_verts, leaf_faces), "leaf geometry must be deterministic"
    print("WL liana selftest: %d tris, %.1f m long; leaf %d tris, %.0f mm" %
          (tris, height, leaf_tris, leaf_length * 1000.0))
    jungle_giant.selftest()
    assert set(LIMITS) == set(models()), "a model without limits"
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sizes = []
    for name, (build, _) in models().items():
        b = build()
        check_model(name, b)
        sizes.append("%s %d" % (name, b.triangles()))
    print("WL jungle selftest: " + ", ".join(sizes))


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Jungle")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    selftest()
    if args.selftest:
        return
    bpy.ops.wm.read_factory_settings(use_empty=True)
    verts, faces = build_geometry()
    obj = new_object("liana", verts, faces, material("Liana", (0.06, 0.16, 0.03)))
    path = os.path.join(args.out, "liana.glb")
    os.makedirs(args.out, exist_ok=True)
    export(obj, path)
    print("WL jungle model:", path)
    for name, (build, smooth) in models().items():
        bpy.ops.wm.read_factory_settings(use_empty=True)
        path = os.path.join(args.out, name + ".glb")
        export(build().object(COLORS, smooth), path)
        print("WL jungle model:", path)

    # 43.6: the leaf as its own model, imported to /Game/Jungle/leaf; 119.1 lays it on the road
    bpy.ops.wm.read_factory_settings(use_empty=True)
    leaf_verts, leaf_faces = build_leaf_geometry()
    leaf = new_object("leaf", leaf_verts, leaf_faces, material("Leaf", (0.3, 0.55, 0.18)), smooth=False)
    leaf_path = os.path.join(args.out, "leaf.glb")
    export(leaf, leaf_path)
    print("WL leaf model:", leaf_path)


if __name__ == "__main__":
    main()
