"""Wheels of the bike models, per detail level (make_bike_models.py).

A wheel lies in the YZ plane with the axle along X; the object origin sits in the axle, so the game can
spin it. All levels keep the same outer radius (WHEEL_R), rotor and cassette side, so the LODs swap
without a jump.
"""
import math

import bmesh
import bpy

from bike_contacts import CHAIN_X
from bike_mesh import (CHAIN_COG, CHAIN_PITCH, DEEP_RIM, WHEEL_R, cylinder, new_object, revolve, section_uv,
                       spoke, sweep, torus)


def build_wheel(name, axle_y, mats, with_cassette, rim_section=DEEP_RIM, detail="low", slug="aeroad"):
    """Wheel in the YZ plane, axle along X; the object origin sits in the axle."""
    if detail != "low":
        return _build_detailed(name, axle_y, mats, with_cassette, detail, slug)
    origin = (0.0, axle_y, WHEEL_R)
    black, rim_mat, metal, rotor = mats["black"], mats["rim"], mats["metal"], mats["rotor"]
    objs = []
    objs.append(torus(name + "Tyre", (0, 0, 0), WHEEL_R - 0.014, 0.014, mats["tyre"], origin))
    # rim: outer bed at the tyre, the profile tapers to the brake track
    objs.append(revolve(name + "Rim", rim_section, rim_mat, origin))
    objs.append(cylinder(name + "Hub", (0, 0, 0), 0.018, 0.105, metal, origin=origin))
    for side in (-1, 1):
        objs.append(cylinder(name + ("HubL" if side < 0 else "HubR"), (side * 0.037, 0, 0), 0.032, 0.012, metal, origin=origin))
    # 24 straight-pull spokes, two-cross look: hub flange offset turns against the rim
    for i in range(12):
        for side in (-1, 1):
            a = 2.0 * math.pi * i / 12 + (0.0 if side > 0 else math.pi / 12)
            hub = (side * 0.037, 0.030 * math.cos(a), 0.030 * math.sin(a))
            rim = (0.0, 0.272 * math.cos(a + 0.5), 0.272 * math.sin(a + 0.5))
            objs.append(spoke(name + "Spoke%d%s" % (i, "R" if side > 0 else "L"), hub, rim, metal, origin))
    objs.append(cylinder(name + "Rotor", (-0.055, 0, 0), 0.080, 0.0018, rotor, origin=origin))
    objs.append(cylinder(name + "Lockring", (-0.055, 0, 0), 0.020, 0.006, metal, origin=origin))
    if with_cassette:
        for i in range(9):
            objs.append(cylinder(name + "Cog%d" % i, (0.035 + i * 0.0045, 0, 0), 0.044 - i * 0.0016, 0.0016, metal, origin=origin))
    return objs


# --- mid and high (41.1) ----------------------------------------------------------------------------
# Per wheel kind: tyre half width, rim top (hook) radius, rim half width, spokes front/rear, crosses,
# bladed spokes, hub flange hole radius and flange thickness. Rims and tyres follow 700c/622 proportions
# scaled to the game's 0.34 m outer radius; the tyre's crown stays exactly on WHEEL_R.
KINDS = {
    "aero": dict(tyre=0.0140, rim_top=0.3215, rim_w=0.0128, spokes=(24, 24), cross=2, blade=True,
                 flange=(0.0205, 0.0055), tread="file", depth=0.0503),
    "road": dict(tyre=0.0140, rim_top=0.3215, rim_w=0.0112, spokes=(28, 32), cross=2, blade=False,
                 flange=(0.0225, 0.0030), tread="file"),
    "city": dict(tyre=0.0200, rim_top=0.3110, rim_w=0.0125, spokes=(36, 36), cross=3, blade=False,
                 flange=(0.0230, 0.0030), tread="city"),
    "bmx": dict(tyre=0.0270, rim_top=0.3040, rim_w=0.0175, spokes=(36, 36), cross=3, blade=False,
                flange=(0.0245, 0.0035), tread="knob"),
}
# 53.1: the time trial wheels are deeper than the Aeroad's, the rear deeper than the front
KINDS["tt"] = dict(KINDS["aero"], rim_w=0.0132, depth=0.069, spokes=(24, 24))
KINDS["ttrear"] = dict(KINDS["tt"], depth=0.089, spokes=(24, 24))
SLUG_KIND = {"aeroad": "aero", "tt": "tt", "steel": "road", "alu": "road",
             "trekking": "city", "damen": "city", "bmx": "bmx"}
