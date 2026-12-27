"""Drivetrain of the bike models, per detail level (make_bike_models.py).

The crankset is its own part: the game turns it around the bottom bracket axle (X), so it is modelled
at crank angle 180 degrees (WLPose::PedalAxle): the right arm points forward (+Y), the left one back.
The arm ends carry the pedal axles at CRANK from the axle and CRANK_X outward, where the game's pedal
bodies and the rider's feet sit. Chain and derailleur do not move and belong to the frame.

low is the model of 38.4. mid and high (41.1) build the crankset of the bike's kind (road double with a
4-arm spider, classic 5-arm, closed time trial ring, trekking triple, city single ring, BMX sprocket), a
chain of alternating links around ring, the cassette's 19 tooth cog and the jockey wheels, the derailleurs
(rear: hanger, knuckles, parallelogram and cage; front: tab, link body and a two-plate cage) and the bottom
bracket cups with the spacers; high adds ring teeth, two plates and a roller per chain link and bolts. Every
level keeps the arm ends and outer faces of low, so the feet stay put.
"""
import math

import bmesh
from mathutils import Vector

from bike_contacts import BB, CHAIN_X, CRANK, CRANK_X
from bike_mesh import CHAIN_COG, CHAIN_PITCH, REAR_AXLE, SEAT_DIR, cylinder, new_object, sweep

PITCH = CHAIN_PITCH
RING_X = CHAIN_X + 0.002    # the big (or only) ring, inside the right arm
RING_STEP = 0.0045          # ring to ring on a double or triple
RING_T = 0.0019             # ring thickness
ARM_OUT = CRANK_X + 0.0015  # outer face of the arms; the caps on the spindle reach CRANK_X + 0.0025 like low
ARM_END = CRANK + 0.0018    # the squared arm end just covers the pedal thread at CRANK
COG_R = PITCH / (2.0 * math.sin(math.pi / CHAIN_COG))  # the cassette cog under the chain (0.0386)

# Per bike: rings (teeth, outside in), spider (arms, bolt circle radius), arm section (half width at the
# axle and at the pedal, half thickness at both, superellipse exponent), materials of arms, spider and rings,
# arm cap style and the rear derailleur's cage length (None: single speed)
KINDS = {
    "aeroad": dict(rings=(50, 34), spider=(4, 0.055), arm=(0.0165, 0.0115, 0.0105, 0.0075, 4.0), arms="black",
                   spider_mat="black", ring_mat="black", caps="road", cage=0.056),
    "alu": dict(rings=(50, 34), spider=(4, 0.055), arm=(0.0165, 0.0115, 0.0105, 0.0075, 4.0), arms="black",
                spider_mat="black", ring_mat="metal", caps="road", cage=0.056),
    "tt": dict(rings=(54,), spider=None, arm=(0.0165, 0.0115, 0.0105, 0.0075, 4.0), arms="black",
               spider_mat="black", ring_mat="black", caps="road", cage=0.056),
    "steel": dict(rings=(52, 42), spider=(5, 0.065), arm=(0.0150, 0.0105, 0.0095, 0.0072, 3.0), arms="metal",
                  spider_mat="metal", ring_mat="metal", caps="dust", cage=0.056),
    "trekking": dict(rings=(48, 36, 26), spider=(4, 0.052), arm=(0.0160, 0.0110, 0.0100, 0.0075, 3.0), arms="metal",
                     spider_mat="metal", ring_mat="black", caps="dust", cage=0.076),
    "damen": dict(rings=(38,), spider=(5, 0.055), arm=(0.0160, 0.0110, 0.0100, 0.0075, 3.0), arms="metal",
                  spider_mat="metal", ring_mat="metal", caps="dust", cage=None),
    "bmx": dict(rings=(25,), spider=None, arm=(0.0130, 0.0120, 0.0115, 0.0110, 2.4), arms="black",
                spider_mat="black", ring_mat="metal", caps="bolt", cage=None),
}


def build_crank(mats, detail="low", slug="aeroad"):
    """Chainring and arms around the bottom bracket axle, in bike coordinates (origin moved by the caller)."""
    if detail != "low":
        return _crankset(mats, detail == "high", slug)
    ring_mat = mats["black" if slug in ("aeroad", "tt") else "metal"]
    objs = [cylinder("Chainring", (CHAIN_X, 0.0, BB[1]), 0.10, 0.006, ring_mat, segments=24)]
    for side in (-1, 1):
        # the arm runs 1 cm inside its outer face, like the primitive crank of AWLBike
        x = side * (CRANK_X - 0.01)
        objs.append(sweep("Crank" + ("R" if side > 0 else "L"), [(x, 0.0, BB[1]), (x, side * CRANK, BB[1])],
                          0.025, 0.025, mats["black"], segments=4, tail=1.0))
    return objs


