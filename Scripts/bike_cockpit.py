"""The parts the rider touches, per detail level (make_bike_models.py): saddle, stem, bar, hoods and grips.

They sit where bike_contacts.fit() puts the rider (38.4): the saddle's sit point, the stem end and the bar
width of the bike. Every level keeps those points, so the hands and the seat stay put when the LOD swaps.
"""
import math

import bmesh
from mathutils import Vector

import bike_bars
from bike_bars import DROP_R, DROP_SIDE, DROP_TAPE_X, EXT_R, EXT_X, FLAT_R, GRIP_LEN, GRIP_R, HOOD, HOOD_P, LIP, SHIFTER  # noqa: F401
from bike_bars import TAPE, TOPS, TT_BRAKE, TT_R, TT_TAPE_X, BMX_RIDGE, ergo_ring  # noqa: F401
from bike_bars import circle as _circle, lerp_table as _lerp_table, se as _se, smoothstep as _smoothstep, wing as _wing
from bike_mesh import BAR_DROP, HEAD_ANGLE, HEAD_TOP, box, new_object, sweep


def build_saddle(fit, mats, detail="low", slug="aeroad"):
    """Saddle shell around the sit point: the sit bones rest on the wide rear part."""
    if detail != "low":
        return _saddle(fit, mats, detail, slug)
    sit_y, sit_z = fit["sit"]
    saddle_sections = [(-0.040, 0.018, 0.010), (-0.10, 0.045, 0.016), (-0.16, 0.062, 0.020),
                       (-0.22, 0.060, 0.018), (-0.27, 0.052, 0.014), (-0.305, 0.030, 0.008)]
    verts, faces = [], []
    n = 12
    for y, half_w, height in saddle_sections:
        for i in range(n):
            a = 2.0 * math.pi * i / n
            # the sit bones rest on the wide rear part, 9 cm ahead of the tail and 2 cm over the middle
            verts.append((half_w * math.cos(a), y - 0.02 + sit_y + 0.235, sit_z - 0.019 + height * math.sin(a)))
    for i in range(len(saddle_sections) - 1):
        for j in range(n):
            j2 = (j + 1) % n
            faces.append((i * n + j, (i + 1) * n + j, (i + 1) * n + j2, i * n + j2))
    faces.append(tuple(range(n - 1, -1, -1)))
    last = (len(saddle_sections) - 1) * n
    faces.append(tuple(last + j for j in range(n)))
    return [new_object("Saddle", verts, faces, mats["saddle"])]


def build_cockpit(bars, stem_end, bar_width, bar_sweep, mats, detail="low", slug="aeroad"):
    """Stem and bar by type. Drop bars share hoods and drops (130 mm), only stem and bar section differ."""
    if detail != "low":
        return _cockpit(bars, stem_end, bar_width, bar_sweep, mats, detail, slug)
    white, black = mats["white"], mats["black"]
    STEM_END, BAR_WIDTH = stem_end, bar_width
    cockpit = []
    y_bar = STEM_END[0] + 0.004
    if bars == "drop":
        # integrated aero stem and flat top bar (across X)
        cockpit.append(sweep("Stem", [(0.0, HEAD_TOP[0] - 0.01, HEAD_TOP[1]), (0.0, STEM_END[0], STEM_END[1])], 0.052, 0.044, black, tail=0.4))
        cockpit.append(sweep("BarTop", [(-BAR_WIDTH, y_bar, STEM_END[1]), (BAR_WIDTH, y_bar, STEM_END[1])], 0.026, 0.030, black, segments=12))
    elif bars == "classic":
        # round stem and bar of the steel frame
        cockpit.append(sweep("Stem", [(0.0, HEAD_TOP[0] - 0.01, HEAD_TOP[1]), (0.0, STEM_END[0], STEM_END[1])], 0.030, 0.030, black, segments=12))
        cockpit.append(sweep("BarTop", [(-BAR_WIDTH, y_bar, STEM_END[1]), (BAR_WIDTH, y_bar, STEM_END[1])], 0.024, 0.026, black, segments=12))
    elif bars == "tt":
        # base bar plus aero extensions with arm pads; the rider rests on them instead of the drops
        cockpit.append(sweep("Stem", [(0.0, HEAD_TOP[0] - 0.01, HEAD_TOP[1]), (0.0, STEM_END[0], STEM_END[1])], 0.040, 0.036, white, tail=0.4))
        cockpit.append(sweep("BarTop", [(-BAR_WIDTH, y_bar, STEM_END[1]), (BAR_WIDTH, y_bar, STEM_END[1])], 0.022, 0.022, black, segments=12))
        for side in (-1, 1):
            tag = "L" if side < 0 else "R"
            # 128.3: the same extension and pad as the other levels, or the bar jumps at the switch
            ctrl = [Vector((side * p[0], p[1], p[2])) for p in bike_bars.ext_ctrl(STEM_END)]
            ctrl.append(ctrl[-1] + (ctrl[-1] - ctrl[-2]).normalized() * SHIFTER[1])
            cockpit.append(sweep("Extension" + tag, [tuple(p) for p in ctrl], 0.018, 0.018, black, segments=10))
            y0, y1 = bike_bars.PAD_SPAN
            mid, slope = 0.5 * (y0 + y1), bike_bars.PAD_RISE
            cockpit.append(box("ArmPad" + tag, (side * EXT_X, STEM_END[0] + bike_bars.PAD_AT[0] + mid,
                                                STEM_END[1] + bike_bars.PAD_AT[1] + slope * mid - 0.008),
                               (0.080, y1 - y0, 0.016), black, rotation=(math.atan(slope), 0.0, 0.0)))
            # bullhorn end of the base bar, where the hands rest out of the aero position
            cockpit.append(sweep("Horn" + tag, [(side * BAR_WIDTH, y_bar - 0.004, STEM_END[1]),
                                                 (side * BAR_WIDTH, y_bar + bar_sweep, STEM_END[1] + 0.015)],
                                 0.026, 0.026, black, segments=10))
    elif bars == "riser":
        # BMX: short stem, the bar rises a little and sweeps back to the grips at the hand target
        cockpit.append(sweep("Stem", [(0.0, HEAD_TOP[0] - 0.01, HEAD_TOP[1]), (0.0, STEM_END[0], STEM_END[1])], 0.036, 0.034, black, segments=12))
        for side in (-1, 1):
            tag = "L" if side < 0 else "R"
            path = [(0.0, STEM_END[0] - 0.004, STEM_END[1] + 0.012),
                    (side * 0.100, STEM_END[0] + 0.014 + 0.3 * bar_sweep, STEM_END[1] + 0.026),
                    (side * BAR_WIDTH, STEM_END[0] + 0.002 + bar_sweep, STEM_END[1] + 0.030)]
            cockpit.append(sweep("Bar" + tag, path, 0.022, 0.022, black, segments=10))
            cockpit.append(sweep("Grip" + tag, [(side * (BAR_WIDTH - 0.06), STEM_END[0] + bar_sweep, STEM_END[1] + 0.029),
                                                (side * BAR_WIDTH, STEM_END[0] + 0.002 + bar_sweep, STEM_END[1] + 0.030)],
                                 0.032, 0.032, black, segments=10))
    else:
        # trekking and women's bike: flat bar, the women's bike's swept back to the upright rider
        cockpit.append(sweep("Stem", [(0.0, HEAD_TOP[0] - 0.01, HEAD_TOP[1]), (0.0, STEM_END[0], STEM_END[1])], 0.032, 0.032, black, segments=12))
        for side in (-1, 1):
            tag = "L" if side < 0 else "R"
            path = [(0.0, STEM_END[0] - 0.005, STEM_END[1] + 0.018),
                    (side * 0.120, STEM_END[0] + 0.016 + 0.3 * bar_sweep, STEM_END[1] + 0.026),
                    (side * BAR_WIDTH, STEM_END[0] + 0.002 + bar_sweep, STEM_END[1] + 0.030)]
            cockpit.append(sweep("Bar" + tag, path, 0.020, 0.020, black, segments=10))
            cockpit.append(sweep("Grip" + tag, [(side * (BAR_WIDTH - 0.08), STEM_END[0] + bar_sweep, STEM_END[1] + 0.029),
                                                (side * BAR_WIDTH, STEM_END[0] + 0.002 + bar_sweep, STEM_END[1] + 0.030)],
                                 0.030, 0.030, black, segments=10))
    if bars in ("drop", "classic"):
        for side in (-1, 1):
            tag = "L" if side < 0 else "R"
            x = side * BAR_WIDTH
            hood = [(x, y_bar, STEM_END[1]),
                    (x, y_bar + 0.035, STEM_END[1] + 0.006),
                    (x, y_bar + 0.062, STEM_END[1] - 0.010)]
            cockpit.append(sweep("Hood" + tag, hood, 0.030, 0.026, black, segments=10))
            drop = [(x, y_bar + 0.010, STEM_END[1] - 0.010),
                    (x, y_bar + 0.050, STEM_END[1] - 0.025),
                    (x, y_bar + 0.075, STEM_END[1] - 0.060),
                    (x, y_bar + 0.075, STEM_END[1] - 0.100),
                    (x, y_bar + 0.055, STEM_END[1] - BAR_DROP),
                    (x, y_bar + 0.020, STEM_END[1] - BAR_DROP - 0.005)]
            cockpit.append(sweep("Drop" + tag, drop, 0.024, 0.024, black, segments=10))
    return cockpit


