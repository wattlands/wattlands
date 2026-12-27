"""Table mountains, canyon walls, camels, camp, clay fort and small life of the Desert (123.2).

Own work except the camel: "Camel" by Google (Poly), CC BY 3.0, https://poly.pizza/m/1IBKBalN1yt, fetched by
fetch_assets.py; it is scaled, smoothed and gets a saddle here. Without the file both camels are left out.

Real size in metres, ground at z 0, front +Y like every model of make_sella_models.py (animals look to +X):
  mesa_a/b, butte_a/b    table mountains: a cliff in beds with flutes on a slope of rubble that goes on 25 m under the ground
  canyon_wall_a/b/c      24 m of rock wall, 18 to 24 m high, 8 m deep; the last metre of both ends steps back, so two that
                         overlap by 2 m meet in a cleft. canyon_end_a/b: 14 m, falling from 20 to 3 m, _b mirrored
  rock_arch              natural arch, 46 m wide and 24 m high, for a road along Y through the middle
  camel, camel_rest      dromedary, hump at 2.15 m; standing (M_Creature swings the legs) and lying
  tent_a/b, fireplace    goat hair tents, open to +Y; ring of stones with embers
  fort                   clay fort of 24 x 24 m with four towers, 6 windows lit at night
  vulture, tumbleweed, lizard_body/_tail, camel_sign (its board looks to -X, as AWLRoad::AddTrafficSigns wants it)

No file carries a texture: desert_materials() in setup_materials.py dresses the slots.

Usage (headless):
  blender -b --python Scripts/make_desert_models.py -- --out RawAssets/Models/Desert
  blender -b --python Scripts/make_desert_models.py -- --render <folder>       # pictures only
  python3 -I Scripts/make_desert_models.py --selftest                          # geometry only, no Blender needed
"""
import argparse
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_landmarks import ROOT, add_beam, add_block, add_uvs  # noqa: E402
from make_ice_models import loft  # noqa: E402
from make_sella_models import MATERIALS, Mesh, add_cylinder, aim, bpy, setup_render_scene, smooth_noise, to_blender  # noqa: E402

MATERIALS.update(rock=((0.44, 0.26, 0.17), 0.95), clay=((0.42, 0.27, 0.19), 0.95), hole=((0.02, 0.015, 0.012), 0.9),
                 goathair=((0.045, 0.032, 0.026), 0.95), brick=((0.30, 0.045, 0.03), 0.9), petrol=((0.01, 0.11, 0.13), 0.9),
                 pole=((0.20, 0.13, 0.08), 0.8), stone=((0.22, 0.16, 0.12), 0.95), log=((0.05, 0.035, 0.03), 0.95),
                 bulb=((1.0, 0.45, 0.25), 0.6), feather=((0.05, 0.033, 0.025), 0.85), skin=((0.45, 0.27, 0.22), 0.7),
                 twig=((0.22, 0.16, 0.11), 0.95), lizard=((0.13, 0.10, 0.08), 0.8), signred=((0.55, 0.03, 0.025), 0.5),
                 signwhite=((0.80, 0.80, 0.80), 0.5), signblack=((0.02, 0.02, 0.02), 0.6), iron=((0.35, 0.35, 0.37), 0.5),
                 coat=((0.36, 0.23, 0.13), 0.9), dark=((0.03, 0.02, 0.015), 0.5), pack=((0.17, 0.11, 0.075), 0.9))

CAMEL = os.path.join(ROOT, "RawAssets", "PolyPizza", "camel", "camel.glb")
FOOT = -25.0          # the slopes of the table mountains end this far under the ground
TALUS = math.tan(math.radians(35.0))
WALL_LENGTH, WALL_SINK = 24.0, 6.0
ROW_SINK = 0.5  # the scatter sets the lowest point of a mesh on the lowest ground under it: a deep skirt would lift the wall out
CLEAR_WIDTH, CLEAR_HEIGHT = 16.0, 12.0  # nothing of the arch in this box over the road
HUMP = 2.15


def ease(lo, hi, v):
    t = min(1.0, max(0.0, (v - lo) / (hi - lo)))
    return t * t * (3.0 - 2.0 * t)


def beds(rng, low, high, count, depth):
    """Layers of rock: (lower edge, how far this bed stands back, how soft it is) from low to high."""
    edges = sorted(rng.uniform(low, high) for _ in range(count - 1))
    return [(z, rng.uniform(0.0, depth), rng.random() < 0.35) for z in [low] + edges]


def bed_at(layers, z):
    back = layers[0]
    for bed in layers:
        if z >= bed[0]:
            back = bed
    return back


