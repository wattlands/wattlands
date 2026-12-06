"""Whole city blocks from the Poly Haven facade kits (87.1).

The kits `modular_urban_apartments_facade` and `modular_factory_facade` (CC0) are walls, windows, doors and
bands on a 3 m grid, laid out side by side in one file. Each wall module spans x -3..0 m in its own frame and
faces +z (glTF, Y up); window, door and wall of a module share the same origin. A `*_corner_large_01` piece
is the left module of a side bent 90 degrees backwards, so it also covers the right module of the next side.
This script walks the four sides of a rectangular footprint, stacks the storeys and writes each building as
`<kit>/<name>_merged.gltf` through merge_gltf_parts.merge_model; import_assets.py imports it like the other
merged kits and build_maps.py scatters it in place of the old facade cubes.

Usage:
  python3 -I Scripts/make_city_buildings.py             build every block below
  python3 -I Scripts/make_city_buildings.py --selftest  placement checks, no kit needed
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from merge_gltf_parts import ROOT, merge_model  # noqa: E402

MODULE = 3.0   # the grid of both kits
STOREY = 3.0   # a wall module's height
PLINTH = 0.75  # the base course under the ground floor, the same in both kits

# Per kit: the pieces of the courses around the footprint (base under the ground floor, cornice over it,
# crown on top) and the plain wall used for corners and the roof.
KITS = {
    "modular_urban_apartments_facade": {
        "base": "base_standard_01", "base_corner": "base_corner_large_01",
        "cornice": "cornice_standard_standard_01", "cornice_corner": "cornice_standard_corner_large_01",
        "crown": "crown_standard_standard_01", "crown_corner": "crown_standard_corner_large_01",
        "wall": "wall_standard_standard_01", "corner": "wall_standard_corner_large_01",
    },
    "modular_factory_facade": {
        "base": "base_standard_standard_01", "base_corner": "base_standard_corner_large_01",
        "cornice": "cornice02_standard_standard_01", "cornice_corner": "cornice02_standard_corner_large_01",
        "crown": "crown_standard_standard_01", "crown_corner": "crown_standard_corner_large_01",
        "wall": "wall_standard_standard_01", "corner": "wall_standard_corner_large_01",
    },
}

# name: kit, modules along the street (front) and in depth, storeys, the window module per storey row
# (ground, middle, top: wall piece and window piece share the suffix), and the ground floor of the front and
# back: a letter per module between the corners, W window, D door (its own module name).
BLOCKS = {
    "city_apartments_a": {
        "kit": "modular_urban_apartments_facade", "size": (6, 4), "storeys": 5,
        "rows": ("centered_large_01", "centered_large_02", "centered_large_03"),
        "door": "centered_large_01", "ground": "WDWW",
    },
    "city_apartments_b": {
        "kit": "modular_urban_apartments_facade", "size": (5, 4), "storeys": 6,
        "rows": ("centered_double_01", "centered_double_02", "centered_double_03"),
        "door": "centered_small_01", "ground": "WDW",
    },
    "city_apartments_c": {
        "kit": "modular_urban_apartments_facade", "size": (4, 4), "storeys": 4,
        "rows": ("offset_small_01", "offset_small_03", "offset_small_05"),
        "door": "offset_small_01", "ground": "DW",
    },
    "city_apartments_d": {
        "kit": "modular_urban_apartments_facade", "size": (7, 5), "storeys": 8,
        "rows": ("centered_small_01", "centered_small_02", "centered_small_03"),
        "door": "centered_large_01", "ground": "WWDWW",
    },
    "city_factory_a": {
        "kit": "modular_factory_facade", "size": (8, 5), "storeys": 4,
        "rows": ("centered_large_01", "centered_large_02", "centered_large_03"),
        "door": "recessed_large_01", "ground": "WWDWWW",
    },
    "city_factory_b": {
        "kit": "modular_factory_facade", "size": (6, 4), "storeys": 5,
        "rows": ("tall_large_01", "tall_large_02", "tall_large_04"),
        "door": "recessed_small_01", "ground": "WDWW",
    },
    # 95.1: more silhouettes so a street of blocks is not one shape repeated — a small, low corner house, a
    # narrow works block and two apartment houses with window patterns and heights of their own
    "city_apartments_e": {
        "kit": "modular_urban_apartments_facade", "size": (3, 3), "storeys": 3,
        "rows": ("centered_small_01", "centered_small_02", "centered_small_03"),
        "door": "centered_small_01", "ground": "D",
    },
    "city_apartments_f": {
        "kit": "modular_urban_apartments_facade", "size": (7, 4), "storeys": 7,
        "rows": ("angled_large_01", "angled_large_02", "angled_small_02"),
        "door": "centered_small_02", "ground": "WWDWW",
    },
    "city_apartments_g": {
        "kit": "modular_urban_apartments_facade", "size": (4, 5), "storeys": 4,
        "rows": ("offset_small_02", "offset_small_04", "offset_small_06"),
        "door": "offset_small_02", "ground": "WD",
    },
    "city_factory_c": {
        "kit": "modular_factory_facade", "size": (4, 4), "storeys": 7,
        "rows": ("tall_large_01", "tall_large_02", "tall_large_04"),
        "door": "recessed_small_01", "ground": "WD",
    },
}


def yaw(degrees):
    """Quaternion (x, y, z, w) of a turn about the up axis."""
    half = math.radians(degrees) * 0.5
    return [0.0, math.sin(half), 0.0, math.cos(half)]


def sides(width, depth):
    """The four sides of a footprint x 0..width, z -depth..0, walked so each side's left end is the next
    side's right end: (right end, direction to the left end, yaw that turns +z to the side's outward normal,
    module count)."""
    nw, nd = int(round(width / MODULE)), int(round(depth / MODULE))
    return [((width, 0.0), (-1.0, 0.0), 0.0, nw),        # front, faces +z
            ((0.0, 0.0), (0.0, -1.0), -90.0, nd),        # left, faces -x
            ((0.0, -depth), (1.0, 0.0), 180.0, nw),      # back, faces -z
            ((width, -depth), (0.0, 1.0), 90.0, nd)]     # right, faces +x


def ring(width, depth, y, straight, corner):
    """One horizontal course around the footprint: the corner piece on each side's leftmost module (which also
    covers the next side's first one) and between the corners `straight`, a piece name or a function
    (side, module) -> piece name."""
    out = []
    for side, ((px, pz), (dx, dz), turn, count) in enumerate(sides(width, depth)):
        for i in range(1, count):
            piece = corner if i == count - 1 else (straight(side, i) if callable(straight) else straight)
            out.append((piece, {"translation": [px + dx * MODULE * i, y, pz + dz * MODULE * i],
                                "rotation": yaw(turn)}))
    return out


def block(spec):
    """The placed kit pieces of one building."""
    kit = KITS[spec["kit"]]
    nw, nd = spec["size"]
    width, depth = nw * MODULE, nd * MODULE
    storeys = spec["storeys"]
    floor0 = PLINTH
    parts = ring(width, depth, 0.0, kit["base"], kit["base_corner"])

    def ground(side, i):
        if side in (0, 2) and 1 <= i <= len(spec["ground"]) and spec["ground"][i - 1] == "D":
            return "door"
        return None

    for storey in range(storeys):
        row = spec["rows"][0 if storey == 0 else (2 if storey == storeys - 1 else 1)]
        y = floor0 + storey * STOREY

        def pick(side, i, storey=storey, row=row):
            if storey == 0 and ground(side, i):
                return "wall_door_" + spec["door"]
            return "wall_window_" + row

        walls = ring(width, depth, y, pick, kit["corner"])
        parts += walls
        for piece, placement in walls:
            if piece.startswith("wall_door_"):
                parts.append(("door_" + piece[len("wall_door_"):], placement))
            elif piece.startswith("wall_window_"):
                parts.append(("window_" + piece[len("wall_window_"):], placement))
    top = floor0 + storeys * STOREY
    parts += ring(width, depth, floor0 + STOREY, kit["cornice"], kit["cornice_corner"])
    parts += ring(width, depth, top, kit["crown"], kit["crown_corner"])
    # Flat roof under the crown: wall planes laid down (+z turned to +y), one per grid cell.
    # ponytail: the facade's own wall texture as roof; a roof material once a camera looks down on the city
    flat = [math.sin(math.radians(-45.0)), 0.0, 0.0, math.cos(math.radians(-45.0))]
    for i in range(nw):
        for j in range(nd):
            parts.append((kit["wall"], {"translation": [MODULE * (i + 1), top + 0.3, -MODULE * j], "rotation": flat}))
    return parts


def selftest():
    # Each side starts where the previous one ended, and the loop closes
    s = sides(18.0, 12.0)
    for k in range(4):
        (px, pz), (dx, dz), _, count = s[k]
        end = (px + dx * MODULE * count, pz + dz * MODULE * count)
        assert end == s[(k + 1) % 4][0], (k, end)
    # The yaw turns the module's +z normal outward: front +z, left -x, back -z, right +x
    for (_, _, turn, _), normal in zip(s, ((0, 1), (-1, 0), (0, -1), (1, 0))):
        q = yaw(turn)
        # rotate (0, 0, 1) by q about y: (sin(2a), cos(2a)) with a the half angle
        x, z = 2 * q[1] * q[3], 1 - 2 * q[1] * q[1]
        assert abs(x - normal[0]) < 1e-9 and abs(z - normal[1]) < 1e-9, (turn, x, z)
    # A 6 x 4 course: 4 corners, 5 + 3 + 5 + 3 straight pieces minus nothing (first module is the corner's)
    course = ring(18.0, 12.0, 0.0, "s", "c")
    assert sum(p == "c" for p, _ in course) == 4 and sum(p == "s" for p, _ in course) == 4 + 2 + 4 + 2, course
    # The ground-floor string has one letter per module between the corners
    for name, spec in BLOCKS.items():
        assert len(spec["ground"]) == spec["size"][0] - 2, (name, spec["ground"])
    print("make_city_buildings selftest ok")


def main(argv):
    if "--selftest" in argv:
        selftest()
        return 0
    for name, spec in BLOCKS.items():
        folder = os.path.join(ROOT, spec["kit"])
        if not os.path.exists(os.path.join(folder, spec["kit"] + ".gltf")):
            print("skip %s: %s not downloaded" % (name, spec["kit"]))
            continue
        parts = block(spec)
        low, high = merge_model(folder, spec["kit"], name + "_merged", parts)
        print("%s: %d pieces, %.1f x %.1f x %.1f m" % (name, len(parts), high[0] - low[0], high[2] - low[2],
                                                       high[1] - low[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