def build_chain(mats, detail="low", slug="aeroad"):
    """Chain from the chainring to the cassette on the right."""
    if detail != "low":
        return _drivetrain(mats, detail == "high", slug)
    top = sweep("ChainTop", [(CHAIN_X, 0.0, 0.40), (CHAIN_X, REAR_AXLE[0], 0.39)], 0.008, 0.008, mats["metal"], segments=4, tail=1.0)
    bottom = sweep("ChainBottom", [(CHAIN_X, 0.0, 0.20), (CHAIN_X, REAR_AXLE[0], 0.29)], 0.008, 0.008, mats["metal"], segments=4, tail=1.0)
    return [top, bottom]


# --- mesh helpers: each returns (verts, faces); Geo collects them into one object per material ----------

class Geo:
    def __init__(self):
        self.verts, self.faces = [], []

    def add(self, part):
        verts, faces = part
        offset = len(self.verts)
        self.verts += verts
        self.faces += [tuple(i + offset for i in f) for f in faces]


def emit(name, geo, mat, sharp=40.0):
    """One object; normals point outward, edges sharper than `sharp` degrees stay hard, the rest is smooth."""
    obj = new_object(name, geo.verts, geo.faces, mat)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    limit = math.radians(sharp)
    for edge in bm.edges:
        if edge.is_manifold and edge.calc_face_angle(0.0) > limit:
            edge.smooth = False
    bm.to_mesh(obj.data)
    bm.free()
    return obj


def _x(x, y, z):
    return x(y, z) if callable(x) else x


def prism(outline, x0, x1):
    """A plate: a (y, z) outline between the faces x0 and x1 (numbers or functions of y, z)."""
    n = len(outline)
    verts = [(_x(x0, y, z), y, z) for y, z in outline] + [(_x(x1, y, z), y, z) for y, z in outline]
    faces = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    faces += [tuple(range(n)), tuple(range(2 * n - 1, n - 1, -1))]
    return verts, faces


def band(outer, inner, x0, x1, closed=True):
    """A plate between two (y, z) curves of equal length, e.g. a chainring between teeth and inner edge."""
    n = len(outer)
    verts = []
    for curve, x in ((outer, x0), (outer, x1), (inner, x0), (inner, x1)):
        verts += [(_x(x, y, z), y, z) for y, z in curve]
    faces = []
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        faces += [(i, j, n + j, n + i), (2 * n + i, 3 * n + i, 3 * n + j, 2 * n + j),
                  (n + i, n + j, 3 * n + j, 3 * n + i), (i, 2 * n + i, 2 * n + j, j)]
    if not closed:
        faces += [(0, n, 3 * n, 2 * n), (n - 1, 3 * n - 1, 4 * n - 1, 2 * n - 1)]
    return verts, faces


def loft(path, sizes, seg, p=2.0, ref=(1.0, 0.0, 0.0), axis=None):
    """Superellipse sections (half sizes along the ref direction and across it) along a 3D path, capped.
    With an axis, every section lies square to it (a straight part whose centre line shifts sideways)."""
    verts, faces = [], []
    for i, point in enumerate(path):
        tangent = Vector(axis) if axis else \
            (Vector(path[min(i + 1, len(path) - 1)]) - Vector(path[max(i - 1, 0)])).normalized()
        r = Vector(ref) if abs(tangent.dot(Vector(ref))) < 0.9 else Vector((0.0, 0.0, 1.0))
        lateral = (r - tangent * r.dot(tangent)).normalized()
        normal = tangent.cross(lateral)
        hl, hn = sizes[i]
        for k in range(seg):
            a = 2.0 * math.pi * k / seg
            c, s = math.cos(a), math.sin(a)
            u = math.copysign(abs(c) ** (2.0 / p), c)
            w = math.copysign(abs(s) ** (2.0 / p), s)
            verts.append(tuple(Vector(point) + lateral * (hl * u) + normal * (hn * w)))
    for i in range(len(path) - 1):
        for k in range(seg):
            k2 = (k + 1) % seg
            faces.append((i * seg + k, i * seg + k2, (i + 1) * seg + k2, (i + 1) * seg + k))
    last = (len(path) - 1) * seg
    faces += [tuple(range(seg - 1, -1, -1)), tuple(last + k for k in range(seg))]
    return verts, faces


def rod(a, b, r, seg):
    """Round rod from a to b."""
    return loft([a, b], [(r, r), (r, r)], seg)


def disc(c, r, x0, x1, seg):
    """Round disc around the X axis through c = (y, z)."""
    return rod((x0, c[0], c[1]), (x1, c[0], c[1]), r, seg)


def circle(c, r, seg, a0=0.0):
    return [(c[0] + r * math.cos(a0 + 2.0 * math.pi * k / seg), c[1] + r * math.sin(a0 + 2.0 * math.pi * k / seg))
            for k in range(seg)]


def pitch_r(teeth):
    return PITCH / (2.0 * math.sin(math.pi / teeth))