# --- table mountains ------------------------------------------------------------------------------------------------------
def tower(m, seed, center, half, height, talus, around, levels):
    """One table mountain: `half` = half axes of the cap in m, `talus` = height of the slope of rubble under the cliff."""
    rng = random.Random(seed)
    waves = [(k, rng.uniform(0, 6.283), rng.uniform(0.02, 0.09) / math.sqrt(k)) for k in (2, 3, 5, 7)]
    round_ = 2.0 * math.pi * math.sqrt((half[0] ** 2 + half[1] ** 2) / 2.0)
    flutes, at = [], 0.0
    while at < round_ - 12.0:
        flutes.append((at, rng.uniform(1.2, 3.0), rng.uniform(0.8, 2.6)))  # where, half width, depth
        at += rng.uniform(12.0, 25.0)
    layers = beds(rng, talus, height, rng.randint(6, 9), 3.0 * min(1.0, min(half) / 40.0))
    setback, layered = 0.0, []
    for z, back, soft in layers:                 # every bed stands a little behind the one below it, soft ones in a groove
        setback += 0.7 * back
        layered.append((z, setback + (1.2 if soft else 0.0), soft))

    def outline(a):
        n = 3.2                                  # between an ellipse and a box
        r = 1.0 / ((abs(math.cos(a)) / half[0]) ** n + (abs(math.sin(a)) / half[1]) ** n) ** (1.0 / n)
        return r * (1.0 + sum(w * math.sin(k * a + p) for k, p, w in waves))

    slope = [FOOT + (talus - FOOT) * i / levels[0] for i in range(levels[0])]
    cliff = [talus + (height - talus) * i / levels[1] for i in range(levels[1] + 1)]
    rings = []
    for z in slope + cliff:
        ring = []
        for i in range(around):
            a = 2.0 * math.pi * i / around
            s = round_ * i / around
            r = outline(a)
            flute = max((d * (1.0 - min(1.0, min(abs(s - f), round_ - abs(s - f)) / w)) for f, w, d in flutes), default=0.0)
            rough = smooth_noise(s, z * 1.6, 7.0, seed) + 0.5 * smooth_noise(s, z, 2.6, seed + 1) - 0.75
            # buttresses and bays, the same from top to bottom, and blocks that broke out of single beds
            r += 0.22 * min(half) * (smooth_noise(s, 1.0, 34.0, seed + 4) - 0.5) + 0.12 * min(half) * (smooth_noise(s, 1.0, 13.0, seed + 5) - 0.5)
            if z > talus and smooth_noise(s, 10.0 * bed_at(layered, z)[0], 11.0, seed + 6) > 0.68:
                r -= 0.05 * min(half) + 1.0
            if z < talus:
                out = (talus - z) / TALUS
                gully = 5.0 * (smooth_noise(s, z * 0.3, 16.0, seed + 2) - 0.5) * min(1.0, out / 12.0)
                r += out + gully + 1.6 * rough - flute * max(0.0, 1.0 - out / 25.0)
            else:
                back = bed_at(layered, z)[1]
                r -= back + flute + (2.4 * rough + 1.2) + 0.06 * (z - talus) * min(1.0, 30.0 / min(half))
                if z == cliff[-1]:
                    r -= 0.8                     # the rim is worn round
            r = max(r, 2.0)
            ring.append((center[0] + r * math.cos(a), center[1] + r * math.sin(a), z))
        rings.append(ring)
    top = rings[-1]
    for share in (0.8, 0.5, 0.2, 0.02):          # the plateau, with 3 m of relief
        rings.append([(center[0] + (x - center[0]) * share, center[1] + (y - center[1]) * share,
                       height + 3.0 * (smooth_noise(x * share, y * share, 24.0, seed + 3) - 0.35) * (1.0 - share) + 0.3) for x, y, _ in top])
    loft(m, rings, "rock", "tower")


def mountain(*towers):
    def build():
        m = Mesh()
        m.smooth = False
        for args in towers:
            tower(m, *args)
        return m
    return build


# --- canyon -----------------------------------------------------------------------------------------------------------------
def rock_face(rng, length, layers):
    """Depth of the rock at (x, z), 0 = the front line, positive = behind it: beds, cracks and lumps. At most 1 m proud."""
    cracks = [(rng.uniform(-length / 2, length / 2), rng.uniform(0.25, 0.6), rng.uniform(0.5, 1.2), rng.uniform(-4, 14), rng.uniform(5, 16)) for _ in range(9)]
    seed = rng.randrange(10000)

    def depth(x, z):
        _, back, soft = bed_at(layers, z)
        value = back + (0.45 if soft else 0.0) + 1.1 * smooth_noise(x, z * 1.4, 4.5, seed) + 0.5 * smooth_noise(x, z, 1.3, seed + 1)
        for cx, width, deep, low, tall in cracks:
            lean = cx + 0.05 * (z - low) + 0.3 * math.sin(z * 0.9 + cx)
            if low < z < low + tall:
                value += deep * max(0.0, 1.0 - abs(x - lean) / width)
        return value
    return depth


def canyon_piece(seed, length, height, mirrored=False, sink=WALL_SINK):
    """A closed body lofted along X; height(u) for u = 0..1 along it. `sink` metres reach under the pivot."""
    def build():
        rng = random.Random(seed)
        m = Mesh()
        m.smooth = False
        layers = beds(rng, -WALL_SINK, 24.0, 9, 0.8)
        depth = rock_face(rng, length, layers)
        stations, up = int(length / 0.4), 46
        lumps = rng.randrange(10000)
        rings = []
        for k in range(stations + 1):
            u = k / stations
            x = length * (u - 0.5)
            top = height(u) + 2.2 * (smooth_noise(x + 100.0, 3.0, 5.0, lumps) - 0.5) + 0.8 * (smooth_noise(x + 100.0, 3.0, 1.6, lumps + 1) - 0.5)
            top = max(top, 1.2)
            end = 1.3 * (1.0 - ease(0.0, 1.6, length / 2 - abs(x)))
            ring = []
            for i in range(up + 1):
                z = -sink + (top + sink) * i / up
                worn = 1.5 * ease(top - 2.5, top, z)
                lean = 0.09 * max(z, 0.0)        # a few degrees back, so it does not fall on the rider
                ring.append((x, 4.0 - min(4.6, depth(x, z) + end + worn + lean), z))
            front = ring[-1][1]
            for i in range(1, 6):
                t = i / 5.0
                ring.append((x, front + (-4.0 - front) * t, top * (1.0 - 0.06 * t) + 0.5 * (smooth_noise(x + 60.0, 9.0 * t, 2.5, lumps + 2) - 0.5)))
            ring.append((x, -4.0, -sink))
            rings.append(ring)
        if mirrored:
            rings = [[(-x, y, z) for x, y, z in ring] for ring in rings]
        loft(m, rings, "rock", "wall")
        return m
    return build


