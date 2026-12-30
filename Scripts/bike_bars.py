"""97.3: the bars the hands hold, without Blender: centre lines, sections and the grippable stretch of each part.

bike_cockpit.py builds the meshes from the same control points and section shapes (it hands mathutils.Vector to
spline() as the point type, so the arithmetic is the one it always ran), and bike_contacts.py derives every grip
from them: the palm on the real bar of each bike, not one shape for all.

Blender bike space as in make_bike_models.py: metres, X to the rider's right, Y forward, Z up. Only the right
side; the left mirrors X.

Usage: python3 Scripts/bike_bars.py --selftest
"""
import math
import sys

TAPE = 0.0015  # bar tape over the bar
# Compact drop bar in the plane of the hoods (forward, up from the bar top at the hood). The tops sit TOPS behind
# the hoods, so the reach to the clamp is about 80 mm and the drop 125 mm; the drop ends come back under the tops.
TOPS = 0.030
DROP_SIDE = [(0.020, -0.004), (0.036, -0.009), (0.047, -0.022), (0.051, -0.042), (0.047, -0.068), (0.033, -0.095),
             (0.012, -0.115), (-0.012, -0.124), (-0.040, -0.127)]
# Hood body: (forward, top, bottom, half width): rear lip on the ramp, the low peak in front of the hand
HOOD = [(0.006, 0.0150, -0.0150, 0.0142), (0.016, 0.0165, -0.0152, 0.0142), (0.030, 0.0180, -0.0168, 0.0140),
        (0.045, 0.0195, -0.0215, 0.0134), (0.060, 0.0212, -0.0290, 0.0136), (0.074, 0.0238, -0.0320, 0.0142),
        (0.086, 0.0268, -0.0315, 0.0141), (0.095, 0.0272, -0.0270, 0.0133), (0.102, 0.0235, -0.0200, 0.0115),
        (0.107, 0.0165, -0.0120, 0.0090)]
LIP = 0.020  # the rear of the hood narrows to a rubber lip around the taped bar over this length
HOOD_P = 2.6  # superellipse exponent of the hood body
DROP_R = {True: 0.0115, False: 0.0119}  # drop bar radius, aero (Aeroad) or round
DROP_TAPE_X = {True: 0.165, False: 0.075}  # the tape starts here; inboard the bare bar (aero: the wing)
TOPS_X = 0.075  # the tops start here: the tape start of the round bar, clear of every stem clamp
TT_R, TT_TAPE_X = 0.0115, 0.172  # time trial base bar
TT_BRAKE = (0.0018, 0.024)  # bar-end brake body: radius over the bar, length past the bar end
EXT_X, EXT_R = 0.095, 0.011  # aero extension: centre line off the middle, radius
# 128.3: the arm pad, from the stem end: where the elbow rests (forward, height of its top), its reach behind and ahead of
# that point and its rise forwards along the forearm. The pads lay 7 cm ahead of the bar and the extensions reached 37 cm
# past it, so the arms were nearly straight; now the elbow is under the shoulder
PAD_AT, PAD_SPAN, PAD_RISE = (-0.060, 0.003), (-0.040, 0.085), 0.30
SHIFTER = (0.0118, 0.026)  # shifter at the extension tip: radius, length past the tip
SHIFTER_DOME, SHIFTER_BACK = 0.004, 0.004  # 97.7: the dome on the shifter's end; how far it reaches back into the extension
# 97.5: the shift paddle leaves the shifter this far past the extension tip (bike_cockpit.py). 97.6: at the shifter's
# end; in its middle (1.4 cm) it left at the thumb's height, and from above it stood out between thumb and index
# finger. PADDLE_SECTION: its half width (across the extension) and half thickness
SHIFT_PADDLE = SHIFTER[1]
PADDLE_SECTION = (0.0055, 0.0028)
FLAT_R = 0.0111  # flat and riser bar
GRIP_R = 0.0155  # flat grip
GRIP_LEN = {True: 0.15, False: 0.125}  # BMX or trekking/city
BMX_RIDGE = 0.0011  # ridges of the BMX grip (high only)