# --- mid and high (41.1) ----------------------------------------------------------------------------------
# Smooth tubes and lofts instead of the polylines of low. The contact points stay: saddle top, the hoods at the
# bar width, the grips at the bar ends. high is LOD0 (close up), mid LOD1 (5-15 m) with about a quarter of it.

X, Y, Z = Vector((1.0, 0.0, 0.0)), Vector((0.0, 1.0, 0.0)), Vector((0.0, 0.0, 1.0))
STEER_AXIS = Vector((0.0, -math.cos(HEAD_ANGLE), math.sin(HEAD_ANGLE)))  # up along the steerer
STEER_BACK = Vector((0.0, -math.sin(HEAD_ANGLE), -math.cos(HEAD_ANGLE)))  # behind the steerer, square to it
HEAD = Vector((0.0, HEAD_TOP[0], HEAD_TOP[1]))


def _spline(ctrl, step):
    """Centripetal Catmull-Rom through the control points, resampled to even spacing (about step metres)."""
    return bike_bars.spline(ctrl, step, Vector)  # 97.3: one implementation, shared with the grips


def _frames(pts, up):
    """Parallel transported frames (tangent, normal, binormal = normal x tangent): no twist where the path turns."""
    n = len(pts)
    tangents = [(pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]).normalized() for i in range(n)]
    normals = [(up - tangents[0] * up.dot(tangents[0])).normalized()]
    for i in range(1, n):
        v = tangents[i - 1].rotation_difference(tangents[i]) @ normals[-1]
        normals.append((v - tangents[i] * v.dot(tangents[i])).normalized())
    return [(t, nm, nm.cross(t)) for t, nm in zip(tangents, normals)]


def _mesh(name, rings, mat, ends=(0.0, 0.0), axes=None):
    """Closed mesh through rings of equal length. ends: dome length per end (0 = flat cap); axes: (centre,
    outward direction) per end, by default the ring centres."""
    rings = [list(r) for r in rings]
    if axes is None:
        c0, c1 = (sum(r, Vector()) / len(r) for r in (rings[0], rings[-1]))
        axes = ((c0, (c0 - c1).normalized()), (c1, (c1 - c0).normalized()))
    tips = []
    for end, ring in ((0, rings[0]), (1, rings[-1])):
        centre, direction = axes[end]
        d = ends[end]
        extra = []
        if d > 0.0:
            for k in range(1, 4):
                phi = k / 4.0 * math.pi / 2.0
                extra.append([centre + direction * d * math.sin(phi) + (q - centre) * math.cos(phi) for q in ring])
        tips.append(centre + direction * d)
        rings = extra[::-1] + rings if end == 0 else rings + extra
    n = len(rings[0])
    verts = [tuple(v) for r in rings for v in r] + [tuple(tips[0]), tuple(tips[1])]
    faces = []
    for i in range(len(rings) - 1):
        for j in range(n):
            j2 = (j + 1) % n
            faces.append((i * n + j, i * n + j2, (i + 1) * n + j2, (i + 1) * n + j))
    t0, t1, last = len(verts) - 2, len(verts) - 1, (len(rings) - 1) * n
    for j in range(n):
        j2 = (j + 1) % n
        faces.append((t0, j2, j))
        faces.append((t1, last + j, last + j2))
    obj = new_object(name, verts, faces, mat)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    for e in bm.edges:  # hard edges where the surface folds (caps, steps), smooth over the round parts
        if e.is_manifold and e.calc_face_angle(0.0) > 1.0:
            e.smooth = False
    bm.to_mesh(obj.data)
    bm.free()
    return obj