def build_rock_arch():
    m = Mesh()
    m.smooth = False
    rng = random.Random(77)
    layers = beds(rng, -3.0, 25.0, 10, 0.9)

    def edge(t, a, b, n):
        """Super ellipse over the road, t = 0 right foot .. pi left foot."""
        c, s = math.cos(t), math.sin(t)
        return math.copysign(a * abs(c) ** (2.0 / n), c), b * abs(s) ** (2.0 / n)
    path = [(-3.0, 0.0), (-1.5, 0.0)] + [(0.0, math.pi * i / 70) for i in range(71)] + [(-1.5, math.pi), (-3.0, math.pi)]
    rings = []
    for k, (sink, t) in enumerate(path):
        ix, iz = edge(t, 11.7, 13.9, 4.5)
        ox, oz = edge(t, 22.4 + 0.8 * math.sin(3.0 * t + 1.0), 23.2 + 0.9 * math.sin(2.0 * t + 0.4), 2.5)
        section = []
        across, thick = 12, 8
        half = 4.4 - 0.9 * math.sin(t)                    # thinner over the road than at the feet
        for j in range(across):                           # inner face, front to back
            section.append((0.0, half - 2.0 * half * j / across))
        for j in range(thick):                            # back
            section.append((j / thick, -half))
        for j in range(across):                           # outer face
            section.append((1.0, -half + 2.0 * half * j / across))
        for j in range(thick):                            # front
            section.append((1.0 - j / thick, half))
        ring = []
        for share, y in section:
            x, z = ix + (ox - ix) * share, iz + (oz - iz) * share + (sink if sink else 0.0)
            rough = smooth_noise(x * 0.8 + z, y + 0.7 * z, 3.2, 41) + 0.5 * smooth_noise(x + 0.5 * z, y + z, 1.1, 42) - 0.75
            bed = bed_at(layers, z)
            shrink = 1.0 - 0.2 * bed[1] - (0.12 if bed[2] else 0.0) + 0.3 * rough
            grow = 1.3 * rough + 0.5                      # away from the road only: the opening stays as it is
            away = 1.0 if x > 0 else -1.0
            ring.append((x + away * max(0.0, grow) * (0.4 + share), y * shrink, z + max(0.0, grow) * 0.8 * math.sin(t)))
        rings.append(ring)
    loft(m, rings, "rock", "arch")
    return m


# --- camp and fort --------------------------------------------------------------------------------------------------------
def sheet(m, point, nu, nv, color, thick=0.02, part="cloth"):
    """A cloth: point(u, v) for u, v = 0..1, `thick` m, closed all round; color(u, v) names the slot of a field."""
    top = [[point(i / nu, j / nv) for j in range(nv + 1)] for i in range(nu + 1)]
    under = []
    for i in range(nu + 1):                               # `thick` along the normal of the cloth at each point
        for j in range(nv + 1):
            a, b = top[min(i + 1, nu)][j], top[max(i - 1, 0)][j]
            c, d = top[i][min(j + 1, nv)], top[i][max(j - 1, 0)]
            p, q = [a[k] - b[k] for k in range(3)], [c[k] - d[k] for k in range(3)]
            n = (p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0])
            size = math.sqrt(sum(c * c for c in n)) or 1.0
            under.append(tuple(top[i][j][k] - n[k] / size * thick for k in range(3)))
    verts = [p for row in top for p in row] + under
    n, w = (nu + 1) * (nv + 1), nv + 1
    faces, mats = [], []
    for i in range(nu):
        for j in range(nv):
            a, b, c, d = i * w + j, (i + 1) * w + j, (i + 1) * w + j + 1, i * w + j + 1
            slot = color((i + 0.5) / nu, (j + 0.5) / nv)
            faces += [(a, b, c, d), (n + d, n + c, n + b, n + a)]
            mats += [slot, slot]
    rim = [i * w for i in range(nu + 1)] + [nu * w + j for j in range(1, w)] + [i * w + nv for i in range(nu - 1, -1, -1)] + [j for j in range(nv - 1, 0, -1)]
    for k, a in enumerate(rim):
        b = rim[(k + 1) % len(rim)]
        faces.append((b, a, n + a, n + b))
        mats.append(mats[0])
    probe = Mesh()
    probe.add(verts, faces, mats)
    if probe.volume(0, len(faces)) < 0:
        faces = [tuple(reversed(f)) for f in faces]
    m.add(verts, faces, mats, part)