def smoothstep(e0, e1, v):
    f = min(max((v - e0) / (e1 - e0), 0.0), 1.0)
    return f * f * (3.0 - 2.0 * f)


def lerp_table(table, t):
    """Piecewise linear lookup in [(t, value), ...]."""
    if t <= table[0][0]:
        return table[0][1]
    for (t0, v0), (t1, v1) in zip(table, table[1:]):
        if t <= t1:
            return v0 + (v1 - v0) * (t - t0) / (t1 - t0)
    return table[-1][1]


def circle(r, n, ry=None):
    ry = r if ry is None else ry
    return [(r * math.cos(2.0 * math.pi * j / n), ry * math.sin(2.0 * math.pi * j / n)) for j in range(n)]


def se(n, hw, up, dn=None, p=2.0, q=None):
    """Superellipse: half width hw, up above and dn below the centre, exponents p (sides) and q (top/bottom)."""
    dn = up if dn is None else dn
    q = p if q is None else q
    pts = []
    for j in range(n):
        a = 2.0 * math.pi * j / n
        c, s = math.cos(a), math.sin(a)
        pts.append((hw * math.copysign(abs(c) ** (2.0 / p), c),
                    (up if s >= 0 else dn) * math.copysign(abs(s) ** (2.0 / q), s)))
    return pts


def wing(n, w, r, chord_f=0.025, chord_b=0.016, thick=0.0085):
    """Aero bar section (leading edge forward = +binormal), blended into the round bar by w = 0..1."""
    pts = []
    for j in range(n):
        a = 2.0 * math.pi * j / n
        c, s = math.cos(a), math.sin(a)
        wu = c * (chord_f if c > 0 else chord_b)
        wv = s * thick * (1.0 - 0.3 * max(-c, 0.0) ** 2)
        pts.append((r * c * (1.0 - w) + wu * w, r * s * (1.0 - w) + wv * w))
    return pts


def ergo_ring(s, n):
    """Ergonomic grip at s metres from its inner end: the outer part grows a flat wing behind the bar for the palm."""
    w = smoothstep(0.03, 0.08, s)
    ring = []
    for u, v in circle(GRIP_R, n):
        if u < 0:
            u *= 1.0 + 1.3 * w
            v = v * (1.0 - 0.35 * w) + 0.004 * w
        ring.append((u, v))
    return ring


class V(tuple):
    """The few vector operations spline() needs, for plain Python (Blender passes mathutils.Vector)."""
    def __new__(cls, c):
        return tuple.__new__(cls, (float(x) for x in c))

    def __add__(self, o):
        return V(a + b for a, b in zip(self, o))

    def __sub__(self, o):
        return V(a - b for a, b in zip(self, o))

    def __mul__(self, k):
        return V(a * k for a in self)

    __rmul__ = __mul__

    @property
    def length(self):
        return math.sqrt(sum(a * a for a in self))

    def lerp(self, o, f):
        return self + (V(o) - self) * f


def spline(ctrl, step, vec=V):
    """Centripetal Catmull-Rom through the control points, resampled to even spacing (about step metres)."""
    pts = [vec(c) for c in ctrl]
    ext = [2.0 * pts[0] - pts[1]] + pts + [2.0 * pts[-1] - pts[-2]]
    dense = [pts[0]]
    for i in range(1, len(ext) - 2):
        p0, p1, p2, p3 = ext[i - 1], ext[i], ext[i + 1], ext[i + 2]
        t1 = (p1 - p0).length ** 0.5
        t2 = t1 + (p2 - p1).length ** 0.5
        t3 = t2 + (p3 - p2).length ** 0.5
        n = max(4, int((p2 - p1).length / step * 4))
        for k in range(1, n + 1):
            t = t1 + (t2 - t1) * k / n
            a1 = p0 * ((t1 - t) / t1) + p1 * (t / t1)
            a2 = p1 * ((t2 - t) / (t2 - t1)) + p2 * ((t - t1) / (t2 - t1))
            a3 = p2 * ((t3 - t) / (t3 - t2)) + p3 * ((t - t2) / (t3 - t2))
            b1 = a1 * ((t2 - t) / t2) + a2 * (t / t2)
            b2 = a2 * ((t3 - t) / (t3 - t1)) + a3 * ((t - t1) / (t3 - t1))
            dense.append(b1 * ((t2 - t) / (t2 - t1)) + b2 * ((t - t1) / (t2 - t1)))
    cum = [0.0]
    for a, b in zip(dense, dense[1:]):
        cum.append(cum[-1] + (b - a).length)
    n = max(1, round(cum[-1] / step))
    out, j = [], 0
    for k in range(n + 1):
        s = cum[-1] * k / n
        while j < len(dense) - 2 and cum[j + 1] < s:
            j += 1
        f = (s - cum[j]) / max(cum[j + 1] - cum[j], 1e-12)
        out.append(dense[j].lerp(dense[j + 1], min(max(f, 0.0), 1.0)))
    return out