def teeth_outline(n, c, rise=0.0020, seat=0.0040, phase=0.0):
    """Sprocket outline: a round roller seat and a rounded tip per tooth, counter-clockwise."""
    R, step, pts = pitch_r(n), 2.0 * math.pi / n, []
    for i in range(n):
        a = phase + i * step
        ca, sa = math.cos(a), math.sin(a)
        for k in (-62.0, -31.0, 0.0, 31.0, 62.0):
            kc, ks = math.cos(math.radians(k)), math.sin(math.radians(k))
            pts.append((c[0] + R * ca - seat * (ca * kc + sa * ks), c[1] + R * sa - seat * (sa * kc - ca * ks)))
        tip = a + 0.5 * step
        for d, h in ((-1.0, 0.8), (0.0, 1.0), (1.0, 0.8)):
            b = tip + d * 0.0011 / R
            pts.append((c[0] + (R + rise * h) * math.cos(b), c[1] + (R + rise * h) * math.sin(b)))
    return pts


def inner_curve(outer, c, radius):
    """Inner edge of a ring: radius(angle) at the angle of every outer point."""
    out = []
    for y, z in outer:
        a = math.atan2(z - c[1], y - c[0])
        out.append((c[0] + radius(a) * math.cos(a), c[1] + radius(a) * math.sin(a)))
    return out


def sprocket(n, c, x, thick, radius, high, mid_seg=64, rise=0.0020, seat=0.0040):
    """Toothed ring (high) or a plain one (mid) between radius(angle) and the teeth."""
    outer = teeth_outline(n, c, rise, seat) if high else circle(c, pitch_r(n) + rise * 0.6, mid_seg)
    return band(outer, inner_curve(outer, c, radius), x - 0.5 * thick, x + 0.5 * thick)


def bump(a, centres, width):
    """1 on the centre angles, falling to 0 at +-width (cos^2)."""
    best = 0.0
    for b in centres:
        d = abs((a - b + math.pi) % (2.0 * math.pi) - math.pi)
        if d < width:
            best = max(best, math.cos(0.5 * math.pi * d / width) ** 2)
    return best


def polar(c, r, a):
    return (c[0] + r * math.cos(a), c[1] + r * math.sin(a))


# --- crankset ---------------------------------------------------------------------------------------------

def _arm(side, kind, high):
    """Crank arm from the round boss on the axle to the squared pedal end; outer face flat at ARM_OUT."""
    hw0, hw1, hx0, hx1, p = kind["arm"]
    boss = max(hw0 + 0.004, 0.019)
    fillet = 0.035
    end0 = ARM_END - 0.011
    nb, nf, ne = (7, 6, 7) if high else (3, 3, 3)
    us = [-boss * math.cos(t) for t in (0.25 + (0.5 * math.pi - 0.25) * k / nb for k in range(nb))]
    us += [fillet * k / nf for k in range(nf)] + [0.5 * (fillet + end0)]
    us += [end0 + (ARM_END - end0) * (k / ne) ** 0.7 for k in range(ne + 1)]
    path, sizes = [], []
    for u in us:
        base_w = hw0 + (hw1 - hw0) * max(u, 0.0) / CRANK
        hx = hx0 + (hx1 - hx0) * max(u, 0.0) / CRANK
        if u < 0.0:
            hw = math.sqrt(max(boss * boss - u * u, 0.0))
        elif u < fillet:
            hw = base_w + (boss - hw0) * (0.5 + 0.5 * math.cos(math.pi * u / fillet))
        else:
            hw = base_w
        if u > end0:
            f = max(1.0 - ((u - end0) / (ARM_END - end0)) ** 4, 0.0) ** 0.25
            hw *= max(f, 0.35)
            hx *= 0.65 + 0.35 * max(f, 0.35)
        path.append((side * (ARM_OUT - hx), BB[0] + side * u, BB[1]))
        sizes.append((hx, hw))
    return loft(path, sizes, 24 if high else 10, p, axis=(0.0, side, 0.0))


def _spider_arm(angle, r0, rb, w0, pad, x_in, x_out, high):
    """Spider arm from the hub to a round bolt pad, as a plate whose faces follow the radius."""
    steps = 4 if high else 2
    local = [(r0 + (rb - r0) * k / steps, -(w0 + (pad - w0) * k / steps)) for k in range(steps)]
    local += [(rb + pad * math.cos(t), pad * math.sin(t))
              for t in (-0.5 * math.pi + math.pi * k / (8 if high else 4) for k in range((8 if high else 4) + 1))]
    local += [(r0 + (rb - r0) * k / steps, w0 + (pad - w0) * k / steps) for k in range(steps - 1, -1, -1)]
    ca, sa = math.cos(angle), math.sin(angle)
    outline = [(BB[0] + u * ca - w * sa, BB[1] + u * sa + w * ca) for u, w in local]
    rad = lambda y, z: math.hypot(y - BB[0], z - BB[1])
    t = lambda y, z: min(max((rad(y, z) - r0) / (rb - r0), 0.0), 1.0)
    return prism(outline, lambda y, z: x_in[0] + (x_in[1] - x_in[0]) * t(y, z),
                 lambda y, z: x_out[0] + (x_out[1] - x_out[0]) * t(y, z))