ROTOR_X, ROTOR_R, ROTOR_T = -0.055, 0.080, 0.0018
# Hub ends meet the frame: rear end caps at x +-0.070 (dropouts 0.074), front +-0.062 (fork ends 0.066); the
# caps sit around the frame's 12 mm thru-axle (radius 0.0062)
HUB_END_REAR, HUB_END_FRONT = 0.070, 0.062
CAP_R, BORE_R = 0.0095, 0.0064
# Cassette 11-25, largest cog inboard; the fifth (19 teeth, pitch radius 0.0386) sits at CHAIN_X 0.050 under the
# chain, the 11 cog and its lockring stay inside the end cap at 0.070
COGS = (25, 23, 21, 20, 19, 17, 15, 14, 13, 12, 11)
COG_STEP, COG_T = 0.0027, 0.0016
COG_X0 = CHAIN_X - COGS.index(CHAIN_COG) * COG_STEP
LOCK_T, CASSETTE_LOCK_T = 0.0040, 0.0018
ROTOR_LOCK_X = ROTOR_X - ROTOR_T * 0.8 - LOCK_T * 0.5  # on the rotor carrier's outer face
CASSETTE_LOCK_X = COG_X0 + 10 * COG_STEP + COG_T * 0.5 + CASSETTE_LOCK_T * 0.5  # on the 11 cog