def tent(length, depth, ridge):
    def build():
        m = Mesh()
        m.smooth = True
        poles = 3 if length > 7 else 2
        xs = [length * (0.12 + 0.76 * i / (poles - 1)) - length / 2 for i in range(poles)]

        def roof(u, v):
            x, y = length * (u - 0.5), depth * (v - 0.5)
            hang = max(math.exp(-((x - p) / (length / poles / 1.9)) ** 2) for p in xs)          # it sags between the poles
            high = ridge * (0.80 + 0.20 * hang)
            low = 1.15 if v < 0.5 else 1.45                                                          # back and front edge
            t = abs(2.0 * v - 1.0)
            z = low + (high - low) * (1.0 - t) ** 1.25
            edge = 1.0 - 0.35 * ease(0.78, 1.0, abs(2.0 * u - 1.0))                               # and falls off at the gables
            return (x * (1.0 - 0.03 * t), y, z * edge)
        stripe = lambda u, v: "brick" if 0.16 < v < 0.22 or 0.78 < v < 0.84 else "goathair"  # noqa: E731
        sheet(m, roof, 36, 24, stripe, part="roof")
        plain = lambda u, v: "brick" if 0.42 < v < 0.52 else "goathair"  # noqa: E731

        def hung(from_u, to_u, from_v, to_v):
            """A wall from an edge of the roof down to the ground, with folds."""
            def at(u, v):
                x, y, z = roof(from_u + (to_u - from_u) * u, from_v + (to_v - from_v) * u)
                fold = 0.06 * math.sin(u * 34.0) * v
                return (x + (fold if from_u == to_u else 0.0), y + (0.0 if from_u == to_u else fold) - 0.12 * v * (from_v == to_v), z * (1.0 - v) - 0.05 * v)
            return at
        sheet(m, hung(0.0, 1.0, 0.0, 0.0), 40, 8, plain, part="back")
        sheet(m, hung(0.0, 0.0, 0.0, 0.62), 16, 8, plain, part="side")
        sheet(m, hung(1.0, 1.0, 0.0, 0.62), 16, 8, plain, part="side")
        for x in xs:
            add_cylinder(m, (x, 0.0, -0.1), 0.045, ridge + 0.22, 8, "pole", "pole")
        for i in range(4):
            x = length * (0.05 + 0.9 * i / 3) - length / 2
            u = x / length + 0.5
            edge = roof(u, 1.0)
            add_beam(m, (edge[0], edge[1] - 0.03, edge[2]), (edge[0], edge[1] - 0.03, -0.1), 0.05, 0.05, "pole", "pole")
            add_beam(m, (edge[0], edge[1], edge[2] - 0.02), (edge[0] * 1.08, edge[1] + 1.7, -0.02), 0.018, 0.018, "pole", "rope")
        add_block(m, -length / 2 + 0.7, length / 2 - 0.7, -depth / 2 + 0.6, depth / 2 - 0.6, -0.05, 0.02, "brick", "carpet")
        for i in range(poles + 2):
            x = -length / 2 + 1.3 + (length - 2.6) * i / (poles + 1)
            add_block(m, x - 0.36, x + 0.36, -depth / 2 + 0.7, -depth / 2 + 1.15, 0.0, 0.3, "petrol" if i % 2 else "brick", "cushion")
        return m
    return build


def pebble(m, rng, center, radius, mat, part, sides=7, rows=4):
    rings = []
    shape = [rng.uniform(0.8, 1.15) for _ in range(sides)]
    for j in range(rows + 1):
        a = math.pi * (0.06 + 0.88 * j / rows)
        rings.append([(center[0] + radius * shape[i] * math.sin(a) * math.cos(6.2832 * i / sides),
                       center[1] + radius * shape[i] * math.sin(a) * math.sin(6.2832 * i / sides),
                       center[2] - radius * 0.75 * math.cos(a)) for i in range(sides)])
    loft(m, rings, mat, part)


def build_fireplace():
    m = Mesh()
    m.smooth = True
    rng = random.Random(5)
    for i in range(11):
        a = 6.2832 * i / 11
        pebble(m, rng, (0.5 * math.cos(a), 0.5 * math.sin(a), 0.05), rng.uniform(0.12, 0.17), "stone", "stone")
    pebble(m, rng, (0, 0, -0.02), 0.27, "bulb", "embers", 12)
    for i in range(6):
        a = 6.2832 * i / 6 + rng.uniform(-0.2, 0.2)
        add_beam(m, (0.40 * math.cos(a), 0.40 * math.sin(a), 0.03), (0.05 * math.cos(a), 0.05 * math.sin(a), 0.33), 0.06, 0.06, "log", "log")
    return m