# --- control points (bike_cockpit.py sweeps its tubes along these) ---------------------------------------------
def drop_ctrl(stem_end, W):
    """Drop bar from the middle of the tops over the ramp to the drop end."""
    z0, yb = stem_end[1], stem_end[0] + 0.004
    yT = yb - TOPS  # the tops; the bar bends forward to the hoods, which stay where low has them
    return [(0.0, yT, z0), (0.06, yT, z0), (0.13, yT, z0), (0.165, yT + 0.004, z0), (W - 0.010, yT + 0.015, z0 - 0.001),
            (W, yb, z0 - 0.002)] + [(W, yb + u, z0 + v) for u, v in DROP_SIDE]


def tt_ctrl(stem_end, W, sweep):
    """Time trial base bar out to the bullhorn end."""
    z0, yb = stem_end[1], stem_end[0] + 0.004
    return [(0.0, yb, z0), (0.06, yb, z0), (0.125, yb, z0), (0.168, yb + 0.008, z0 + 0.002), (0.192, yb + 0.035, z0 + 0.006),
            (W, yb + 0.075, z0 + 0.010), (W, yb + 0.115, z0 + 0.013), (W, yb + sweep, z0 + 0.015)]


def ext_ctrl(stem_end):
    """Aero extension with its ski bend; the shifter sits at the tip. Its rear runs inside the arm pad's thickness."""
    z0, yb = stem_end[1], stem_end[0] + 0.004
    x = EXT_X
    return [(x, yb - 0.090, z0 - 0.024), (x, yb, z0 + 0.003), (x, yb + 0.100, z0 + 0.040),
            (x, yb + 0.172, z0 + 0.066), (x, yb + 0.210, z0 + 0.094), (x, yb + 0.228, z0 + 0.134)]


def paddle_ctrl(tip, t):
    """97.6: the shift paddle's centre line (control points) from the extension tip and its direction: out of the
    shifter's end, outwards and on along the extension. Right side; bike_cockpit.py builds it, bike_contacts.py
    checks the hand against it."""
    p1 = _add(tip, t, SHIFT_PADDLE)
    return [p1, _add(_add(p1, (1.0, 0.0, 0.0), 0.014), t, 0.008), _add(_add(p1, (1.0, 0.0, 0.0), 0.019), t, 0.045)]


def flat_ctrl(bmx, stem_end, W, sweep):
    """Flat, city or riser bar from the clamp to the bar end: (clamp y, clamp z, BMX rise, control points)."""
    sy, sz = stem_end
    if bmx:
        # the bar clamps low and rises in two uprights, braced by the crossbar, to the grips
        cy, cz = sy - 0.004, sz - 0.045
        rise = sz + 0.030 - cz  # the grips stay where low has them
        ctrl = [(0.0, cy, cz), (0.040, cy, cz), (0.066, cy + 0.003, cz + 0.010), (0.084, cy + 0.008, cz + 0.040),
                (0.098, cy + 0.013, cz + rise - 0.011), (0.120, cy + 0.018, cz + rise - 0.001),
                (0.18, cy + 0.020, cz + rise + 0.001), (W, cy + 0.006, cz + rise)]
        return cy, cz, rise, ctrl
    cy, cz = sy - 0.005, sz + 0.018
    end = (W, sy + 0.002 + sweep, sz + 0.030)
    if sweep < 0:  # city bar sweeping back to the upright rider
        ctrl = [(0.0, cy, cz), (0.06, cy + 0.012, cz + 0.002), (0.13, cy - 0.004, cz + 0.006), (0.19, cy - 0.042, cz + 0.010), end]
    else:
        ctrl = [(0.0, cy, cz), (0.05, cy + 0.002, cz + 0.001), (0.12, cy + 0.021, cz + 0.008), (0.20, cy + 0.030, cz + 0.011), end]
    return cy, cz, 0.0, ctrl