def _tube(name, pts, mat, ring, up=Z, ends=(0.0, 0.0)):
    """Sweeps ring(i, s) -> [(along binormal, along normal), ...] along the points (s = arc length)."""
    frames = _frames(pts, up)
    rings, s = [], 0.0
    for i, (p, (t, nm, b)) in enumerate(zip(pts, frames)):
        if i:
            s += (p - pts[i - 1]).length
        rings.append([p + b * u + nm * v for u, v in ring(i, s)])
    axes = ((pts[0], -frames[0][0]), (pts[-1], frames[-1][0]))
    return _mesh(name, rings, mat, ends, axes)


def _rod(name, a, b, r, mat, n, ends=(0.0, 0.0), up=Z):
    """Straight round rod from a to b."""
    a, b = Vector(a), Vector(b)
    if abs((b - a).normalized().dot(up)) > 0.95:
        up = X
    return _tube(name, [a, b], mat, lambda i, s: _circle(r, n), up, ends)


# --- saddle ---------------------------------------------------------------------------------------------------
# Per kind, over t from the tail (0) to the nose (1): half width, top height over the sit point, padding above
# and below the edge line, the underside's hollow, the centre channel (t0, t1, depth, width) and the length.
_ROAD = dict(tail=-0.09, nose=0.175, p_up=3.4, p_dn=2.2, shell=True,
             hw=[(0, 0.052), (0.05, 0.063), (0.13, 0.067), (0.26, 0.062), (0.40, 0.047), (0.54, 0.034),
                 (0.70, 0.027), (0.86, 0.022), (1, 0.016)],
             top=[(0, 0.0), (0.08, 0.001), (0.2, 0.0), (0.4, -0.0025), (0.65, -0.003), (0.85, -0.003), (0.97, -0.005),
                  (1, -0.008)],
             up=[(0, 0.010), (0.25, 0.012), (0.6, 0.009), (1, 0.006)],
             dn=[(0, 0.011), (0.3, 0.009), (0.6, 0.007), (1, 0.006)],
             hollow=[(0, 0.005), (0.5, 0.009), (1, 0.004)], channel=(0.16, 0.74, 0.0045, 0.010))
SADDLES = {
    "road": _ROAD,
    "comfort": dict(_ROAD, hw=[(t, w * (1.12 if t < 0.5 else 1.05)) for t, w in _ROAD["hw"]],
                    up=[(0, 0.012), (0.3, 0.015), (0.7, 0.012), (1, 0.008)], channel=(0.2, 0.7, 0.006, 0.014)),
    "tt": dict(_ROAD, nose=0.15, hw=[(0, 0.054), (0.06, 0.064), (0.18, 0.067), (0.36, 0.058), (0.56, 0.045),
                                     (0.80, 0.038), (1, 0.035)],
               top=[(0, 0.001), (0.3, 0.0), (0.7, -0.002), (1, -0.004)], channel=(0.3, 0.9, 0.007, 0.009)),
    "bmx": dict(_ROAD, tail=-0.10, nose=0.14, p_up=2.8,
                hw=[(0, 0.044), (0.1, 0.054), (0.3, 0.055), (0.55, 0.046), (0.8, 0.036), (1, 0.030)],
                top=[(0, 0.001), (0.5, 0.001), (1, -0.002)], up=[(0, 0.016), (1, 0.014)],
                dn=[(0, 0.010), (1, 0.008)], hollow=[(0, 0.008), (1, 0.006)], channel=None),
    "leather": dict(tail=-0.09, nose=0.175, p_up=2.4, p_dn=5.0, shell=False, channel=None,
                    hw=[(0, 0.060), (0.06, 0.070), (0.18, 0.072), (0.32, 0.062), (0.48, 0.040), (0.65, 0.026),
                        (0.85, 0.022), (1, 0.017)],
                    top=[(0, 0.001), (0.25, 0.0), (0.6, -0.002), (1, -0.004)], up=[(0, 0.006), (1, 0.005)],
                    dn=[(0, 0.033), (0.3, 0.027), (0.6, 0.016), (1, 0.010)],
                    hollow=[(0, 0.028), (0.3, 0.022), (0.6, 0.011), (1, 0.006)]),
}
SADDLES["sprung"] = dict(SADDLES["leather"], nose=0.16,
                         hw=[(0, 0.074), (0.06, 0.086), (0.2, 0.088), (0.36, 0.072), (0.52, 0.046),
                             (0.70, 0.030), (0.86, 0.025), (1, 0.019)],
                         dn=[(0, 0.034), (0.3, 0.028), (0.6, 0.017), (1, 0.011)],
                         hollow=[(0, 0.029), (0.3, 0.023), (0.6, 0.012), (1, 0.007)])
SADDLE_KIND = {"aeroad": "road", "alu": "road", "tt": "tt", "trekking": "comfort", "steel": "leather",
               "damen": "sprung", "bmx": "bmx"}