def build_fort():
    m = Mesh()
    m.smooth = False
    rng = random.Random(19)
    half = 11.4

    def wall(a, b, low, high, part="wall"):
        """A clay wall from a to b, 0.9 m thick at the foot, its crown broken between the two heights."""
        length = math.hypot(b[0] - a[0], b[1] - a[1])
        d = ((b[0] - a[0]) / length, (b[1] - a[1]) / length)
        n = max(2, int(length / 0.5))
        seed = rng.randrange(1000)
        rings = []
        for k in range(n + 1):
            s = length * k / n
            top = low + (high - low) * smooth_noise(s, 2.0, 3.4, seed) + 0.5 * (smooth_noise(s, 5.0, 0.9, seed + 1) - 0.5)
            x, y = a[0] + d[0] * s, a[1] + d[1] * s
            ring = []
            for out, z in ((-0.45, -1.5), (-0.42, 0.6), (-0.33, 0.6 * top), (-0.26, top), (0.26, top), (0.33, 0.6 * top), (0.42, 0.6), (0.45, -1.5)):
                bump = 0.06 * (smooth_noise(s, z, 1.2, seed + 2) - 0.5)
                ring.append((x - d[1] * (out + bump), y + d[0] * (out + bump), z))
            rings.append(ring)
        loft(m, rings, "clay", part)
    wall((-half, -half), (half, -half), 4.2, 5.4)
    wall((half, -half), (half, half), 2.2, 5.2)          # the broken side
    wall((-half, half), (-half, -half), 4.0, 5.3)
    wall((half, half), (1.7, half), 4.4, 5.2)
    wall((-1.7, half), (-half, half), 4.4, 5.2)
    add_block(m, -2.3, 2.3, half - 0.5, half + 0.55, 3.3, 5.4, "clay", "gate")
    for side in (-1, 1):
        add_block(m, side * 2.0 - 0.45, side * 2.0 + 0.45, half - 0.6, half + 0.7, -1.5, 5.0, "clay", "gate")
        add_beam(m, (side * 1.55, half + 0.2, 1.6), (side * 2.6, half + 1.55, 1.6), 0.12, 3.2, "pole", "door")
    lit = 0
    for cx, cy in ((-half, -half), (half, -half), (-half, half), (half, half)):
        rings = []
        for z, r in ((-1.5, 2.5), (0.5, 2.4), (4.0, 2.15), (6.9, 1.95), (7.0, 2.15), (7.35, 2.15), (7.4, 1.95)):
            rings.append([(cx + r * sx, cy + r * sy, z) for sx, sy in ((1, 0.75), (0.75, 1), (-0.75, 1), (-1, 0.75), (-1, -0.75), (-0.75, -1), (0.75, -1), (1, -0.75))])
        loft(m, rings, "clay", "tower")
        for i in range(8):                                # merlons, some have fallen
            a = math.radians(45.0 * i)
            if rng.random() < 0.8:
                x, y = cx + 1.75 * math.cos(a), cy + 1.75 * math.sin(a)
                add_block(m, x - 0.3, x + 0.3, y - 0.3, y + 0.3, 7.2, 7.2 + rng.uniform(0.5, 0.85), "clay", "merlon")
        front = 1 if cy > 0 else -1
        for z in (3.0, 5.3):                               # windows on the outer faces: a dark hole, six of them lit behind
            glow = cy > 0 or (cx > 0 and z > 4)
            y = cy + front * (2.16 if z > 4 else 2.27)
            add_block(m, cx - 0.3, cx + 0.3, min(y - front * 0.25, y), max(y - front * 0.25, y), z, z + 0.75, "hole", "window")
            if glow and lit < 6:
                lit += 1
                add_block(m, cx - 0.2, cx + 0.2, y - 0.02, y + 0.02, z + 0.08, z + 0.67, "bulb", "light")
    # a keep behind the back wall, so it reads from afar
    add_block(m, -4.5, 4.5, -10.6, -4.2, -1.5, 6.3, "clay", "keep")
    add_block(m, -4.8, 4.8, -10.9, -3.9, 6.3, 6.6, "clay", "keep")
    for x in (-2.9, 0.0, 2.9):
        add_block(m, x - 0.3, x + 0.3, -4.21, -4.17, 4.3, 5.1, "hole", "window")
        if lit < 6:
            lit += 1
            add_block(m, x - 0.2, x + 0.2, -4.18, -4.15, 4.38, 5.02, "bulb", "light")
        add_beam(m, (x, -4.3, 5.8), (x, -3.6, 5.8), 0.14, 0.14, "pole", "beam")
    assert lit == 6
    return m


# --- small life -------------------------------------------------------------------------------------------------------------
def build_vulture():
    """2.4 m from tip to tip, looks to +X, wings raised by 8 degrees with five fingers each; seen from below only."""
    m = Mesh()
    m.smooth = True

    def body(stations, mat, part):
        loft(m, [[(x, w * math.cos(6.2832 * i / 8), z + h * math.sin(6.2832 * i / 8)) for i in range(8)] for x, w, h, z in stations], mat, part)
    body([(-0.30, 0.03, 0.02, 0.0), (-0.18, 0.09, 0.07, 0.0), (0.0, 0.12, 0.10, 0.0), (0.18, 0.09, 0.08, 0.0), (0.26, 0.05, 0.05, 0.01)], "feather", "body")
    body([(0.24, 0.045, 0.045, 0.01), (0.33, 0.03, 0.03, 0.02), (0.38, 0.04, 0.036, 0.02), (0.43, 0.02, 0.02, 0.01), (0.47, 0.006, 0.01, -0.01)], "skin", "head")
    body([(-0.58, 0.16, 0.006, 0.0), (-0.42, 0.13, 0.008, 0.0), (-0.24, 0.06, 0.02, 0.0)], "feather", "tail")
    rise = math.tan(math.radians(8.0))
    for side in (-1, 1):
        # (how far out, front edge, back edge)
        rings = [[(front, side * y, z + 0.012), (back, side * y, z + 0.004), (back, side * y, z - 0.004), (front, side * y, z - 0.012)]
                 for y, front, back in ((0.06, 0.17, -0.20), (0.35, 0.25, -0.24), (0.62, 0.24, -0.25), (0.86, 0.17, -0.22)) for z in (y * rise,)]
        loft(m, rings, "feather", "wing")
        for i in range(5):
            root, turn = 0.14 - 0.075 * i, math.radians(12.0 - 13.0 * i)
            reach = 0.34 - 0.025 * i
            tip = (root + reach * math.sin(turn), 0.84 + reach * math.cos(turn))
            rings = [[(x + w, side * y, z + 0.005), (x - w, side * y, z + 0.005), (x - w, side * y, z - 0.005), (x + w, side * y, z - 0.005)]
                     for x, y, w in ((root, 0.82, 0.036), ((root + tip[0]) / 2, (0.82 + tip[1]) / 2, 0.034), (tip[0], tip[1], 0.012)) for z in (y * rise + 0.02 * (y - 0.8),)]
            loft(m, rings, "feather", "finger")
    return m