def _finish(obj, smooth=True, sharp=35):
    """Outward normals; smooth shading with hard edges above `sharp` degrees (glTF splits the normals there)."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    bm.to_mesh(obj.data)
    bm.free()
    for poly in obj.data.polygons:
        poly.use_smooth = smooth
    if smooth:
        obj.data.set_sharp_from_angle(angle=math.radians(sharp))
    return obj


def _revolve(name, loop, mat, segments, origin):
    """Revolves a closed (radius, x) loop around the X axis; the loop is turned counter-clockwise first, so the
    normals point outward."""
    area = sum(loop[j][1] * loop[(j + 1) % len(loop)][0] - loop[(j + 1) % len(loop)][1] * loop[j][0]
               for j in range(len(loop)))
    if area < 0:
        loop = loop[::-1]
    n = len(loop)
    verts, faces, uvs = [], [], []
    v = section_uv(loop)
    for i in range(segments):
        a = 2.0 * math.pi * i / segments
        ca, sa = math.cos(a), math.sin(a)
        for r, x in loop:
            verts.append((x, r * ca, r * sa))
    for i in range(segments):
        i2 = (i + 1) % segments
        u0, u1 = i / segments, (i + 1) / segments
        for j in range(n):
            j2 = (j + 1) % n
            faces.append((i * n + j, i2 * n + j, i2 * n + j2, i * n + j2))
            v0, v1 = v[j], (1.0 if j2 == 0 else v[j2])
            uvs += [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
    return _finish(new_object(name, verts, faces, mat, origin, uvs=uvs))


def _solid(name, pts, faces, x, thick, mat, origin, smooth=False):
    """Flat plate in the YZ plane (pts as (y, z)), given faces, extruded thick along X around x."""
    bm = bmesh.new()
    lo = [bm.verts.new((x - thick * 0.5, y, z)) for y, z in pts]
    hi = [bm.verts.new((x + thick * 0.5, y, z)) for y, z in pts]
    edges = {}
    for f in faces:
        bm.faces.new([hi[k] for k in f])
        bm.faces.new([lo[k] for k in reversed(f)])
        for a, b in zip(f, f[1:] + f[:1]):
            edges[(a, b)] = edges.get((a, b), 0) + 1
    for a, b in edges:
        if (b, a) not in edges:  # boundary edge: a wall between the two faces
            bm.faces.new((lo[a], lo[b], hi[b], hi[a]))
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-7)
    loose = [v for v in bm.verts if not v.link_faces]
    bmesh.ops.delete(bm, geom=loose, context="VERTS")
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = origin
    obj.data.materials.append(mat)
    return _finish(obj, smooth)


def _polar_plate(name, radii, n_ang, keep, x, thick, mat, origin, phase=0.0):
    """Annular plate on a polar grid; keep(i, j) decides whether cell i (angle) j (ring) is solid."""
    pts, index, faces = [], {}, []

    def vid(i, j):
        key = (i % n_ang, j)
        if key not in index:
            a = 2.0 * math.pi * key[0] / n_ang + phase
            index[key] = len(pts)
            pts.append((radii[j] * math.cos(a), radii[j] * math.sin(a)))
        return index[key]

    for i in range(n_ang):
        for j in range(len(radii) - 1):
            if keep(i, j):
                faces.append((vid(i, j), vid(i + 1, j), vid(i + 1, j + 1), vid(i, j + 1)))
    return _solid(name, pts, faces, x, thick, mat, origin)


def _rod(name, a, b, radius, mat, origin, segments=8, width=None):
    """Round (or with width, elliptic: width along X) rod from a to b. The sides shade smooth like a
    cylinder (5+ sides turn below 80 degrees); only the end caps (90 degrees) keep a hard edge."""
    return _finish(sweep(name, [a, b], width or radius * 2.0, radius * 2.0, mat, segments=segments,
                         tail=1.0, origin=origin), sharp=80)


def _tyre(name, kind, mats, detail, origin):
    """Casing as a revolved ellipse whose crown touches WHEEL_R; its bead sits in the rim channel.
    high adds the bead line and the tread: file pattern on road and time trial tyres, blocks on city and BMX."""
    k = KINDS[kind]
    high = detail == "high"
    tread = k["tread"] if high else None
    top = WHEEL_R - (0.0035 if tread == "knob" else 0.0015 if tread == "city" else 0.0)
    exposed = top - k["rim_top"]
    rc, b, a = k["rim_top"] + 0.35 * exposed, 0.65 * exposed, k["tyre"]
    t0 = math.asin((k["rim_top"] - 0.0025 - rc) / b)
    n = 20 if high else 12  # even: the crown point lands on the top
    ts = [t0 + (math.pi - 2.0 * t0) * s / n for s in range(n + 1)]
    bead = {}
    if high:
        # bead line: a molded ridge 3 mm above the rim, three extra points per side
        for side in (1, -1):
            tb = math.asin((k["rim_top"] + 0.003 - rc) / b)
            tb = tb if side > 0 else math.pi - tb
            for off, bump in ((-0.035, 0.0), (0.0, 0.0005), (0.035, 0.0)):
                bead[tb + side * off] = bump
            if tread == "file":
                # edge of the tread cap: a molded line where the tread rubber meets the thin sidewall
                te = math.acos(0.0122 / a)
                te = te if side > 0 else math.pi - te
                for off, bump in ((-0.025, 0.0), (0.0, 0.0003), (0.025, 0.0)):
                    bead[te + side * off] = bump
        ts = sorted(set(ts) | set(bead))
    loop = []
    for t in ts:
        bump = bead.get(t, 0.0)
        loop.append((rc + (b + bump) * math.sin(t), (a + bump) * math.cos(t)))
    objs = [_revolve(name + "Tyre", loop, mats["tyre"], 144 if high else 96, origin)]
    if tread:
        objs.append(_tread(name + "Tread", kind, rc, a, b, top, mats["black"], origin))
    return objs


def _tread(name, kind, rc, a, b, top, mat, origin):
    """Blocks on the casing ellipse (rc, a, b), their tops reaching WHEEL_R on the crown."""
    verts, faces = [], []

    def block(phi, t, length, width, height, slant=0.0, taper=0.75, sink=0.0012):
        r, x = rc + b * math.sin(t), a * math.cos(t)
        nr, nx = math.sin(t) / b, math.cos(t) / a
        ln = math.hypot(nr, nx)
        nr, nx = nr / ln, nx / ln
        pr, px = nx, -nr  # along the profile
        cp, sp = math.cos(phi), math.sin(phi)
        pos = (x, r * cp, r * sp)
        nrm = (nx, nr * cp, nr * sp)
        prof = (px, pr * cp, pr * sp)
        circ = (0.0, -sp, cp)
        cs, ss = math.cos(slant), math.sin(slant)
        u = tuple(circ[q] * cs + prof[q] * ss for q in range(3))
        v = tuple(-circ[q] * ss + prof[q] * cs for q in range(3))
        base = len(verts)
        for lift, scale in ((-sink, 1.0), (height, taper)):
            for su, sv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                verts.append(tuple(pos[q] + nrm[q] * lift + u[q] * su * scale * length * 0.5
                                   + v[q] * sv * scale * width * 0.5 for q in range(3)))
        faces.extend([(base + 3, base + 2, base + 1, base), (base + 4, base + 5, base + 6, base + 7)])
        for e in range(4):
            e2 = (e + 1) % 4
            faces.append((base + e, base + e2, base + 4 + e2, base + 4 + e))

    h = WHEEL_R - top
    crown = math.pi / 2.0
    if kind in ("aero", "road", "tt", "ttrear"):
        # file tread: slick centre, staggered rows of low diamonds on the shoulders, slanted into chevrons
        rows = 200
        for i in range(rows):
            for side in (-1, 1):
                for row, off in enumerate((0.40, 0.64)):
                    phi = 2.0 * math.pi * (i + 0.5 * row) / rows
                    block(phi, crown + side * off, 0.0070, 0.0032, 0.00035, slant=side * 0.7, taper=0.6,
                          sink=0.0003)
    elif kind == "bmx":
        rows = 120
        for i in range(rows):
            phi = 2.0 * math.pi * i / rows
            if i % 2 == 0:
                block(phi, crown, 0.0085, 0.010, h)
                for side in (-1, 1):
                    block(phi, crown + side * 1.0, 0.0085, 0.008, h * 0.9, taper=0.7)
            else:
                for side in (-1, 1):
                    block(phi, crown + side * 0.48, 0.0085, 0.009, h)
    else:
        # city tread: herringbone blocks either side of a slick centre strip, staggered shoulder blocks
        rows = 180
        for i in range(rows):
            phi = 2.0 * math.pi * i / rows
            for side in (-1, 1):
                block(phi, crown + side * 0.34, 0.0095, 0.0045, h, slant=side * 0.6, taper=0.85, sink=0.0008)
            side = 1 if i % 2 else -1
            block(phi, crown + side * 0.92, 0.0080, 0.0060, h * 0.9, taper=0.85, sink=0.0008)
    return _finish(new_object(name, verts, faces, mat, origin), smooth=False)


def _rim_loop(kind, high):
    """Closed (radius, x) section of the rim: tyre channel with hooks, then the sidewall to the spoke bed."""
    k = KINDS[kind]
    deep = kind in ("aero", "tt", "ttrear")
    top, w = k["rim_top"], k["rim_w"]
    # right half from the middle of the channel outward and down to the spoke bed
    half = [(top - 0.0045, 0.0), (top - 0.0045, 0.0035), (top - 0.0028, 0.0058), (top - 0.0028, w - 0.0022),
            (top - 0.0004, w - 0.0021), (top, w - 0.0012), (top - 0.0004, w - 0.0002), (top - 0.0012, w)]
    if deep:
        # deep toroidal carbon section, widest a third of the way down, rounded spoke bed; the depth comes
        # from the kind (the time trial wheels are deeper, the rear one deeper still)
        side = [(top - f * k["depth"], w + dx) for f, dx in
                ((0.119, 0.0007), (0.239, 0.0013), (0.378, 0.0014), (0.517, 0.0009), (0.636, -0.0002),
                 (0.746, -0.0019), (0.835, -0.0040), (0.905, -0.0064), (0.954, -0.0092),
                 (0.984, -0.0115), (1.0, 0.0))]
    else:
        # box rim: flat sidewall, rounded corner, slightly peaked spoke bed with the nipple holes
        depth = 0.020 if kind != "road" else 0.019
        side = [(top - depth + 0.0065, w), (top - depth + 0.0042, w - 0.0005), (top - depth + 0.0022, w - 0.0018),
                (top - depth + 0.0008, w - 0.0040), (top - depth + 0.0002, w * 0.45), (top - depth, 0.0)]
    if not high:
        half = half[:2] + half[3:4] + half[5:6] + half[7:]
        side = side[1::2] if deep else side[0:1] + side[2:3] + side[4:]
        side = side if side[-1][1] == 0.0 else side + [(top - (k["depth"] if deep else 0.019), 0.0)]
    right = half + side
    return right + [(r, -x) for r, x in reversed(right[1:-1])], right[-1][0]


def _hub_loop(fl_x, fl_r, fl_t, rear, high):
    """(radius, x) section of the hub shell: end cap, rotor carrier on the left, flanges, then the freehub body
    and its end cap (rear) or a collar mirroring the carrier and the end cap (front), closed through the bore."""
    xl, xr = fl_x
    end = HUB_END_REAR if rear else HUB_END_FRONT
    carrier = ROTOR_X - ROTOR_T * 0.8  # the rotor carrier ends under the lockring
    pts = [(BORE_R, -end), (CAP_R - 0.0006, -end), (CAP_R, -end + 0.0006), (CAP_R, carrier),
           (0.0170, carrier), (0.0170, -0.0480), (0.0150, -0.0475)]
    for xf in (xl, xr):
        h = fl_t * 0.5
        flange = [(0.0145, xf - h - 0.003), (fl_r - 0.0015, xf - h), (fl_r, xf - h + 0.0006),
                  (fl_r, xf + h - 0.0006), (fl_r - 0.0015, xf + h), (0.0140, xf + h + 0.0025)]
        if not high:
            flange = flange[0:2] + flange[4:]
        pts += flange
        if xf == xl:
            mid = (xl + xr) * 0.5
            pts += [(0.0125, xl + 0.012), (0.0115, mid), (0.0125, xr - 0.012)]
    if rear:
        pts += [(0.0165, xr + 0.004), (0.0165, CASSETTE_LOCK_X), (CAP_R, CASSETTE_LOCK_X)]
    else:
        collar = LOCK_T * 0.5 - ROTOR_LOCK_X  # as far out as the lockring on the left
        pts += [(0.0150, 0.0475), (0.0160, 0.0490), (0.0160, collar - 0.0012), (0.0148, collar), (CAP_R, collar)]
    pts += [(CAP_R, end - 0.0006), (CAP_R - 0.0006, end), (BORE_R, end)]
    return pts


def _rotor(name, mats, spider_mat, high, origin):
    objs = []
    x = ROTOR_X
    if high:
        # braking ring with staggered cut-outs, the outer edge left whole
        radii = [0.0610, 0.0640, 0.0670, 0.0700, 0.0730, 0.0760, 0.0785, ROTOR_R]
        keep = lambda i, j: not ((j in (1, 2) and i % 4 == 0) or (j in (4, 5) and i % 4 == 2))  # noqa: E731
        objs.append(_polar_plate(name + "Rotor", radii, 120, keep, x, ROTOR_T, mats["rotor"], origin))
        objs.append(_polar_plate(name + "RotorCarrier", [0.0168, 0.0225, 0.0265], 48, lambda i, j: True,
                                 x, ROTOR_T * 1.6, spider_mat, origin))
        arms = 6
    else:
        objs.append(_polar_plate(name + "Rotor", [0.0610, ROTOR_R], 48, lambda i, j: True, x, ROTOR_T,
                                 mats["rotor"], origin))
        objs.append(_polar_plate(name + "RotorCarrier", [0.0168, 0.0265], 24, lambda i, j: True, x,
                                 ROTOR_T * 1.6, spider_mat, origin))
        arms = 6
    steps = 8 if high else 4
    for k in range(arms):
        # flat, gently curved spider arms from the carrier, flaring into a pad riveted under the braking ring
        a0 = 2.0 * math.pi * k / arms
        line = []
        for s in range(steps + 1):
            f = s / steps
            r = 0.0230 + f * (0.0650 - 0.0230)
            a = a0 + 0.30 * f - 0.06 * f * f
            pad = max(0.0, (f - 0.4) / 0.6) ** 2
            line.append((r * math.cos(a), r * math.sin(a), 0.0085 - 0.0030 * f + 0.0095 * pad))
        pts, faces = [], []
        for s, (y, z, w) in enumerate(line):
            (y0, z0, _), (y1, z1, _) = line[max(s - 1, 0)], line[min(s + 1, steps)]
            ln = math.hypot(y1 - y0, z1 - z0)
            py, pz = -(z1 - z0) / ln * w * 0.5, (y1 - y0) / ln * w * 0.5
            pts += [(y + py, z + pz), (y - py, z - pz)]
            if s:
                faces.append((2 * s - 2, 2 * s - 1, 2 * s + 1, 2 * s))
        objs.append(_solid(name + "RotorArm%d" % k, pts, faces, x, ROTOR_T * 1.3, spider_mat, origin))
    return objs


def _lockring(name, x, r_in, r_out, depth, mat, high, origin):
    if high:
        keep = lambda i, j: j == 0 or i % 2 == 0  # noqa: E731  notches for the tool
        return _polar_plate(name, [r_in, r_out - 0.0018, r_out], 24, keep, x, depth, mat, origin)
    return _polar_plate(name, [r_in, r_out], 16, lambda i, j: True, x, depth, mat, origin)


def _cog(name, teeth, x, mat, high, origin):
    rp = CHAIN_PITCH / (2.0 * math.sin(math.pi / teeth))
    r_in = 0.0165  # on the freehub body
    if not high:
        return _polar_plate(name, [r_in, rp + 0.0012], 32, lambda i, j: True, x, COG_T, mat, origin)
    # tooth outline: root valley, flank, narrow tip
    shape = ((0.0, rp - 0.0036), (0.16, rp - 0.0029), (0.30, rp - 0.0002), (0.42, rp + 0.0022),
             (0.58, rp + 0.0022), (0.70, rp - 0.0002), (0.84, rp - 0.0029))
    pts, faces = [], []
    m = teeth * len(shape)
    for t in range(teeth):
        for f, r in shape:
            a = 2.0 * math.pi * (t + f) / teeth
            pts.append((r * math.cos(a), r * math.sin(a)))
            pts.append((r_in * math.cos(a), r_in * math.sin(a)))
    for q in range(m):
        q2 = (q + 1) % m
        faces.append((2 * q, 2 * q2, 2 * q2 + 1, 2 * q + 1))
    return _solid(name, pts, faces, x, COG_T, mat, origin)


def _build_detailed(name, axle_y, mats, with_cassette, detail, slug):
    """mid (LOD1) and high (LOD0): shaped tyre, rim, hub, laced spokes, rotor and cassette."""
    kind = SLUG_KIND.get(slug, "road")
    if kind == "tt":
        kind = "ttrear" if with_cassette else "tt"
    k = KINDS[kind]
    high = detail == "high"
    origin = (0.0, axle_y, WHEEL_R)
    deep = kind in ("aero", "tt", "ttrear")
    hub_mat = mats["black"] if deep else mats["metal"]
    spoke_mat = mats["black"] if deep else mats["metal"]
    objs = _tyre(name, kind, mats, detail, origin)
    rim_loop, bed = _rim_loop(kind, high)
    objs.append(_revolve(name + "Rim", rim_loop, mats["rim"], 96 if high else 48, origin))

    # hub: flanges left and right; a rear hub's drive-side flange sits inboard of the cassette
    hole_r, fl_t = k["flange"]
    fl_x = (-0.0345, 0.0225) if with_cassette else (-0.0345, 0.0345)
    objs.append(_revolve(name + "Hub", _hub_loop(fl_x, hole_r + 0.0038, fl_t, with_cassette, high),
                         hub_mat, 48 if high else 24, origin))

    # spokes: rim hole i alternates left/right flange; leading and trailing spokes alternate per flange
    n = k["spokes"][1 if with_cassette else 0]
    cross = k["cross"]
    rim_off = 0.0 if deep else 0.0015
    for i in range(n):
        side = -1 if i % 2 == 0 else 1
        lead = 1 if (i // 2) % 2 == 0 else -1
        phi = 2.0 * math.pi * i / n
        alpha = phi + lead * cross * 4.0 * math.pi / n
        xf = fl_x[0] if side < 0 else fl_x[1]
        # J-bend spokes: heads alternate inside and outside of the flange, the spoke leaves the other face
        face = 0.0 if k["blade"] else -side * lead * fl_t * 0.5
        hub = (xf + face, hole_r * math.cos(alpha), hole_r * math.sin(alpha))
        r_end = bed + 0.0012
        rim = (side * rim_off, r_end * math.cos(phi), r_end * math.sin(phi))
        tag = "%d" % i
        if k["blade"]:
            objs.append(_rod(name + "Spoke" + tag, hub, rim, 0.0011, spoke_mat, origin,
                             segments=8 if high else 4, width=0.0009))
        else:
            objs.append(_rod(name + "Spoke" + tag, hub, rim, 0.0010, spoke_mat, origin, segments=6 if high else 5))
        if high:
            # nipple at the rim, along the spoke
            d = [hub[q] - rim[q] for q in range(3)]
            ln = math.sqrt(sum(c * c for c in d))
            d = [c / ln for c in d]
            p0 = tuple(rim[q] + d[q] * 0.0003 for q in range(3))
            p1 = tuple(rim[q] + d[q] * (0.0085 if deep else 0.0105) for q in range(3))
            objs.append(_rod(name + "Nipple" + tag, p0, p1, 0.0017, mats["metal"] if not deep else spoke_mat,
                             origin, segments=6))
            if not k["blade"]:
                head_x = xf - face * 1.0 + (-1 if face > 0 else 1) * 0.0006
                objs.append(_rod(name + "SpokeHead" + tag, (head_x - 0.0006, hub[1], hub[2]),
                                 (head_x + 0.0006, hub[1], hub[2]), 0.0019, spoke_mat, origin, segments=6))

    # valve: Presta stem through the spoke bed between two spoke holes, with its rim nut
    phi = math.pi / n
    c, s = math.cos(phi), math.sin(phi)
    out = 0.016 if deep else 0.022

    def at(r):
        return (0.0, r * c, r * s)

    objs.append(_rod(name + "Valve", at(bed + 0.004), at(bed - out), 0.0030, mats["metal"], origin,
                     segments=12 if high else 6))
    objs.append(_rod(name + "ValveNut", at(bed + 0.0005), at(bed - 0.0040), 0.0050, mats["metal"], origin,
                     segments=8 if high else 6))
    if high:
        objs.append(_rod(name + "ValveCore", at(bed - out + 0.001), at(bed - out - 0.007), 0.0013, mats["metal"],
                         origin, segments=8))
        objs.append(_rod(name + "ValveTip", at(bed - out - 0.006), at(bed - out - 0.0085), 0.0021, mats["metal"],
                         origin, segments=8))

    # disc rotor on the left, centre-lock with its lockring outboard
    objs += _rotor(name, mats, mats["black"] if deep else mats["rotor"], high, origin)
    objs.append(_lockring(name + "Lockring", ROTOR_LOCK_X, CAP_R, 0.0200, LOCK_T, mats["metal"], high, origin))
    if with_cassette:
        for i, teeth in enumerate(COGS):
            objs.append(_cog(name + "Cog%d" % i, teeth, COG_X0 + i * COG_STEP, mats["metal"], high, origin))
        objs.append(_lockring(name + "CassetteLock", CASSETTE_LOCK_X, CAP_R, 0.0180, CASSETTE_LOCK_T,
                              mats["metal"], high, origin))
    return objs
