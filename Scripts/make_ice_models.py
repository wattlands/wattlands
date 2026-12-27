"""Snow banks, frozen waterfall and fishing camp of the Ice world (118.2). All own work.

Real size in metres, ground at z 0, front +Y like every model of make_sella_models.py:
  snow_bank_a/b/c  4 m of ploughed snow along X, 1.1 m deep, 0.35 / 0.45 / 0.6 m high. Laid every 3.7 m as a closed run
                   (build_maps.py), so the low ends overlap by 0.3 m; it reaches 0.3 m below its pivot into the verge
  frozen_fall      wall of 40 ice columns with icicles and a foot of ice, 14 m wide and 18 m high
  fishing_hut      plank hut on runners with stove pipe and one lit window, 2.4 x 2.0 x 2.1 m
  sled             1.8 m cargo sled
  ice_hole         hole in the ice with a rim of snow, a rod on its stand
  pennant          3.2 m pole with a red pennant

No file carries a texture: ice_model_materials() in setup_materials.py sets snow, ice, planks and the lit pane.

Usage (headless):
  blender -b --python Scripts/make_ice_models.py -- --out RawAssets/Models/Ice
  blender -b --python Scripts/make_ice_models.py -- --render <folder>       # pictures only
  python3 -I Scripts/make_ice_models.py --selftest                          # geometry only, no Blender needed
"""
import argparse
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_landmarks import ROOT, add_beam, add_block, add_uvs  # noqa: E402
from make_sella_models import MATERIALS, Mesh, add_cone, add_cylinder, bpy, setup_render_scene, to_blender  # noqa: E402

MATERIALS.update(snowbank=((0.75, 0.83, 0.89), 0.8), ice=((0.30, 0.50, 0.62), 0.3), planks=((0.24, 0.15, 0.09), 0.85),
                 pane=((0.02, 0.03, 0.04), 0.12), hole=((0.01, 0.02, 0.03), 0.1), iron=((0.05, 0.05, 0.055), 0.6),
                 canvas=((0.10, 0.16, 0.22), 0.9), pennant_red=((0.55, 0.04, 0.03), 0.8))

BANK_LENGTH, BANK_DEPTH, BANK_STEP, BANK_SINK = 4.0, 1.1, 3.7, 0.3
FALL_WIDTH, FALL_HEIGHT, COLUMNS = 14.0, 18.0, 40


def loft(mesh, rings, mat, part):
    """Closed body through rings of equally many points, capped at both ends and wound outward."""
    n = len(rings[0])
    faces = [(k * n + i, k * n + (i + 1) % n, (k + 1) * n + (i + 1) % n, (k + 1) * n + i)
             for k in range(len(rings) - 1) for i in range(n)]
    faces += [tuple(reversed(range(n))), tuple((len(rings) - 1) * n + i for i in range(n))]
    verts = [p for ring in rings for p in ring]
    probe = Mesh()
    probe.add(verts, faces, mat)
    if probe.volume(0, len(faces)) < 0:
        faces = [tuple(reversed(f)) for f in faces]
    mesh.add(verts, faces, mat, part)


def snow_bank(height, seed):
    def build():
        m = Mesh()
        m.smooth = True
        rng = random.Random(seed)
        lumps = [(rng.uniform(0.7, 2.6), rng.uniform(0, 6.28), rng.uniform(0.05, 0.12)) for _ in range(4)]
        across, stations = 10, 20
        rings = []
        for k in range(stations + 1):
            x = BANK_LENGTH * (k / stations - 0.5)
            end = min(1.0, (BANK_LENGTH / 2 - abs(x)) / 0.6)
            # the ends run lower and narrower into the next piece, never down to nothing: the run stays closed
            taper = 0.7 + 0.3 * end * end * (3 - 2 * end)
            top = height * taper * (0.86 + sum(a * math.sin(f * 2 * math.pi * x / BANK_LENGTH * 1.5 + p) for f, p, a in lumps))
            ring = [(x, -BANK_DEPTH / 2 * taper, -BANK_SINK)]
            for j in range(across + 1):
                a = math.pi * j / across
                bump = 1.0 + (rng.uniform(-0.05, 0.05) if 0 < j < across else 0.0)
                ring.append((x, -math.cos(a) * BANK_DEPTH / 2 * taper, max(0.0, math.sin(a)) ** 0.8 * min(top, height) * bump))
            ring.append((x, BANK_DEPTH / 2 * taper, -BANK_SINK))
            rings.append(ring)
        loft(m, rings, "snowbank", "bank")
        return m
    return build