class _SaddleShape:
    """The saddle surface as a function of t (tail to nose) and the angle around the cross-section."""

    def __init__(self, cfg, sit_y, sit_z):
        self.cfg, self.sit_y, self.sit_z = cfg, sit_y, sit_z

    def y(self, t):
        return self.sit_y + self.cfg["tail"] + t * (self.cfg["nose"] - self.cfg["tail"])

    def section(self, t):
        """(half width, top centre z, up, down, hollow) with rounded ends at tail and nose."""
        c = self.cfg
        f = min(1.0, (min(t, 1.0 - t) + 0.004) / 0.035)
        f = math.sqrt(max(1.0 - (1.0 - f) ** 2, 0.0)) * 0.7 + 0.3
        g = 0.55 + 0.45 * f
        up, dn = _lerp_table(c["up"], t) * g, _lerp_table(c["dn"], t) * g
        z_top = self.sit_z + _lerp_table(c["top"], t) - _lerp_table(c["up"], t) * (1.0 - g)
        closed = _smoothstep(0.0, 0.08, t) * _smoothstep(0.0, 0.08, 1.0 - t)  # convex end sections, closed cantle
        return _lerp_table(c["hw"], t) * f, z_top, up, dn, _lerp_table(c["hollow"], t) * g * closed

    def point(self, t, a, inset=0.0, drop=0.0):
        hw, z_top, up, dn, hollow = self.section(t)
        hw -= inset
        c, s = math.cos(a), math.sin(a)
        p = self.cfg["p_up"] if s >= 0 else self.cfg["p_dn"]
        x = hw * math.copysign(abs(c) ** (2.0 / p), c)
        r = x / max(hw, 1e-6)
        z = z_top - up - 0.05 * hw * r * r  # the edge line, a little lower at the sides (crown)
        if s >= 0:
            z += up * abs(s) ** (2.0 / p)
            ch = self.cfg["channel"]
            if ch:
                k = _smoothstep(ch[0], ch[0] + 0.12, t) * (1.0 - _smoothstep(ch[1] - 0.12, ch[1], t))
                z -= ch[2] * k * math.exp(-(x / ch[3]) ** 2) * abs(s) ** 4
        else:
            z -= (dn + drop) * abs(s) ** (2.0 / p) - hollow * (1.0 - r * r) ** 2 * abs(s)
        return Vector((x, self.y(t), z))

    def under(self, t, x):
        """Height of the underside at t and lateral x."""
        hw = self.section(t)[0]
        a = -math.acos(min(abs(x) / hw, 1.0) ** (self.cfg["p_dn"] / 2.0))
        return self.point(t, a).z


def _ring_angles(shape, n):
    """n angles around the mid-saddle section, spaced by arc length plus turning: dense at the edges and in the
    channel, so few samples neither facet the rim nor cut a wedge into the top."""
    m = 720
    pts = [shape.point(0.5, 2.0 * math.pi * k / m) for k in range(m)]
    cum = [0.0]
    for k in range(m):
        a, b, c = pts[k - 1], pts[k], pts[(k + 1) % m]
        turn = (b - a).angle(c - b, 0.0)
        cum.append(cum[-1] + (c - b).length + 0.006 * turn)
    out, k = [], 0
    for j in range(n):
        target = cum[-1] * j / n
        while cum[k + 1] < target:
            k += 1
        out.append(2.0 * math.pi * (k + (target - cum[k]) / max(cum[k + 1] - cum[k], 1e-12)) / m)
    return out


def _saddle(fit, mats, detail, slug):
    high = detail == "high"
    sit_y, sit_z = fit["sit"]
    kind = SADDLE_KIND[slug]
    cfg = SADDLES[kind]
    shape = _SaddleShape(cfg, sit_y, sit_z)
    nt, na = (36, 40) if high else (20, 24)
    ts = [0.5 - 0.5 * math.cos(math.pi * k / (nt - 1)) for k in range(nt)]  # denser at tail and nose
    ring = _ring_angles(shape, na)
    parts = [_mesh("Saddle", [[shape.point(t, a) for a in ring] for t in ts], mats["saddle"])]
    if cfg["shell"]:
        # the nylon base under the padded cover, showing as a dark rim under the padding
        ns = 24 if high else 12
        shell_ts = [0.01 + 0.98 * (0.5 - 0.5 * math.cos(math.pi * k / (ns - 1))) for k in range(ns)]
        shell_ring = _ring_angles(shape, 24 if high else 14)
        rings = []
        for t in shell_ts:
            inset = 0.05 * shape.section(t)[0]
            rings.append([shape.point(t, a, inset, 0.0025) if math.sin(a) < 0 else
                          shape.point(t, a, inset) - Vector((0, 0, 0.004)) for a in shell_ring])
        parts.append(_mesh("SaddleBase", rings, mats["black"]))
    # rails: 7 mm, straight under the clamp, bending up into the shell at both ends
    rail_r, rail_n = 0.0035, (10 if high else 6)
    step = 0.009 if high else 0.025
    z_r = sit_z - 0.030
    for side in (-1, 1):
        tag = "L" if side < 0 else "R"
        tr = 0.07
        xr = side * 0.62 * shape.section(tr)[0]
        rear = Vector((xr, shape.y(tr), shape.under(tr, xr) + 0.004))
        front = Vector((side * 0.005, shape.y(0.92), shape.under(0.92, 0.005) + 0.003))
        ys = min(sit_y + 0.10, front.y - 0.05)  # straight under the clamp, then in under the nose
        mid = [(side * 0.022, sit_y - 0.04, z_r), (side * 0.022, sit_y + 0.03, z_r), (side * 0.022, ys, z_r),
               (side * 0.014, ys + 0.6 * (front.y - ys), 0.5 * (z_r + front.z))]
        if kind == "sprung":
            # the rails run back and down to the coil springs under the cantle
            base = Vector((side * 0.050, sit_y - 0.058, sit_z - 0.075))
            ctrl = [base + Vector((0, 0, 0.002)), (side * 0.046, sit_y - 0.054, sit_z - 0.060),
                    (side * 0.030, sit_y - 0.048, z_r - 0.004)] + mid + [front]
            top = Vector((base.x, base.y, shape.under((base.y - shape.y(0)) / (cfg["nose"] - cfg["tail"]), base.x) + 0.004))
            turns, coil_r, wire = 6.5, 0.011, 0.0022
            per = 8 if high else 4
            nseg = int(turns * per)
            helix = [Vector((base.x + coil_r * math.cos(2 * math.pi * k / per), base.y + coil_r * math.sin(2 * math.pi * k / per),
                             base.z + (top.z - base.z) * k / nseg)) for k in range(nseg + 1)]
            parts.append(_tube("Spring" + tag, helix, mats["metal"], lambda i, s: _circle(wire, 5 if high else 3), Y))
            parts.append(_rod("SpringSeat" + tag, base - Vector((0, 0, 0.003)), base + Vector((0, 0, 0.002)),
                              coil_r + 0.003, mats["metal"], 16 if high else 8))
            parts.append(_rod("SpringCap" + tag, top - Vector((0, 0, 0.004)), top + Vector((0, 0, 0.004)),
                              coil_r + 0.003, mats["metal"], 16 if high else 8))
        else:
            ctrl = [rear, (side * 0.032, sit_y - 0.062, z_r + 0.004)] + mid + [front]
        parts.append(_tube("Rail" + tag, _spline(ctrl, step), mats["metal"], lambda i, s: _circle(rail_r, rail_n), Z))
    if kind in ("leather", "sprung"):
        # rivets along the cantle of the leather saddle
        t = 0.045
        hw = shape.section(t)[0]
        for k in range(5):
            x = (k - 2) / 2.0 * 0.78 * hw
            a = math.acos(min(abs(x) / hw, 1.0) ** (cfg["p_up"] / 2.0))
            p = shape.point(t, a if x >= 0 else math.pi - a)
            parts.append(_rod("Rivet%d" % k, p - Vector((0, 0, 0.002)), p + Vector((0, 0, 0.0002)), 0.0045,
                              mats["metal"], 12 if high else 6, ends=(0.0, 0.0012)))
    return parts