def _crankset(mats, high, slug):
    kind = KINDS[slug]
    c = (BB[0], BB[1])
    geo = {"black": Geo(), "metal": Geo()}
    arms, spider_g, rings_g = geo[kind["arms"]], geo[kind["spider_mat"]], geo[kind["ring_mat"]]
    bolts = geo["metal"]
    seg = 20 if high else 10
    for side in (-1, 1):
        arms.add(_arm(side, kind, high))
    # spindle through the bottom bracket, its ends inside the arm bosses
    geo["metal"].add(disc(c, 0.0095 if slug == "bmx" else 0.012, -ARM_OUT + 0.001, ARM_OUT - 0.001, seg))
    # caps on the spindle ends: preload cap left (road), dust caps (square taper), bolts (BMX)
    cap_r, cap_sides = {"road": (0.0105, (-1,)), "dust": (0.011, (-1, 1)), "bolt": (0.0075, (-1, 1))}[kind["caps"]]
    for side in cap_sides:
        (geo["metal"] if kind["caps"] == "bolt" else geo["black"]).add(
            disc(c, cap_r, side * (ARM_OUT - 0.001), side * (CRANK_X + 0.0025), seg))
    # spacers on the spindle from the bearing cups (x +-0.0505) to the arms, a preload ring on the left
    arm_in = ARM_OUT - 2.0 * kind["arm"][2]
    for side in (-1, 1):
        geo["black"].add(disc(c, 0.0140, side * 0.0500, side * (arm_in + 0.0005), seg))
    knurl = [polar(c, 0.0172 if k % 2 else 0.0162, math.pi * k / 18) for k in range(36)] if high else circle(c, 0.017, 12)
    geo["metal" if kind["arms"] == "black" else "black"].add(prism(knurl, -(arm_in + 0.0005), -(arm_in - 0.0045)))
    if kind["caps"] == "road" and high:
        # pinch bolts of the left arm, across the arm behind the boss
        for x in (ARM_OUT - 0.0055, ARM_OUT - 0.0135):
            geo["metal"].add(rod((-x, BB[0] - 0.026, BB[1] - 0.0185), (-x, BB[0] - 0.026, BB[1] + 0.0185), 0.0032, 12))

    rings = kind["rings"]
    xs = [RING_X - i * RING_STEP for i in range(len(rings))]
    spider = kind["spider"]
    if spider:
        n_arms, bolt_r = spider
        offset = math.pi / n_arms if n_arms == 4 else 0.0  # 4 arms as an X, the 5-arm crank has one under the arm
        angles = [offset + 2.0 * math.pi * k / n_arms for k in range(n_arms)]
        pad = 0.0075
        x_tip = RING_X + 0.5 * RING_T
        for a in angles:
            spider_g.add(_spider_arm(a, 0.006, bolt_r, 0.0135, pad, (x_tip + 0.005, x_tip), (ARM_OUT - 0.017, x_tip + 0.0045), high))
            bolt = polar(c, bolt_r, a)
            inner_ring = xs[1] if len(rings) > 1 else xs[0]
            bolts.add(disc(bolt, 0.0042, inner_ring - 0.5 * RING_T - 0.0006, x_tip + 0.0045, 12 if high else 6))
            bolts.add(disc(bolt, 0.0055, x_tip + 0.0040, x_tip + 0.0058, 16 if high else 8))
        if len(rings) == 3:
            # the granny ring bolts to bosses on the back of the spider
            for a in angles:
                boss = polar(c, 0.037, a)
                spider_g.add(disc(boss, 0.0052, xs[2] + 0.5 * RING_T, x_tip + 0.004, 12 if high else 6))
        for i, (n, x) in enumerate(zip(rings, xs)):
            body = pitch_r(n) - 0.012
            bolt_circle = 0.037 if i == 2 else bolt_r
            if body - bolt_circle > 0.012:
                # wide ring: tabs reach in to the bolts
                radius = lambda a, body=body, b=bolt_circle: body - (body - (b - 0.007)) * bump(a, angles, 0.24)
            else:
                radius = lambda a, b=bolt_circle: b - 0.007
            rings_g.add(sprocket(n, c, x, RING_T, radius, high))
    elif slug == "tt":
        # single aero ring with a closed disc over the spider
        rings_g.add(sprocket(rings[0], c, xs[0], RING_T, lambda a: pitch_r(rings[0]) - 0.019, high))
        rim = pitch_r(rings[0]) - 0.010
        n = 72 if high else 32
        dome = lambda y, z: xs[0] + 0.5 * RING_T + 0.0005 + 0.0075 * (1.0 - (math.hypot(y - c[0], z - c[1]) / rim) ** 2)
        spider_g.add(band(circle(c, rim, n), circle(c, 0.019, n), xs[0] + 0.5 * RING_T - 0.0005, dome))
    else:
        # BMX: sprocket with five windows on a hub
        spokes = [2.0 * math.pi * k / 5 for k in range(5)]
        rings_g.add(sprocket(rings[0], c, xs[0], 0.0030, lambda a: 0.039 - 0.022 * bump(a, spokes, 0.30), high,
                             mid_seg=60, rise=0.0026))
        spider_g.add(disc(c, 0.022, xs[0] + 0.001, ARM_OUT - 0.018, 24 if high else 12))
        for a in spokes:
            bolts.add(disc(polar(c, 0.0285, a + math.pi / 5), 0.0035, xs[0] + 0.0015, xs[0] + 0.0030, 8))
    return [emit("Crank" + k.capitalize(), g, mats[k]) for k, g in geo.items() if g.faces]