def build_frozen_fall():
    m = Mesh()
    m.smooth = True
    rng = random.Random(118)

    def column(x, y, z0, z1, radius, part, sharp=False):
        """An uneven column; sharp: an icicle that hangs from z1 and ends in a point at z0."""
        levels, sides = (6 if sharp else 13), 8
        beat, shift = rng.uniform(1.6, 3.4), rng.uniform(0, 6.28)
        rings = []
        for k in range(levels + 1):
            t = k / levels
            r = radius * (max(0.04, t ** 0.8) if sharp else 0.82 + 0.22 * math.sin(beat * 2 * math.pi * t + shift) + 0.5 * (1 - t) ** 4)
            rings.append([(x + r * math.cos(2 * math.pi * i / sides) + (0 if sharp else 0.12 * math.sin(3 * t + shift)),
                           y + r * 0.8 * math.sin(2 * math.pi * i / sides), z0 + (z1 - z0) * t) for i in range(sides)])
        loft(m, rings, "ice", part)

    # a wall behind the columns, so no light falls through between them
    add_block(m, -FALL_WIDTH / 2 + 0.8, FALL_WIDTH / 2 - 0.8, -1.2, -0.3, -1.0, FALL_HEIGHT - 3.6, "ice", "wall")
    for i in range(COLUMNS):
        u = (i + 0.5) / COLUMNS * 2 - 1
        x = u * (FALL_WIDTH / 2 - 0.5) + rng.uniform(-0.12, 0.12)
        front = 0.9 * (1 - u * u) + rng.uniform(-0.35, 0.35)       # it bulges in the middle
        broken = rng.random() < 0.2                                 # one in five hangs free and ends in a point
        foot = rng.uniform(5.0, 11.0) if broken else -1.0
        top = FALL_HEIGHT - rng.uniform(0.2, 1.6) - 1.5 * u * u
        column(x, front - 0.3, foot, top, rng.uniform(0.28, 0.5), "column", broken)
    for i in range(46):
        x = rng.uniform(-FALL_WIDTH / 2 + 0.6, FALL_WIDTH / 2 - 0.6)
        z = rng.choice((FALL_HEIGHT - 1.6, 12.5, 8.0)) + rng.uniform(-0.8, 0.8)
        column(x, 0.75 * (1 - (2 * x / FALL_WIDTH) ** 2) + 0.35, z - rng.uniform(1.0, 2.8), z, rng.uniform(0.08, 0.16), "icicle", True)
    for i in range(9):                                             # the spray froze to humps at the foot
        x = -FALL_WIDTH / 2 + 1.4 + i * 1.4
        r = rng.uniform(1.0, 1.7)
        rings = [[(x + r * math.cos(a) * math.cos(b), 0.9 + r * math.cos(a) * math.sin(b), -0.5 + 1.1 * r * math.sin(a))
                  for b in (2 * math.pi * s / 12 for s in range(12))] for a in (0.0, 0.35, 0.7, 1.05, 1.4)]
        loft(m, rings, "ice", "foot")
    return m