# --- what a hand holds ----------------------------------------------------------------------------------------
def _add(a, b, k=1.0):
    return tuple(x + y * k for x, y in zip(a, b))


def _dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def _unit(v):
    n = math.sqrt(_dot(v, v))
    return tuple(c / n for c in v)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


class Part:
    """One bar part along its centre line. s is the arc length from the line's start; past the end the line runs on
    straight (bar-end brake, shifter). ring(s, q, t) gives the section as 3D offsets from the centre q; lo/hi bound
    the stretch a hand can hold and wrap(s) is the round diameter the fingers close around there."""

    def __init__(self, pts, ring, lo, hi, wrap):
        self.pts = [tuple(p) for p in pts]
        self.cum = [0.0]
        for a, b in zip(self.pts, self.pts[1:]):
            self.cum.append(self.cum[-1] + math.dist(a, b))
        self.length = self.cum[-1]
        self.ring, self.lo, self.hi, self.wrap = ring, lo, hi, wrap

    def at(self, s):
        """Centre point and unit tangent at arc length s."""
        p, c = self.pts, self.cum
        if s >= self.length:
            t = _unit(_add(p[-1], p[-2], -1.0))
            return _add(p[-1], t, s - self.length), t
        if s <= 0.0:
            t = _unit(_add(p[1], p[0], -1.0))
            return _add(p[0], t, s), t
        i = max(1, min(len(p) - 1, next(k for k in range(1, len(c)) if c[k] >= s)))
        f = (s - c[i - 1]) / max(c[i] - c[i - 1], 1e-12)
        q = tuple(a + (b - a) * f for a, b in zip(p[i - 1], p[i]))
        j0, j1 = max(i - 2, 0), min(i + 1, len(p) - 1)
        return q, _unit(_add(p[j1], p[j0], -1.0))

    def project(self, x):
        """Arc length of the point on the (extended) centre line nearest to x."""
        best = (1e9, 0.0)
        segs = [(self.pts[0], self.pts[1], 0.0, True, False)]
        segs += [(a, b, c, False, False) for a, b, c in zip(self.pts, self.pts[1:], self.cum)]
        segs += [(self.pts[-2], self.pts[-1], self.cum[-2], False, True)]
        for a, b, c0, before, after in segs:
            d = _add(b, a, -1.0)
            L2 = _dot(d, d)
            f = _dot(_add(x, a, -1.0), d) / L2
            f = min(f, 0.0) if before else max(f, 1.0) if after else min(max(f, 0.0), 1.0)
            q = _add(a, d, f)
            dist = math.dist(q, x)
            if dist < best[0]:
                best = (dist, c0 + f * math.sqrt(L2))
        return best[1]

    def frame(self, s):
        """Centre, tangent, normal (up, square to the tangent) and binormal (normal x tangent), as _tube's rings."""
        q, t = self.at(s)
        up = (0.0, 0.0, 1.0)
        nm = _add(up, t, -_dot(up, t))
        if _dot(nm, nm) < 1e-6:
            nm = _add((1.0, 0.0, 0.0), t, -t[0])
        nm = _unit(nm)
        return q, t, nm, _cross(nm, t)

    def depth(self, s, d):
        """How far the section at s reaches from the centre line in direction d (the palm rests on that point)."""
        q, t = self.at(s)
        return max(_dot(o, d) for o in self.ring(s, q, t))