# --- chain and derailleurs --------------------------------------------------------------------------------

def chain_x(y):
    """The chain line: from the big ring straight back to the cog at CHAIN_X."""
    t = min(max((y - REAR_AXLE[0]) / (BB[0] - REAR_AXLE[0]), 0.0), 1.0)
    return CHAIN_X + (RING_X - CHAIN_X) * t


def belt(circles):
    """Closed chain path (y, z) around (centre, radius, wrap) circles in running order; wrap +1 is
    counter-clockwise in the YZ plane, -1 clockwise (the upper jockey wheel). Returns points and the
    tangent runs (start, end) between the circles."""
    n = len(circles)
    runs = []
    for i in range(n):
        (c1, r1, s1), (c2, r2, s2) = circles[i], circles[(i + 1) % n]
        p1, p2 = s1 * r1, s2 * r2
        dy, dz = c2[0] - c1[0], c2[1] - c1[1]
        d = math.hypot(dy, dz)
        phi, alpha = math.atan2(dz, dy), math.acos((p1 - p2) / d)
        for sign in (1.0, -1.0):
            nrm = (math.cos(phi + sign * alpha), math.sin(phi + sign * alpha))
            t1 = (c1[0] + p1 * nrm[0], c1[1] + p1 * nrm[1])
            t2 = (c2[0] + p2 * nrm[0], c2[1] + p2 * nrm[1])
            if (t2[0] - t1[0]) * -nrm[1] + (t2[1] - t1[1]) * nrm[0] > 0.0:
                break
        runs.append((t1, t2))
    pts = []
    for i, (cen, r, s) in enumerate(circles):
        start, end = runs[i - 1][1], runs[i][0]
        a0 = math.atan2(start[1] - cen[1], start[0] - cen[0])
        a1 = math.atan2(end[1] - cen[1], end[0] - cen[0])
        delta = (a1 - a0) % (2.0 * math.pi) if s > 0 else -((a0 - a1) % (2.0 * math.pi))
        steps = max(2, int(abs(delta) / math.radians(2.0)))
        pts += [polar(cen, r, a0 + delta * k / steps) for k in range(steps + 1)]
    return pts, runs


def resample(pts, count=None):
    """Points at equal steps along the closed polyline: the roller centres (count of them, even)."""
    seglen = [math.dist(pts[i], pts[(i + 1) % len(pts)]) for i in range(len(pts))]
    total = sum(seglen)
    if count is None:
        count = int(round(total / PITCH / 2.0)) * 2
    step, out, i, acc = total / count, [], 0, 0.0
    for k in range(count):
        s = k * step
        while acc + seglen[i] < s:
            acc += seglen[i]
            i += 1
        t = (s - acc) / seglen[i] if seglen[i] > 0 else 0.0
        a, b = pts[i], pts[(i + 1) % len(pts)]
        out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out


def _links(rollers, wide, high):
    """Chain: inner and outer links alternating. high: two plates per link and a roller between the inner
    plates; mid: one solid per link with a coarser outline, the outer links wider than the inner ones."""
    k = 1.35 if wide else 1.0  # BMX chain is 1/8 inch
    plates, rolls = Geo(), Geo()
    n = len(rollers)
    arc = [45 * j for j in range(5)] if high else [0, 90, 180]
    for i in range(n):
        a, b = rollers[i], rollers[(i + 1) % n]
        d = (b[0] - a[0], b[1] - a[1])
        length = math.hypot(*d)
        u = (d[0] / length, d[1] / length)
        w = (-u[1], u[0])
        inner = i % 2 == 0
        end, waist = (0.0052, 0.0040) if inner else (0.0059, 0.0043)
        local = [(end * math.cos(t), end * math.sin(t)) for t in (math.radians(90 + q) for q in arc)]
        local.append((0.5 * length, -waist))
        local += [(length + end * math.cos(t), end * math.sin(t)) for t in (math.radians(-90 + q) for q in arc)]
        local.append((0.5 * length, waist))
        outline = [(a[0] + u[0] * p + w[0] * q, a[1] + u[1] * p + w[1] * q) for p, q in local]
        cx = 0.5 * (chain_x(a[0]) + chain_x(b[0]))
        x0, x1 = ((0.0011, 0.0019) if inner else (0.0019, 0.0028))
        if not high:
            plates.add(prism(outline, cx - x1 * k, cx + x1 * k))
            continue
        for side in (-1, 1):
            plates.add(prism(outline, cx + side * x0 * k, cx + side * x1 * k))
        rolls.add(disc(a, 0.0038, chain_x(a[0]) - 0.0011 * k, chain_x(a[0]) + 0.0011 * k, 8))
    return plates, rolls


