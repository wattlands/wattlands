"""121.3: what stands between the houses of the Villages: squares, maypole, market stall, well, gate and pavilion of
Longshan, lanterns, the mill with its wheel, poultry, the tractor with its plough, maize and wrapped bales.

Only builders, in the frame of make_village_models.py (metres, front +Y, Z up, origin on the ground), which dresses,
exports and checks them. Animals and machines look along +X.
"""
import math

from make_sella_models import MATERIALS, Mesh, add_box, add_cone, add_cylinder, add_quad, add_roof, add_window
from make_transit_models import strut, text

# Linear colours; nothing yellow
MATERIALS.update(
    square_cobble=((0.22, 0.21, 0.20), 0.85), square_clay=((0.34, 0.27, 0.21), 0.95),
    paint_white=((0.74, 0.75, 0.76), 0.5), paint_blue=((0.03, 0.12, 0.38), 0.5), fir_green=((0.03, 0.075, 0.03), 0.9),
    awning_red=((0.42, 0.035, 0.03), 0.8), awning_white=((0.72, 0.72, 0.70), 0.8), lantern_red=((0.55, 0.03, 0.02), 0.5),
    rope=((0.05, 0.045, 0.04), 0.9), apple_red=((0.36, 0.03, 0.02), 0.5), cabbage=((0.12, 0.22, 0.08), 0.8),
    hen_white=((0.68, 0.66, 0.62), 0.9), hen_brown=((0.20, 0.075, 0.035), 0.9), comb_red=((0.50, 0.02, 0.02), 0.6),
    beak=((0.38, 0.20, 0.09), 0.6), tail_green=((0.015, 0.06, 0.045), 0.4), duck_grey=((0.34, 0.31, 0.28), 0.9),
    duck_brown=((0.13, 0.075, 0.045), 0.9), tractor_red=((0.36, 0.02, 0.015), 0.4), tractor_dark=((0.05, 0.05, 0.055), 0.6),
    tyre=((0.018, 0.018, 0.02), 0.9), rim=((0.55, 0.55, 0.55), 0.5), maize=((0.07, 0.13, 0.04), 0.8),
    maize_stem=((0.11, 0.16, 0.06), 0.8), wrap_white=((0.60, 0.63, 0.60), 0.35), wrap_green=((0.27, 0.40, 0.31), 0.35))

SQUARE = (26.0, 12.0)
SQUARE_TOP = 0.11       # place(level=0) leaves 5 cm of it, so the slab stands 6 cm over the highest ground
GATE_CLEAR_W, GATE_CLEAR_H = 10.0, 6.2
WHEEL_R = 2.5           # MillWheelRadiusCm in WLRoadVillage.cpp
MILL_AXLE = (0.0, -4.95, 1.9)  # of the wheel in the frame of the mill house; the water strip lies 34 cm over the wheel
MAIZE_BLOCK = 3.0


def ball(m, centre, radii, mat, sides=8, rings=5, part=None):
    """Closed ellipsoid."""
    cx, cy, cz = centre
    verts = [(cx, cy, cz - radii[2])]
    for k in range(1, rings):
        t = math.pi * k / rings - math.pi / 2
        verts += [(cx + radii[0] * math.cos(t) * math.cos(2 * math.pi * i / sides),
                   cy + radii[1] * math.cos(t) * math.sin(2 * math.pi * i / sides), cz + radii[2] * math.sin(t)) for i in range(sides)]
    verts.append((cx, cy, cz + radii[2]))
    top = len(verts) - 1
    faces = [(0, 1 + (i + 1) % sides, 1 + i) for i in range(sides)]
    for k in range(rings - 2):
        a, b = 1 + k * sides, 1 + (k + 1) * sides
        faces += [(a + i, a + (i + 1) % sides, b + (i + 1) % sides, b + i) for i in range(sides)]
    a = 1 + (rings - 2) * sides
    faces += [(a + i, a + (i + 1) % sides, top) for i in range(sides)]
    m.add(verts, faces, mat, part)


