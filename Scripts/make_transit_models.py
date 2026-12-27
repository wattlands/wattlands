"""113.4 / 113.3: the elevated railway of the works district and the bus stop of the City, all built here.

  rail_support  one steel support: laced column on the left sidewalk, bracket and cross beam towards the road
  rail_span     25 m of open track: two plate girders, sleepers, rails, walkway. Open on purpose: from the road below the
                sky and the train show between the sleepers. AddElevatedRail stretches it to the real span (a few percent)
  rail_buffer   buffer stop, one at either end of the line
  rail_station  46 m platform over the left sidewalk with canopy, two flights of stairs and signs
  rail_car_end  driving car, cab at +X; the same mesh turned round closes the train
  rail_car_mid  the middle car
  bus_stop      shelter with bench, timetable, poster and the sign of the invented line 7

Metres; X along the road, -Y towards the road for the railway (the glTF import turns -Y into Unreal's +Y, the right of
the road). Origins: support = foot of the column at road height; span, buffer and station = middle of the track at road
height; cars = middle of the car on the rail top; bus_stop = middle of the slab, open to +Y (it stands on the right).

Every model carries UVs of one repeat per TILE_M metres. SKIN names the Poly Haven texture setup_materials.py lays
on a material (no copy of a texture in the GLBs); the lettering is geometry from Blender's own font.

Usage (headless):
  blender -b --python Scripts/make_transit_models.py -- --out RawAssets/Models/StreetClutter
  blender -b --python Scripts/make_transit_models.py -- --render /tmp/transit      # pictures from the rider's view
  python3 -I Scripts/make_transit_models.py --selftest      # geometry only, no Blender needed
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_sella_models import MATERIALS, Mesh, add_box, add_cylinder, bpy, to_blender  # noqa: E402

# Shared with AddElevatedRail (WLRoad.cpp): side offsets in metres from the middle of the road, heights above it
COLUMN = -8.2      # the supports have always stood there
TRACK = -4.5
RAIL_TOP = 8.34
SPAN = 25.0
CAR_PITCH = 14.2   # WLTransit::CarPitchCm
CAR_LEN = 13.6
FLOOR = 0.95       # car floor above the rail = platform above the rail
CLEAR = 6.0        # nothing over the asphalt hangs lower
TILE_M = 2.0

# Tint times the mean of the texture is the colour one sees (sRGB mean of painted_plaster_wall 0.65, linear 0.38)
PLASTER, CONCRETE, PLANKS = "painted_plaster_wall", "concrete_pavement", "weathered_planks"
SKIN = {
    "rail_steel": (PLASTER, (0.30, 0.44, 0.44)),      # grey-green bridge paint
    "rail_steel_dark": (PLASTER, (0.13, 0.17, 0.18)),
    "rail_concrete": (CONCRETE, (1.35, 1.45, 1.6)),
    "rail_wood": (PLANKS, (0.95, 1.0, 1.05)),
    "stop_wood": (PLANKS, (2.2, 2.1, 2.0)),
}
MATERIALS.update({name: (tuple(min(1.0, 0.38 * c) for c in tint), 0.7) for name, (_, tint) in SKIN.items()})
MATERIALS.update(rail_top=((0.45, 0.45, 0.46), 0.3), car_petrol=((0.0, 0.107, 0.138), 0.35),
                 car_grey=((0.55, 0.57, 0.58), 0.35), car_white=((0.8, 0.81, 0.82), 0.4),
                 car_roof=((0.16, 0.17, 0.18), 0.6), car_under=((0.035, 0.037, 0.04), 0.7),
                 car_orange=((0.73, 0.054, 0.0), 0.45), rubber_dark=((0.012, 0.012, 0.013), 0.8),
                 rail_window=((0.02, 0.026, 0.03), 0.08), rail_lamp=((0.85, 0.87, 0.9), 0.3),
                 tail_red=((0.5, 0.01, 0.01), 0.3), sign_petrol=((0.0, 0.107, 0.138), 0.45),
                 frost=((0.42, 0.50, 0.50), 0.18), stop_metal=((0.10, 0.11, 0.12), 0.4))


def solid(m, verts, faces, mat):
    """Adds a closed body and turns its faces outward, so the callers need not care about the winding."""
    probe = Mesh()
    probe.add(verts, faces, "rubber_dark")
    if probe.volume(0, len(faces)) < 0:
        faces = [tuple(reversed(f)) for f in faces]
    m.add(verts, faces, mat)


def strut(m, a, b, wide, high, mat):
    """Bar from a to b; wide is measured level, high across it."""
    d = [b[i] - a[i] for i in range(3)]
    n = math.sqrt(sum(c * c for c in d))
    d = [c / n for c in d]
    flat = math.hypot(d[0], d[1])
    s = (-d[1] / flat, d[0] / flat, 0.0) if flat > 1e-6 else (1.0, 0.0, 0.0)
    u = (d[1] * s[2] - d[2] * s[1], d[2] * s[0] - d[0] * s[2], d[0] * s[1] - d[1] * s[0])
    verts = [tuple(p[i] + s[i] * x * wide / 2 + u[i] * z * high / 2 for i in range(3))
             for p in (a, b) for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    solid(m, verts, [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], mat)


def plate(m, outline, at, thick, axis, mat):
    """Outline of 2D points as a plate of the given thickness: axis "x" takes (y, z), axis "y" takes (x, z)."""
    n = len(outline)
    verts = [((at + s * thick / 2, p, q) if axis == "x" else (p, at + s * thick / 2, q)) for s in (-1, 1) for p, q in outline]
    faces = [tuple(range(n)), tuple(range(2 * n - 1, n - 1, -1))]
    faces += [(i, n + i, n + (i + 1) % n, (i + 1) % n) for i in range(n)]
    solid(m, verts, faces, mat)


def text(m, words, at, size, facing, mat="car_white"):
    """Lettering, centred on `at`, readable from the side `facing` points to. Becomes geometry in dress()."""
    if not hasattr(m, "texts"):
        m.texts = []
    m.texts.append((words, at, size, facing, mat))


def railing(m, a, b, post_step, mat="rail_steel", height=1.05):
    """Posts and three bars between two points (a stair's railing just climbs)."""
    n = max(1, round(math.dist(a, b) / post_step))
    for i in range(n + 1):
        p = [a[k] + (b[k] - a[k]) * i / n for k in range(3)]
        add_box(m, (p[0], p[1], p[2] + height / 2), (0.05, 0.05, height), mat)
    for z, thick in ((0.35, 0.03), (0.7, 0.03), (height, 0.06)):
        strut(m, (a[0], a[1], a[2] + z), (b[0], b[1], b[2] + z), thick, thick, mat)


# --- railway ---------------------------------------------------------------------------------------------------

def build_support():
    m = Mesh()
    add_box(m, (0, 0, 0.1), (1.0, 1.0, 1.1), "rail_concrete")
    plate(m, [(-0.5, 0.65), (0.5, 0.65), (0.36, 0.8), (-0.36, 0.8)], 0, 0.72, "x", "rail_concrete")
    add_box(m, (0, 0, 0.83), (0.68, 0.68, 0.06), "rail_steel")
    # Laced column: four angles, crossed flats on all four faces
    c, top = 0.24, 6.1
    for sx in (-1, 1):
        for sy in (-1, 1):
            add_box(m, (sx * c, sy * (c + 0.045), 3.45), (0.13, 0.025, 5.3), "rail_steel")
            add_box(m, (sx * (c + 0.052), sy * c, 3.45), (0.025, 0.115, 5.3), "rail_steel")
    panels = 9
    for i in range(panels):
        z0, z1 = 0.95 + i * (top - 1.0) / panels, 0.95 + (i + 1) * (top - 1.0) / panels
        for s in (-1, 1):
            k = 1 if i % 2 else -1
            strut(m, (-k * c, s * 0.27, z0), (k * c, s * 0.27, z1), 0.02, 0.07, "rail_steel")
            strut(m, (s * 0.28, -k * c, z0), (s * 0.28, k * c, z1), 0.02, 0.07, "rail_steel")
        for sx in (-1, 1):
            for sy in (-1, 1):
                add_cylinder(m, (sx * c, sy * 0.30 - 0.02, z0 + 0.06), 0.024, 0.04, 6, "rail_steel", axis="y")
    for z in (0.95, 3.4, 5.95):
        add_box(m, (0, 0, z), (0.60, 0.62, 0.22), "rail_steel")
    # Cross beam towards the road (-Y): full depth over the column, slimmer at the tip
    back, tip, z_top = 0.6, -5.35, 7.05
    under = [(back, 6.1), (-1.9, 6.1), (tip, 6.45)]
    outline = [(back, z_top), (tip, z_top)] + under[::-1]
    for sx in (-1, 1):
        plate(m, outline, sx * 0.14, 0.03, "x", "rail_steel")
    add_box(m, (0, (back + tip) / 2, z_top - 0.02), (0.46, back - tip, 0.04), "rail_steel")
    for (y0, z0), (y1, z1) in zip(under, under[1:]):
        strut(m, (0, y0, z0), (0, y1, z1), 0.46, 0.04, "rail_steel")
    for y in (back - 0.02, tip + 0.02):
        z0 = 6.1 if y > 0 else 6.45
        add_box(m, (0, y, (z0 + z_top) / 2), (0.46, 0.04, z_top - z0), "rail_steel")
    for i in range(7):
        y = 0.2 - i * 0.85
        z0 = 6.12 + max(0.0, -1.9 - y) * 0.35 / 3.45
        for sx in (-1, 1):
            add_box(m, (sx * 0.19, y, (z0 + z_top) / 2), (0.09, 0.03, z_top - z0 - 0.02), "rail_steel")
            for k in range(4):
                add_cylinder(m, (sx * 0.17 - 0.02, y - 0.09, z0 + 0.14 + k * 0.2), 0.024, 0.04, 6, "rail_steel", axis="x")
    # Curved bracket under the beam: web with a flange that follows the quarter circle
    r = 1.45
    arc = [(-0.28 - r + r * math.cos(t), 6.1 - r + r * math.sin(t)) for t in [math.pi / 2 * i / 8 for i in range(9)]]
    plate(m, [(-0.28, 6.1)] + arc[::1], 0, 0.04, "x", "rail_steel")
    for (y0, z0), (y1, z1) in zip(arc, arc[1:]):
        strut(m, (0, y0, z0), (0, y1, z1), 0.24, 0.03, "rail_steel")
    # Bearings under the two girders
    for y in (-(TRACK - COLUMN) - 0.85, -(TRACK - COLUMN) + 0.85):
        add_box(m, (0, y, 7.075), (0.4, 0.4, 0.05), "rail_steel_dark")
    return m


def build_span():
    m = Mesh()
    mid = SPAN / 2
    bottom, top = 7.1, 8.0
    for y in (-0.85, 0.85):
        add_box(m, (mid, y, (bottom + top) / 2), (SPAN, 0.03, top - bottom), "rail_steel")
        for z in (bottom + 0.02, top - 0.02):
            add_box(m, (mid, y, z), (SPAN, 0.34, 0.04), "rail_steel")
        for i in range(20):
            x = 0.625 + i * 1.25
            for s in (-1, 1):
                add_box(m, (x, y + s * 0.09, (bottom + top) / 2), (0.03, 0.14, top - bottom - 0.08), "rail_steel")
        for i in range(int(SPAN / 0.3125)):  # rivets where the rider looks: along the foot of the web, outer face
            s = -1 if y < 0 else 1
            add_cylinder(m, (0.15 + i * 0.3125, y + s * 0.03 - 0.015, bottom + 0.11), 0.022, 0.03, 6, "rail_steel", axis="y")
    # Cross frames and wind bracing between the girders
    for i in range(6):
        x = i * 5.0 if 0 < i < 5 else (0.12 if i == 0 else SPAN - 0.12)
        for z in (bottom + 0.12, top - 0.14):
            strut(m, (x, -0.83, z), (x, 0.83, z), 0.09, 0.09, "rail_steel")
        strut(m, (x, -0.83, bottom + 0.15), (x, 0.83, top - 0.15), 0.06, 0.06, "rail_steel")
        strut(m, (x + 0.07, 0.83, bottom + 0.15), (x + 0.07, -0.83, top - 0.15), 0.06, 0.06, "rail_steel")
    for i in range(10):
        s = 1 if i % 2 else -1
        strut(m, (i * 2.5 + 0.2, -0.8 * s, bottom + 0.07), (i * 2.5 + 2.3, 0.8 * s, bottom + 0.07), 0.08, 0.05, "rail_steel")
    # Sleepers; every fourth is longer and carries the walkway on the left (+Y)
    n = 40
    for i in range(n):
        long = i % 4 == 2
        x = (i + 0.5) * SPAN / n
        add_box(m, (x, 0.42 if long else 0.0, top + 0.09), (0.24, 3.36 if long else 2.5, 0.18), "rail_wood")
    for y in (-0.7175, 0.7175):
        for z, w, h in ((0.19, 0.15, 0.02), (0.25, 0.025, 0.10), (0.32, 0.07, 0.04)):
            add_box(m, (mid, y, top + z), (SPAN, w, h), "rail_top" if z > 0.3 else "rail_steel_dark")
    add_box(m, (mid, 1.12, top + 0.31), (SPAN, 0.09, 0.06), "rail_steel_dark")  # third rail on its chairs
    for i in range(10):
        add_box(m, (1.56 + i * 2.5, 1.12, top + 0.23), (0.1, 0.1, 0.12), "rubber_dark")
    for y in (1.52, 1.68, 1.84, 2.0):
        add_box(m, (mid, y, top + 0.205), (SPAN, 0.13, 0.04), "rail_wood")
    railing(m, (0.03, 2.06, top + 0.18), (SPAN - 0.03, 2.06, top + 0.18), 2.5, height=0.95)
    return m


def build_buffer():
    """Buffer stop facing +X, the end of the track at X 0."""
    m = Mesh()
    z = RAIL_TOP
    for y in (-0.7175, 0.7175):
        strut(m, (0.15, y, z), (1.3, y, z + 0.95), 0.12, 0.14, "rail_steel")
        strut(m, (1.35, y, z - 0.05), (1.35, y, z + 1.0), 0.14, 0.14, "rail_steel")
        strut(m, (2.1, y, z), (1.35, y, z + 0.75), 0.10, 0.10, "rail_steel")
        add_cylinder(m, (1.5, y, z + 0.72), 0.06, 0.3, 10, "rail_steel_dark", axis="x")
        add_cylinder(m, (1.8, y, z + 0.72), 0.2, 0.05, 14, "rail_steel_dark", axis="x")
    add_box(m, (1.42, 0, z + 0.72), (0.16, 2.3, 0.34), "tail_red")
    for y in (-0.75, 0.0, 0.75):
        add_box(m, (1.42, y, z + 0.72), (0.17, 0.35, 0.342), "car_white")
    railing(m, (0.05, -1.25, 8.18), (0.05, 1.25, 8.18), 1.25)  # the far one is turned round: same on both sides
    return m


def build_station():
    m = Mesh()
    deck = RAIL_TOP + FLOOR
    edge, back, half = 1.42, 5.4, 23.0          # platform from the train's side to the outer edge of the sidewalk
    lane = back + 0.85                          # middle of the stairs, behind the sidewalk
    col_y = 5.2
    add_box(m, (0, (edge + back) / 2, deck - 0.13), (2 * half, back - edge, 0.22), "rail_concrete")
    add_box(m, (0, edge + 0.2, deck - 0.01), (2 * half, 0.4, 0.06), "car_white")          # safety strip at the edge
    add_box(m, (0, edge + 0.55, deck - 0.01), (2 * half, 0.12, 0.05), "car_petrol")
    # Under the slab: joists along, a beam over every column, bracket struts
    for y in (edge + 0.15, edge + 1.35, edge + 2.55, back - 0.15):
        add_box(m, (0, y, deck - 0.36), (2 * half, 0.12, 0.24), "rail_steel")
    cols = [-22.0, -15.4, -8.8, -2.2, 2.2, 8.8, 15.4, 22.0]
    for x in cols:
        add_box(m, (x, (edge + back) / 2, deck - 0.60), (0.24, back - edge, 0.24), "rail_steel")
        add_box(m, (x, col_y, (deck - 0.5) / 2), (0.26, 0.05, deck - 0.4), "rail_steel")  # H column
        for s in (-1, 1):
            add_box(m, (x + s * 0.13, col_y, (deck - 0.5) / 2), (0.03, 0.26, deck - 0.4), "rail_steel")
        add_box(m, (x, col_y, 0.12), (0.6, 0.6, 0.7), "rail_concrete")
        strut(m, (x, col_y - 0.1, deck - 2.3), (x, edge + 1.0, deck - 0.68), 0.12, 0.16, "rail_steel")
    for a, b in zip(cols, cols[1:]):
        if b - a > 5:
            strut(m, (a, col_y, 6.0), (b, col_y, deck - 0.8), 0.06, 0.06, "rail_steel")
            strut(m, (b, col_y + 0.07, 6.0), (a, col_y + 0.07, deck - 0.8), 0.06, 0.06, "rail_steel")
    # Two flights, down to either end: 27 steps, a landing, 27 steps
    foot_z, steps, tread = 0.11, 54, 0.29
    rise = (deck - foot_z) / steps
    for s in (-1, 1):
        x, z = s * 1.6, deck
        add_box(m, (s * 0.8, lane, deck - 0.1), (1.6, 1.7, 0.16), "rail_concrete")
        for part in range(2):
            x0, z0 = x, z
            for _ in range(steps // 2):
                z -= rise
                add_box(m, (x + s * tread / 2, lane, z - 0.03), (tread + 0.03, 1.5, 0.06), "rail_concrete")
                add_box(m, (x + 0.01 * s, lane, z + rise / 2 - 0.03), (0.02, 1.5, rise), "rail_steel_dark")
                x += s * tread
            for y in (lane - 0.78, lane + 0.78):
                strut(m, (x0, y, z0 - 0.12), (x, y, z - 0.12), 0.06, 0.34, "rail_steel")
                railing(m, (x0, y, z0), (x, y, z), 1.1)
            if part == 0:
                add_box(m, (x + s * 0.7, lane, z - 0.06), (1.4, 1.7, 0.12), "rail_concrete")
                for y in (lane - 0.78, lane + 0.78):
                    railing(m, (x, y, z), (x + s * 1.4, y, z), 1.4)
                    for dx in (0.12, 1.28):
                        add_box(m, (x + s * dx, y, z / 2), (0.14, 0.14, z - 0.1), "rail_steel")
                x += s * 1.4
        # Gate at the foot: a sign that reads from the direction one comes from, and the forecourt slab
        gate = x + s * 0.45
        add_box(m, (x + s * 0.6, lane, -0.12), (2.4, 2.0, 0.46), "rail_concrete")
        for y in (lane - 0.95, lane + 0.95):
            add_box(m, (gate, y, 1.65), (0.12, 0.12, 3.1), "rail_steel")
        add_box(m, (gate, lane, 3.0), (0.16, 2.3, 0.62), "sign_petrol")
        for f in (-1, 1):
            text(m, "Werkviertel", (gate + f * 0.085, lane + f * 0.24, 3.0), 0.235, (f, 0, 0))
            add_box(m, (gate + f * 0.083, lane - f * 0.88, 3.0), (0.02, 0.36, 0.42), "car_orange")
            text(m, "7", (gate + f * 0.1, lane - f * 0.88, 3.0), 0.32, (f, 0, 0))
        add_box(m, (gate, lane, 2.66), (0.14, 1.7, 0.05), "rail_lamp")
    # Railings: open at the stair head, closed at both ends
    for s in (-1, 1):
        railing(m, (s * 1.65, back - 0.06, deck), (s * (half - 0.04), back - 0.06, deck), 1.8)
        railing(m, (s * (half - 0.04), edge + 0.35, deck), (s * (half - 0.04), back - 0.06, deck), 1.8)
    railing(m, (-1.6, lane + 0.78, deck), (1.6, lane + 0.78, deck), 1.6)
    # Canopy: posts with a pair of arms, slatted ceiling, petrol fascia, two light strips
    for x in (-15.4, -8.8, -2.2, 2.2, 8.8, 15.4):
        add_box(m, (x, 3.9, deck + 1.5), (0.16, 0.16, 3.0), "rail_steel")
        for y in (1.6, back - 0.1):
            strut(m, (x, 3.9, deck + 2.2), (x, y, deck + 3.02), 0.08, 0.10, "rail_steel")
        add_box(m, (x, 3.2, deck + 3.07), (0.12, 4.6, 0.12), "rail_steel")
    roof = 2 * 18.0
    for i in range(12):
        add_box(m, (0, 1.05 + i * 0.4, deck + 3.16), (roof, 0.34, 0.04), "stop_wood")
    add_box(m, (0, 3.25, deck + 3.24), (roof, 4.9, 0.10), "car_roof")
    for y in (0.8, 5.7):
        add_box(m, (0, y, deck + 3.2), (roof + 0.1, 0.08, 0.34), "sign_petrol")
    for s in (-1, 1):
        add_box(m, (s * roof / 2, 3.25, deck + 3.2), (0.08, 4.9, 0.34), "sign_petrol")
    for y in (2.2, 4.6):
        add_box(m, (0, y, deck + 3.11), (roof - 2, 0.12, 0.05), "rail_lamp")
    # On the platform: benches back to back with the railing, name boards, a map case
    for x in (-12.0, -5.5, 5.5, 12.0):
        for i in range(3):
            add_box(m, (x, back - 0.75 + i * 0.16, deck + 0.46), (1.9, 0.13, 0.05), "stop_wood")
        for dx in (-0.75, 0.75):
            add_box(m, (x + dx, back - 0.58, deck + 0.22), (0.06, 0.4, 0.44), "stop_metal")
    for x in (-12.0, 12.0):
        add_box(m, (x, back - 0.2, deck + 1.75), (3.0, 0.08, 0.5), "sign_petrol")
        text(m, "Werkviertel", (x, back - 0.245, deck + 1.75), 0.34, (0, -1, 0))
        for dx in (-1.2, 1.2):
            add_box(m, (x + dx, back - 0.14, deck + 0.9), (0.06, 0.06, 1.7), "stop_metal")
    add_box(m, (-18.5, back - 0.3, deck + 1.15), (1.1, 0.1, 1.2), "stop_metal")
    add_box(m, (-18.5, back - 0.355, deck + 1.2), (0.95, 0.02, 0.95), "car_white")
    # The name for the road: a long board under the slab, level with the eye line below the girders
    for x in (-12.1, 12.1):
        add_box(m, (x, col_y - 0.25, 5.35), (6.2, 0.12, 0.95), "sign_petrol")
        add_box(m, (x, col_y - 0.315, 4.92), (6.2, 0.02, 0.06), "car_orange")
        text(m, "Werkviertel", (x + 0.55, col_y - 0.32, 5.38), 0.68, (0, -1, 0))
        add_box(m, (x - 2.55, col_y - 0.32, 5.38), (0.62, 0.02, 0.66), "car_orange")
        text(m, "7", (x - 2.55, col_y - 0.335, 5.38), 0.56, (0, -1, 0))
    return m


# --- train -----------------------------------------------------------------------------------------------------

# Half profile of the body from the sill to the ridge, and the colour of the strip that ends at the point
PROFILE = [(1.18, 0.78, None), (1.30, 0.92, "car_petrol"), (1.325, 1.05, "car_petrol"), (1.325, 1.62, "car_petrol"),
           (1.325, 1.70, "car_orange"), (1.325, 2.72, "car_grey"), (1.30, 2.92, "car_grey"), (1.22, 3.10, "car_grey"),
           (1.08, 3.26, "car_roof"), (0.88, 3.38, "car_roof"), (0.60, 3.47, "car_roof"), (0.30, 3.52, "car_roof"),
           (0.0, 3.535, "car_roof")]


def body(m, rings):
    """Skin through rings of (x, scale across, lift of the roof); closed at both ends."""
    pts = [(y, z) for y, z, _ in PROFILE] + [(-y, z) for y, z, _ in PROFILE[-2::-1]]
    skin = [c for _, _, c in PROFILE[1:]]
    skin = skin + skin[::-1] + ["car_under"]
    n = len(pts)
    verts = [(x, y * k, z - (drop * max(0.0, z - 1.7) / 1.8)) for x, k, drop in rings for y, z in pts]
    faces, mats = [], []
    for r in range(len(rings) - 1):
        for i in range(n):
            j = (i + 1) % n
            faces.append((r * n + i, r * n + j, (r + 1) * n + j, (r + 1) * n + i))
            mats.append(skin[i])
    last = (len(rings) - 1) * n
    faces += [tuple(range(n)), tuple(range(last + n - 1, last - 1, -1))]
    mats += ["car_grey", "car_petrol" if rings[-1][1] < 1 else "car_grey"]
    solid(m, verts, faces, mats)


def side_window(m, x, w, z0=1.86, z1=2.62):
    for s in (-1, 1):
        y = s * 1.325
        add_box(m, (x, y, (z0 + z1) / 2), (w, 0.024, z1 - z0), "rail_window")
        for z in (z0, z1):
            add_box(m, (x, y, z), (w + 0.08, 0.05, 0.045), "car_under")
        for dx in (-w / 2, w / 2):
            add_box(m, (x + dx, y, (z0 + z1) / 2), (0.045, 0.05, z1 - z0), "car_under")


def door(m, x):
    for s in (-1, 1):
        y = s * 1.325
        add_box(m, (x, y, 1.80), (1.42, 0.02, 1.80), "car_under")          # the joint round the leaves
        for d in (-1, 1):
            add_box(m, (x + d * 0.345, y, 1.79), (0.66, 0.04, 1.72), "car_white")
            add_box(m, (x + d * 0.345, y, 2.10), (0.42, 0.056, 0.98), "rail_window")
            add_box(m, (x + d * 0.06, y, 1.55), (0.03, 0.09, 0.3), "rail_top")
        add_box(m, (x, y, 0.90), (1.45, 0.10, 0.05), "rail_top")           # step


def bogie(m, x):
    for dx in (-0.95, 0.95):
        add_cylinder(m, (x + dx, -0.80, 0.36), 0.055, 1.60, 10, "rail_top", axis="y")
        for s in (-1, 1):
            add_cylinder(m, (x + dx, s * 0.7175 - 0.06, 0.36), 0.36, 0.12, 20, "rail_steel_dark", axis="y")
            add_cylinder(m, (x + dx, s * 0.655 - 0.015, 0.33), 0.39, 0.03, 20, "rail_steel_dark", axis="y")
            add_box(m, (x + dx, s * 0.93, 0.38), (0.26, 0.16, 0.26), "car_under")
            add_cylinder(m, (x + dx, s * 0.93, 0.5), 0.07, 0.17, 10, "rail_steel_dark")
        add_box(m, (x + dx * 0.55, 0, 0.42), (0.5, 0.75, 0.42), "car_under")  # motor
    for s in (-1, 1):
        add_box(m, (x, s * 0.93, 0.60), (2.5, 0.10, 0.14), "car_under")
        strut(m, (x - 0.8, s * 0.93, 0.56), (x, s * 0.93, 0.40), 0.09, 0.12, "car_under")
        strut(m, (x + 0.8, s * 0.93, 0.56), (x, s * 0.93, 0.40), 0.09, 0.12, "car_under")
    add_box(m, (x, 0, 0.60), (0.5, 1.8, 0.16), "car_under")
    add_cylinder(m, (x, 0, 0.62), 0.3, 0.2, 14, "rail_steel_dark")


def underframe(m):
    for y in (-0.45, 0.45):
        add_box(m, (0, y, 0.72), (CAR_LEN - 1.0, 0.14, 0.18), "car_under")
    for i in range(7):
        add_box(m, (-4.8 + i * 1.6, 0, 0.72), (0.10, 2.3, 0.14), "car_under")
    for x, y, w, d, h in ((-1.7, 0.75, 1.7, 0.7, 0.44), (0.4, 0.8, 1.4, 0.6, 0.40), (-1.2, -0.75, 1.1, 0.75, 0.46),
                          (1.6, -0.75, 1.9, 0.7, 0.38)):
        add_box(m, (x, y, 0.68 - h / 2 + 0.02), (w, d, h), "car_under")
        add_box(m, (x, y, 0.68 - h - 0.01), (w * 0.85, d * 0.8, 0.03), "rail_steel_dark")
    for y in (-0.16, 0.16):
        add_cylinder(m, (-0.4, y, 0.44), 0.13, 2.2, 12, "rail_steel_dark", axis="x")
    for x in (-4.6, 4.6):
        bogie(m, x)


def build_car(cab):
    m = Mesh()
    h = CAR_LEN / 2
    body(m, [(-h, 1.0, 0.0), (h - 0.75, 1.0, 0.0), (h - 0.35, 0.965, 0.06), (h, 0.88, 0.2)] if cab
         else [(-h, 1.0, 0.0), (h, 1.0, 0.0)])
    underframe(m)
    for x in (-3.0, 3.0) if not cab else (-3.0, 2.4):
        door(m, x)
    xs = [(-5.0, 1.6), (-1.35, 1.35), (0.15, 1.35), (1.55, 1.15)] if not cab else [(-5.0, 1.6), (-1.35, 1.35), (0.35, 1.7)]
    for x, w in xs + ([(5.0, 1.6)] if not cab else [(3.95, 1.0)]):
        side_window(m, x, w)
    for x in (-3.6, 0.0, 3.4):  # roof: ventilators
        add_box(m, (x, 0, 3.55), (2.0, 1.0, 0.18), "car_roof")
        for i in range(5):
            add_box(m, (x - 0.8 + i * 0.4, 0, 3.65), (0.22, 0.9, 0.03), "car_under")
    ends = (-1,) if cab else (-1, 1)
    for s in ends:  # bellows and door of the gangway
        for i in range(3):
            add_box(m, (s * (h + 0.05 + i * 0.1), 0, 1.95), (0.06, 1.25 - 0.06 * (i % 2), 2.1), "rubber_dark")
        add_box(m, (s * (h + 0.15), 0, 0.62), (0.32, 0.25, 0.2), "car_under")
    if cab:
        side_window(m, 5.35, 0.7, 1.80, 2.62)
        # Windscreen on the raked nose: the roof end lies 0.2 lower, the plate follows it
        glass = [(-1.02, 1.80), (1.02, 1.80), (0.94, 2.68), (-0.94, 2.68)]
        plate(m, glass, h + 0.005, 0.03, "x", "rail_window")
        add_box(m, (h + 0.012, 0, 2.24), (0.03, 0.05, 0.9), "car_under")
        add_box(m, (h + 0.01, 0, 2.86), (0.03, 1.5, 0.24), "rubber_dark")
        text(m, "7  Hafen", (h + 0.027, 0, 2.86), 0.19, (1, 0, 0), "rail_lamp")
        add_box(m, (h + 0.005, 0, 1.66), (0.03, 2.33, 0.08), "car_orange")
        for s in (-1, 1):
            add_box(m, (h + 0.01, s * 0.82, 1.38), (0.04, 0.5, 0.24), "car_under")
            add_cylinder(m, (h + 0.02, s * 0.70, 1.38), 0.085, 0.03, 14, "rail_lamp", axis="x")
            add_cylinder(m, (h + 0.02, s * 0.93, 1.38), 0.065, 0.03, 14, "tail_red", axis="x")
            strut(m, (h + 0.03, s * 0.08, 1.92), (h + 0.03, s * 0.62, 2.22), 0.02, 0.025, "rubber_dark")  # wipers
        add_box(m, (h - 0.05, 0, 0.62), (0.5, 0.34, 0.24), "car_under")
        add_box(m, (h + 0.22, 0, 0.62), (0.12, 0.44, 0.32), "rail_steel_dark")
        plate(m, [(-1.05, 0.30), (1.05, 0.30), (1.1, 0.72), (-1.1, 0.72)], h - 0.12, 0.06, "x", "car_under")
        text(m, "W 7", (4.65, -1.33, 1.38), 0.26, (0, -1, 0))
        text(m, "W 7", (4.65, 1.33, 1.38), 0.26, (0, 1, 0))
    return m


# --- bus stop --------------------------------------------------------------------------------------------------

def build_bus_stop():
    """4.9 x 1.6 m, 2.6 m high above the slab. Z 0 is the top of the sidewalk; the ground behind the sidewalk lies up to
    26 cm lower, so the slab reaches 45 cm down."""
    m = Mesh()
    front, back = 0.78, -0.72
    add_box(m, (0, 0, -0.225), (4.9, 1.6, 0.45), "rail_concrete")
    for x in (-2.0, 0.0, 2.0):
        add_box(m, (x, back + 0.05, 1.2), (0.08, 0.08, 2.4), "stop_metal")
    for x in (-2.0, 2.0):
        add_box(m, (x, 0.45, 1.2), (0.08, 0.08, 2.4), "stop_metal")
        add_box(m, (x, -0.1, 2.36), (0.08, 1.2, 0.10), "stop_metal")
    # Roof: slab with a petrol fascia, wooden ceiling and a light strip
    add_box(m, (0, 0.02, 2.53), (4.6, 1.55, 0.08), "car_roof")
    for y in (front, back - 0.03):
        add_box(m, (0, y, 2.5), (4.7, 0.05, 0.22), "sign_petrol")
    for x in (-2.33, 2.33):
        add_box(m, (x, 0.02, 2.5), (0.05, 1.5, 0.22), "sign_petrol")
    for i in range(8):
        add_box(m, (0, -0.62 + i * 0.185, 2.44), (4.55, 0.165, 0.03), "stop_wood")
    add_box(m, (0, 0.25, 2.415), (3.4, 0.09, 0.03), "rail_lamp")
    text(m, "Linie 7", (-1.55, front + 0.03, 2.5), 0.15, (0, 1, 0))
    text(m, "Hafen  –  Altstadt  –  Werkviertel", (0.75, front + 0.03, 2.5), 0.125, (0, 1, 0))
    # Back wall of frosted glass with two rows of dashes, over a metal foot rail
    for x in (-1.0, 1.0):
        add_box(m, (x, back + 0.05, 1.27), (1.84, 0.015, 1.96), "frost")
        for z in (0.27, 2.27):
            add_box(m, (x, back + 0.05, z), (1.92, 0.05, 0.05), "stop_metal")
        for i in range(9):
            for z in (1.0, 1.55):
                add_box(m, (x - 0.8 + i * 0.2, back + 0.05, z), (0.10, 0.02, 0.05), "car_white")
    # Left end glass, right end poster case
    add_box(m, (-2.0, -0.12, 1.27), (0.015, 1.0, 1.96), "frost")
    for z in (0.27, 2.27):
        add_box(m, (-2.0, -0.12, z), (0.05, 1.06, 0.05), "stop_metal")
    add_box(m, (2.0, -0.12, 1.27), (0.16, 1.14, 2.0), "stop_metal")
    for s in (-1, 1):
        f = (s, 0, 0)
        add_box(m, (2.0 + s * 0.082, -0.12, 1.27), (0.012, 1.0, 1.84), "sign_petrol")
        add_box(m, (2.0 + s * 0.09, -0.12, 0.62), (0.012, 1.0, 0.30), "car_orange")
        text(m, "WATT", (2.0 + s * 0.09, -0.12, 1.86), 0.24, f)
        text(m, "statt Stau", (2.0 + s * 0.09, -0.12, 1.57), 0.14, f)
        text(m, "Wattlands", (2.0 + s * 0.098, -0.12, 0.62), 0.16, f)
        for i in range(3):  # three hills, the middle one tallest
            y0 = -0.12 + (i - 1) * 0.30
            plate(m, [(y0 - 0.24, 0.80), (y0 + 0.24, 0.80), (y0, 1.05 + 0.18 * (i == 1))], 2.0 + s * 0.092, 0.01, "x",
                  "car_white" if i == 1 else "frost")
    # Bench: four slats on steel feet, with a back rest
    for i in range(3):
        add_box(m, (-0.2, back + 0.27 + i * 0.13, 0.46), (3.0, 0.11, 0.045), "stop_wood")
    for z in (0.70, 0.84):
        add_box(m, (-0.2, back + 0.17, z), (3.0, 0.03, 0.10), "stop_wood")
    for x in (-1.5, -0.2, 1.1):
        add_box(m, (x, back + 0.40, 0.22), (0.05, 0.36, 0.44), "stop_metal")
        add_box(m, (x, back + 0.145, 0.62), (0.05, 0.03, 0.55), "stop_metal")
    # Timetable on the front post
    add_box(m, (-2.0, 0.51, 1.45), (0.46, 0.04, 0.62), "stop_metal")
    add_box(m, (-2.0, 0.534, 1.45), (0.40, 0.012, 0.56), "car_white")
    add_box(m, (-2.0, 0.542, 1.66), (0.36, 0.01, 0.08), "sign_petrol")
    for i in range(6):
        add_box(m, (-2.0, 0.542, 1.56 - i * 0.06), (0.32, 0.008, 0.012), "stop_metal")
    # The stop sign on its mast at the end one comes from, both faces across the road
    mast = (-2.32, 0.66)
    add_cylinder(m, (*mast, 0.0), 0.04, 2.84, 12, "stop_metal")
    add_cylinder(m, (mast[0] - 0.02, mast[1], 3.12), 0.30, 0.04, 28, "car_white", axis="x")
    for s in (-1, 1):
        x = mast[0] + s * 0.024 - (0.008 if s < 0 else 0.0)
        add_cylinder(m, (x, mast[1], 3.12), 0.265, 0.008, 28, "sign_petrol", axis="x")
        text(m, "H", (mast[0] + s * 0.034, mast[1], 3.12), 0.36, (s, 0, 0))
        text(m, "7", (mast[0] + s * 0.03, mast[1] + 0.32 + s * 0.17, 2.62), 0.17, (s, 0, 0))
        text(m, "Hafen", (mast[0] + s * 0.03, mast[1] + 0.32 - s * 0.08, 2.62), 0.095, (s, 0, 0))
    add_box(m, (mast[0], mast[1] + 0.32, 2.62), (0.04, 0.56, 0.24), "car_orange")
    # Bin on the last post
    add_cylinder(m, (2.24, 0.55, 0.42), 0.15, 0.48, 14, "stop_metal")
    add_cylinder(m, (2.24, 0.55, 0.90), 0.16, 0.03, 14, "rail_top")
    return m


MODELS = (("rail_support", build_support), ("rail_span", build_span), ("rail_buffer", build_buffer),
          ("rail_station", build_station), ("rail_car_end", lambda: build_car(True)),
          ("rail_car_mid", lambda: build_car(False)), ("bus_stop", build_bus_stop))


# --- Blender ---------------------------------------------------------------------------------------------------

def letter(m):
    """The lettering of text() as geometry of the mesh (needs Blender's font)."""
    from mathutils import Matrix, Vector
    for words, at, size, facing, mat in getattr(m, "texts", []):
        curve = bpy.data.curves.new("t", "FONT")
        curve.body, curve.size = words, size * 1.35  # size is the height of a capital
        curve.align_x, curve.align_y = "CENTER", "CENTER"
        curve.resolution_u, curve.extrude = 3, 0.004
        obj = bpy.data.objects.new("t", curve)
        bpy.context.collection.objects.link(obj)
        me = bpy.data.meshes.new_from_object(obj.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        n = Vector(facing)
        right = Vector((0, 0, 1)).cross(n)
        turn = Matrix((right, (0, 0, 1), n)).transposed()
        m.add([tuple(Vector(at) + turn @ v.co) for v in me.vertices], [tuple(p.vertices) for p in me.polygons], mat)
        bpy.data.objects.remove(obj)


def dress(m, name):
    """The object in Blender: lettering as geometry, box projected UVs in metres, round parts shaded smooth."""
    letter(m)
    obj = to_blender(m, name)
    me = obj.data
    uv = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        a = max(range(3), key=lambda i: abs(poly.normal[i]))
        u, v = ((1, 2), (0, 2), (0, 1))[a]
        if me.materials[poly.material_index].name.split(".")[0].endswith("_wood"):  # the grain follows the board
            corners = [me.vertices[i].co for i in poly.vertices]
            if max(c[u] for c in corners) - min(c[u] for c in corners) > max(c[v] for c in corners) - min(c[v] for c in corners):
                u, v = v, u
        for li in poly.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            uv.data[li].uv = (co[u] / TILE_M, co[v] / TILE_M)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(32))
    return obj


def export(name, builder, out_dir):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj = dress(builder(), name)
    path = os.path.join(out_dir, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=True,
                              export_cameras=False, export_lights=False)
    obj.data.calc_loop_triangles()
    print("WL transit: %s %d triangles, %d materials" % (path, len(obj.data.loop_triangles), len(obj.data.materials)))


def show_textures():
    """For the pictures only: lays the textures of SKIN on the materials as setup_materials.py does in the engine."""
    raw = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "RawAssets", "PolyHaven", "Textures")
    for mat in bpy.data.materials:
        name = mat.name.split(".")[0].removeprefix("WL_")
        if name not in SKIN or not mat.use_nodes:
            continue
        tex, tint = SKIN[name]
        nodes, links = mat.node_tree.nodes, mat.node_tree.links
        image = nodes.new("ShaderNodeTexImage")
        image.image = bpy.data.images.load(os.path.join(raw, tex, tex + "_diff_2k.jpg"), check_existing=True)
        mul = nodes.new("ShaderNodeVectorMath")
        mul.operation = "MULTIPLY"
        mul.inputs[1].default_value = tint
        links.new(image.outputs[0], mul.inputs[0])
        links.new(mul.outputs[0], nodes["Principled BSDF"].inputs["Base Color"])


def pictures(out_dir, only):
    from make_sella_models import aim, render, setup_render_scene
    os.makedirs(out_dir, exist_ok=True)

    def scene():
        _, cam = setup_render_scene(1600, 900, 400.0)
        cam.data.clip_start = 0.05
        bpy.data.objects["floor"].location.z = -0.15
        road = Mesh()
        add_box(road, (0, 0, -0.05), (400, 14, 0.1), "rubber_dark")
        for s in (-1, 1):
            add_box(road, (0, s * 8.15, 0.0), (400, 2.3, 0.22), "car_roof")
        MATERIALS["rubber_dark"], keep = ((0.06, 0.06, 0.065), 0.9), MATERIALS["rubber_dark"]
        to_blender(road, "road")
        MATERIALS["rubber_dark"] = keep
        return cam

    def shoot(cam, name, eye, target, lens=24):
        cam.data.lens = lens
        cam.location = eye
        aim(cam, target)
        render(out_dir, name + ".png")

    def place(name, builder, *spots):
        obj = dress(builder(), name)
        for i, (x, y, z, turn) in enumerate(spots):
            o = obj if i == 0 else obj.copy()
            if i:
                bpy.context.collection.objects.link(o)
            o.location, o.rotation_euler.z = (x, y, z), turn

    models = dict(MODELS)
    # In these scenes +Y is the left of the road: a side offset l of the road lies at -l
    if only in ("", "rail"):
        cam = scene()
        place("rail_support", models["rail_support"], *[(i * SPAN, -COLUMN, 0, 0) for i in range(-3, 6)])
        place("rail_span", models["rail_span"], *[(i * SPAN, -TRACK, 0, 0) for i in range(-3, 5)])
        place("rail_station", models["rail_station"], (50, -TRACK, 0, 0))
        place("rail_buffer", models["rail_buffer"], (-75, -TRACK, 0, 0))
        place("rail_car_end", models["rail_car_end"], (10 - CAR_PITCH, -TRACK, RAIL_TOP, math.pi), (10 + CAR_PITCH, -TRACK, RAIL_TOP, 0))
        place("rail_car_mid", models["rail_car_mid"], (10, -TRACK, RAIL_TOP, 0))
        show_textures()
        shoot(cam, "rail_ahead", (-28, -3, 2.2), (12, 2.5, 5.0))
        shoot(cam, "rail_up", (0, -3.0, 1.8), (9, 4.5, 9))
        shoot(cam, "rail_back", (42, -5, 2.0), (20, 4, 8.5), 28)
        shoot(cam, "station", (22, -4.5, 2.0), (45, 8, 5.5))
        shoot(cam, "station_side", (52, -6.5, 1.8), (53, 8, 5.5), 18)
        shoot(cam, "train_near", (33, -8, 9.5), (17, 4.5, 10), 26)
        shoot(cam, "platform", (31, 9.2, 11.1), (60, 6.2, 10.4), 22)
        shoot(cam, "pillar", (-3.5, 2.5, 1.7), (0.5, 7.0, 4.5), 20)
        shoot(cam, "end", (-84, -3, 1.9), (-70, 4.5, 8), 26)
    if only in ("", "bus"):
        cam = scene()
        place("bus_stop", models["bus_stop"], (0, -10.2, 0.11, 0))
        show_textures()
        shoot(cam, "bus_far", (-14, -3, 1.8), (0, -10, 1.6), 30)
        shoot(cam, "bus_near", (-4.5, -3.5, 1.7), (0, -10.2, 1.5), 26)
        shoot(cam, "bus_front", (0.4, -4.2, 1.7), (0, -10.2, 1.5), 28)


def selftest():
    # The numbers the C++ repeats: a train posed for another girder height would float or sink
    source = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "Source", "Wattlands")
    for name, line in (("WLRoad.cpp", "RailTopCm = %d.f;" % round(RAIL_TOP * 100)), ("WLTransit.h", "CarPitchCm = %d.f;" % round(CAR_PITCH * 100))):
        with open(os.path.join(source, name), encoding="utf-8") as f:
            assert line in f.read(), name + " lacks: " + line
    for name, builder in MODELS:
        m = builder()
        assert set(m.mats) <= set(MATERIALS), name
        for r, g, b in {MATERIALS[k][0] for k in m.mats} | {SKIN[k][1] for k in m.mats if k in SKIN}:
            assert not (r > 1.25 * b and g > 0.6 * r), "%s: yellow" % name  # the user's dislike
        lo = [min(v[i] for v in m.verts) for i in range(3)]
        hi = [max(v[i] for v in m.verts) for i in range(3)]
        print("make_transit_models: %-13s %5.2f x %5.2f x %5.2f m, %d triangles" % (
            name, *(hi[i] - lo[i] for i in range(3)), m.tris()))
        if name.startswith("rail_") and "car" not in name:
            side = COLUMN if name == "rail_support" else TRACK
            for x, y, z in m.verts:
                assert z >= CLEAR or side - y < -7.0 or name == "rail_support" and side - y < -6.4, (
                    "%s hangs %.2f m over the asphalt at %.2f" % (name, z, side - y))
        if name == "rail_span":
            assert abs(lo[0]) < 0.05 and abs(hi[0] - SPAN) < 0.05, (lo, hi)
        if "car" in name:
            assert lo[2] > -0.07 and -1.42 < lo[1] and hi[1] < 1.42, (lo, hi)  # flanges below the rail, clear of the platform
            assert hi[0] - lo[0] < CAR_PITCH + 0.5 and hi[0] <= CAR_PITCH / 2 + 0.05, (lo, hi)
        if name == "rail_station":
            assert min(v[1] for v in m.verts if RAIL_TOP < v[2] < RAIL_TOP + 3.0) >= 1.40  # clear of the train
        if name == "bus_stop":
            assert max(abs(lo[1]), hi[1]) < 1.35 and hi[0] - lo[0] < 5.3 and lo[2] < -0.4, (lo, hi)
    print("make_transit_models selftest ok")


def main():
    argv = sys.argv[1:]
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/StreetClutter")
    parser.add_argument("--render", default="", help="write pictures there instead of exporting")
    parser.add_argument("--only", default="", choices=("", "rail", "bus"), help="pictures of one scene")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
        return 0
    if args.render:
        pictures(args.render, args.only)
        return 0
    out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), args.out)
    os.makedirs(out, exist_ok=True)
    for name, builder in MODELS:
        export(name, builder, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