def pill(c, size, x0, x1, seg, bevel, p=2.0):
    """Rounded block along X through c = (y, z): superellipse section of half sizes (y, z), its two end
    edges rounded with `bevel` (a knuckle, a pulley hub, a derailleur body)."""
    hy, hz = size
    prof = [(x0 + bevel * (1.0 - math.cos(t)), bevel * (1.0 - math.sin(t)))
            for t in (0.5 * math.pi * k / 3 for k in range(4))]
    prof += [(x1 - x, d) for x, d in reversed([(x - x0, d) for x, d in prof])]
    return loft([(x, c[0], c[1]) for x, _ in prof], [(hz - d, hy - d) for _, d in prof], seg, p,
                ref=(0.0, 0.0, 1.0), axis=(1.0, 0.0, 0.0))


def capsule(c1, r1, c2, r2, seg, waist=0.0):
    """Plate outline (y, z) around two circles, its sides drawn in by `waist` in the middle."""
    length = math.dist(c1, c2)
    u = ((c2[0] - c1[0]) / length, (c2[1] - c1[1]) / length)
    w = (-u[1], u[0])
    at = lambda c, a, b: (c[0] + u[0] * a + w[0] * b, c[1] + u[1] * a + w[1] * b)
    half = seg // 2
    side = [(length * k / half, r1 + (r2 - r1) * k / half - waist * math.sin(math.pi * k / half)) for k in range(1, half)]
    pts = [at(c2, r2 * math.cos(t), r2 * math.sin(t)) for t in (-0.5 * math.pi + math.pi * k / half for k in range(half + 1))]
    pts += [at(c1, a, h) for a, h in reversed(side)]
    pts += [at(c1, r1 * math.cos(t), r1 * math.sin(t)) for t in (0.5 * math.pi + math.pi * k / half for k in range(half + 1))]
    pts += [at(c1, a, -h) for a, h in side]
    return pts


def zigzag(n, c, rise=0.0018, seat=0.0030):
    """Cheap sprocket outline (mid): a tip and a seat per tooth."""
    r, step = pitch_r(n), math.pi / n
    return [polar(c, r + (rise if k % 2 else -seat), k * step) for k in range(2 * n)]


def _pulley(black, metal, j, high, bolt_x):
    """Jockey wheel at j: 11 teeth on a wider body, bearing caps out to the cage plates, bolt heads on them."""
    if high:
        outer = teeth_outline(11, j, 0.0018, 0.0039)
    else:
        outer = zigzag(11, j)
    black.add(band(outer, inner_curve(outer, j, lambda a: 0.0150), CHAIN_X - 0.0012, CHAIN_X + 0.0012))
    seg = 20 if high else 10
    black.add(pill(j, (0.0158, 0.0158), CHAIN_X - 0.0030, CHAIN_X + 0.0030, seg, 0.0010))
    metal.add(disc(j, 0.0058, CHAIN_X - 0.0062, CHAIN_X + 0.0062, 12 if high else 6))
    if high:
        for x0, x1 in bolt_x:
            metal.add(pill(j, (0.0042, 0.0042), x0, x1, 12, 0.0006))


def _rear_derailleur(black, metal, high, cage):
    """Road rear derailleur hanging from the right dropout: hanger, B-knuckle, a parallelogram of two links
    (the outer one under a cover) back and down to the P-knuckle, and the cage of two plates with the jockey
    wheels, swung down and forward. Hanger and body stay outside the dropout (x 0.0765) and the cassette."""
    ay, az = REAR_AXLE
    b = (ay - 0.004, az - 0.030)          # B-bolt in the hanger
    p = (ay - 0.036, az - 0.062)          # cage pivot (P-knuckle)
    j1 = (ay - 0.013, az - 0.075)         # upper jockey, under the cog
    swing = math.radians(22.0)
    j2 = (j1[0] + cage * math.sin(swing), j1[1] - cage * math.cos(swing))
    seg = 20 if high else 10
    # hanger on the dropout's outer face (the thru-axle end comes from the frame)
    black.add(prism(capsule((ay, az), 0.0105, b, 0.0098, seg, 0.0025), 0.0765, 0.0835))
    # B-knuckle with the tension screw at its back
    black.add(pill(b, (0.0108, 0.0108), 0.0830, 0.0990, seg, 0.0030))
    if high:
        metal.add(rod((0.0905, b[0] - 0.0085, b[1] + 0.0060), (0.0905, b[0] - 0.0135, b[1] + 0.0105), 0.0018, 8))
        metal.add(disc(b, 0.0045, 0.0985, 0.1000, 12))
    # parallelogram: a chunky outer link under a bright cover, the inner link just inside it
    mid = (0.5 * (b[0] + p[0]) + 0.002, 0.5 * (b[1] + p[1]) - 0.001)
    for dx, hx, hn in ((0.0, 0.0058, (0.0140, 0.0135, 0.0115)), (-0.0125, 0.0045, (0.0115, 0.0105, 0.0095))):
        path = [(0.0915 + dx, b[0], b[1]), (0.0850 + dx, mid[0], mid[1]), (0.0765 + dx, p[0], p[1])]
        black.add(loft(path, [(hx, h) for h in hn], seg, 3.0))
    span = (p[0] - b[0], p[1] - b[1])
    along = lambda y, z: min(max(((y - b[0]) * span[0] + (z - b[1]) * span[1]) / (span[0] ** 2 + span[1] ** 2), 0.0), 1.0)
    face = lambda y, z: 0.0915 + 0.0058 + (0.0765 - 0.0915) * along(y, z)
    metal.add(prism(capsule((b[0] - 0.003, b[1] - 0.003), 0.0105, p, 0.0085, seg + 4, 0.0012),
                    lambda y, z: face(y, z) - 0.0010, lambda y, z: face(y, z) + 0.0018))
    # P-knuckle from the cage out to the links
    black.add(pill(p, (0.0098, 0.0098), CHAIN_X + 0.0074, 0.0805, seg, 0.0025))
    # cage: slim outer plate with the arm to the pivot on it, inner plate; the pulley teeth stand out of both
    out0, out1 = CHAIN_X + 0.0060, CHAIN_X + 0.0078
    black.add(prism(capsule(j1, 0.0128, j2, 0.0136, seg + 4, 0.0035), out0, out1))
    black.add(prism(capsule(p, 0.0092, j1, 0.0090, seg, 0.0020), out1 - 0.0002, out1 + 0.0016))
    metal.add(prism(capsule(j1, 0.0112, j2, 0.0120, seg + 4, 0.0030), CHAIN_X - 0.0078, CHAIN_X - 0.0060))
    _pulley(black, metal, j1, high, [(out1 + 0.0014, out1 + 0.0028), (CHAIN_X - 0.0090, CHAIN_X - 0.0076)])
    _pulley(black, metal, j2, high, [(out1 - 0.0002, out1 + 0.0012), (CHAIN_X - 0.0090, CHAIN_X - 0.0076)])
    return j1, j2