def build_tumbleweed():
    m = Mesh()
    m.smooth = True
    rng = random.Random(8)

    def unit():
        while True:
            v = [rng.uniform(-1, 1) for _ in range(3)]
            n = math.sqrt(sum(c * c for c in v))
            if 0.2 < n < 1:
                return [c / n for c in v]
    for _ in range(70):                                   # each twig leaves the middle and bends along the ball
        a, b = unit(), unit()
        path = []
        for i in range(6):
            t = i / 5.0
            d = [a[k] * (1.0 - 0.75 * t) + b[k] * 0.9 * t for k in range(3)]
            n = math.sqrt(sum(c * c for c in d)) or 1.0
            r = 0.4 * min(1.0, 0.12 + 1.25 * t) * rng.uniform(0.94, 1.0)
            path.append([c / n * r for c in d])
        rings = []
        for i, p in enumerate(path):
            q, o = path[min(i + 1, 5)], path[max(i - 1, 0)]
            d = [q[k] - o[k] for k in range(3)]
            n = math.sqrt(sum(c * c for c in d))
            d = [c / n for c in d]
            s = [d[1], -d[0], 0.0] if abs(d[2]) < 0.9 else [0.0, d[2], -d[1]]
            n = math.sqrt(sum(c * c for c in s))
            s = [c / n for c in s]
            u = [d[1] * s[2] - d[2] * s[1], d[2] * s[0] - d[0] * s[2], d[0] * s[1] - d[1] * s[0]]
            w = 0.0065 * (1.0 - 0.75 * i / 5.0)
            rings.append([tuple(p[k] + w * (s[k] * math.cos(6.2832 * j / 3) + u[k] * math.sin(6.2832 * j / 3)) for k in range(3)) for j in range(3)])
        loft(m, rings, "twig", "twig")
    return m


def lizard_part(stations):
    def build():
        m = Mesh()
        m.smooth = True
        loft(m, [[(x, w * math.cos(6.2832 * i / 10), max(0.004, z + h * math.sin(6.2832 * i / 10))) for i in range(10)] for x, w, h, z in stations], "lizard", "body")
        if len(stations) > 5:
            for x, reach in ((0.10, 0.06), (-0.10, -0.06)):
                for side in (-1, 1):
                    add_beam(m, (x, side * 0.03, 0.045), (x + 0.3 * reach, side * 0.10, 0.05), 0.022, 0.02, "lizard", "leg")
                    add_beam(m, (x + 0.3 * reach, side * 0.10, 0.05), (x + reach, side * 0.115, 0.004), 0.018, 0.016, "lizard", "leg")
        return m
    return build


# Outline of the camel on the sign, from the hoof of the hind leg over the hump to the head and back along the belly; about 100 wide
CAMEL_LINE = ((3, 0), (9, 0), (9, 3), (8, 20), (12, 31), (17, 36), (34, 34), (52, 34), (55, 20), (56, 3), (54, 0), (62, 0), (62, 4), (63, 20),
              (66, 38), (74, 39), (82, 44), (87, 55), (97, 56), (99, 60), (91, 65), (85, 68), (80, 66), (77, 56), (70, 51), (60, 51), (52, 53),
              (44, 60), (36, 65), (29, 63), (21, 55), (9, 50), (5, 45), (1, 40), (-6, 34), (-4, 32), (3, 37), (4, 31), (5, 15))


def build_camel_sign():
    m = Mesh()
    add_cylinder(m, (0.03, 0, -0.5), 0.03, 2.7, 10, "iron", "post")

    def plate(points, x, mat, part):
        """A plate 6 mm thick whose face lies at x and looks to -X; points = (y, z)."""
        loft(m, [[(at, y, z) for y, z in points] for at in (x, x + 0.006)], mat, part)

    def triangle(size):
        middle, points = 1.75, []
        for k in range(3):                                # the corners are cut round
            a = math.radians(90 + 120 * k)
            for turn in (-26, 0, 26):
                r = size * (0.94 if turn else 0.965)
                points.append((r * math.cos(a) + 0.055 * size * math.cos(a + math.radians(2.3 * turn)),
                               middle + r * math.sin(a) + 0.055 * size * math.sin(a + math.radians(2.3 * turn))))
        return points
    plate(triangle(0.52), -0.010, "signred", "border")
    plate(triangle(0.385), -0.014, "signwhite", "field")
    plate([(-(x - 49) * 0.0036, 1.585 + z * 0.0036) for x, z in CAMEL_LINE], -0.018, "signblack", "camel")
    return m


WALLS = (("a", 31, 21.0, 24.0), ("b", 32, 23.0, 18.5), ("c", 33, 19.0, 22.0))
MODELS = [("mesa_a", mountain((11, (0, 0), (118, 62), 95.0, 40.0, 420, (14, 40)))),
          ("mesa_b", mountain((12, (0, 0), (66, 50), 80.0, 32.0, 320, (12, 38)))),
          ("butte_a", mountain((13, (0, 0), (24, 18), 90.0, 26.0, 220, (12, 56)))),
          ("butte_b", mountain((14, (-30, 4), (15, 13), 75.0, 24.0, 150, (10, 40)), (15, (4, -6), (12, 15), 66.0, 24.0, 150, (10, 36)),
                               (16, (33, 5), (11, 11), 58.0, 24.0, 140, (10, 32))))]
