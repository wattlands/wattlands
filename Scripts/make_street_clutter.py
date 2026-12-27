"""Street clutter for the city (95.4): a bike rack, a wheeled refuse container and a small playground.

Three things the front yards of the residential district were missing. Every model stands on its ground
plane, metres, X across the street front, Y towards the street, origin in the middle of the footprint — the
same convention as the Sella and village sets (`make_sella_models.py` supplies the builders and palette).

  bike_rack         1.90 x 0.45 x 0.85 m  two steel rails with four U hoops
  dumpster          1.27 x 1.01 x 1.30 m  two-wheeled container, green body, steel lid and handle
  playground_corner 3.60 x 1.70 x 1.10 m  sandbox with a seesaw beside it
  guard_rail        4.00 x 0.20 x 0.75 m  120.1: W-beam on one post, the piece of every guard rail (AWLRoad::AddGuardRail);
                                          front +Y, beam centred over the origin, the post 0.9 m into the ground

Usage (headless):
  blender -b --python Scripts/make_street_clutter.py -- --out RawAssets/Models/StreetClutter
  python3 -I Scripts/make_street_clutter.py --selftest      # geometry only, no Blender needed
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_sella_models import MATERIALS, Mesh, add_box, add_cylinder, bpy, export  # noqa: E402

# 95.4: colours the Sella palette does not carry — sand, playground plastics, stainless steel
MATERIALS.update(sand=((0.86, 0.76, 0.55), 0.95),
                 plastic_green=((0.07, 0.15, 0.08), 0.55),
                 steel=((0.55, 0.56, 0.58), 0.30),
                 paint_red=((0.52, 0.06, 0.05), 0.45),
                 paint_petrol=((0.0, 0.15, 0.19), 0.45))

TUBE_R = 0.025      # the rack's steel tube
RACK_W, RACK_D = 1.9, 0.45
RACK_H = 0.80


def add_hoop(mesh, x, width, height, z0=TUBE_R, mat="steel", r=TUBE_R):
    """One U of the rack across its depth: two uprights and the cross bar, in the Y-Z plane. The uprights
    land on the two rails (width = rail spacing), so the hoops stand on the rack and not beside it."""
    for dy in (-width / 2.0, width / 2.0):
        add_cylinder(mesh, (x, dy, z0), r, height, 8, mat)
    add_cylinder(mesh, (x, -width / 2.0, z0 + height), r, width, 8, mat, axis="y")


def build_bike_rack(variant=None):
    m = Mesh()
    # Two rails along the length; the hoops stand on them. The scatter sinks every piece 5 cm into the ground,
    # so the rails end up flush with the surface and the hoops are what shows: no concrete base needed
    rail = RACK_D / 2.0 - TUBE_R
    for y in (-rail, rail):
        add_cylinder(m, (-RACK_W / 2.0, y, TUBE_R), TUBE_R, RACK_W, 8, "steel", axis="x")
    for x in (-0.72, -0.24, 0.24, 0.72):
        add_hoop(m, x, 2.0 * rail, RACK_H)
    return m


def build_dumpster(variant=None):
    m = Mesh()
    WHEEL_R, SKID = 0.10, 0.195
    # Two wheels at the back (opposite the handle), axle across the width; the body rests on them and its
    # front skirt runs down to the ground, like a real two-wheeled container tipped up on its front edge
    for x in (-0.42, 0.42):
        # Centre at radius * cos(pi/sides): the lowest vertex of the prism touches the ground exactly
        add_cylinder(m, (x - 0.04, -0.30, WHEEL_R * math.cos(math.pi / 10)), WHEEL_R, 0.08, 10, "rubber",
                     axis="x")
    add_box(m, (0.0, 0.0, SKID + 0.50), (1.25, 0.90, 1.00), "plastic_green")   # body on the wheels
    add_box(m, (0.0, 0.32, SKID / 2.0), (1.25, 0.26, SKID), "plastic_green")   # front skirt down to the ground
    add_box(m, (0.0, 0.0, SKID + 1.00 + 0.05), (1.27, 0.94, 0.10), "steel")    # lid, a hand's width over the rim
    add_box(m, (0.0, 0.49, SKID + 0.92), (1.05, 0.08, 0.09), "steel")          # handle bar on the front (+Y)
    return centre(m)


def centre(mesh):
    """Moves the geometry onto the footprint centre: the scatter places a piece by its pivot, and a seesaw
    hanging 1 m to one side would put half of it inside a house."""
    xs = [v[0] for v in mesh.verts]
    ys = [v[1] for v in mesh.verts]
    dx, dy = -(min(xs) + max(xs)) / 2.0, -(min(ys) + max(ys)) / 2.0
    mesh.verts = [(x + dx, y + dy, z) for x, y, z in mesh.verts]
    return mesh


def build_playground(variant=None):
    m = Mesh()
    # Sandbox: four boards, a hand's width wide and 22 cm high, sand inside. Kept at 1.5 m so the whole
    # corner stays 1.7 m deep: the yard strip in front of the houses is only ~3 m wide
    half, board, height = 0.75, 0.10, 0.22
    for sx in (-1.0, 1.0):
        add_box(m, (sx * (half + board / 2.0), 0.0, height / 2.0), (board, 2 * half + board, height), "wood_mid")
        add_box(m, (0.0, sx * (half + board / 2.0), height / 2.0), (2 * half + board, board, height), "wood_mid")
    add_box(m, (0.0, 0.0, height - 0.05), (2 * half, 2 * half, 0.06), "sand")
    # Seesaw beside it: post, plank at rest, two handle bars
    cx = half + board + 0.95
    add_box(m, (cx, 0.0, 0.35), (0.16, 0.16, 0.70), "wood_dark")
    add_box(m, (cx, 0.0, 0.74), (1.90, 0.26, 0.08), "paint_red")
    for dy in (-0.85, 0.85):
        add_cylinder(m, (cx + dy, 0.0, 0.78), 0.022, 0.32, 6, "steel")
    add_box(m, (cx + 0.81, 0.0, 0.81), (0.28, 0.28, 0.06), "paint_petrol")  # seat on the plank end
    return centre(m)


RAIL_LENGTH, RAIL_TOP = 4.0, 0.75


def build_guard_rail(variant=None):
    m = Mesh()
    # The W of the beam, 31 cm high and 8 cm deep with two ridges towards the road, as a 4 mm sheet with both faces. The
    # ends stay open: the next piece begins there
    profile = [(0.0, 0.0), (0.04, -0.05), (0.04, -0.095), (-0.04, -0.155), (0.04, -0.215), (0.04, -0.26), (0.0, -0.31)]
    ring = [(y, RAIL_TOP + z) for y, z in profile] + [(y - 0.004, RAIL_TOP + z) for y, z in reversed(profile)]
    n, half = len(ring), RAIL_LENGTH / 2.0
    m.add([(x, y, z) for x in (-half, half) for y, z in ring],
          [(i, n + i, n + (i + 1) % n, (i + 1) % n) for i in range(n)], "steel", "beam")
    # C-post behind the beam, a hand below its top edge
    add_box(m, (0.0, -0.104, -0.10), (0.06, 0.12, 1.60), "steel", "post")
    return m


MODELS = (("bike_rack", build_bike_rack), ("dumpster", build_dumpster),
          ("playground_corner", build_playground), ("guard_rail", build_guard_rail))


def selftest():
    for name, builder in MODELS:
        m = builder()
        xs = [v[0] for v in m.verts]
        ys = [v[1] for v in m.verts]
        zs = [v[2] for v in m.verts]
        assert len(m.faces) > 0, name
        assert set(m.mats) <= set(MATERIALS), "%s: unknown material %s" % (
            name, sorted(set(m.mats) - set(MATERIALS)))
        if name == "guard_rail":  # not scattered: the road lays the pieces end to end
            assert abs(max(xs) - 2.0) < 1e-6 and abs(min(xs) + 2.0) < 1e-6, "guard_rail is not 4 m long about its middle"
            assert abs(max(zs) - RAIL_TOP) < 1e-6 and abs(min(zs) + 0.9) < 1e-6 and m.tris() < 150, "guard_rail height"
            assert m.volume(*m.spans[0][1:]) > 0, "guard_rail winds inward"
            continue
        # Pivot in the middle of the footprint: the scatter places by the pivot
        assert abs((min(xs) + max(xs)) / 2.0) < 1e-6, "%s is not centred in X" % name
        assert abs((min(ys) + max(ys)) / 2.0) < 1e-6, "%s is not centred in Y" % name
        assert min(zs) >= -1e-6, "%s dips below the ground plane" % name
        assert abs(min(zs)) < 1e-6, "%s does not stand on the ground" % name
        print("make_street_clutter: %-18s %5.2f x %5.2f x %5.2f m, %d faces" % (
            name, max(xs) - min(xs), max(ys) - min(ys), max(zs), len(m.faces)))
    print("make_street_clutter selftest ok")


def main():
    argv = sys.argv[1:]  # Blender keeps its own flags before "--", a plain python3 run has none
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/StreetClutter")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
        return 0
    out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), args.out)
    os.makedirs(out, exist_ok=True)
    for name, builder in MODELS:
        export({"name": name}, out, builder=builder, label="WL street clutter:")
    return 0


if __name__ == "__main__":
    sys.exit(main())