def _front_derailleur(black, metal, high, ring_teeth, top_run):
    """Braze-on front derailleur: tab on the seat tube, link body over the chain and a cage of two curved
    plates following the big ring just above its teeth; the outer plate turns in towards its tail."""
    (ya, za), (yb, zb) = top_run
    cz = lambda y: za + (zb - za) * (y - ya) / (yb - ya)  # roller line of the upper run
    rb = pitch_r(ring_teeth) + 0.0045

    def plate(y0, y1, hi, bulge, steps):
        """Plate between the ring (bottom) and the chain line + hi (top), its ends rounded."""
        tops, bots = [], []
        for k in range(steps + 1):
            t = k / steps
            y = y0 + (y1 - y0) * t
            bot = max(BB[1] + math.sqrt(max(rb * rb - y * y, 0.0)), cz(y) - 0.016)
            top = cz(y) + hi + bulge * math.sin(math.pi * t)
            e = min(min(t, 1.0 - t) / 0.15, 1.0)
            half, mid = 0.5 * (top - bot) * (0.30 + 0.70 * math.sqrt(1.0 - (1.0 - e) ** 2)), 0.5 * (top + bot)
            tops.append((y, mid + half))
            bots.append((y, mid - half))
        return tops, bots

    front, tail = 0.014, -0.060
    twist = lambda x: (lambda y, z: x - 0.0028 * min(max((front - y) / (front - tail), 0.0), 1.0))
    steps = 18 if high else 7
    tops, bots = plate(front, tail, 0.0185, 0.0040, steps)
    metal.add(band(tops, bots, twist(RING_X + 0.0066), twist(RING_X + 0.0082), closed=False))
    if high:
        # the outer plate's lower edge is folded in
        metal.add(band(bots, [(y, z + 0.0020) for y, z in bots], twist(RING_X + 0.0044), twist(RING_X + 0.0067), closed=False))
    black.add(band(*plate(front - 0.010, tail + 0.012, 0.0140, 0.0020, steps), RING_X - 0.0082, RING_X - 0.0066, closed=False))
    # tail spacer screw between the plates
    yt = tail + 0.008
    metal.add(rod((RING_X - 0.0070, yt, cz(yt) + 0.0110), (twist(RING_X + 0.0090)(yt, 0), yt, cz(yt) + 0.0110), 0.0018, 8))
    # tab on the seat tube; the link body sits on it and reaches out over the cage's front half
    zb_ = cz(-0.020) + 0.031
    s = (zb_ - BB[1]) / SEAT_DIR[1]
    tube = (BB[0] + SEAT_DIR[0] * s, BB[1] + SEAT_DIR[1] * s)
    fwd = (SEAT_DIR[1], -SEAT_DIR[0])  # across the tube, forward
    tab_c = (tube[0] + fwd[0] * 0.008, tube[1] + fwd[1] * 0.008)
    tab = [(tab_c[0] + SEAT_DIR[0] * a + fwd[0] * q, tab_c[1] + SEAT_DIR[1] * a + fwd[1] * q)
           for a, q in ((-0.012, -0.008), (-0.012, 0.008), (0.005, 0.008), (0.005, -0.008))]
    black.add(prism(tab, 0.006, 0.0190))
    body = (tube[0] + 0.021, zb_)
    seg = 16 if high else 8
    black.add(pill(body, (0.0135, 0.0105), 0.0150, RING_X + 0.0080, seg, 0.0025, 3.0))
    # cage carrier: from under the body down to both plates' top front
    yc = body[0] + 0.006
    black.add(prism([(yc - 0.010, body[1] - 0.004), (yc + 0.008, body[1] - 0.004),
                     (yc + 0.010, cz(yc + 0.010) + 0.0160), (yc - 0.012, cz(yc - 0.012) + 0.0160)],
                    RING_X - 0.0080, RING_X + 0.0070))
    # outer link with the mounting bolt, and the limit screws on top
    link = capsule((body[0] - 0.003, body[1] + 0.001), 0.0085, (yc + 0.006, cz(yc + 0.006) + 0.0170), 0.0060, seg)
    black.add(prism(link, RING_X + 0.0078, RING_X + 0.0096))
    metal.add(pill((body[0] - 0.003, body[1] + 0.001), (0.0040, 0.0040), RING_X + 0.0094, RING_X + 0.0112, 12 if high else 6, 0.0006))
    if high:
        for x in (0.028, 0.036):
            metal.add(rod((x, body[0] - 0.004, body[1] + 0.008), (x, body[0] - 0.004, body[1] + 0.0135), 0.0018, 8))