def build_fishing_hut():
    m = Mesh()
    w, d, floor, eaves, ridge = 1.2, 1.0, 0.18, 1.6, 2.1
    for y in (-0.7, 0.7):                                          # it is towed onto the ice on two runners
        add_block(m, -1.45, 1.45, y - 0.06, y + 0.06, -0.03, floor, "planks", "runner")
    add_block(m, -w, w, -d, d, floor, floor + 0.08, "planks", "floor")
    # upright boards of uneven depth on all four walls, gables in the end walls (ridge along Y)
    boards = 12
    for i in range(boards):
        x0, x1 = -w + 2 * w * i / boards, -w + 2 * w * (i + 1) / boards - 0.015
        top = eaves + (ridge - eaves) * (1 - abs(x0 + x1) / 2 / w) - 0.04
        for s in (-1, 1):
            out = d + 0.01 + 0.012 * (i % 3)  # clear of the floor's edge, no shared faces
            add_block(m, x0, x1, *sorted((s * (d - 0.05), s * out)), floor, top, "planks", "wall")
    for i in range(10):
        y0, y1 = -d + 0.2 * i, -d + 0.2 * (i + 1) - 0.015
        for s in (-1, 1):
            add_block(m, *sorted((s * (w - 0.05), s * (w + 0.01 + 0.012 * (i % 3)))), y0, y1, floor, eaves, "planks", "wall")
    # door and window in the front (+Y)
    add_block(m, -0.95, -0.25, d, d + 0.07, floor + 0.05, 1.62, "canvas", "door")
    add_block(m, -0.36, -0.31, d + 0.07, d + 0.11, 0.85, 1.0, "iron", "handle")
    add_block(m, 0.2, 0.8, d + 0.03, d + 0.055, 0.95, 1.4, "pane", "pane")
    for x0, x1, z0, z1 in ((0.14, 0.86, 0.88, 0.95), (0.14, 0.86, 1.4, 1.47), (0.14, 0.2, 0.95, 1.4), (0.8, 0.86, 0.95, 1.4),
                           (0.48, 0.52, 0.95, 1.4)):
        add_block(m, x0, x1, d, d + 0.08, z0, z1, "planks", "frame")
    # roof of two slabs with snow on it
    for s in (-1, 1):
        for low, thick, mat, part, reach in ((0.0, 0.05, "planks", "roof", 0.2), (0.05, 0.13, "snowbank", "roof_snow", 0.17)):
            run = w + reach
            fall = (ridge - eaves) / w
            section = [(0.0, ridge + low), (0.0, ridge + low + thick), (s * run, ridge - fall * run + low + thick),
                       (s * run, ridge - fall * run + low)]
            loft(m, [[(x, y, z) for x, z in section] for y in (-d - reach, d + reach)], mat, part)
    add_cylinder(m, (0.65, -0.5, 1.7), 0.06, 0.85, 10, "iron", "pipe")
    add_cone(m, (0.65, -0.5, 2.55), 0.12, 0.1, 10, "iron", "pipe")
    return m


def build_sled():
    m = Mesh()
    for y in (-0.28, 0.28):
        track = [(-0.95, 0.04), (0.6, 0.04), (0.78, 0.1), (0.88, 0.22), (0.9, 0.36)]  # turned up at the front (+X)
        for (x0, z0), (x1, z1) in zip(track, track[1:]):
            add_beam(m, (x0, y, z0), (x1, y, z1), 0.05, 0.05, "planks", "runner")
        for x in (-0.7, 0.0, 0.55):
            add_block(m, x - 0.025, x + 0.025, y - 0.025, y + 0.025, 0.04, 0.3, "planks", "post")
        add_beam(m, (-0.8, y, 0.04), (-0.95, y, 0.95), 0.04, 0.04, "planks", "handle")
    add_beam(m, (-0.95, -0.3, 0.95), (-0.95, 0.3, 0.95), 0.04, 0.04, "planks", "handle")
    for i in range(5):
        y = -0.24 + 0.12 * i
        add_block(m, -0.8, 0.86, y - 0.045, y + 0.045, 0.3, 0.325, "planks", "deck")
    add_block(m, -0.6, 0.35, -0.24, 0.24, 0.325, 0.62, "canvas", "load")
    for x in (-0.35, 0.1):
        add_block(m, x - 0.02, x + 0.02, -0.25, 0.25, 0.3, 0.632, "iron", "strap")
    return m


def build_ice_hole():
    m = Mesh()
    rng = random.Random(7)
    add_cylinder(m, (0, 0, -0.05), 0.27, 0.07, 20, "hole", "water")  # 2 cm over the lake, which has no hole
    # rim of dug-out snow: a ring of overlapping lumps
    for i in range(14):
        a = 2 * math.pi * i / 14
        r = rng.uniform(0.09, 0.15)
        cx, cy = 0.36 * math.cos(a), 0.36 * math.sin(a)
        loft(m, [[(cx + r * math.cos(b) * math.cos(c), cy + r * math.cos(b) * math.sin(c), -0.03 + r * math.sin(b))
                  for c in (2 * math.pi * s / 8 for s in range(8))] for b in (0.0, 0.5, 1.0, 1.4)], "snowbank", "rim")
    add_beam(m, (0.62, 0.1, -0.03), (0.52, 0.0, 0.42), 0.025, 0.025, "planks", "stand")
    add_beam(m, (0.62, -0.1, -0.03), (0.52, 0.0, 0.42), 0.025, 0.025, "planks", "stand")
    add_beam(m, (0.95, 0.0, 0.25), (0.05, 0.0, 0.62), 0.018, 0.018, "iron", "rod")
    add_beam(m, (0.05, 0.0, 0.62), (0.05, 0.0, 0.02), 0.005, 0.005, "iron", "line")
    return m