MODELS += [("canyon_wall_" + n, canyon_piece(seed, WALL_LENGTH, lambda u, a=a, b=b: a + (b - a) * u, sink=ROW_SINK)) for n, seed, a, b in WALLS]
MODELS += [("canyon_fill", canyon_piece(32, WALL_LENGTH, lambda u: 23.0 - 4.5 * u))]  # wall b as a single piece
MODELS += [("canyon_end_" + n, canyon_piece(37, 14.0, lambda u: 20.0 - 17.0 * u ** 0.8, n == "b")) for n in "ab"]
MODELS += [("rock_arch", build_rock_arch), ("tent_a", tent(9.0, 5.0, 2.4)), ("tent_b", tent(6.0, 4.0, 2.1)), ("fireplace", build_fireplace),
           ("fort", build_fort), ("vulture", build_vulture), ("tumbleweed", build_tumbleweed),
           ("lizard_body", lizard_part([(-0.16, 0.022, 0.018, 0.035), (-0.10, 0.045, 0.028, 0.045), (0.0, 0.055, 0.034, 0.05), (0.10, 0.042, 0.028, 0.05),
                                        (0.15, 0.024, 0.02, 0.055), (0.20, 0.034, 0.022, 0.06), (0.25, 0.024, 0.015, 0.055), (0.285, 0.008, 0.007, 0.05)])),
           ("lizard_tail", lizard_part([(0.0, 0.022, 0.018, 0.0), (-0.12, 0.016, 0.013, -0.012), (-0.25, 0.009, 0.008, -0.02), (-0.38, 0.003, 0.003, -0.024)])),
           ("camel_sign", build_camel_sign)]


# --- the camel, Blender only ------------------------------------------------------------------------------------------------
def build_camel(resting=False):
    """The downloaded camel at its real size with cloth and packs. Hips at about 1.1 m, legs at x = +-0.7 (setup_materials.py)."""
    from mathutils import Vector
    from mathutils.bvhtree import BVHTree
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=CAMEL)
    new = [o for o in bpy.data.objects if o not in before]
    src = [o for o in new if o.type == "MESH"][0]
    verts = [src.matrix_world @ v.co for v in src.data.vertices]
    faces = [tuple(p.vertices) for p in src.data.polygons]
    eyes = [src.data.materials[p.material_index].name.startswith("03") for p in src.data.polygons]
    for o in new:
        bpy.data.objects.remove(o)
    low = min(v.z for v in verts)
    hump = max(v.z for v in verts if v.x < 20)            # the head stands higher and further forward
    scale = HUMP / (hump - low)
    feet = [v for v in verts if v.z < low + 3]
    mid = ((min(v.x for v in feet) + max(v.x for v in feet)) / 2, (min(v.y for v in feet) + max(v.y for v in feet)) / 2)
    verts = [Vector(((v.x - mid[0]) * scale, (v.y - mid[1]) * scale, (v.z - low) * scale)) for v in verts]
    if resting:                                           # the legs fold under the body, which sinks to the ground
        verts = [Vector((v.x + (0.35 if v.x > 0 else -0.25) * (1.0 - ease(0.2, 1.1, v.z)) * -1.0, v.y * (1.0 + 0.35 * (1.0 - ease(0.3, 1.1, v.z))),
                         0.12 * v.z if v.z < 1.05 else v.z - 0.924)) for v in verts]
    m = Mesh()
    m.smooth = True
    m.add([tuple(v) for v in verts], faces, ["dark" if eye else "coat" for eye in eyes], "body")
    drop = 0.924 if resting else 0.0
    # Cloth: rays from outside onto the back, so it lies on the hump wherever that is
    tree = BVHTree.FromPolygons(verts, faces)
    axis = Vector((0.0, 0.0, 1.35 - drop))
    grid, nu, nv = [], 14, 26
    for i in range(nu + 1):
        row = []
        for j in range(nv + 1):
            x, a = -0.55 + 1.02 * i / nu, math.radians(-104.0 + 208.0 * j / nv)
            way = Vector((0.0, math.sin(a), math.cos(a)))
            hit = tree.ray_cast(axis + Vector((x, 0, 0)) + way * 2.0, -way)[0]
            row.append(tuple((hit if hit else axis + Vector((x, 0, 0)) + way * 0.4) + way * 0.03))
        grid.append(row)

    def stripe(u, v):
        edge = min(u, 1.0 - u, v * 1.6, (1.0 - v) * 1.6)
        return "petrol" if 0.07 < edge < 0.15 else "brick"
    sheet(m, lambda u, v: grid[round(u * nu)][round(v * nv)], nu, nv, stripe, 0.015)
    for side in (-1, 1):                                  # two packs, tied over the back
        a = math.radians(78.0 * side)
        way = Vector((0.0, math.sin(a), math.cos(a)))
        hit = tree.ray_cast(axis + Vector((-0.05, 0, 0)) + way * 2.0, -way)[0] or axis + way * 0.4
        c = hit + way * 0.17
        rings = []
        for x, share in ((-0.34, 0.7), (-0.28, 0.94), (0.0, 1.0), (0.24, 0.94), (0.30, 0.7)):
            rings.append([(c.x + x, c.y + 0.16 * share * math.copysign(abs(math.cos(t)) ** 0.7, math.cos(t)),
                           c.z + 0.25 * share * math.copysign(abs(math.sin(t)) ** 0.7, math.sin(t))) for t in [6.2832 * k / 14 for k in range(14)]])
        loft(m, rings, "pack", "pack")
        for x in (-0.18, 0.12):
            add_beam(m, (c.x + x, c.y + 0.165 * side, c.z - 0.2), (c.x + x, c.y + 0.10 * side, c.z + 0.26), 0.03, 0.02, "pole", "rope")
    return m