def _swept(part_ring):
    """Section given as (binormal, normal) pairs to 3D offsets, in _tube's frame."""
    def ring(self, s):
        q, t, nm, b = self.frame(s)
        return [_add(_add((0.0, 0.0, 0.0), b, u), nm, v) for u, v in part_ring(s, q)]
    return ring


def _part(pts, ring2d, lo, hi, wrap):
    part = Part(pts, None, lo, hi, wrap)
    sweep_ring = _swept(ring2d)
    part.ring = lambda s, q, t: sweep_ring(part, s)
    return part


def _s_at(part, pred):
    """Arc length of the first centre point that meets pred."""
    return next(c for p, c in zip(part.pts, part.cum) if pred(p))


N = 48  # section samples
STEP = 0.001  # centre line sampling, 1 mm


def parts(bars, stem_end, W, sweep, aero=False):
    """The parts a hand holds on one cockpit, by hold name (the keys of bike_contacts.GRIPS)."""
    z0, yb = stem_end[1], stem_end[0] + 0.004
    if bars in ("drop", "classic"):
        r, x_tape = DROP_R[aero], DROP_TAPE_X[aero]

        def bar_ring(s, q):
            x = q[0]
            if x >= x_tape:
                return circle(r + TAPE, N)
            if aero:
                return wing(N, 1.0 - smoothstep(0.12, 0.158, x), r)
            return circle(0.0159 + (r - 0.0159) * smoothstep(0.045, 0.07, x), N)

        def bar_wrap(s, part):
            q, _ = part.at(s)
            return 2.0 * (r + TAPE) if q[0] >= x_tape else None  # None: not round, the curl table stands
        pts = spline(drop_ctrl(stem_end, W), STEP)
        bar = _part(pts, bar_ring, 0.0, 0.0, None)
        bar.wrap = lambda s: bar_wrap(s, bar)
        # tops: from the tape start of the round bar (on the aero bar the same, on its wing clear of the stem) out
        # to where the bend has turned 45 deg
        tops = _part(pts, bar_ring, _s_at(bar, lambda p: p[0] >= TOPS_X),
                     next(c for k, c in enumerate(bar.cum) if bar.at(c)[1][0] < math.cos(math.radians(45.0))), None)
        tops.wrap = bar.wrap
        # drops: the bottom and the lower half of the hook, from 8.5 cm under the stem to the bar end
        drops = _part(pts, bar_ring, _s_at(bar, lambda p: p[1] > yb and p[2] < z0 - 0.085), bar.length, None)
        drops.wrap = bar.wrap
        # hood: the body ahead of the lip, centre line through each section's middle
        us = [HOOD[0][0] + LIP + (HOOD[-1][0] - HOOD[0][0] - LIP) * k / 60 for k in range(61)]

        def hood_mid(u):
            return 0.5 * (lerp_table([(h[0], h[1]) for h in HOOD], u) + lerp_table([(h[0], h[2]) for h in HOOD], u))
        hood_pts = [(W, yb + u, z0 + hood_mid(u)) for u in us]

        def hood_ring(s, q, t):
            u = q[1] - yb
            top = lerp_table([(h[0], h[1]) for h in HOOD], u)
            bot = lerp_table([(h[0], h[2]) for h in HOOD], u)
            hw = lerp_table([(h[0], h[3]) for h in HOOD], u)
            return [(a, 0.0, b) for a, b in se(N, hw, 0.5 * (top - bot), p=HOOD_P)]
        hood = Part(hood_pts, hood_ring, 0.0, 0.0, lambda s: None)
        hood.hi = hood.length
        return {"hood": hood, "tops": tops, "drops": drops}
    if bars == "tt":
        pts = spline(tt_ctrl(stem_end, W, sweep), STEP)

        def base_ring(s, q):
            if s > base.length:
                return circle(TT_R + TT_BRAKE[0], N)
            x = q[0]
            if x >= TT_TAPE_X:
                return circle(TT_R + TAPE, N)
            return wing(N, 1.0 - smoothstep(0.11, 0.155, x), TT_R, 0.027, 0.018, 0.0095)
        base = _part(pts, base_ring, 0.0, 0.0, lambda s: 2.0 * (TT_R + TAPE))
        base.lo = _s_at(base, lambda p: p[0] >= TT_TAPE_X)
        base.hi = base.length + TT_BRAKE[1]
        ext = _part(spline(ext_ctrl(stem_end), STEP), lambda s, q: circle(EXT_R if s <= ext.length else SHIFTER[0], N),
                    0.0, 0.0, lambda s: 2.0 * EXT_R)
        ext.lo = _s_at(ext, lambda p: p[1] >= yb + 0.12)  # the ski bend, ahead of the arm pads
        ext.hi = ext.length + SHIFTER[1]
        return {"aeroend": base, "aero": ext}
    bmx = bars == "riser"
    pts = spline(flat_ctrl(bmx, stem_end, W, sweep)[3], STEP)
    grip_len = GRIP_LEN[bmx]

    def grip_ring(s, q):
        g = s - (bar.length - grip_len)
        if g < 0.0:
            return circle(FLAT_R, N)
        return circle(GRIP_R + BMX_RIDGE, N) if bmx else ergo_ring(g, N)  # the palm rests on the BMX grip's ridges
    bar = _part(pts, grip_ring, 0.0, 0.0, lambda s: 2.0 * (GRIP_R + (0.5 * BMX_RIDGE if bmx else 0.0)))
    bar.lo, bar.hi = bar.length - grip_len, bar.length
    return {"flat": bar}