def build_pennant():
    m = Mesh()
    add_cylinder(m, (0, 0, -0.1), 0.03, 3.3, 8, "planks", "pole")
    # a wedge 1.5 cm thick, so it has two sides without a two-sided cloth material
    loft(m, [[(0.03, y, 3.15), (0.9, y, 2.93), (0.03, y, 2.7)] for y in (-0.008, 0.008)], "pennant_red", "flag")
    return m


MODELS = (("snow_bank_a", snow_bank(0.35, 11)), ("snow_bank_b", snow_bank(0.45, 23)), ("snow_bank_c", snow_bank(0.6, 37)),
          ("frozen_fall", build_frozen_fall), ("fishing_hut", build_fishing_hut), ("sled", build_sled),
          ("ice_hole", build_ice_hole), ("pennant", build_pennant))


def selftest():
    box = {}
    for name, builder in MODELS:
        m = builder()
        box[name] = m.bounds()
        for part, first, last in m.spans:
            assert m.volume(first, last) > 0, "%s: %s winds inward" % (name, part)
        assert m.tris() < 20000, (name, m.tris())
        assert builder().verts == m.verts, name + ": not the same model on every run"
    for name, height in (("snow_bank_a", 0.35), ("snow_bank_b", 0.45), ("snow_bank_c", 0.6)):
        (x0, x1), (y0, y1), (z0, z1) = box[name]
        assert abs(x1 - x0 - BANK_LENGTH) < 1e-6 and y1 - y0 <= BANK_DEPTH + 1e-6, (name, box[name])
        assert 0.75 * height < z1 < 1.1 * height and abs(z0 + BANK_SINK) < 1e-6, (name, z0, z1)
        verts = dict(MODELS)[name]().verts
        at_end = max(v[2] for v in verts if v[0] > BANK_LENGTH / 2 - 0.01)
        assert at_end > 0.3 * height, name + ": the run would open at the ends"
    assert BANK_LENGTH - BANK_STEP > 0.25
    # The step is the spacing of the run in build_maps.py
    with open(os.path.join(ROOT, "Scripts", "build_maps.py"), encoding="utf-8") as f:
        assert "SNOW_BANK_STEP_M = %.1f" % BANK_STEP in f.read(), "build_maps.py lays the banks at another step"
    (x0, x1), _, (_, top) = box["frozen_fall"]
    assert abs(x1 - x0 - FALL_WIDTH) < 1.0 and abs(top - FALL_HEIGHT) < 0.5, box["frozen_fall"]
    print("make_ice_models selftest ok")


def build_object(name, builder):
    obj = to_blender(builder(), name)
    add_uvs(obj, 1.5)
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
    print("WL ice model: %s, %d triangles" % (path, sum(len(p.vertices) - 2 for p in obj.data.polygons)))


def render(out):
    from mathutils import Vector
    os.makedirs(out, exist_ok=True)
    models = dict(MODELS)
    run = [(("snow_bank_a", "snow_bank_b", "snow_bank_c")[i % 3], (i * BANK_STEP - 9.0, 0, 0)) for i in range(6)]
    views = {"banks": ((-6, 7, 1.6), (0, 0, 0.2), 28, run),
             "fall": ((-9, 26, 1.7), (0, 0, 8.5), 28, [("frozen_fall", (0, 0, 0))]),
             "camp": ((-3.2, 5.6, 1.7), (0.6, 0.6, 0.8), 30, [("fishing_hut", (0, 0, 0)), ("sled", (2.3, 1.2, 0)),
                                                            ("ice_hole", (-0.4, 2.6, 0)), ("pennant", (-2.0, 0.2, 0))])}
    for name, (camera, target, lens, objects) in views.items():
        setup_render_scene(1300, 900, ground=400.0)
        for model, where in objects:
            build_object(model, models[model]).location = where
        data = bpy.data.cameras.new("cam")
        data.lens = lens
        cam = bpy.data.objects.new("cam", data)
        cam.location = camera
        cam.rotation_euler = (Vector(target) - Vector(camera)).to_track_quat("-Z", "Y").to_euler()
        bpy.context.scene.collection.objects.link(cam)
        bpy.context.scene.camera = cam
        bpy.context.scene.render.filepath = os.path.join(out, name + ".png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[1:]  # Blender keeps its own flags before "--", a plain python3 run has none
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Ice")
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
        for name, builder in MODELS:
            export(name, builder, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