def selftest():
    box = {}
    for name, builder in MODELS:
        m = builder()
        box[name] = m.bounds()
        for part, first, last in m.spans:
            assert m.volume(first, last) > 0, "%s: %s winds inward" % (name, part)
        assert m.tris() < 50000, (name, m.tris())
        assert builder().verts == m.verts, name + ": not the same model on every run"
    for name, size, height in (("mesa_a", (330, 225), 95), ("mesa_b", (200, 170), 80), ("butte_a", (110, 95), 90), ("butte_b", (150, 95), 75)):
        verts = dict(MODELS)[name]().verts
        # at the ground; the slope goes on below it
        ground = [v for v in verts if -3.0 < v[2] < 6.0]
        for k in (0, 1):
            across = max(v[k] for v in ground) - min(v[k] for v in ground)
            assert abs(across - size[k]) < 0.18 * size[k], (name, "xy"[k], across)
        (_, _), (_, _), (low, high) = box[name]
        assert low <= -20.0 and abs(high - height) < 4.0, (name, low, high)
        assert max(v[2] for v in verts) - height < 4.0
    for name, _, a, b in WALLS:
        (x0, x1), (y0, y1), (z0, z1) = box["canyon_wall_" + name]
        assert abs(x1 - x0 - WALL_LENGTH) < 1e-6 and y0 >= -4.001 and y1 <= 4.0 and z0 == -ROW_SINK, (name, box["canyon_wall_" + name])
        assert 17.0 < z1 < 26.0, z1
    for (x, y, z) in build_rock_arch().verts:
        assert not (abs(x) < CLEAR_WIDTH / 2 and -2.0 < z < CLEAR_HEIGHT), "the arch stands in the road: %.1f %.1f %.1f" % (x, y, z)
    (x0, x1), _, (z0, z1) = box["rock_arch"]
    assert 43 < x1 - x0 < 49 and z0 <= -3.0 and 22 < z1 < 27, box["rock_arch"]
    (_, _), (y0, y1), _ = box["vulture"]
    assert abs(y1 - y0 - 2.4) < 0.15, y1 - y0
    assert max(v for axis in box["tumbleweed"] for v in axis) <= 0.42
    print("make_desert_models selftest ok")


def everything():
    extra = [("camel", build_camel), ("camel_rest", lambda: build_camel(True))]
    if not os.path.exists(CAMEL):
        print("WL desert model: no camel, %s is missing (Scripts/fetch_assets.py)" % CAMEL)
        extra = []
    return MODELS + extra


def build_object(name, builder):
    obj = to_blender(builder(), name)
    add_uvs(obj, 4.0)
    return obj


def export(name, builder, out):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj = build_object(name, builder)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    path = os.path.join(out, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True,
                              export_cameras=False, export_lights=False)
    print("WL desert model: %s, %d triangles" % (path, sum(len(p.vertices) - 2 for p in obj.data.polygons)))


def render(out):
    os.makedirs(out, exist_ok=True)
    models = dict(everything())
    wall = [("canyon_wall_" + "abc"[i % 3], (i * 22.0 - 22.0, -12.0, 0), 0) for i in range(3)]
    views = {
        "mesas": ((60, 900, 60), (0, 0, 40), 40, [("mesa_a", (-230, 0, 0), 0), ("mesa_b", (80, 0, 0), 0), ("butte_a", (250, 0, 0), 0), ("butte_b", (400, 0, 0), 0)]),
        "mesa": ((120, 420, 12), (0, 0, 42), 28, [("mesa_a", (0, 0, 0), 0)]),
        "canyon": ((-30, 0, 2.2), (30, -5, 7), 24, wall + [("canyon_end_a", (47, -12, 0), 0), ("canyon_end_b", (-39, -12, 0), 0)]),
        "arch": ((6, 60, 2.2), (0, 0, 10), 30, [("rock_arch", (0, 0, 0), 0)]),
        "camp": ((-1, 15, 2.2), (0, 0, 1.0), 30, [("tent_a", (-4.5, -2, 0), 15), ("tent_b", (5, -1, 0), -25), ("fireplace", (0, 5, 0), 0),
                                                ("camel", (6.5, 5.5, 0), 160), ("camel_rest", (-5.5, 5.5, 0), 30)]),
        "camel": ((0.6, 6.5, 1.6), (0.3, 0, 1.1), 40, [("camel", (0, 0, 0), 0)]),
        "fort": ((16, 40, 9), (0, 0, 3), 32, [("fort", (0, 0, 0), 0)]),
        "small": ((-3.4, 1.4, 1.6), (0, 0.2, 1.0), 34, [("camel_sign", (0, 0.4, 0), 0), ("vulture", (0.6, -1.4, 1.9), 60), ("tumbleweed", (-0.6, -0.9, 0.4), 0),
                                                 ("lizard_body", (-1.6, 0.2, 0), 60), ("lizard_tail", (-1.68, 0.06, 0.04), 60)]),
    }
    for name, (camera, target, lens, objects) in views.items():
        _, cam = setup_render_scene(1300, 800, ground=4000.0)
        bpy.data.materials["WL_ground"].node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.45, 0.33, 0.24, 1.0)
        for model, where, turn in objects:
            if model in models:
                obj = build_object(model, models[model])
                obj.location, obj.rotation_euler = where, (0, 0, math.radians(turn))
        cam.data.lens = lens
        cam.data.clip_start = 0.1
        cam.location = camera
        aim(cam, target)
        bpy.context.scene.render.filepath = os.path.join(out, name + ".png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[1:]  # Blender keeps its own flags before "--", a plain python3 run has none
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Desert")
    parser.add_argument("--render", metavar="FOLDER")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
    elif args.render:
        render(args.render)
    else:
        out = os.path.join(ROOT, args.out)
        os.makedirs(out, exist_ok=True)
        for name, builder in everything():
            export(name, builder, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