# --- cockpit --------------------------------------------------------------------------------------------------
TAPE_RIDGE = 0.0007  # overlap step of each wrap (high only)
TAPE_PITCH = 0.021


def _mirror(obj):
    """The left-hand copy of a right-hand part."""
    import bpy
    mesh = obj.data.copy()
    mesh.transform(((-1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    copy = bpy.data.objects.new(obj.name[:-1] + "L" if obj.name.endswith("R") else obj.name + "L", mesh)
    bpy.context.collection.objects.link(copy)
    return copy


def _both(parts):
    return parts + [_mirror(p) for p in parts]


def _trim(pts, d):
    """The path without its last d metres (the bar end inside a grip)."""
    total = 0.0
    for i in range(len(pts) - 1, 0, -1):
        seg = (pts[i] - pts[i - 1]).length
        if total + seg >= d:
            cut = pts[i].lerp(pts[i - 1], (d - total) / seg)
            return pts[:i] + [cut] if (cut - pts[i - 1]).length > 0.3 * seg else pts[:i - 1] + [cut]
        total += seg
    return pts


def _at(pts, s_from_end):
    """Index of the path point s metres before the end."""
    total = 0.0
    for i in range(len(pts) - 1, 0, -1):
        total += (pts[i] - pts[i - 1]).length
        if total >= s_from_end:
            return i
    return 0


def _taped(r, n, high):
    """Round section with bar tape; at high the wraps overlap in a helix, each wrap a small step."""
    def ring(i, s):
        pts = []
        for j in range(n):
            a = 2.0 * math.pi * j / n
            rr = r + TAPE
            if high:
                f = (s / TAPE_PITCH + j / n) % 1.0
                rr += TAPE_RIDGE * f * f
            pts.append((rr * math.cos(a), rr * math.sin(a)))
        return pts
    return ring


def _round_stem(K, mat, black, metal, high, r_body=0.016):
    """Threadless stem: spacers, steerer clamp with pinch bolts and top cap, round body, bar clamp and faceplate."""
    n = 24 if high else 12
    a = STEER_AXIS
    s_c = min(max((K.z - 0.004 - HEAD.z) / a.z, 0.028), 0.085)
    C = HEAD + a * s_c
    parts = [_tube("HeadsetCover", [HEAD - a * 0.002, HEAD + a * 0.004], black,
                   lambda i, s: [(u, v + 0.006 * (1 - i)) for u, v in _circle(0.025 if i == 0 else 0.019, n)], Y)]
    span = s_c - 0.020 - 0.004
    count = max(1, round(span / 0.005)) if span < 0.025 else 1  # a tall stack is one riser sleeve
    for k in range(count):
        s0 = 0.004 + span * k / count
        parts.append(_rod("Spacer%d" % k, HEAD + a * (s0 + 0.0002), HEAD + a * (s0 + span / count), 0.0185, black, n, up=Y))
    parts.append(_rod("SteererClamp", C - a * 0.020, C + a * 0.020, 0.0195, mat, n, (0.0015, 0.0015), Y))
    parts.append(_rod("TopCap", C + a * 0.0195, C + a * 0.0245, 0.0175, black, n, (0.0, 0.0015), Y))
    parts.append(_rod("TopCapBolt", C + a * 0.025, C + a * 0.0275, 0.0045, metal, 8 if high else 6, (0.0, 0.001), Y))
    for k in (-1, 1):
        p = C + STEER_BACK * 0.019 + a * (0.010 * k)
        parts.append(_rod("PinchBolt%d" % k, p - X * 0.016, p + X * 0.016, 0.0035, metal, 10 if high else 6, (0.001, 0.001)))
    d = (K - C).normalized()
    body = [C.lerp(K, k / 6.0) for k in range(7)]
    parts.append(_tube("StemBody", body, mat, lambda i, s: _circle(r_body * (1.0 - 0.08 * i / 6.0), n), Z))
    parts.append(_rod("BarClamp", K - X * 0.021, K + X * 0.021, 0.0195, mat, n, (0.0015, 0.0015)))
    parts.append(_rod("Faceplate", K + d * 0.006 - X * 0.020, K + d * 0.006 + X * 0.020, 0.0185, mat, n, (0.0015, 0.0015)))
    up = X.cross(d).normalized()
    for k, (sx, sz) in enumerate(((-1, -1), (-1, 1), (1, -1), (1, 1))):
        p = K + X * (0.013 * sx) + up * (0.010 * sz)
        parts.append(_rod("FaceBolt%d" % k, p + d * 0.018, p + d * 0.0255, 0.0032, metal, 8 if high else 6, (0.0, 0.0008)))
    return parts


def _head_section(n, w, d, grow):
    """The aero head tube's top section (make_bike_models: kamm, width w, depth d, nose 42 % ahead of the
    steering axis, flat-cut tail behind it), grown by `grow` all round: round front, squared tail."""
    pts = []
    for j in range(n):
        a = 2.0 * math.pi * j / n
        c, s = math.cos(a), math.sin(a)
        if s >= 0.0:
            pts.append(((0.5 * w + grow) * c, (0.42 * d + grow) * s))
        else:
            pts.append(((0.5 * w + grow) * math.copysign(abs(c) ** 0.5, c), -(0.58 * d + grow) * abs(s) ** 0.5))
    return pts


def _aero_stem(K, mat, high, head=(0.046, 0.068), clamp=False, cover=None):
    """One-piece aero stem: headset cover grown from the head tube (its top section `head`), flattened body into
    the bar's wing; with clamp the body ends in a rounded block over the base bar instead (time trial). The cover
    takes its own material when given, so the time trial's white frame can keep a white cover under a black stem."""
    n = 28 if high else 12
    a = STEER_AXIS
    C = HEAD + a * (0.014 if clamp else 0.020)  # 128.3: the time trial bar sits low, a high stem would stand up as a block
    # the cover continues the head tube's outline up to the stem, a rounded lip at its top
    parts = [_tube("HeadsetCover", [HEAD - a * 0.004, HEAD + a * 0.007, HEAD + a * 0.011], mat if cover is None else cover,
                   lambda i, s: _head_section(n, head[0], head[1], (0.0012, 0.0012, -0.003)[i]), Y, ends=(0.0, 0.002))]
    d = (K - C).normalized()
    rear, front = C - d * 0.012, K + d * (0.010 if clamp else 0.014)  # the front runs into the wing up to its leading edge
    m = 10 if high else 5
    body = [rear.lerp(front, k / m) for k in range(m + 1)]
    deep, taper = (0.016, 0.003) if clamp else (0.019, 0.0105)  # the time trial stem stays deep enough to wrap the base bar
    parts.append(_tube("StemBody", body, mat,
                       lambda i, s: _se(n, 0.020 - 0.0025 * i / m, deep - taper * (i / m) ** 1.3, p=3.2), Z,
                       ends=(0.009, 0.010 if clamp else 0.0)))
    return parts


def _cockpit(bars, stem_end, bar_width, bar_sweep, mats, detail, slug):
    high = detail == "high"
    if bars in ("drop", "classic"):
        return _drop_cockpit(stem_end, bar_width, mats, high, slug)
    if bars == "tt":
        return _tt_cockpit(stem_end, bar_width, bar_sweep, mats, high)
    return _flat_cockpit(bars, stem_end, bar_width, bar_sweep, mats, high, slug)


# 97.3: the drop bar's centre line, hood table and radii live in bike_bars.py, where the grips are derived from them
LEVER = [(0.084, -0.024), (0.080, -0.050), (0.072, -0.078), (0.056, -0.103), (0.040, -0.120)]


def _drop_cockpit(stem_end, W, mats, high, slug):
    aero = slug == "aeroad"
    black = mats["black"]
    alloy = mats["metal"] if slug == "steel" else black  # the steel bike's polished stem, bar and levers
    n = 20 if high else 12
    step = 0.003 if high else 0.011
    z0, yb = stem_end[1], stem_end[0] + 0.004
    yT = yb - TOPS  # the tops; the bar bends forward to the hoods, which stay where low has them
    K = Vector((0.0, yT, z0))
    pts = _spline(bike_bars.drop_ctrl(stem_end, W), step)
    x_tape = DROP_TAPE_X[aero]
    k_tape = next(i for i, p in enumerate(pts) if p.x >= x_tape)
    r_bar = DROP_R[aero]

    def centre_ring(i, s):
        x = pts[i].x
        if aero:
            return _wing(n, 1.0 - _smoothstep(0.12, 0.158, x), r_bar)
        return _circle(0.0159 + (r_bar - 0.0159) * _smoothstep(0.045, 0.07, x), n)
    right = [_tube("BarR", pts[:k_tape + 1], black if aero else alloy, centre_ring, Z),
             _tube("TapeR", pts[k_tape:], black, _taped(r_bar, n, high), Z)]
    end, tangent = pts[-1], (pts[-1] - pts[-2]).normalized()
    right.append(_rod("PlugR", end - tangent * 0.003, end + tangent * 0.003, r_bar + TAPE + 0.0003, black, n, (0.0, 0.002)))
    # hood: lever body under the rubber, peak in front; the rear rings close round the taped bar as a lip
    ns = 24 if high else 10
    nh = 24 if high else 12
    ramp = [p for p in pts if p.x > W - 0.001 and yb - 0.001 < p.y < yb + HOOD[0][0] + LIP + 0.01]
    rt = r_bar + TAPE

    def bar_z(y):
        for p0, p1 in zip(ramp, ramp[1:]):
            if p0.y <= y <= p1.y:
                return p0.z + (p1.z - p0.z) * (y - p0.y) / max(p1.y - p0.y, 1e-9)
        return ramp[0].z if y < ramp[0].y else ramp[-1].z
    circle = _circle(1.0, nh)
    u0 = HOOD[0][0]
    rings = [[Vector((W + rr * c, yb + u, bar_z(yb + u) + rr * sn)) for c, sn in circle]
             for u, rr in ((u0 - 0.004, rt - 0.0004), (u0 - 0.0025, rt + 0.0006))]
    for k in range(ns):
        u = u0 + (HOOD[-1][0] - u0) * k / (ns - 1)
        top = _lerp_table([(h[0], h[1]) for h in HOOD], u)
        bot = _lerp_table([(h[0], h[2]) for h in HOOD], u)
        hw = _lerp_table([(h[0], h[3]) for h in HOOD], u)
        zc = 0.5 * (top + bot)
        w = _smoothstep(u0, u0 + LIP, u)
        zb, rl = bar_z(yb + u) - z0, rt + 0.0013
        rings.append([Vector((W + a * w + rl * c * (1.0 - w), yb + u, z0 + (zc + b) * w + (zb + rl * sn) * (1.0 - w)))
                      for (a, b), (c, sn) in zip(_se(nh, hw, top - zc, p=HOOD_P), circle)])
    right.append(_mesh("HoodR", rings, black, ends=(0.0, 0.004)))
    blade = _spline([(W, yb + u, z0 + v) for u, v in LEVER], 0.006 if high else 0.02)
    m = len(blade) - 1
    right.append(_tube("LeverR", blade, alloy, lambda i, s: _se(12 if high else 6, 0.0065 - 0.0018 * i / m, 0.0042, p=3.0),
                       X, ends=(0.0, 0.004)))
    parts = _both(right)
    parts += _aero_stem(K, black, high) if aero else _round_stem(K, alloy, black, mats["metal"], high)
    return parts


def _tt_cockpit(stem_end, W, sweep, mats, high):
    black, white = mats["black"], mats["white"]
    n = 20 if high else 10
    step = 0.003 if high else 0.011
    z0, yb = stem_end[1], stem_end[0] + 0.004
    # 53.1: the stem is black like the fork; only the headset cover stays in the frame's white
    parts = _aero_stem(Vector((0.0, yb, z0)), black, high, (0.038, 0.084), clamp=True, cover=white)
    pts = _spline(bike_bars.tt_ctrl(stem_end, W, sweep), step)
    k_tape = next(i for i, p in enumerate(pts) if p.x >= TT_TAPE_X)
    r_bar = TT_R
    right = [_tube("BaseBarR", pts[:k_tape + 1], black,
                   lambda i, s: _wing(n, 1.0 - _smoothstep(0.11, 0.155, pts[i].x), r_bar, 0.027, 0.018, 0.0095), Z),
             _tube("TapeR", pts[k_tape:], black, _taped(r_bar, n, high), Z)]
    # bar-end brake lever: body in the horn's end, blade forward and down
    end, t = pts[-1], (pts[-1] - pts[-2]).normalized()
    right.append(_rod("BrakeBodyR", end - t * 0.004, end + t * TT_BRAKE[1], r_bar + TT_BRAKE[0], black, n, (0.0, 0.003)))
    e1 = end + t * 0.016 - Z * 0.009
    blade = _spline([e1, e1 + t * 0.030 - Z * 0.006, e1 + t * 0.056 - Z * 0.022], 0.006 if high else 0.02)
    right.append(_tube("BrakeLeverR", blade, black, lambda i, s: _se(12 if high else 6, 0.0060, 0.0042, p=3.0), X,
                       ends=(0.0, 0.004)))
    # aero extension with its ski bend, the shifter at the tip
    x = EXT_X
    ext = _spline(bike_bars.ext_ctrl(stem_end), step)
    ext = _spline(ext, 2.0 * step)
    right.append(_tube("ExtensionR", ext, black, lambda i, s: _circle(EXT_R, n), X, ends=(0.005, 0.0)))
    tip, t = ext[-1], (ext[-1] - ext[-2]).normalized()
    right.append(_rod("ShifterR", tip - t * bike_bars.SHIFTER_BACK, tip + t * SHIFTER[1], SHIFTER[0], black, n,
                      (0.0, bike_bars.SHIFTER_DOME), X))
    paddle = _spline([Vector(p) for p in bike_bars.paddle_ctrl(tuple(tip), tuple(t))], 0.006 if high else 0.02)
    right.append(_tube("ShiftLeverR", paddle, black,
                       lambda i, s: _se(10 if high else 6, *bike_bars.PADDLE_SECTION, p=3.0), Z, ends=(0.0, 0.003)))
    # arm rest: clamp block on the extension, cup and pad
    nt, na = (16, 24) if high else (7, 12)
    # extension clamp on the base bar; its top follows the pad and stays inside the cup
    right.append(_pad("ExtClampR", x, yb - 0.024, yb + 0.032, 0.0165, z0 - 0.016, z0 + 0.013, 0.0, black, nt, na, 4.0,
                      (bike_bars.PAD_RISE, yb)))
    # The rider's elbow rests on the pad's top (a contact of the pose, WLBikeContacts::Bikes PadZ, checked by
    # Wattlands.Pose.Fit). 128.3: the pad lies along the rising forearm, its elbow end behind the base bar
    yp, top = stem_end[0] + bike_bars.PAD_AT[0], z0 + bike_bars.PAD_AT[1]
    y0, y1 = yp + bike_bars.PAD_SPAN[0], yp + bike_bars.PAD_SPAN[1]
    rise = (bike_bars.PAD_RISE, yp)
    right.append(_pad("ArmBracketR", x, yp - 0.010, yb + 0.010, 0.016, top - 0.040, top - 0.014, 0.0, black, nt, na, 4.0, rise))
    right.append(_pad("ArmCupR", x, y0 - 0.006, y1 + 0.006, 0.0445, top - 0.018, top - 0.006, -0.004, black, nt, na, 3.0, rise))
    right.append(_pad("ArmPadR", x, y0, y1, 0.038, top - 0.012, top, 0.004, black, nt, na, 2.6, rise))
    return parts + _both(right)


def _pad(name, cx, y0, y1, hw, z_bot, z_top, dish, mat, nt, na, p, rise=(0.0, 0.0)):
    """Rounded block along Y (arm pads, cups, brackets); dish > 0 hollows the top, < 0 raises its rim. rise = (slope, y):
    the block climbs forwards by that slope, its heights hold at y."""
    rings = []
    for k in range(nt):
        f = 0.5 - 0.5 * math.cos(math.pi * k / (nt - 1))
        y = y0 + (y1 - y0) * f
        e = min(f, 1.0 - f) * (y1 - y0) / 0.02
        g = math.sqrt(max(1.0 - (1.0 - min(e, 1.0)) ** 2, 0.0)) * 0.75 + 0.25
        w = hw * g
        zm = 0.5 * (z_top + z_bot) + rise[0] * (y - rise[1])
        h = 0.5 * (z_top - z_bot) * (0.6 + 0.4 * g)
        ring = []
        for u, v in _se(na, w, h, p=p):
            r = u / w
            if v > 0:
                v -= (dish * (1.0 - r * r) if dish > 0 else dish * r ** 4) * (v / h)
            ring.append(Vector((cx + u, y, zm + v)))
        rings.append(ring)
    return _mesh(name, rings, mat)


def _flat_cockpit(bars, stem_end, W, sweep, mats, high, slug):
    black, metal = mats["black"], mats["metal"]
    bmx = bars == "riser"
    n = 20 if high else 10
    step = 0.003 if high else 0.011
    r_bar = FLAT_R
    cy, cz, rise, ctrl = bike_bars.flat_ctrl(bmx, stem_end, W, sweep)
    K = Vector((0.0, cy, cz))
    pts = _spline(ctrl, step)
    frames = _frames(pts, Z)
    grip_len = GRIP_LEN[bmx]
    right = [_tube("BarR", _trim(pts, 0.006), black,
                   lambda i, s: _circle(r_bar if bmx else 0.0159 + (r_bar - 0.0159) * _smoothstep(0.035, 0.06, pts[i].x), n), Z)]
    gpts = _spline(pts[_at(pts, grip_len):], 0.0012 if high else 0.008)
    gpts = _trim(gpts, 0.004)
    m = len(gpts) - 1
    gn = 16 if high else 8
    if bmx:
        def grip(i, s):
            return _circle(GRIP_R + (BMX_RIDGE * (0.5 + 0.5 * math.cos(2.0 * math.pi * s / 0.007)) if high else 0.0), gn)
        right.append(_rod("FlangeR", gpts[0] - (gpts[1] - gpts[0]).normalized() * 0.002,
                          gpts[0] + (gpts[1] - gpts[0]).normalized() * 0.004, 0.022, black, n, (0.0015, 0.0015)))
    else:
        def grip(i, s):
            return ergo_ring(s, gn)  # ergonomic grip: the outer part grows a flat wing behind the bar for the palm
        right.append(_rod("GripRingR", gpts[0] - (gpts[1] - gpts[0]).normalized() * 0.008, gpts[0] + (gpts[1] - gpts[0]).normalized() * 0.001,
                          0.0160, metal, n, (0.0008, 0.0008)))
    right.append(_tube("GripR", gpts, black, grip, Z, ends=(0.0, 0.004)))
    # brake lever: clamp, perch and a blade in front of the grip
    i = _at(pts, grip_len + 0.014)
    P, (T, U, F) = pts[i], frames[i]
    right.append(_rod("LeverClampR", P - T * 0.007, P + T * 0.007, r_bar + 0.004, black, n, (0.001, 0.001), F))
    right.append(_tube("LeverPerchR", [P + F * 0.006, P + F * 0.030 - U * 0.002], black,
                       lambda i, s: _se(12 if high else 6, 0.0095, 0.011, p=3.5), T, ends=(0.0, 0.004)))
    blade = _spline([P + F * 0.028 + T * 0.004 - U * 0.004, P + F * 0.040 + T * 0.040 - U * 0.008,
                     P + F * 0.038 + T * (0.075 if bmx else 0.095) - U * 0.013], 0.006 if high else 0.02)
    right.append(_tube("LeverR", blade, metal if bmx else black, lambda i, s: _se(10 if high else 6, 0.0038, 0.0075, p=3.0), U,
                       ends=(0.0, 0.003)))
    single = []
    if not bmx:
        # shifter pod under the bar, inside the brake lever: both sides on the trekking bike, the hub gear's
        # right only on the city bike
        i = _at(pts, grip_len + 0.042)
        P, (T, U, F) = pts[i], frames[i]
        pod = [_rod("PodClampR", P - T * 0.006, P + T * 0.006, r_bar + 0.0035, black, n, (0.001, 0.001), F),
               _tube("PodR", [P - U * 0.021 - T * 0.016 - F * 0.002, P - U * 0.021 + T * 0.016 - F * 0.002], black,
                     lambda i, s: _se(16 if high else 8, 0.017, 0.013, p=3.5), U, ends=(0.004, 0.004)),
               _tube("ThumbR", [P - U * 0.030 + F * 0.012, P - U * 0.036 + F * 0.026 + T * 0.012], black,
                     lambda i, s: _se(8 if high else 4, 0.0065, 0.0028, p=3.0), U, ends=(0.002, 0.003))]
        if sweep < 0:
            single += pod
        else:
            right += pod
        # bell on the left, inside the shifter
        i = _at(pts, grip_len + 0.075)
        m = lambda v: Vector((-v.x, v.y, v.z))  # noqa: E731
        P, T, U, F = (m(v) for v in (pts[i],) + frames[i])
        single += [_rod("BellClamp", P - T * 0.006, P + T * 0.006, r_bar + 0.003, black, n, (0.001, 0.001), F),
                   _rod("BellPost", P + U * 0.010, P + U * 0.022, 0.004, metal, 8)]
        mb = 8 if high else 4
        dome = [P + U * (0.020 + 0.022 * math.sin(0.5 * math.pi * k / mb)) for k in range(mb + 1)]
        single.append(_tube("Bell", dome, metal,
                            lambda i, s: _circle(0.026 * math.cos(0.47 * math.pi * i / mb) + 0.001, 24 if high else 10),
                            F, ends=(0.0, 0.0015)))
        single.append(_tube("BellStriker", [P + U * 0.026 + F * 0.022, P + U * 0.030 + F * 0.036 - T * 0.010], black,
                            lambda i, s: _se(8 if high else 4, 0.004, 0.0025, p=3.0), U, ends=(0.002, 0.002)))
    parts = _both(right) + single
    if bmx:
        k = next(i for i, p in enumerate(pts) if p.z >= cz + 0.62 * rise)
        c = pts[k]
        parts.append(_rod("CrossBar", Vector((-c.x, c.y, c.z)), c, 0.0095, black, n))
    parts += _round_stem(K, black, black, metal, high, 0.019 if bmx else 0.016)
    return parts