def _chain_guard(high, top_run, ring_teeth):
    """City bike: a painted half guard over the upper run and the top of the ring, with a lip over the chain."""
    (ya, za), (yb, zb) = top_run
    cz = lambda y: za + (zb - za) * (y - ya) / (yb - ya)
    r_out, r_in = pitch_r(ring_teeth) + 0.016, 0.064
    rear = REAR_AXLE[0] + 0.075
    top = cz(0.0) + 0.0145
    a_top = math.asin(min((top - BB[1]) / r_out, 1.0))  # where the top edge meets the outer arc, ahead of the axle
    steps = 16 if high else 6
    outline = [(rear, cz(rear) - 0.0120), (rear, cz(rear) + 0.0145)]
    outline += [(r_out * math.cos(a_top), top)]
    outline += [polar(BB, r_out, a_top - (a_top - math.radians(15.0)) * k / steps) for k in range(1, steps + 1)]
    outline += [polar(BB, r_in, math.radians(15.0) + (math.radians(112.0) - math.radians(15.0)) * k / steps)
                for k in range(steps + 1)]
    plate = Geo()
    plate.add(prism(outline, 0.0590, 0.0610))
    # lip over the chain, out from the plate
    plate.add(prism([(rear, top - 0.002), (r_out * math.cos(a_top) - 0.004, top - 0.002),
                     (r_out * math.cos(a_top) - 0.004, top), (rear, top)], CHAIN_X - 0.012, 0.0600))
    # stays: to the seat tube and down to the chainstay
    seat_y = BB[0] + SEAT_DIR[0] * (top - 0.004 - BB[1]) / SEAT_DIR[1]
    plate.add(rod((0.010, seat_y, top - 0.004), (CHAIN_X - 0.010, seat_y, top - 0.004), 0.0028, 8))
    y_cs = REAR_AXLE[0] + 0.10
    t = (y_cs - BB[0]) / (REAR_AXLE[0] + 0.01 - BB[0])
    cs = (0.028 + 0.024 * t, BB[1] + (REAR_AXLE[1] - BB[1]) * t)
    plate.add(rod((0.0598, y_cs, cz(y_cs) - 0.010), (cs[0] + 0.004, y_cs, cs[1] + 0.008), 0.0025, 8))
    return plate


def _drivetrain(mats, high, slug):
    kind = KINDS[slug]
    black, metal, guard = Geo(), Geo(), None
    ring = (BB[0], BB[1])
    ring_teeth = kind["rings"][0]
    circles = [(ring, pitch_r(ring_teeth), 1), ((REAR_AXLE[0], REAR_AXLE[1]), COG_R, 1)]
    if kind["cage"]:
        j1, j2 = _rear_derailleur(black, metal, high, kind["cage"])
        circles += [(j1, pitch_r(11), -1), (j2, pitch_r(11), 1)]
    pts, runs = belt(circles)
    if len(kind["rings"]) > 1:
        _front_derailleur(black, metal, high, ring_teeth, runs[0])
    if slug == "damen":
        guard = _chain_guard(high, runs[0], ring_teeth)
    # bottom bracket cups outside the shell, splined at high
    for side in (-1, 1):
        x0, x1 = side * 0.0410, side * 0.0505
        outline = [polar(ring, 0.0215 if k % 2 else 0.0203, math.pi * k / 16) for k in range(32)] if high \
            else circle(ring, 0.021, 12)
        black.add(prism(outline, x0, x1))
        black.add(disc(ring, 0.0235, side * 0.0405, side * 0.0430, 24 if high else 12))
    rollers = resample(pts)
    plates, rolls = _links(rollers, slug == "bmx", high)
    objs = [emit("ChainPlates" if high else "Chain", plates, mats["metal"], 50.0)]
    if high:
        objs.append(emit("ChainRollers", rolls, mats["metal"], 50.0))
    objs += [emit(name, g, mats[m]) for name, g, m in (("DriveBlack", black, "black"), ("DriveMetal", metal, "metal")) if g.faces]
    if guard:
        objs.append(emit("ChainGuard", guard, mats["white"]))
    return objs
