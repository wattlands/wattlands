"""Whole city blocks from the Poly Haven facade kits (87.1).

The kits `modular_urban_apartments_facade` and `modular_factory_facade` (CC0) are walls, windows, doors and
bands on a 3 m grid, laid out side by side in one file. Each wall module spans x -3..0 m in its own frame and
faces +z (glTF, Y up); window, door and wall of a module share the same origin. A `*_corner_large_01` piece
is the left module of a side bent 90 degrees backwards, so it also covers the right module of the next side.
This script walks the four sides of a rectangular footprint, stacks the storeys and writes each building as
`<kit>/<name>_merged.gltf` through merge_gltf_parts.merge_model; import_assets.py imports it like the other
merged kits and build_maps.py scatters it in place of the old facade cubes.

113.3: flatten() removes the grid of tiny triangles from the plain walls (a tenth of the triangles is left, the look is the
same), the roof is one sheet with units, vents and water tanks on it, the brick blocks carry fire escapes, and
every block with "shops" is built a second time as <name>_shops with a street front of shops. Shop windows, signs, shutters
and awnings lie in one atlas (make_shop_signs.py); its layout stands here, because this file needs no Pillow and
setup_materials.py imports it inside the editor.

Usage:
  python3 -I Scripts/make_city_buildings.py             build every block below
  python3 -I Scripts/make_city_buildings.py --selftest  placement checks, no kit needed
"""
import math
import os
import random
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
# 113.3: "shops", the street front of the _shops version from left to right as the rider sees it: ("H",) is the house's own
# door, else a letter per module (W window, D door, S shutter down, G and g the two with graffiti), the sign, the
# colour of the frame and the awning. "roof": what stands on it (S stair head, U cooling unit, V vents, T water tank).
# "escape": fire escapes on the front and the back.
BLOCKS = {
    "city_apartments_a": {
        "kit": "modular_urban_apartments_facade", "size": (6, 4), "storeys": 5,
        "rows": ("centered_large_01", "centered_large_02", "centered_large_03"),
        "door": "centered_large_01", "ground": "WDWW",
        "shops": [("WD", "baker", "red", "stripe_red"), ("H",), ("WDW", "cafe", "green", "stripe_green")],
        "roof": "SUV",
    },
    "city_apartments_b": {
        "kit": "modular_urban_apartments_facade", "size": (5, 4), "storeys": 6,
        "rows": ("centered_double_01", "centered_double_02", "centered_double_03"),
        "door": "centered_small_01", "ground": "WDW",
        "shops": [("DW", "books", "navy", None), ("H",), ("WD", "flowers", "green", "stripe_petrol")],
        "roof": "SVU",
    },
    "city_apartments_c": {
        "kit": "modular_urban_apartments_facade", "size": (4, 4), "storeys": 4,
        "rows": ("offset_small_01", "offset_small_03", "offset_small_05"),
        "door": "offset_small_01", "ground": "DW",
        "shops": [("WD", "bikes", "charcoal", "stripe_navy"), ("H",), ("D", "records", "red", None)],
        "roof": "UV",
    },
    "city_apartments_d": {
        "kit": "modular_urban_apartments_facade", "size": (7, 5), "storeys": 8,
        "rows": ("centered_small_01", "centered_small_02", "centered_small_03"),
        "door": "centered_large_01", "ground": "WWDWW",
        "shops": [("DW", "pharmacy", "white", None), ("G", "keys", "charcoal", None), ("H",),
                  ("WDW", "market", "petrol", "stripe_red")],
        "roof": "SUUV",
    },
    "city_factory_a": {
        "kit": "modular_factory_facade", "size": (8, 5), "storeys": 4,
        "rows": ("centered_large_01", "centered_large_02", "centered_large_03"),
        "door": "recessed_large_01", "ground": "WWDWWW",
        "roof": "TSU", "escape": True,
    },
    "city_factory_b": {
        "kit": "modular_factory_facade", "size": (6, 4), "storeys": 5,
        "rows": ("tall_large_01", "tall_large_02", "tall_large_04"),
        "door": "recessed_small_01", "ground": "WDWW",
        "shops": [("WDW", "pub", "green", None), ("H",), ("gD", "tools", "charcoal", None)],
        "roof": "TSV", "escape": True,
    },
    # 95.1: more silhouettes so a street of blocks is not one shape repeated — a small, low corner house, a
    # narrow works block and two apartment houses with window patterns and heights of their own
    "city_apartments_e": {
        "kit": "modular_urban_apartments_facade", "size": (3, 3), "storeys": 3,
        "rows": ("centered_small_01", "centered_small_02", "centered_small_03"),
        "door": "centered_small_01", "ground": "D",
        "shops": [("DW", "kiosk", "petrol", "stripe_navy"), ("H",)],
        "roof": "V",
    },
    "city_apartments_f": {
        "kit": "modular_urban_apartments_facade", "size": (7, 4), "storeys": 7,
        "rows": ("angled_large_01", "angled_large_02", "angled_small_02"),
        "door": "centered_small_02", "ground": "WWDWW",
        "roof": "SUV",
    },
    "city_apartments_g": {
        "kit": "modular_urban_apartments_facade", "size": (4, 5), "storeys": 4,
        "rows": ("offset_small_02", "offset_small_04", "offset_small_06"),
        "door": "offset_small_02", "ground": "WD",
        "shops": [("D", "hair", "red", None), ("H",), ("WD", "ice", "white", "stripe_petrol")],
        "roof": "US",
    },
    "city_factory_c": {
        "kit": "modular_factory_facade", "size": (4, 4), "storeys": 7,
        "rows": ("tall_large_01", "tall_large_02", "tall_large_04"),
        "door": "recessed_small_01", "ground": "WD",
        "shops": [("SD", "workshop", "navy", None), ("H",), ("D", "snack", "red", "stripe_red")],
        "roof": "TU", "escape": True,
    },
    # 117.3: low podiums of the light canyon in Neon: a lit row of shops under the glass towers
    "city_podium_a": {
        "kit": "modular_urban_apartments_facade", "size": (8, 3), "storeys": 2,
        "rows": ("centered_small_01", "centered_small_02", "centered_small_03"),
        "door": "centered_large_01", "ground": "WDWWDW",
        "shops": [("WDW", "market", "petrol", "stripe_red"), ("H",), ("WD", "cafe", "green", "stripe_green"),
                  ("SD", "workshop", "navy", None)],
        "roof": "UV",
    },
    "city_podium_b": {
        "kit": "modular_urban_apartments_facade", "size": (6, 3), "storeys": 2,
        "rows": ("centered_small_01", "centered_small_02", "centered_small_03"),
        "door": "centered_large_01", "ground": "WDWW",
        "shops": [("WDW", "baker", "red", "stripe_red"), ("H",), ("WD", "books", "charcoal", None)],
        "roof": "U",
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


def ring(width, depth, y, straight, corner, front=True):
    """One horizontal course around the footprint: the corner piece on each side's leftmost module (which also
    covers the next side's first one) and between the corners `straight`, a piece name or a function
    (side, module) -> piece name. front=False leaves the street side open for the shops (113.3): the two corner
    pieces that reach round into it give way to straight ones."""
    out = []
    for side, ((px, pz), (dx, dz), turn, count) in enumerate(sides(width, depth)):
        if side == 0 and not front:
            continue
        for i in range(0 if side == 1 and not front else 1, count):
            bend = i == count - 1 and (front or side != 3)
            piece = corner if bend else (straight(side, i) if callable(straight) else straight)
            out.append((piece, {"translation": [px + dx * MODULE * i, y, pz + dz * MODULE * i],
                                "rotation": yaw(turn)}))
    return out


# 113.3: the atlas of make_shop_signs.py (RawAssets/Ads/city_shops.png, 4096 px square): tile -> (x, y, w, h) in px from
# the top left. Signs, shop windows and shutters are pictures; the small tiles are surfaces, filled to their rim.
SHEET = 4096
SIGNS = ["baker", "cafe", "books", "flowers", "bikes", "pharmacy", "market", "kiosk", "ice", "pub", "workshop", "tools",
         "keys", "hair", "records", "snack"]  # the last four are half as wide, for shops of one module
WINDOWS = ["baker", "cafe", "books", "flowers", "bikes", "market", "bar", "tools"]
SHUTTERS = ["S", "s", "G", "g"]
SWATCHES = ["stripe_red", "stripe_green", "stripe_navy", "stripe_petrol", "green", "navy", "red", "petrol", "charcoal",
            "white", "steel", "zinc", "louver", "planks", "stone", "soffit"]
SHOP_WINDOW = {"pharmacy": "market", "kiosk": "bar", "ice": "bar", "pub": "bar", "workshop": "tools", "keys": "tools",
               "hair": "books", "records": "books", "snack": "cafe"}  # signs without a window picture of their own
TILES = {}
for _i, _n in enumerate(SIGNS):
    TILES["sign_" + _n] = ((_i % 2 * 2048, _i // 2 * 192, 2048, 192) if _i < 12 else ((_i - 12) * 1024, 1152, 1024, 192))
for _i, _n in enumerate(WINDOWS):
    TILES["window_" + _n] = (_i % 4 * 1024, 1344 + _i // 4 * 700, 1024, 700)
for _i, _n in enumerate(SHUTTERS):
    TILES["shutter_" + _n] = (_i * 1024, 2744, 1024, 768)
for _i, _n in enumerate(SWATCHES):
    TILES[_n] = (_i % 8 * 512, 3512 + _i // 8 * 292, 512, 292)

SHEET_MATERIAL, GLASS_MATERIAL, ROOF_MATERIAL = "city_shop_sheet", "city_shop_glass", "city_roof"
FRONT_H = PLINTH + STOREY  # a shop front reaches from the ground to the cornice over the ground floor
OUT = 1.08                 # how far awnings and fire escapes reach out of the wall, the same on front and back
PIER = 0.22                # the strip of house wall between two shops


def flatten(attributes, triangles):
    """113.3: takes every vertex out that changes nothing: the kits' plain walls are a grid of 4,608 triangles. A vertex
    slides along an edge into a neighbour if all its faces keep their plane, area, normal and texture mapping, so curved
    trim, mouldings, openings and seams stay to the millimetre."""
    points, normals, uvs = attributes["POSITION"], attributes["NORMAL"], attributes["TEXCOORD_0"]
    key = [tuple(round(c * 5000) for c in p) for p in points]
    faces = {i: t for i, t in enumerate(triangles) if len({key[v] for v in t}) == 3}
    around = {}
    for i, t in faces.items():
        for v in t:
            around.setdefault(key[v], set()).add(i)

    def cross(a, b, c):
        u, w = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
        return u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]

    def slide(spot, to):
        """The faces that remain if the vertex at spot moves to `to`, or None."""
        mine = around[spot]
        moved = {}
        for i in mine:
            if any(key[v] == to for v in faces[i]):
                a, b = next(v for v in faces[i] if key[v] == spot), next(v for v in faces[i] if key[v] == to)
                if moved.setdefault(a, b) != b:
                    return None
        area, left = {}, {}
        for i in mine:
            t = faces[i]
            a = next(v for v in t if key[v] == spot)
            if a not in moved:
                return None
            b = moved[a]
            if sum(x * y for x, y in zip(normals[a], normals[b])) < 0.9999:
                return None
            old = cross(*(points[v] for v in t))
            size = math.sqrt(sum(c * c for c in old))
            area[a] = area.get(a, 0.0) + size
            # The old face's mapping, carried on to the target, must give the target's own texture place
            p, q, o = (points[v] for v in t)
            d = [points[b][k] - p[k] for k in range(3)]
            if size == 0 or abs(sum(old[k] * d[k] for k in range(3))) > size * 2e-4:
                return None  # the target lies off this face's plane
            e = cross(p, points[b], o), cross(p, q, points[b])
            g, h = (sum(x * y for x, y in zip(c, old)) / (size * size) for c in e)
            for k in range(2):
                want = uvs[t[0]][k] + g * (uvs[t[1]][k] - uvs[t[0]][k]) + h * (uvs[t[2]][k] - uvs[t[0]][k])
                if abs(want - uvs[b][k]) > 1e-3:
                    return None
            if any(key[v] == to for v in t):
                continue
            n = [b if v == a else v for v in t]
            now = cross(*(points[v] for v in n))
            length = math.sqrt(sum(c * c for c in now))
            if length < 1e-7 or sum(x * y for x, y in zip(old, now)) < 0.9999 * size * length:
                return None
            area[a] -= length
            left[i] = n
        # A bent outline would lose or win area
        return left if all(abs(v) < 1e-6 for v in area.values()) else None

    todo = list(around)
    while todo:
        again = set()
        for spot in todo:
            if not around.get(spot):
                continue
            near = {key[v] for i in around[spot] for v in faces[i]} - {spot}
            best = None
            for to in sorted(near):
                left = slide(spot, to)
                if left is not None:  # the target with the shortest longest edge, against slivers
                    long = max([math.dist(points[t[k]], points[t[k - 1]]) for t in left.values() for k in range(3)] or [0])
                    if best is None or long < best[0]:
                        best = long, left
            if best:
                for i in list(around[spot]):
                    for v in faces[i]:
                        around[key[v]].discard(i)
                    if i in best[1]:
                        faces[i] = best[1][i]
                        for v in faces[i]:
                            around[key[v]].add(i)
                    else:
                        del faces[i]
                again |= near
        todo = sorted(again)
    return [faces[i] for i in sorted(faces)]


class Extra:
    """Own geometry beside the kit's pieces: {material: (attributes, indices)} for merge_model."""

    def __init__(self):
        self.parts = {}

    def face(self, material, corners, uvs, normals=None):
        """A flat convex face, corners counter-clockwise seen from outside."""
        a, b, c = corners[0], corners[1], corners[2]
        u, w = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
        n = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
        size = math.sqrt(sum(k * k for k in n)) or 1.0
        attributes, indices = self.parts.setdefault(material, ({"POSITION": [], "NORMAL": [], "TEXCOORD_0": []}, []))
        base = len(attributes["POSITION"])
        attributes["POSITION"] += [tuple(p) for p in corners]
        attributes["NORMAL"] += normals or [tuple(k / size for k in n)] * len(corners)
        attributes["TEXCOORD_0"] += [tuple(k) for k in uvs]
        for i in range(2, len(corners)):
            indices += [base, base + i - 1, base + i]

    def quad(self, tile, corners, part=(0.0, 0.0, 1.0, 1.0), material=SHEET_MATERIAL, inset=6):
        """Corners from the lower left counter-clockwise; part: the piece of the atlas tile (left, top, right, bottom)."""
        x, y, w, h = TILES[tile]
        left, right = ((x + inset + k * (w - 2 * inset)) / SHEET for k in (part[0], part[2]))
        top, bottom = ((y + inset + k * (h - 2 * inset)) / SHEET for k in (part[1], part[3]))
        self.face(material, corners, ((left, bottom), (right, bottom), (right, top), (left, top)))

    def beam(self, tile, start, end, wide, high):
        """A bar from start to end, `wide` across and `high` upwards (an upright one: along x)."""
        d = [end[k] - start[k] for k in range(3)]
        long = math.sqrt(sum(k * k for k in d))
        d = [k / long for k in d]
        up = (1.0, 0.0, 0.0) if abs(d[1]) > 0.999 else (0.0, 1.0, 0.0)
        side = (d[1] * up[2] - d[2] * up[1], d[2] * up[0] - d[0] * up[2], d[0] * up[1] - d[1] * up[0])
        size = math.sqrt(sum(k * k for k in side))
        side = [k / size * wide / 2 for k in side]
        top = [k * high / 2 for k in (side[1] * d[2] - side[2] * d[1], side[2] * d[0] - side[0] * d[2],
                                      side[0] * d[1] - side[1] * d[0])]
        top = [k / (wide / 2) for k in top]

        def at(p, s, t):
            return [p[k] + s * side[k] + t * top[k] for k in range(3)]
        # Surfaces at 1.5 m a tile, so a thin bar shows no squeezed picture
        def patch(a, b):
            return 0.0, 0.0, min(a / 1.5, 1.0), min(b / 0.85, 1.0)
        for s, t in ((1, -1), (-1, 1)):  # the two sides, then top and bottom
            self.quad(tile, [at(start, s, t), at(end, s, t), at(end, s, -t), at(start, s, -t)], patch(long, high), inset=24)
        for s, t in ((-1, -1), (1, 1)):
            self.quad(tile, [at(start, s, t), at(end, s, t), at(end, -s, t), at(start, -s, t)], patch(long, wide), inset=24)
        self.quad(tile, [at(start, -1, -1), at(start, 1, -1), at(start, 1, 1), at(start, -1, 1)], patch(wide, high), inset=24)
        self.quad(tile, [at(end, 1, -1), at(end, -1, -1), at(end, -1, 1), at(end, 1, 1)], patch(wide, high), inset=24)

    def box(self, tile, low, high):
        """An upright box between two corners."""
        z = (low[2] + high[2]) / 2
        y = (low[1] + high[1]) / 2
        self.beam(tile, (low[0], y, z), (high[0], y, z), high[2] - low[2], high[1] - low[1])

    def round(self, tile, x, y, z, low, high, tall, sides=20):
        """An upright tube or cone: radius `low` at the bottom, `high` at the top (0 = a point)."""
        def at(i, r, up):
            return x + math.sin(math.tau * i / sides) * r, y + up, z + math.cos(math.tau * i / sides) * r
        for i in range(sides):
            self.quad(tile, [at(i, low, 0), at(i + 1, low, 0), at(i + 1, high, tall), at(i, high, tall)],
                      (i / sides, 0.0, (i + 1) / sides, 1.0), inset=24)
        if high:
            self.face(SHEET_MATERIAL, [at(i, high, tall) for i in range(sides)], [middle(tile)] * sides)


def middle(tile):
    x, y, w, h = TILES[tile]
    return (x + w / 2) / SHEET, (y + h / 2) / SHEET


def wall(extra, material, x0, x1, y0, y1, z):
    """A strip of house wall facing the street, on the kit's 3 m unwrap."""
    extra.face(material, [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)],
               [(x / MODULE, 1.0 - (y - PLINTH) / STOREY) for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))])


def shop_front(extra, spec, house):
    """113.3: the street front of the ground floor. The wall is at z 0, the street at +z."""
    left = 0.0
    width = spec["size"][0] * MODULE
    for x in (-0.2, width):  # behind the plinth's cut end at both corners of the house
        extra.box("stone", (x, 0.0, -0.06), (x + 0.2, PLINTH, 0.0))
    for shop in spec["shops"]:
        right = left + MODULE * len(shop[0])
        for x0, x1 in ((left, left + PIER), (right - PIER, right)):
            wall(extra, house, x0, x1, 0.0, FRONT_H, 0.1)
            for x, turn in ((x0, -1), (x1, 1)):  # the pier's cheeks, back to the glass
                corners = [(x, 0.0, 0.1), (x, 0.0, -0.2), (x, FRONT_H, -0.2), (x, FRONT_H, 0.1)]
                extra.face(house, corners if turn > 0 else [corners[k] for k in (1, 0, 3, 2)],
                           [(0.0, 1.25), (0.1, 1.25), (0.1, 0.0), (0.0, 0.0)])
        if shop[0] == "H":  # the kit's door module stands here (block()); above it plain wall up to the cornice
            wall(extra, house, left, right, STOREY, FRONT_H, 0.0)
        else:
            shop_window(extra, shop, left + PIER, right - PIER, left, house)
        left = right


def shop_window(extra, shop, x0, x1, left, house):
    modules, sign, paint, awning = shop
    wall(extra, house, x0, x1, 3.62, FRONT_H, 0.02)
    # The board over the windows with the name on it, never wider than the picture's 5.5 m
    extra.box(paint, (x0, 2.93, -0.1), (x1, 3.62, 0.07))
    half = min(x1 - x0 - 0.1, 5.5) / 2
    mid = (x0 + x1) / 2
    extra.box("charcoal", (mid - half, 3.0, 0.07), (mid + half, 3.55, 0.12))
    extra.quad("sign_" + sign, [(mid - half + 0.02, 3.02, 0.125), (mid + half - 0.02, 3.02, 0.125),
                                (mid + half - 0.02, 3.53, 0.125), (mid - half + 0.02, 3.53, 0.125)])
    picture = "window_" + (sign if sign in WINDOWS else SHOP_WINDOW[sign])

    def pane(a, b, low, high, z, share):
        """Glass with the picture of the room behind it; share: the piece of the picture's width."""
        extra.quad(picture, [(a, low, z), (b, low, z), (b, high, z), (a, high, z)],
                   (share[0], (2.88 - high) / 2.13, share[1], (2.88 - low) / 2.13), GLASS_MATERIAL)

    def window(a, b, share):
        """Panelled foot, frame and glass between a and b."""
        extra.box(paint, (a, 0.0, -0.2), (b, 0.72, -0.05))
        extra.box(paint, (a + 0.12, 0.14, -0.05), (b - 0.12, 0.6, -0.025))
        extra.box("stone", (a, 0.0, -0.05), (b, 0.1, 0.0))
        extra.box(paint, (a, 0.72, -0.2), (b, 0.8, 0.03))      # sill
        extra.box(paint, (a, 2.86, -0.18), (b, 2.93, -0.03))   # head
        extra.box(paint, (a, 2.36, -0.16), (b, 2.41, -0.05))   # bar under the top light
        for x in (a, b - 0.07):
            extra.box(paint, (x, 0.8, -0.18), (x + 0.07, 2.86, -0.03))
        pane(a, b, 0.76, 2.88, -0.12, share)

    for i, kind in enumerate(modules):
        a, b = max(left + i * MODULE, x0), min(left + (i + 1) * MODULE, x1)
        if kind == "W":
            window(a, (a + b) / 2, (0.0, 0.5))
            window((a + b) / 2, b, (0.5, 1.0))
        elif kind == "D":
            c, d = (a + b) / 2 - 0.65, (a + b) / 2 + 0.65
            window(a, c, (0.0, 0.3))
            window(d, b, (0.7, 1.0))
            back = -0.75  # the door stands back in a porch
            for x, y in ((c, 1), (d, -1)):  # facing the porch; they end where the window boxes begin, or the two would flicker
                corners = [(x, 0.0, back), (x, 0.0, -0.2), (x, 2.93, -0.2), (x, 2.93, back)]
                extra.quad(paint, corners if y < 0 else [corners[k] for k in (1, 0, 3, 2)], inset=24)
            extra.quad("soffit", [(c, 2.93, back), (d, 2.93, back), (d, 2.93, 0.0), (c, 2.93, 0.0)], inset=24)
            extra.box("stone", (c, 0.0, back), (d, 0.06, 0.05))
            extra.box(paint, (c, 0.06, back - 0.06), (d, 0.76, back))         # kick panel
            extra.box(paint, (c + 0.2, 0.2, back), (d - 0.2, 0.64, back + 0.02))
            for x in (c, d - 0.12):
                extra.box(paint, (x, 0.76, back - 0.06), (x + 0.12, 2.93, back + 0.02))
            extra.box(paint, (c, 2.2, back - 0.06), (d, 2.32, back + 0.02))
            extra.box("zinc", (d - 0.2, 0.9, back + 0.02), (d - 0.16, 1.5, back + 0.08))
            pane(c + 0.1, d - 0.1, 0.76, 2.88, back - 0.01, (0.32, 0.68))
        else:  # a shutter pulled down
            extra.quad("shutter_" + kind, [(a, 0.0, -0.12), (b, 0.0, -0.12), (b, 2.68, -0.12), (a, 2.68, -0.12)])
            extra.box("zinc", (a, 2.62, -0.2), (b, 2.93, 0.02))
            for x in (a, b - 0.08):
                extra.box("zinc", (x, 0.0, -0.16), (x + 0.08, 2.62, -0.05))
    if awning:
        high, low, near, far = 2.95, 2.42, 0.09, OUT
        parts = len(modules)
        for i in range(parts):
            a, b = (x0 + (x1 - x0) * k / parts for k in (i, i + 1))
            extra.quad(awning, [(a, low, far), (b, low, far), (b, high, near), (a, high, near)], (0, 0, 1, 0.8))
            extra.quad(awning, [(a, low - 0.22, far), (b, low - 0.22, far), (b, low, far), (a, low, far)], (0, 0.8, 1, 1))
        for x, order in ((x0, (0, 1, 2)), (x1, (0, 2, 1))):  # the cheeks
            corners = [(x, low, near), (x, low, far), (x, high, near)]
            extra.face(SHEET_MATERIAL, [corners[k] for k in order], [middle(paint)] * 3)
            extra.beam("steel", (x, low - 0.02, near), (x, low - 0.02, far), 0.03, 0.03)


def fire_escape(extra, spec, module, back):
    """113.3: steel landings with railings before every upper storey, stairs between them, the ladder to the street pulled up.
    module counts from the left of the front."""
    depth = spec["size"][1] * MODULE
    left = module * MODULE + 0.1

    def at(x, y, z):  # z out of the wall; on the back the whole thing is turned round
        return (spec["size"][0] * MODULE - left - x, y, -depth - z) if back else (left + x, y, z)

    def bar(p, q, wide=0.04, high=0.04):
        extra.beam("steel", at(*p), at(*q), wide, high)

    long, deep = 2.8, OUT - 0.03
    for storey in range(1, spec["storeys"]):
        y = PLINTH + STOREY * storey + 0.12
        top = storey == spec["storeys"] - 1
        for i in range(12):  # the grating, open where the stairs come up
            z = 0.06 + i * (deep - 0.1) / 11
            bar((0.0, y, z), (long if z < 0.52 or storey == 1 else 0.75, y, z), 0.05, 0.03)
        for x in (0.0, long / 2, long):
            bar((x, y - 0.05, 0.0), (x, y - 0.05, deep), 0.05, 0.07)
            bar((x, y, deep - 0.05), (x, y + 0.75, 0.02), 0.025, 0.025)  # stay, upwards: below hangs the shop's sign
        for up in (0.35, 0.65, 1.0):
            bar((0.0, y + up, deep), (long, y + up, deep), 0.03, 0.03)
            for x in (0.0, long):
                bar((x, y + up, 0.0), (x, y + up, deep), 0.03, 0.03)
        for i in range(5):
            bar((long * i / 4, y - 0.05, deep), (long * i / 4, y + 1.0, deep), 0.035, 0.035)
        if not top:
            for z in (0.55, 0.98):
                bar((long - 0.25, y, z), (0.75, y + STOREY, z), 0.03, 0.14)
            for i in range(1, 12):
                x = long - 0.25 - (long - 1.0) * i / 12
                bar((x, y + STOREY * i / 12, 0.55), (x, y + STOREY * i / 12, 0.98), 0.18, 0.025)
    for x in (0.15, 0.55):
        bar((x, 3.72, deep - 0.05), (x, 6.2, deep - 0.05))
    for i in range(8):
        bar((0.15, 3.85 + i * 0.3, deep - 0.05), (0.55, 3.85 + i * 0.3, deep - 0.05), 0.025, 0.025)


def roof(extra, spec, name, house):
    """113.3: one sheet of roofing on the kit's old roof height and what stands on it (the letters in spec["roof"])."""
    width, depth = (n * MODULE for n in spec["size"])
    y = PLINTH + spec["storeys"] * STOREY + 0.3
    extra.face(ROOF_MATERIAL, [(0, y, 0), (width, y, 0), (width, y, -depth), (0, y, -depth)],
               [(0, 0), (width / 3, 0), (width / 3, -depth / 3), (0, -depth / 3)])
    rng = random.Random(name)  # a string seed: the same roof on every run
    # The pieces share the length of the roof, front and back in turn
    for i, kind in enumerate(spec["roof"]):
        x = 1.6 + (width - 3.2) * (i + 0.5) / len(spec["roof"])
        z = -depth * (0.36 if i % 2 else 0.64) + rng.uniform(-0.4, 0.4)
        if kind == "S":  # stair head with a door
            x0, x1, z0, z1, high = x - 1.3, x + 1.3, z - 1.6, z + 1.6, y + 2.5
            for a, b, c, d in ((x0, z1, x1, z1), (x1, z1, x1, z0), (x1, z0, x0, z0), (x0, z0, x0, z1)):
                long = math.dist((a, b), (c, d)) / MODULE
                extra.face(house, [(a, y, b), (c, y, d), (c, high, d), (a, high, b)],
                           [(0, 1), (long, 1), (long, 1 - 2.5 / STOREY), (0, 1 - 2.5 / STOREY)])
            extra.box("zinc", (x0 - 0.12, high, z0 - 0.12), (x1 + 0.12, high + 0.12, z1 + 0.12))
            extra.box("charcoal", (x - 0.45, y, z1), (x + 0.45, y + 2.0, z1 + 0.04))
        elif kind == "U":  # cooling unit: louvred box on feet with two fans, the pipe along the roof
            extra.box("louver", (x - 1.1, y + 0.25, z - 0.55), (x + 1.1, y + 1.45, z + 0.55))
            for a in (-0.9, 0.9):
                extra.box("steel", (x + a - 0.06, y, z - 0.5), (x + a + 0.06, y + 0.25, z + 0.5))
            for a in (-0.55, 0.55):
                extra.round("steel", x + a, y + 1.45, z, 0.42, 0.42, 0.14)
            extra.beam("zinc", (x + 1.1, y + 0.4, z), (x + 1.7, y + 0.4, z), 0.3, 0.3)
            extra.beam("zinc", (x + 1.7, y - 0.1, z), (x + 1.7, y + 0.55, z), 0.3, 0.3)
        elif kind == "V":  # chimney with two pots, and vent pipes
            for a, b, c, d in ((-0.45, 0.35, 0.45, 0.35), (0.45, 0.35, 0.45, -0.35), (0.45, -0.35, -0.45, -0.35), (-0.45, -0.35, -0.45, 0.35)):
                long = math.dist((a, b), (c, d)) / MODULE
                extra.face(house, [(x + a, y, z + b), (x + c, y, z + d), (x + c, y + 1.7, z + d), (x + a, y + 1.7, z + b)],
                           [(0, 1), (long, 1), (long, 0.43), (0, 0.43)])
            extra.box("stone", (x - 0.53, y + 1.7, z - 0.43), (x + 0.53, y + 1.82, z + 0.43))
            for a in (-0.22, 0.22):
                extra.round("red", x + a, y + 1.82, z, 0.13, 0.1, 0.4, 12)
            for a in (1.0, 1.35):
                extra.round("zinc", x + a, y, z + 0.5, 0.08, 0.08, 0.7, 10)
        elif kind == "T":  # water tank: staves, hoops and a pointed lid on a steel frame
            for a in (-0.85, 0.85):
                for b in (-0.85, 0.85):
                    extra.beam("steel", (x + a, y, z + b), (x + a, y + 1.6, z + b), 0.13, 0.13)
                extra.beam("steel", (x + a, y + 0.1, z - 0.85), (x + a, y + 1.5, z + 0.85), 0.05, 0.05)
                extra.beam("steel", (x - 0.85, y + 1.5, z + a), (x + 0.85, y + 0.1, z + a), 0.05, 0.05)
                extra.beam("steel", (x + a, y + 1.65, z - 1.2), (x + a, y + 1.65, z + 1.2), 0.14, 0.14)
            extra.round("steel", x, y + 1.7, z, 1.38, 1.38, 0.1)
            extra.round("planks", x, y + 1.8, z, 1.3, 1.22, 2.5, 24)
            for a in (0.25, 0.8, 1.4, 2.1):
                extra.round("steel", x, y + 1.8 + a, z, 1.325 - a * 0.032, 1.325 - a * 0.032, 0.05, 24)
            extra.round("zinc", x, y + 4.3, z, 1.42, 0.0, 0.85, 24)


def block(spec, shops=False):
    """The placed kit pieces of one building."""
    kit = KITS[spec["kit"]]
    nw, nd = spec["size"]
    width, depth = nw * MODULE, nd * MODULE
    storeys = spec["storeys"]
    floor0 = PLINTH
    parts = ring(width, depth, 0.0, kit["base"], kit["base_corner"], not shops)

    def ground(side, i):
        if side in (0, 2) and 1 <= i <= len(spec["ground"]) and spec["ground"][i - 1] == "D":
            return "door"
        return None

    for storey in range(storeys):
        row = spec["rows"][0 if storey == 0 else (2 if storey == storeys - 1 else 1)]
        y = floor0 + storey * STOREY

        def pick(side, i, storey=storey, row=row):
            if i in (0, (nw if side in (0, 2) else nd) - 1):
                return kit["wall"]  # 113.3: where a corner piece gave way to the shops
            if storey == 0 and ground(side, i):
                return "wall_door_" + spec["door"]
            return "wall_window_" + row

        walls = ring(width, depth, y, pick, kit["corner"], storey > 0 or not shops)
        if shops and storey == 0:  # the house's own door, on the ground instead of on the plinth
            at = MODULE
            for shop in spec["shops"]:
                if shop[0] == "H":
                    walls.append(("wall_door_" + spec["door"], {"translation": [at, 0.0, 0.0], "rotation": yaw(0.0)}))
                at += MODULE * len(shop[0])
        parts += walls
        for piece, placement in walls:
            if piece.startswith("wall_door_"):
                parts.append(("door_" + piece[len("wall_door_"):], placement))
            elif piece.startswith("wall_window_"):
                parts.append(("window_" + piece[len("wall_window_"):], placement))
    top = floor0 + storeys * STOREY
    parts += ring(width, depth, floor0 + STOREY, kit["cornice"], kit["cornice_corner"])
    parts += ring(width, depth, top, kit["crown"], kit["crown_corner"])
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
    # 113.3: a flat 4 x 4 grid falls to the two triangles of its outline; with one corner vertex lifted off the plane
    # everything round that corner stays
    grid = [(x / 4, y / 4, 0.0) for y in range(5) for x in range(5)]
    cells = [t for y in range(4) for x in range(4) for i in [y * 5 + x] for t in ([i, i + 1, i + 6], [i, i + 6, i + 5])]
    attributes = {"POSITION": grid, "NORMAL": [(0.0, 0.0, 1.0)] * 25, "TEXCOORD_0": [(x, 1 - y) for x, y, _ in grid]}
    plain = flatten(attributes, cells)
    assert len(plain) == 2 and {v for t in plain for v in t} == {0, 4, 20, 24}, plain
    bent = flatten(dict(attributes, POSITION=grid[:24] + [(1.0, 1.0, 0.1)]), cells)
    assert {18, 19, 23, 24} <= {v for t in bent for v in t} and len(bent) < 12, bent
    # A box encloses its volume with its faces turned outwards, lying, leaning and upright
    for start, end in (((0, 0, 0), (2, 0, 0)), ((0, 0, 0), (0, 1, 2)), ((0, 0, 0), (0, 2, 0))):
        extra = Extra()
        extra.beam("steel", start, end, 0.5, 0.25)
        (attributes, indices), = extra.parts.values()
        p = [attributes["POSITION"][i] for i in indices]
        volume = sum(a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0])
                     for a, b, c in zip(p[::3], p[1::3], p[2::3])) / 6
        assert abs(volume - 0.125 * math.dist(start, end)) < 1e-9, (start, end, volume)
    # The shops fill the street front, and every name they use has its tile inside the sheet, none over another
    for name, spec in BLOCKS.items():
        for letters, sign, paint, awning in (s for s in spec.get("shops", []) if len(s) > 1):
            assert "sign_" + sign in TILES and paint in TILES and (awning is None or awning in TILES), (name, sign)
            assert "window_" + (sign if sign in WINDOWS else SHOP_WINDOW.get(sign, "")) in TILES, (name, sign)
            assert (len(letters) == 1) == (sign in SIGNS[12:]), (name, sign, "the narrow boards are for one module")
        assert "shops" not in spec or sum(len(s[0]) for s in spec["shops"]) == spec["size"][0], name
    tiles = sorted(TILES.values())
    for i, (x, y, w, h) in enumerate(tiles):
        assert x + w <= SHEET and y + h <= SHEET, (x, y, w, h)
        assert not any(a < x + w and x < a + c and b < y + h and y < b + d for a, b, c, d in tiles[i + 1:]), (x, y)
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
        house = spec["kit"] + ("_plaster" if "apartments" in spec["kit"] else "_brick")
        for shops in ((False, True) if "shops" in spec else (False,)):
            extra = Extra()
            roof(extra, spec, name, house)
            if shops:
                shop_front(extra, spec, house)
            # merge_model centres the block by its bounds, so what reaches out in front does so at the back as well
            if spec.get("escape"):
                fire_escape(extra, spec, 1, False)
            if spec.get("escape") or shops:
                fire_escape(extra, spec, 1, True)
            low, high = merge_model(folder, spec["kit"], name + ("_shops" if shops else "") + "_merged", block(spec, shops),
                                    flatten, extra.parts)
            middle_z = -spec["size"][1] * MODULE / 2
            assert abs(low[2] + high[2] - 2 * middle_z) < 0.02, "%s: pivot off the middle, %s %s" % (name, low, high)
            print("%s%s: %.1f x %.1f x %.1f m" % (name, "_shops" if shops else "", high[0] - low[0], high[2] - low[2],
                                                  high[1] - low[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