def ring(m, centre, radius, thick, mat, sides=16, tube=5):
    """Lying torus: a wreath."""
    verts, faces = [], []
    for i in range(sides):
        a = 2 * math.pi * i / sides
        for k in range(tube):
            b = 2 * math.pi * k / tube
            r = radius + thick * math.cos(b)
            verts.append((centre[0] + r * math.cos(a), centre[1] + r * math.sin(a), centre[2] + thick * math.sin(b)))
    for i in range(sides):
        for k in range(tube):
            j, n = (i + 1) % sides, (k + 1) % tube
            faces.append((i * tube + k, j * tube + k, j * tube + n, i * tube + n))
    m.add(verts, faces, mat)


def build_square(mat):
    m = Mesh()
    add_box(m, (0, 0, (SQUARE_TOP - 0.6) / 2), (SQUARE[0], SQUARE[1], SQUARE_TOP + 0.6), mat)
    return m


def build_maypole():
    """14 m, white and blue in a spiral, two wreaths, six signs of the guilds."""
    m = Mesh()
    sides, steps, height, r = 12, 40, 13.2, 0.15
    add_cylinder(m, (0, 0, 0), 0.55, 0.35, 12, "stone")
    verts = [(r * math.cos(2 * math.pi * i / sides), r * math.sin(2 * math.pi * i / sides), height * k / steps)
             for k in range(steps + 1) for i in range(sides)]
    faces, mats = [], []
    for k in range(steps):
        for i in range(sides):
            faces.append((k * sides + i, k * sides + (i + 1) % sides, (k + 1) * sides + (i + 1) % sides, (k + 1) * sides + i))
            mats.append("paint_blue" if (i + k) % sides < sides // 2 else "paint_white")
    m.add(verts, faces, mats)
    for k in range(3):  # a small fir at the top
        add_cone(m, (0, 0, height - 0.5 + k * 0.4), 0.55 - 0.13 * k, 0.75, 9, "fir_green")
    for z, wreath in ((11.3, 0.75), (9.9, 1.05)):
        ring(m, (0, 0, z), wreath, 0.10, "fir_green")
        for i in range(4):
            a = math.pi / 4 + math.pi / 2 * i
            strut(m, (wreath * math.cos(a), wreath * math.sin(a), z), (0.1 * math.cos(a), 0.1 * math.sin(a), z + 0.9), 0.02, 0.02, "rope")
        for i in range(8):
            a = 2 * math.pi * i / 8
            add_box(m, (wreath * math.cos(a), wreath * math.sin(a), z - 0.28), (0.05, 0.05, 0.36), "paint_blue" if i % 2 else "paint_white")
    for k, z in enumerate((8.3, 6.9, 5.5)):  # arms across the front with a sign at both ends
        add_box(m, (0, 0.0, z), (2.9 - 0.3 * k, 0.07, 0.07), "wood_dark")
        for side in (-1, 1):
            x = side * (1.2 - 0.15 * k)
            add_box(m, (x, 0, z - 0.42), (0.62, 0.05, 0.62), "paint_white")
            add_box(m, (x, 0, z - 0.42), (0.40, 0.07, 0.40), ("shutter_green", "awning_red", "paint_blue")[(k + (side > 0)) % 3])
            add_box(m, (x, 0, z - 0.42), (0.10, 0.09, 0.30), "paint_white")
    return m


def build_stall():
    """Market stall, 3 x 2 m: counter, striped awning, crates with fruit."""
    m = Mesh()
    for x in (-1.4, 1.4):
        for y, z in ((-0.9, 2.55), (0.9, 2.15)):
            add_box(m, (x, y, z / 2), (0.08, 0.08, z), "wood_mid")
    n = 10
    for i in range(n):
        x0, x1 = -1.6 + 3.2 * i / n, -1.6 + 3.2 * (i + 1) / n
        mat = "awning_red" if i % 2 else "awning_white"
        add_quad(m, [(x0, -1.05, 2.62), (x0, 1.25, 2.10), (x1, 1.25, 2.10), (x1, -1.05, 2.62)][::-1], mat)
        add_quad(m, [(x0, 1.25, 2.10), (x0, 1.25, 1.88), (x1, 1.25, 1.88), (x1, 1.25, 2.10)][::-1], mat)
    add_box(m, (0, 0.55, 0.42), (2.9, 0.75, 0.84), "wood_dark")
    add_box(m, (0, 0.55, 0.87), (3.0, 0.85, 0.06), "wood_mid")
    for i, fruit in enumerate(("apple_red", "cabbage", "apple_red", "cabbage")):
        x = -1.08 + 0.72 * i
        add_box(m, (x, 0.55, 0.99), (0.62, 0.55, 0.18), "wood_mid")
        for k in range(6):
            ball(m, (x - 0.19 + 0.19 * (k % 3), 0.42 + 0.26 * (k // 3), 1.10), (0.10, 0.11, 0.09), fruit, 6, 4)
    for x in (-1.0, -0.35, 0.9):
        add_box(m, (x, -0.55, 0.17), (0.6, 0.45, 0.34), "wood_mid")
    return m


def build_well():
    """Round clay well with two posts, a beam and a bucket."""
    m = Mesh()
    r0, r1, h, n = 0.95, 0.70, 0.85, 16
    pts = [(math.cos(2 * math.pi * i / n), math.sin(2 * math.pi * i / n)) for i in range(n)]
    verts = [(c * r, s * r, z) for r, z in ((r0 + 0.08, 0.0), (r0, h), (r1, h), (r1, 0.12)) for c, s in pts]
    faces, mats = [], []
    for k, mat in enumerate(("clay_plaster", "fieldstone", "clay_block_wall")):
        for i in range(n):
            faces.append((k * n + i, k * n + (i + 1) % n, (k + 1) * n + (i + 1) % n, (k + 1) * n + i))
            mats.append(mat)
    m.add(verts, faces, mats)
    m.add([(c * r1, s * r1, 0.12) for c, s in pts], [tuple(range(n))], "tractor_dark")  # the dark of the shaft
    for s in (-1, 1):
        add_box(m, (s * 1.0, 0, 1.15), (0.14, 0.14, 2.3), "wood_dark")
    add_box(m, (0, 0, 2.28), (2.5, 0.16, 0.16), "wood_dark")
    add_cylinder(m, (0, 0, 1.33), 0.012, 0.9, 5, "rope")
    add_cylinder(m, (0, 0, 1.05), 0.13, 0.30, 10, "wood_mid", radius_top=0.16)
    return m


def build_paifang():
    """The gate over the street into Longshan: four red posts, three tiled roofs, a board with the name."""
    from make_village_models import add_chinese_roof, add_mesh
    m = Mesh()
    inner, outer = GATE_CLEAR_W / 2 + 0.25, GATE_CLEAR_W / 2 + 2.45
    for x, top in ((-outer, 6.0), (-inner, 7.9), (inner, 7.9), (outer, 6.0)):
        add_box(m, (x, 0, 0.45), (0.62, 1.1, 0.9), "stone")
        add_box(m, (x, 0, top / 2), (0.46, 0.46, top), "red_lacquer")
    beam = GATE_CLEAR_H + 0.25
    add_box(m, (0, 0, beam), (2 * inner, 0.38, 0.5), "red_lacquer")
    add_box(m, (0, 0, 7.6), (2 * inner, 0.36, 0.4), "red_lacquer")
    for i in range(9):
        add_box(m, (-4.6 + 1.15 * i, 0, 7.05), (0.10, 0.22, 0.75), "tile_dark")
    add_box(m, (0, 0, 7.06), (3.6, 0.50, 0.86), "tile_dark")
    for side in (-1, 1):
        text(m, "Longshan", (0, side * 0.262, 7.06), 0.40, (0, side, 0), "paint_white")
        for z in (4.7, 5.7):
            add_box(m, (side * (inner + outer) / 2, 0, z), (outer - inner, 0.32, 0.34), "red_lacquer")
    roof = Mesh()
    add_chinese_roof(roof, inner + 0.1, 0.45, 7.95)
    add_mesh(m, roof)
    for side in (-1, 1):
        roof = Mesh()
        add_chinese_roof(roof, 0.9, 0.35, 6.05)
        add_mesh(m, roof, dx=side * (outer - 0.45))
    return m


def build_pavilion():
    """Six red columns, a curved grey roof, open on all sides, 5 m across."""
    m = Mesh()
    n, r = 6, 2.2
    at = [(math.cos(math.pi / 3 * i + math.pi / 6), math.sin(math.pi / 3 * i + math.pi / 6)) for i in range(n)]
    add_cylinder(m, (0, 0, -0.5), 2.75, 0.75, 24, "stone")
    for c, s in at:
        add_cylinder(m, (c * r, s * r, 0.25), 0.13, 2.75, 10, "red_lacquer")
    for i in range(n):
        a, b = at[i], at[(i + 1) % n]
        for z, high in ((2.85, 0.22), (2.45, 0.08)):
            strut(m, (a[0] * r, a[1] * r, z), (b[0] * r, b[1] * r, z), 0.10, high, "red_lacquer")
        if i != 1:  # the way in on the front
            strut(m, (a[0] * r, a[1] * r, 0.68), (b[0] * r, b[1] * r, 0.68), 0.34, 0.07, "wood_mid")
    # rings of a hexagon from the lifted eave to the point
    rings = ((3.25, 3.02), (2.75, 2.92), (2.0, 3.18), (1.2, 3.75), (0.5, 4.55), (0.12, 5.05))
    verts = [(c * rad, s * rad, z + (0.16 if k == 0 else 0.0)) for k, (rad, z) in enumerate(rings) for c, s in at]
    faces = [(k * n + i, k * n + (i + 1) % n, (k + 1) * n + (i + 1) % n, (k + 1) * n + i) for k in range(len(rings) - 1) for i in range(n)]
    m.add(verts, faces, "tile_grey")
    m.add([(x, y, z - 0.12) for x, y, z in verts], [tuple(reversed(f)) for f in faces], "wood_dark")
    for c, s in at:
        for (r0, z0), (r1, z1) in zip(rings, rings[1:]):
            z0 += 0.16 if r0 == rings[0][0] else 0.0
            strut(m, (c * r0, s * r0, z0 + 0.03), (c * r1, s * r1, z1 + 0.03), 0.12, 0.10, "tile_dark")
    ball(m, (0, 0, 5.2), (0.17, 0.17, 0.24), "red_lacquer", 10, 6)
    return m


def build_lantern_string():
    """Two poles, a sagging rope and seven red lanterns, 8 m."""
    m = Mesh()
    for s in (-1, 1):
        add_box(m, (s * 4.0, 0, 1.7), (0.12, 0.12, 3.4), "red_lacquer")
    pts = [(-4.0 + 8.0 * i / 8, 0.0, 3.3 - 0.45 * (1 - (i / 4.0 - 1) ** 2)) for i in range(9)]
    for a, b in zip(pts, pts[1:]):
        strut(m, a, b, 0.02, 0.02, "rope")
    for x, y, z in pts[1:-1]:
        ball(m, (x, y, z - 0.32), (0.21, 0.21, 0.19), "lantern_red", 10, 6)
        for dz in (0.12, 0.52):
            add_cylinder(m, (x, y, z - dz - 0.02), 0.09, 0.05, 8, "tractor_dark")
    return m


def build_street_lantern():
    """Stone lantern, 1.6 m."""
    m = Mesh()
    add_box(m, (0, 0, 0.10), (0.55, 0.55, 0.20), "stone")
    add_box(m, (0, 0, 0.55), (0.24, 0.24, 0.75), "stone")
    add_box(m, (0, 0, 0.97), (0.50, 0.50, 0.10), "stone")
    for x in (-0.16, 0.16):
        for y in (-0.16, 0.16):
            add_box(m, (x, y, 1.15), (0.08, 0.08, 0.28), "stone")
    add_box(m, (0, 0, 1.14), (0.22, 0.22, 0.24), "awning_white")
    m.add([(-0.36, -0.36, 1.29), (0.36, -0.36, 1.29), (0.36, 0.36, 1.29), (-0.36, 0.36, 1.29), (0, 0, 1.58)],
          [(0, 1, 4), (1, 2, 4), (2, 3, 4), (3, 0, 4), (3, 2, 1, 0)], "stone")
    return m


def build_mill():
    """Mill, 10 x 8 m: stone ground floor, timber above, the launder on posts along the back wall, ending over the wheel."""
    m = Mesh()
    w, d, ground, upper = 10.0, 8.0, 2.9, 2.4
    # down into the bank of the pond, whose water lies 30 cm under the floor
    add_box(m, (0, 0, ground / 2 - 0.8), (w, d, ground + 1.6), "stone")
    add_box(m, (0, 0, ground + (upper - 0.16) / 2), (w + 0.2, d + 0.2, upper - 0.16), "wood_dark")
    add_roof(m, w + 0.2, d + 0.2, ground + upper, math.radians(38), 0.3, "tile", "wood_dark")  # short eaves: the launder passes behind them
    for x in (-3.4, 3.0):
        add_window(m, x, d / 2 + 0.02, 1.0, 0.9, 1.1, "glass", "shutter_green")
    for x in (-3.4, -1.1, 1.1, 3.4):
        add_window(m, x, d / 2 + 0.12, ground + 0.7, 0.8, 1.0, "glass", "shutter_green")
    add_box(m, (0, d / 2 + 0.03, 1.15), (1.4, 0.10, 2.3), "wood_mid")
    add_box(m, (0, d / 2 + 0.06, 2.42), (1.8, 0.16, 0.2), "wood_dark")
    for i in range(12):  # boards of the upper floor
        add_box(m, (-4.6 + 0.836 * i, d / 2 + 0.115, ground + 1.1), (0.05, 0.03, 2.2), "wood_mid")
    ax, ay, az = MILL_AXLE
    add_box(m, (ax, -d / 2 - 0.12, az), (0.7, 0.3, 0.7), "fieldstone")
    add_box(m, (ax, ay - 1.0, az - 1.3), (0.6, 0.4, 3.0), "fieldstone")  # the outer bearing, down into the water
    top = az + WHEEL_R + 0.12
    x0, x1 = -8.2, 0.3
    add_box(m, ((x0 + x1) / 2, ay, top), (x1 - x0, 0.9, 0.08), "wood_mid")
    for s in (-1, 1):
        add_box(m, ((x0 + x1) / 2, ay + s * 0.41, top + 0.2), (x1 - x0, 0.08, 0.42), "wood_mid")
    add_box(m, (x0, ay, top + 0.2), (0.08, 0.9, 0.42), "wood_mid")
    for x in (-7.9, -5.6, -3.4):
        for s in (-1, 1):
            add_box(m, (x, ay + s * 0.38, (top - 1.0) / 2), (0.16, 0.16, top + 1.0), "wood_dark")
        add_box(m, (x, ay, top - 0.10), (0.16, 1.1, 0.14), "wood_dark")
    return m


def build_mill_wheel():
    """5 m across, 1.2 m wide, 16 buckets, two rims, eight spokes; the pivot in the axle, the axle along Y."""
    m = Mesh()
    n, half = 32, 0.6
    pts = [(math.cos(2 * math.pi * i / n), math.sin(2 * math.pi * i / n)) for i in range(n)]
    for s in (-1, 1):
        y0, y1 = s * half, s * (half - 0.08)
        verts = [(c * r, y, z * r) for y in (y0, y1) for r in (WHEEL_R, WHEEL_R - 0.42) for c, z in pts]
        faces = []
        for i in range(n):
            j = (i + 1) % n
            quads = [(i, j, n + j, n + i), (2 * n + i, 3 * n + i, 3 * n + j, 2 * n + j), (i, 2 * n + i, 2 * n + j, j), (n + i, n + j, 3 * n + j, 3 * n + i)]
            faces += quads if s < 0 else [tuple(reversed(q)) for q in quads]
        m.add(verts, faces, "wood_mid")
        for k in range(4):
            a = math.pi / 4 * k
            c, z = math.cos(a) * (WHEEL_R - 0.35), math.sin(a) * (WHEEL_R - 0.35)
            y = s * (half - 0.12 - 0.012 * k)
            strut(m, (-c, y, -z), (c, y, z), 0.10, 0.14, "wood_dark")
    for k in range(16):
        a = 2 * math.pi * k / 16
        b = a + 0.17
        strut(m, (math.cos(b) * (WHEEL_R - 0.45), 0, math.sin(b) * (WHEEL_R - 0.45)), (math.cos(a) * (WHEEL_R - 0.02), 0, math.sin(a) * (WHEEL_R - 0.02)),
              2 * half - 0.17, 0.05, "wood_mid")
    add_cylinder(m, (0, -1.0, 0), 0.17, 2.0, 12, "wood_dark", axis="y")
    return m


def build_bird(kind):
    """Hen, rooster or duck, rounded bodies; the duck lies with its waterline at z 0."""
    m = Mesh()
    if kind == "duck":
        ball(m, (0, 0, 0.055), (0.21, 0.115, 0.105), "duck_grey", 10, 6)
        ball(m, (0.12, 0, 0.07), (0.10, 0.10, 0.09), "duck_brown", 8, 5)
        add_cone(m, (-0.17, 0, 0.09), 0.05, 0.09, 6, "paint_white")
        strut(m, (0.15, 0, 0.12), (0.19, 0, 0.25), 0.05, 0.05, "tail_green")
        ball(m, (0.20, 0, 0.275), (0.062, 0.045, 0.045), "tail_green", 8, 5)
        add_box(m, (0.275, 0, 0.262), (0.07, 0.04, 0.016), "beak")
        return m
    rooster = kind == "rooster"
    k = 1.35 if rooster else 1.0
    body = "hen_brown" if kind != "hen" else "hen_white"
    ball(m, (0, 0, 0.20 * k), (0.145 * k, 0.092 * k, 0.095 * k), body, 8, 6)
    ball(m, (0.10 * k, 0, 0.265 * k), (0.055 * k, 0.048 * k, 0.085 * k), body, 7, 5)
    ball(m, (0.135 * k, 0, 0.345 * k), (0.038 * k, 0.030 * k, 0.034 * k), body, 7, 5)
    strut(m, (0.165 * k, 0, 0.342 * k), (0.20 * k, 0, 0.332 * k), 0.016 * k, 0.014 * k, "beak")
    for i in range(3):
        add_box(m, (0.115 * k + 0.022 * i * k, 0, 0.385 * k + 0.004 * (i % 2)), (0.018 * k, 0.012, (0.05 if rooster else 0.028) * k), "comb_red")
    add_box(m, (0.158 * k, 0, 0.30 * k), (0.018, 0.014, 0.04 * k), "comb_red")
    tail = "tail_green" if rooster else body
    for i in range(5 if rooster else 3):
        lean = 0.5 + 0.32 * i
        x, z = -0.11 * k, 0.23 * k
        length = (0.24 if rooster else 0.11) * k
        strut(m, (x, 0.012 * (i % 2), z), (x - length * math.sin(lean), 0.012 * (i % 2), z + length * math.cos(lean)), 0.018, 0.05 * k, tail)
    for s in (-1, 1):
        ball(m, (-0.015 * k, s * 0.082 * k, 0.21 * k), (0.095 * k, 0.022 * k, 0.055 * k), "tail_green" if rooster else body, 6, 4)
        add_box(m, (0.01, s * 0.035 * k, 0.055 * k), (0.012, 0.012, 0.11 * k), "beak")
        add_box(m, (0.03, s * 0.035 * k, 0.006), (0.06, 0.035, 0.012), "beak")
    return m


def wheel(m, x, y, radius, width):
    add_cylinder(m, (x, y - width / 2, radius), radius, width, 20, "tyre", axis="y")
    add_cylinder(m, (x, y - width / 2 - 0.02, radius), radius * 0.58, width + 0.04, 14, "rim", axis="y")
    for i in range(18):  # the cleats
        a = 2 * math.pi * i / 18
        c, s = math.cos(a), math.sin(a)
        strut(m, (x + c * radius, y - width * 0.45, radius + s * radius), (x + math.cos(a + 0.14) * radius, y + width * 0.45, radius + math.sin(a + 0.14) * radius),
              0.05, 0.05, "tyre")


def build_tractor():
    """An old red tractor, 3.6 x 1.7 x 2.4 m, with an open roof."""
    m = Mesh()
    for s in (-1, 1):
        wheel(m, -0.85, s * 0.66, 0.72, 0.36)
        wheel(m, 1.15, s * 0.58, 0.40, 0.22)
        # mudguards as three plates over the big wheels
        for a0, a1 in ((0.45, 1.05), (1.05, 1.65), (1.65, 2.35)):
            strut(m, (-0.85 + 0.82 * math.cos(a0), s * 0.66, 0.72 + 0.82 * math.sin(a0)), (-0.85 + 0.82 * math.cos(a1), s * 0.66, 0.72 + 0.82 * math.sin(a1)), 0.42, 0.04, "tractor_red")
        for x in (-1.15, 0.05):
            add_box(m, (x, s * 0.52, 1.75), (0.05, 0.05, 1.2), "tractor_dark")
    add_box(m, (0.75, 0, 0.98), (1.55, 0.62, 0.62), "tractor_red")
    add_cylinder(m, (-0.02, 0, 1.24), 0.31, 1.54, 14, "tractor_red", axis="x")  # the rounded bonnet
    add_box(m, (1.54, 0, 0.98), (0.06, 0.50, 0.52), "tractor_dark")
    for s in (-1, 1):
        add_cylinder(m, (1.50, s * 0.36, 1.18), 0.09, 0.12, 10, "rim", axis="x")
    add_box(m, (0.2, 0, 0.58), (2.6, 0.36, 0.30), "tractor_dark")
    add_box(m, (1.15, 0, 0.42), (0.12, 1.0, 0.10), "tractor_dark")
    add_cylinder(m, (-0.85, -0.60, 0.72), 0.10, 1.20, 10, "tractor_dark", axis="y")
    add_box(m, (-0.55, 0, 0.72), (0.9, 0.9, 0.06), "tractor_dark")
    add_box(m, (-0.80, 0, 1.12), (0.42, 0.44, 0.10), "tractor_dark")
    add_box(m, (-1.02, 0, 1.36), (0.08, 0.44, 0.40), "tractor_dark")
    strut(m, (-0.05, 0, 1.15), (-0.30, 0, 1.50), 0.04, 0.04, "tractor_dark")
    add_cylinder(m, (-0.33, 0, 1.49), 0.19, 0.03, 14, "tractor_dark")
    add_box(m, (-0.55, 0, 2.36), (1.5, 1.25, 0.06), "tractor_red")
    add_cylinder(m, (0.95, 0.18, 1.45), 0.035, 0.65, 8, "tractor_dark")
    return m


def build_plough():
    """Three shares on a frame, 2 m, drawn at -X behind the tractor."""
    m = Mesh()
    strut(m, (0.95, 0.30, 0.62), (-0.95, -0.45, 0.62), 0.10, 0.10, "tractor_red")
    strut(m, (0.95, -0.30, 0.62), (0.2, 0.0, 0.62), 0.08, 0.08, "tractor_red")
    strut(m, (0.95, 0.0, 1.05), (0.95, 0.0, 0.60), 0.08, 0.08, "tractor_red")
    for i in range(3):
        x, y = 0.55 - 0.65 * i, 0.14 - 0.255 * i
        strut(m, (x, y, 0.62), (x - 0.10, y, 0.10), 0.05, 0.09, "tractor_dark")
        m.add([(x + 0.18, y, 0.0), (x - 0.38, y + 0.05, 0.0), (x - 0.42, y + 0.30, 0.42), (x + 0.02, y + 0.04, 0.38)], [(0, 1, 2, 3)], "rim")
    return m


def build_maize():
    """3 x 3 m of maize: four rows of nine plants, 1.9 m high, a stalk and seven bent leaves each."""
    m = Mesh()

    def rnd(i):
        return ((i * 2654435761) & 0xFFFFFFFF) / 4294967296.0
    for plant in range(36):
        row, k = divmod(plant, 9)
        x = -MAIZE_BLOCK / 2 + 0.375 + 0.75 * row + 0.10 * (rnd(plant * 7 + 1) - 0.5)
        y = -MAIZE_BLOCK / 2 + 1 / 6 + k / 3.0 + 0.10 * (rnd(plant * 7 + 2) - 0.5)
        high = 1.75 + 0.3 * rnd(plant * 7 + 3)
        n = 3
        base = [(x + 0.018 * math.cos(2 * math.pi * i / n), y + 0.018 * math.sin(2 * math.pi * i / n), -0.05) for i in range(n)]
        m.add(base + [(x, y, high)], [(i, (i + 1) % n, n) for i in range(n)], "maize_stem")
        turn = 6.283 * rnd(plant * 7 + 4)
        for leaf in range(7):
            a = turn + math.pi * leaf + 0.5 * (rnd(plant * 31 + leaf) - 0.5)  # two ranks, as maize has them
            z = high * (0.16 + 0.115 * leaf)
            reach = 0.62 * (1.0 - 0.07 * leaf)
            c, s = math.cos(a), math.sin(a)
            pts = [(0.0, 0.0, 0.03), (0.38, 0.27, 0.045), (0.75, 0.26, 0.036), (1.0, 0.08, 0.0)]  # along, up, half width
            left = [(x + c * reach * t - s * w, y + s * reach * t + c * w, z + up * 0.9) for t, up, w in pts]
            right = [(x + c * reach * t + s * w, y + s * reach * t - c * w, z + up * 0.9) for t, up, w in pts[:-1]]
            tip = 3
            verts = left + right
            m.add(verts, [(4, 5, 1, 0), (5, 6, 2, 1), (6, tip, 2)], "maize")
        # the tassel
        add_cone(m, (x, y, high - 0.02), 0.035, 0.26, 3, "maize_stem")
    return m


def build_bale():
    """A round bale in its wrap, lying, 1.25 m."""
    m = Mesh()
    for i, mat in enumerate(("wrap_white", "wrap_green", "wrap_white")):
        r = 0.622 if i == 1 else 0.625
        add_cylinder(m, (0, -0.6 + 0.4 * i, r), r, 0.4, 20, mat, axis="y")
    return m


# name -> (builder, extra: smooth shading angle in degrees, most triangles)
PROPS = {
    "village_square_stone": (lambda: build_square("square_cobble"), 0, 20),
    "village_square_clay": (lambda: build_square("square_clay"), 0, 20),
    "maypole": (build_maypole, 40, 2500), "market_stall": (build_stall, 40, 1500), "clay_well": (build_well, 40, 400),
    "paifang": (build_paifang, 0, 2500), "pavilion": (build_pavilion, 40, 1500), "lantern_string": (build_lantern_string, 60, 1500),
    "street_lantern": (build_street_lantern, 0, 200), "mill_house": (build_mill, 0, 1000), "mill_wheel": (build_mill_wheel, 30, 1000),
    "hen": (lambda: build_bird("hen"), 60, 500), "hen_brown": (lambda: build_bird("hen_brown"), 60, 500),
    "rooster": (lambda: build_bird("rooster"), 60, 500), "duck": (lambda: build_bird("duck"), 60, 400),
    "tractor": (build_tractor, 40, 2600), "plough": (build_plough, 0, 200), "maize_block": (build_maize, 0, 2500),
    "bale_wrapped": (build_bale, 40, 250),
}


def selftest():
    for name, (builder, _, most) in PROPS.items():
        m = builder()
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert m.tris() <= most, "%s: %d triangles" % (name, m.tris())
        assert set(m.mats) <= set(MATERIALS), "%s: unknown material" % name
        size = {"village_square_stone": (26, 12), "tractor": (3.6, 1.8), "mill_wheel": (5, 2), "maize_block": (4.2, 4.2), "duck": (0.55, 0.25)}.get(name)
        if size:
            assert x1 - x0 <= size[0] + 0.05 and y1 - y0 <= size[1] + 0.05, "%s: %.2f x %.2f m" % (name, x1 - x0, y1 - y0)
        assert name in ("mill_wheel", "duck") or z0 <= 0.01, "%s floats %.2f m" % (name, z0)
    # the gate leaves the street open
    gate = build_paifang()
    for f in gate.faces:
        mid = [sum(gate.verts[i][k] for i in f) / len(f) for k in range(3)]
        assert not (abs(mid[0]) < GATE_CLEAR_W / 2 - 0.1 and mid[2] < GATE_CLEAR_H - 0.01), "the gate is blocked at %s" % mid
    assert all(abs(v[0]) >= 4.9 for v in gate.verts if v[2] < 5.0), "a post stands in the street"
    # the wheel turns free of the wall and the launder
    mill = build_mill()
    ax, ay, az = MILL_AXLE
    for v in mill.verts:
        if abs(v[1] - ay) < 0.62 and abs(v[1] - ay) < 0.60 - 1e-6:
            assert math.hypot(v[0] - ax, v[2] - az) > WHEEL_R - 1e-6 or abs(v[0]) > WHEEL_R, "the mill touches its wheel at %s" % (v,)
    print("WL village props selftest: %d models, %d triangles together" % (len(PROPS), sum(b().tris() for b, _, _ in PROPS.values())))