def selftest():
    # spline: even spacing through the control points, and V behaves like the vectors it stands in for
    pts = spline([(0, 0, 0), (0.1, 0, 0), (0.2, 0.05, 0)], 0.001)
    gaps = [math.dist(a, b) for a, b in zip(pts, pts[1:])]
    assert max(gaps) - min(gaps) < 1e-6 and abs(gaps[0] - 0.001) < 1e-4, (min(gaps), max(gaps))
    assert math.dist(pts[0], (0, 0, 0)) < 1e-12 and math.dist(pts[-1], (0.2, 0.05, 0)) < 1e-12
    assert 2.0 * V((1, 2, 3)) - V((1, 1, 1)) == (1.0, 3.0, 5.0) and V((0, 0, 0)).lerp((2, 4, 6), 0.5) == (1.0, 2.0, 3.0)
    # a part: the tape's section reaches its radius in every direction, the line runs on straight past its end
    p = parts("classic", (0.50, 0.95), 0.1975, 0.0)
    drops = p["drops"]
    q, t = drops.at(drops.length - 0.01)
    assert abs(drops.depth(drops.length - 0.01, (1.0, 0.0, 0.0)) - (DROP_R[False] + TAPE)) < 1e-4
    q2, _ = drops.at(drops.length + 0.02)
    assert abs(math.dist(q, q2) - 0.03) < 1e-3
    assert abs(drops.project(q2) - (drops.length + 0.02)) < 1e-6
    assert drops.lo < drops.hi == drops.length and 0.07 < drops.hi - drops.lo < 0.10, (drops.lo, drops.hi)
    # the hood is taller than wide and its centre line runs forward; the tops start at the tape
    hood = p["hood"]
    hq, ht = hood.at(0.02)
    assert ht[1] > 0.95 and hood.depth(0.02, (0, 0, 1)) > hood.depth(0.02, (1, 0, 0)), ht
    tops = p["tops"]
    assert abs(tops.at(tops.lo)[0][0] - DROP_TAPE_X[False]) < 0.002 and 0.15 < tops.at(tops.hi)[0][0] < 0.20
    # the ergonomic grip's wing lies behind the bar: the palm side reaches further back than the front
    f = parts("trekking", (0.45, 1.0), 0.30, 0.0)["flat"]
    s = f.length - 0.02
    fwd = f.frame(s)[3]
    back = tuple(-c for c in fwd)
    assert f.depth(s, back) > f.depth(s, fwd) + 0.01 and abs(f.depth(s, fwd) - GRIP_R) < 1e-4
    print("bike bars: ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        print(__doc__)
    sys.exit(0)
