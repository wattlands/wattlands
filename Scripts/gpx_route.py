"""Turns the Stelvio GPX track into the point list the world builder builds the road from.

The world is 1:1, in metres, with the first track point as origin: x = east, y = north,
z = elevation above sea level (the route lifts the whole course, so the absolute value is fine).
The output holds the ascent only; the builder appends `points[-2:0:-1]` to make the lap — up the pass
and back down the same road, with neither the summit nor the start repeated. Output JSON:

    {"points": [[x, y, z], ...],
     "hairpins": [{"nr": 48, "km": 8.6, "x": -5560.0, "y": -5646.6, "side": 1}, ...]}

The Kehren are numbered from the bottom up: 48 is the lowest switchback, 1 the last below the
summit. side is +1 for a right-hand Kehre, -1 for a left-hand one, seen from the rider going up.

Usage:
  python3 -I Scripts/gpx_route.py Assets/Stelvio/stelvio.gpx Scripts/stelvio_route.json
  python3 -I Scripts/gpx_route.py --selftest
"""
import argparse
import bisect
import json
import math
import os
import sys
from unittest import mock

# Windows encodes redirected output in the locale code page (cp1252), which lacks characters like the
# check mark and the arrow; the check logs and this tool would stop with UnicodeEncodeError (PLAN 12.3)
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
import xml.etree.ElementTree as ET

EARTH_M_PER_DEG = 111132.0
HAIRPIN_GAP_M = 13.0   # a Kehre's legs are pushed this far apart: 12 m left one stacked Kehre at 3.4 m
ROUND_M = 5.5          # then every corner is rounded to this radius, above MIN_BEND_M
KINK_M = 3.0           # spread_legs rounds only what its push kinks tighter than this
LEVEL_M = 30.0         # the height of a Kehre spreads over this many metres of its legs
STEP_M = 4.0           # the written line's spacing (Stelvio and Sella): the spline follows an even step


def load(path):
    """Track points as (lat, lon, ele), consecutive duplicates dropped.

    A file without exactly one usable track segment raises ValueError: two separate segments are
    not one road, and a point without <ele> would silently plant the road at zero metres.
    """
    segments = []
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as error:
        raise ValueError("%s is no readable GPX: %s" % (path, error))
    for segment in root.iter():
        if not segment.tag.endswith("trkseg"):
            continue
        points = []
        for node in segment:
            if not node.tag.endswith("trkpt"):
                continue
            ele = None
            for child in node:
                if child.tag.endswith("ele") and child.text:
                    ele = float(child.text)
            if ele is None:
                raise ValueError("%s has a track point without elevation" % path)
            if not node.get("lat") or not node.get("lon"):
                raise ValueError("%s has a track point without position" % path)
            try:
                point = (float(node.get("lat")), float(node.get("lon")), ele)
            except ValueError:
                raise ValueError("%s has a track point that is not a number" % path) from None
            if not points or point[:2] != points[-1][:2]:
                points.append(point)
        if points:
            segments.append(points)
    if len(segments) > 1:
        raise ValueError("%s has %d track segments, expected one" % (path, len(segments)))
    if not segments or len(segments[0]) < 2:
        raise ValueError("%s has no track with at least two points" % path)
    return segments[0]


def to_local(points):
    """Metres around the first point: x east, y north, z elevation."""
    lat0, lon0, _ = points[0]
    cos = math.cos(math.radians(sum(p[0] for p in points) / len(points)))
    return [((lon - lon0) * EARTH_M_PER_DEG * cos, (lat - lat0) * EARTH_M_PER_DEG, ele)
            for lat, lon, ele in points]


def distance_m(a, b):
    return math.hypot(b[0] - a[0], b[1] - a[1])


def cumulative_m(points):
    out = [0.0]
    for i in range(1, len(points)):
        out.append(out[-1] + distance_m(points[i - 1], points[i]))
    return out


def _turn(a, b):
    return (b - a + 540.0) % 360.0 - 180.0


def despike(points, close_m=3.5, path_m=5.0, window=12):
    """Drops the spans where the line folds back on itself.

    The recording doubles back and returns within a few metres — a receiver knot of two points, or a
    loop thirty or eighty metres long where the ride circled a junction and came back onto the same
    road. The ribbon built from such a span folds over itself, and three of the places the user
    reported are exactly these loops. A span that comes back within `close_m` of where it started
    after more than `path_m` of riding is taken for one. On dense stretches the same test also thins
    a bend, whose chord is all but as long as its path; the even step and the rounding below do the
    same to those. Repeats until none is left — folds nest.
    """
    out = [list(p) for p in points]
    changed = True
    while changed:
        changed = False
        for i in range(1, len(out) - 2):
            for j in range(i + 1, min(i + window, len(out) - 2) + 1):
                if distance_m(out[i - 1], out[j]) > close_m:
                    continue
                if sum(distance_m(out[k - 1], out[k]) for k in range(i, j + 1)) < path_m:
                    continue
                del out[i:j]
                changed = True
                break
    return [tuple(p) for p in out]


def _circumcircle(a, b, c):
    """Centre and radius of the circle through three points in the map, (None, inf) when straight."""
    d = 2.0 * (a[0] * (b[1] - c[1]) + b[0] * (c[1] - a[1]) + c[0] * (a[1] - b[1]))
    if abs(d) < 1e-9:
        return None, float("inf")
    a2, b2, c2 = a[0] * a[0] + a[1] * a[1], b[0] * b[0] + b[1] * b[1], c[0] * c[0] + c[1] * c[1]
    ux = (a2 * (b[1] - c[1]) + b2 * (c[1] - a[1]) + c2 * (a[1] - b[1])) / d
    uy = (a2 * (c[0] - b[0]) + b2 * (a[0] - c[0]) + c2 * (b[0] - a[0])) / d
    return (ux, uy), math.hypot(a[0] - ux, a[1] - uy)


def min_radius(points, radius_m, damping=0.5, passes=400, only=None):
    """Rounds every corner of the line that is tighter than radius_m.

    The recording cuts its switchbacks: the apex is a hook of one or two metres, and the ribbon of
    an eight-metre road folds over itself there — tighter than half the road width, the inner edge
    runs backwards. Each such vertex is pulled toward the chord of its neighbours, which straightens
    the hook into an arc; half a step per pass so the bend spreads over the neighbours. The radius a
    hairpin can reach is set by how far its two legs are apart — a U-turn over 10 m legs never
    rounds past 5 m — so the target is what the road can take, not a promise; spread_legs makes the
    room first. Elevation is untouched. `only` limits the work to those vertices; the ends never move.
    """
    out = [list(p) for p in points]
    if len(out) < 3:
        return points
    for _ in range(passes):
        moved = False
        for i in (range(1, len(out) - 1) if only is None else [k for k in only if 0 < k < len(out) - 1]):
            center, r = _circumcircle(out[i - 1], out[i], out[i + 1])
            if center is None or r >= radius_m:
                continue
            mid_x = 0.5 * (out[i - 1][0] + out[i + 1][0])
            mid_y = 0.5 * (out[i - 1][1] + out[i + 1][1])
            out[i][0] += (mid_x - out[i][0]) * damping
            out[i][1] += (mid_y - out[i][1]) * damping
            moved = True
        if not moved:
            break
    return [(x, y, z) for x, y, z in out]


MIN_BEND_M = 5.0   # tightest centre-line radius a built road may have (the check at creation)
LEG_GAP_M = 8.0    # nearest two stretches of the road may come: 6.5-8 m ribbons side by side


def tight_bends(points, radius_m=MIN_BEND_M, chord_m=5.0):
    """(radius, metre) of every place where the line bends tighter than radius_m.

    Measured like the road check in the editor (check_placement.py): the circle through the points
    chord_m before and after each metre of the line, so the spacing of the point list does not matter.
    """
    line = resample(points, 1.0)
    dist = cumulative_m(line)
    k = max(1, int(round(chord_m)))
    out = []
    for i in range(k, len(line) - k):
        _, r = _circumcircle(line[i - k], line[i], line[i + k])
        if r < radius_m:
            out.append((r, dist[i]))
    return out


def _kms(dists):
    places = sorted({round(d / 1000.0, 2) for d in dists})
    return ", ".join("%.2f" % km for km in places[:20]) + (" …" if len(places) > 20 else "")


def close_legs(points, gap_m=LEG_GAP_M, closed=False):
    """Metres of the line where another stretch of it, further than a half circle along, is nearer than
    gap_m: two legs whose ribbons overlap, or a line that crosses itself (no radius shows that)."""
    line = resample(points, 1.0)
    dist = cumulative_m(line)
    n, skip = len(line), int(math.ceil(0.5 * math.pi * gap_m))
    grid = {}
    for i, p in enumerate(line):
        grid.setdefault((int(p[0] // gap_m), int(p[1] // gap_m)), []).append(i)
    out = []
    for i, p in enumerate(line):
        cx, cy = int(p[0] // gap_m), int(p[1] // gap_m)
        if any(j > i + skip and (not closed or i + n - j > skip) and distance_m(p, line[j]) < gap_m
               for gx in (cx - 1, cx, cx + 1) for gy in (cy - 1, cy, cy + 1) for j in grid.get((gx, gy), ())):
            out.append(dist[i])
    return out


def check_bends(points, radius_m=MIN_BEND_M, closed=False):
    """Refuses a line the road ribbon would kink or fold on: a bend tighter than radius_m, or two of
    its stretches closer than LEG_GAP_M."""
    found = tight_bends(points, radius_m)
    if found:
        raise ValueError("%d samples bend tighter than %.1f m (tightest %.1f m), at km %s"
                         % (len(found), radius_m, min(r for r, _ in found), _kms(d for _, d in found)))
    near = close_legs(points, closed=closed)
    if near:
        raise ValueError("%d samples lie closer than %.1f m to another stretch of the road, at km %s"
                         % (len(near), LEG_GAP_M, _kms(near)))


def _even(points, step_m):
    """resample, but the line keeps its true end: resample drops an end closer than half a step."""
    out = [list(p) for p in resample(points, step_m)]
    out[-1] = list(points[-1])
    return out


def spread_legs(points, gap_m, step_m, closed=False, rounds=40, passes=20, damping=0.5):
    """Pushes the two legs of every hairpin apart until they are gap_m apart.

    The recording cuts its switchbacks: on the Stelvio the legs of a Kehre lie 5 to 8 m apart, so no
    rounding can give the turn more than a 3 m radius — a U-turn is at most as wide as its legs. Every
    pair of points closer than gap_m whose distance along the road is more than a half circle of that
    width is pushed apart, and a light rounding carries the push into the neighbours; the turn opens
    into the bulb a real Kehre has. `points` must be on an even step_m; after each round only the
    stretches that moved are put back on it, since every resampling cuts the corners of the whole line
    (once over the Sella: 54 m shorter). Elevation is untouched. On a closed line the end is the
    start's neighbour, not a leg far down the road.
    ponytail: rebuilds the neighbour pairs once per round from a grid; fine for 12 000 points.
    """
    line = [list(p) for p in points]
    skip = int(math.ceil(0.5 * math.pi * gap_m / step_m))
    cell = 1.5 * gap_m          # the pairs of a round: points move well under half a gap in it
    for _ in range(rounds):
        n = len(line)
        grid = {}
        for i, p in enumerate(line):
            grid.setdefault((int(p[0] // cell), int(p[1] // cell)), []).append(i)
        pairs = []
        for i, p in enumerate(line):
            cx, cy = int(p[0] // cell), int(p[1] // cell)
            for gx in (cx - 1, cx, cx + 1):
                for gy in (cy - 1, cy, cy + 1):
                    pairs += [(i, j) for j in grid.get((gx, gy), ())
                              if j > i + skip and (not closed or i + n - j > skip)
                              and 0 < i and j < n - 1 and distance_m(p, line[j]) < cell]
        touched = set()
        for _ in range(passes):
            delta = {}
            for i, j in pairs:
                a, b = line[i], line[j]
                dx, dy = a[0] - b[0], a[1] - b[1]
                dist = math.hypot(dx, dy)
                if dist >= gap_m or dist < 1e-6:
                    continue
                push = 0.5 * (gap_m - dist) * damping / dist
                da, db = delta.setdefault(i, [0.0, 0.0, 0]), delta.setdefault(j, [0.0, 0.0, 0])
                da[0] += dx * push
                da[1] += dy * push
                db[0] -= dx * push
                db[1] -= dy * push
                da[2] += 1
                db[2] += 1
            if not delta:
                break
            # the mean push, not the sum: a point has ten partners on the other leg at a 2 m step, and
            # their sum threw a stacked Kehre's leg over the next one, where pushing apart kept it crossed
            for i, (dx, dy, count) in delta.items():
                line[i][0] += dx / count
                line[i][1] += dy / count
            near = {k for i in delta for k in range(max(1, i - skip), min(n - 1, i + skip + 1))}
            touched |= near
            # only the kinks the push leaves: rounding toward a wider radius pulled every bulb back in and
            # ate the legs — 1.4 km of the Stelvio's 25.2, with the climb on the shorter road
            line = [list(p) for p in min_radius(line, KINK_M, passes=3, only=sorted(near))]
        if not touched:
            break
        # back on the even step, stretch by stretch from the end so the indices in front stay valid
        spans = []
        for k in sorted(touched):
            if spans and k <= spans[-1][1] + 1:
                spans[-1][1] = k
            else:
                spans.append([k, k])
        for lo, hi in reversed(spans):
            lo, hi = lo - 1, hi + 1               # the untouched neighbours anchor the stretch
            line[lo:hi + 1] = _even(line[lo:hi + 1], step_m)
    return [tuple(p) for p in line]


def resample(points, step_m):
    """The same line at an even spacing: the spline's auto tangents overshoot on uneven points.

    One point every 3.5 m on a climb, one every 40 m on a straight — a curve built through those
    kinks where the spacing changes, and the road with it. At an even step the spline follows the
    line. Elevation is interpolated with the rest.
    """
    if len(points) < 2 or step_m <= 0.0:
        return list(points)
    out = [tuple(points[0])]
    rest = 0.0
    for a, b in zip(points, points[1:]):
        seg = distance_m(a, b)
        if seg < 1e-9:
            continue
        at = 0.0
        while rest + (seg - at) >= step_m:
            at += step_m - rest
            rest = 0.0
            t = at / seg
            out.append(tuple(a[k] + (b[k] - a[k]) * t for k in range(3)))
        rest += seg - at
    # A last point closer than half a step to the one before it would be the short neighbour the even
    # step exists to avoid — and when the length is a whole multiple of the step, a duplicate
    if rest >= 0.5 * step_m or len(out) < 2:
        out.append(tuple(points[-1]))
    return out


def smooth(points, half_m, step_m):
    """Moving average over ±half_m of the road: takes the receiver's wobble out, keeps the bends."""
    if len(points) < 2 or step_m <= 0.0:
        return list(points)
    half = max(1, int(round(half_m / step_m)))
    n = len(points)
    sums = [(0.0, 0.0, 0.0)]
    total = [0.0, 0.0, 0.0]
    for p in points:
        total = [total[k] + p[k] for k in range(3)]
        sums.append(tuple(total))
    out = []
    for i in range(n):
        lo, hi = max(0, i - half), min(n - 1, i + half)
        count = hi - lo + 1
        out.append(tuple((sums[hi + 1][k] - sums[lo][k]) / count for k in range(3)))
    out[0], out[-1] = points[0], points[-1]
    return out


# 102.1: the receiver's wander over 30-100 m leaves S-curves on straight stretches that the single
# boxcar lets through. `straighten` lays the line whose curvature changes as little as possible within a
# corridor around the smoothed recording: +-3 m on a straight, +-0.5 m in a bend, so the bends keep
# their shape. The stiffness changes by a bounded factor per point; a hard edge there bends the line
# sharply where a straight runs into a corner.
BEND_HALF_M = 48.0         # a bend is judged by the heading change across this much road on either side
STRAIGHT_DEG = 10.0        # below this heading change the stretch is a straight and gets the wide corridor
BEND_DEG = 30.0            # from here on it is a bend and gets the narrow one
STRAIGHT_CORRIDOR_M = 3.0
BEND_CORRIDOR_M = 0.5
STIFFNESS = 1.0e5          # weight of the squared third difference against the squared offset
STIFFNESS_LOG_STEP = 0.25  # largest change of ln(stiffness) from one point to the next
STRAIGHTEN_ROUNDS = 40


def _wrap(angle):
    return (angle + math.pi) % (2.0 * math.pi) - math.pi


def turns_deg(points):
    """Signed heading change at every point, in degrees; 0 at the ends."""
    seg = [math.atan2(b[1] - a[1], b[0] - a[0]) for a, b in zip(points, points[1:])]
    return [0.0] + [math.degrees(_wrap(b - a)) for a, b in zip(seg, seg[1:])] + [0.0]


def bend_deg(points, step_m):
    """How much of a bend each point sits in: the largest heading change across +-BEND_HALF_M nearby."""
    n = len(points)
    half = max(2, int(round(BEND_HALF_M / step_m)))
    seg = [math.atan2(b[1] - a[1], b[0] - a[0]) for a, b in zip(points, points[1:])]
    seg.append(seg[-1])
    net = [abs(math.degrees(_wrap(seg[min(n - 1, i + half)] - seg[max(0, i - half)]))) for i in range(n)]
    # the neighbourhood catches the middle of an S, where the two halves cancel out
    return [max(net[max(0, i - half // 2):i + half // 2 + 1]) for i in range(n)]


def _stiff_line(points, stiffness):
    """Minimises sum (p - q)^2 + sum stiffness * (third difference of q)^2; the two ends are held."""
    n = len(points)
    third = (-1.0, 3.0, -3.0, 1.0)
    hold = 1.0e9
    band = [[1.0, 0.0, 0.0, 0.0] for _ in range(n)]     # upper half of the symmetric matrix
    band[0][0] = band[-1][0] = hold
    for i in range(n - 3):
        weight = 0.5 * (stiffness[i + 1] + stiffness[i + 2])
        for a in range(4):
            for b in range(a, 4):
                band[i + a][b - a] += weight * third[a] * third[b]
    q = [[p[0], p[1]] for p in points]
    for c in (0, 1):
        q[0][c] *= hold
        q[-1][c] *= hold
    for i in range(n):
        row = band[i][:]
        for j in range(1, min(4, n - i)):
            f = row[j] / row[0]
            for k in range(j, 4):
                band[i + j][k - j] -= f * row[k]
            q[i + j][0] -= f * q[i][0]
            q[i + j][1] -= f * q[i][1]
    for i in range(n - 1, -1, -1):
        for c in (0, 1):
            q[i][c] = (q[i][c] - sum(band[i][j] * q[i + j][c] for j in range(1, min(4, n - i)))) / band[i][0]
    return [(x, y, p[2]) for (x, y), p in zip(q, points)]


def straighten(points, step_m):
    """Takes the receiver's wander out of the straight stretches; bends stay within BEND_CORRIDOR_M.

    The height is not touched. Returns a new list of the same length.
    """
    if len(points) < 4 or step_m <= 0.0:
        return list(points)
    corridor = []
    for bend in bend_deg(points, step_m):
        straight = max(0.0, min(1.0, (BEND_DEG - bend) / (BEND_DEG - STRAIGHT_DEG)))
        corridor.append(BEND_CORRIDOR_M * (STRAIGHT_CORRIDOR_M / BEND_CORRIDOR_M) ** straight)
    log_stiffness = [math.log(STIFFNESS)] * len(points)
    for _ in range(STRAIGHTEN_ROUNDS):
        line = _stiff_line(points, [math.exp(v) for v in log_stiffness])
        excess = [distance_m(a, b) / c for a, b, c in zip(line, points, corridor)]
        if max(excess) <= 1.05:
            return line
        # softer where the line leaves the corridor, and gradually so toward both sides
        log_stiffness = [v - 2.0 * math.log(e) if e > 1.0 else v for v, e in zip(log_stiffness, excess)]
        for order in (range(1, len(points)), range(len(points) - 2, -1, -1)):
            side = -1 if order.step > 0 else 1
            for i in order:
                log_stiffness[i] = min(log_stiffness[i], log_stiffness[i + side] + STIFFNESS_LOG_STEP)
    raise ValueError("straighten does not settle: %.2f times the corridor" % max(excess))


def wobble_deg(points, members):
    """RMS heading change per step over `members`. Pick them once, on the line before straightening:
    a set chosen anew on each line drops the very points that got worse."""
    turn = turns_deg(points)
    return math.sqrt(sum(turn[i] ** 2 for i in members) / len(members))


def new_kinks(before, after):
    """Points that turn 5 deg or more in a step where the line before stayed under 4 deg around them."""
    old, new = turns_deg(before), turns_deg(after)
    return [i for i in range(len(new))
            if abs(new[i]) >= 5.0 and max(abs(t) for t in old[max(0, i - 8):i + 9]) < 4.0]


def spread_climb(points, half_m, step_m, closed=True):
    """Carries the climb of a switchback out of the turn and into its legs.

    The recording climbs on through a hairpin, so its height change sits on the ten or fifteen metres the
    turn is long — 45 % grade where the legs run at 8 %. Rounding the turn shortens it further. A moving
    average over ±half_m of the height alone leaves the map where it is and spreads that change over the
    legs. On a loop the ends are neighbours, so the average wraps, and the two ends are then set to their
    common mean to keep the seam level; an open line (the Stelvio's ascent) averages what lies on the line
    and keeps the height of its start and its summit.
    """
    if len(points) < 2 or step_m <= 0.0:
        return list(points)
    half = max(1, int(round(half_m / step_m)))
    n = len(points)
    z = [p[2] for p in points]
    out = []
    for i in range(n):
        if closed:
            window = [z[(i + k) % n] for k in range(-half, half + 1)]
        else:   # shrinks toward the ends, symmetric, so the ends keep their height
            reach = min(half, i, n - 1 - i)
            window = z[i - reach:i + reach + 1]
        out.append((points[i][0], points[i][1], sum(window) / len(window)))
    if not closed:
        return out
    end = 0.5 * (out[0][2] + out[-1][2])
    out[0], out[-1] = (out[0][0], out[0][1], end), (out[-1][0], out[-1][1], end)
    return out


def _bearings(points, dist, chord_m=5.0):
    """Heading of the road at every point, taken over a chord of ±chord_m.

    A single GPX segment is 3.5 m long and noisy — headings from one segment flip by more than
    100° within 10 m — so the chord is what makes the fold-back test stable.
    """
    n = len(points)
    out = []
    for i in range(n):
        a = bisect.bisect_left(dist, dist[i] - chord_m)
        b = min(bisect.bisect_left(dist, dist[i] + chord_m), n - 1)
        if b <= a:
            a, b = max(0, min(a, n - 2)), min(a + 1, n - 1)
        dx, dy = points[b][0] - points[a][0], points[b][1] - points[a][1]
        if math.hypot(dx, dy) < 1e-6:
            out.append(out[-1] if out else 0.0)
        else:
            out.append(math.degrees(math.atan2(dx, dy)))
    return out


def hairpins(points, arm_m=25.0, turn_deg=120.0, min_spacing_m=60.0):
    """The switchbacks of the given track, numbered from the bottom up.

    A switchback is where the road folds back: the heading arm_m before and arm_m after the point
    differ by more than turn_deg. The turn is summed segment by segment, not taken as a difference,
    because a fold-back of 187° would otherwise wrap to 173° and report the wrong side. That is the
    shape of a Kehre, and unlike a running turn sum it does not fire on the ordinary bends of a
    winding pass road. Bends closer than min_spacing_m are one Kehre; the pass has real double
    switchbacks only 70 to 110 m apart (verified: the road between them runs straight), so the
    spacing has to stay below that. A switchback closer than arm_m to either end is not counted:
    without road on both sides there is nothing to fold back from. Pass the ascent only; the
    descent has the same bends backwards.
    """
    if len(points) < 3:
        return []
    dist = cumulative_m(points)
    bear = _bearings(points, dist)
    n = len(points)

    candidates = []
    for i in range(n):
        if dist[i] < arm_m or dist[-1] - dist[i] < arm_m:
            continue
        lo = bisect.bisect_left(dist, dist[i] - arm_m)
        hi = bisect.bisect_left(dist, dist[i] + arm_m)
        if hi <= lo:
            continue
        turn = sum(_turn(bear[k], bear[k + 1]) for k in range(lo, hi))
        if abs(turn) >= turn_deg:
            candidates.append((i, turn))
    # Greedy by sharpness, so a bend never counts twice
    candidates.sort(key=lambda c: -abs(c[1]))
    keep = []
    for i, turn in candidates:
        if all(abs(dist[i] - dist[k]) >= min_spacing_m for k, _ in keep):
            keep.append((i, turn))
    keep.sort(key=lambda c: dist[c[0]])
    return [{"nr": len(keep) - k, "km": round(dist[i] / 1000.0, 2),
             "x": round(points[i][0], 1), "y": round(points[i][1], 1),
             "side": 1 if turn > 0 else -1}
            for k, (i, turn) in enumerate(keep)]


def route(points):
    """The ascent up to the summit, its hairpins opened and rounded, plus its switchbacks.

    The summit is the highest point of the track, not half its length: a one-way track would
    otherwise be cut in the middle and report half its Kehren. The Kehren are found on the cleaned line, where
    the road is built; the line is checked (check_bends) before it is handed out. Opening and rounding the
    hairpins and straightening the line costs 0.5 km of the 25.3 km ascent, and the climb stays: 12.0 % instead of
    11.2 % on the steepest 50 m at km 9.2.
    ponytail: about 6 s on the Stelvio, most of the selftest's time; cache the result if that grows.
    """
    local = to_local(points)
    summit = max(range(len(local)), key=lambda i: local[i][2])
    if summit < 1:
        raise ValueError("track does not ascend: its highest point is the first")
    ascent = local[:summit + 1]
    # Opening and rounding move the map, not the height: a Kehre drawn shorter keeps its climb, 23 % over
    # 5 m at km 12.2 — spread over its legs like on the Sella
    built = _even(min_radius(spread_legs(_even(ascent, 2.0), HAIRPIN_GAP_M, 2.0), ROUND_M), STEP_M)
    # 107.4: the receiver's wobble stayed in the line, 700 changes of direction that kinked every centre
    # line dash. Straightened after the Kehren are opened, then rounded once more where that tightened a turn
    built = _even(min_radius(straighten(built, STEP_M), ROUND_M), STEP_M)
    line = spread_climb(built, LEVEL_M, STEP_M, closed=False)
    check_bends(line)
    return {"points": [[round(x, 2), round(y, 2), round(z, 2)] for x, y, z in line],
            "hairpins": hairpins(line)}


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("gpx", nargs="?")
    parser.add_argument("out", nargs="?")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
        return 0
    if not args.gpx or not args.out:
        parser.error("gpx and out are required")
    data = route(load(args.gpx))
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=1)
    length = cumulative_m(data["points"])[-1] / 1000.0
    print("%d points, %.2f km one way, %d hairpins"
          % (len(data["points"]), length, len(data["hairpins"])))
    return 0


# --- selftest -------------------------------------------------------------

STELVIO_POINTS = 6219
STELVIO_FIRST_KM = 8.58
STELVIO_LAST_KM = 24.42


def climb_numbers(points, bends, passes):
    """122: numbers for the bends of a lap over several passes: every climb counts down to 1 at its top, every descent up from
    1. `bends` and `passes` are the kilometres of both in order; returns (number, index of the pass) for each bend. The lap is
    cut at the lowest point between two passes."""
    along = [0.0]
    for a, b in zip(points, points[1:]):
        along.append(along[-1] + math.hypot(b[0] - a[0], b[1] - a[1]) / 1000.0)
    ends = [0.0] + list(passes) + [along[-1]]
    lows = [0.0] + [min((p[2], at) for p, at in zip(points, along) if ends[i] <= at <= ends[i + 1])[1] for i in range(1, len(ends) - 1)]
    lows[-1] = along[-1]  # behind the last pass the lap closes, it goes down to its end
    out = []
    for km in bends:
        i = next(k for k in range(len(passes)) if km <= lows[k + 1] or k == len(passes) - 1)
        same = [b for b in bends if (b <= passes[i]) == (km <= passes[i]) and lows[i] <= b <= lows[i + 1]]
        out.append((len(same) - same.index(km) if km <= passes[i] else same.index(km) + 1, i))
    return out


def selftest():
    import tempfile

    # 122: two passes, 4 km apart with a valley between: up 3, down 2, up 2, down 1
    lap = [(x * 100.0, 0.0, 100.0 * (10 - abs(x - 20) if x <= 40 else 10 - abs(x - 60))) for x in range(0, 81)]
    assert climb_numbers(lap, [0.5, 1.0, 1.9, 2.5, 3.5, 4.5, 5.5, 7.0], [2.0, 6.0]) == [
        (3, 0), (2, 0), (1, 0), (1, 0), (2, 0), (2, 1), (1, 1), (1, 1)], "climb numbers"

    folder = tempfile.TemporaryDirectory()
    path = os.path.join(folder.name, "zigzag.gpx")
    # Two switchbacks: up 300 m, a U-turn, 200 m down, a second U-turn, 800 m up again. The last leg
    # is long enough that both switchbacks sit well inside the track. They turn opposite ways, as on a
    # pass: two right-hand turns would lay the third leg onto the first, a road running on itself
    _write_gpx(path, _walk([(300.0, 0.0, 0.5), (0.0, 180.0, 0.5), (200.0, 0.0, 0.5),
                            (0.0, -180.0, 0.5), (800.0, 0.0, 0.5)]))
    pts = load(path)
    assert len(pts) == 1661, len(pts)
    local = to_local(pts)
    assert abs(local[0][0]) < 1e-6 and abs(local[0][1]) < 1e-6, local[0]
    assert local[0][2] == 1000.0
    # 30 one-metre steps north: the y axis is the latitude axis
    assert 29.0 < local[30][1] < 31.0, local[30][1]

    found = hairpins(local)
    assert len(found) == 2, found
    assert found[0]["nr"] == 2 and found[1]["nr"] == 1
    assert found[0]["km"] < found[1]["km"]
    # a clockwise sweep is a right-hand Kehre, the second one sweeps back
    assert found[0]["side"] == 1 and found[1]["side"] == -1, found

    data = route(pts)
    assert len(data["points"]) >= 3
    assert len(data["hairpins"]) == 2, data["hairpins"]
    # the ascent stops at the highest point, well before the track ends
    assert max(p[2] for p in data["points"]) == round(max(p[2] for p in local), 2)

    _selftest_rejects(folder.name)
    _selftest_drops_duplicates(folder.name)
    _selftest_sections(folder.name)
    _selftest_cleaning()
    _selftest_bends()
    _selftest_straighten()

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    gpx = os.path.join(root, "Assets", "Stelvio", "stelvio.gpx")
    out = os.path.join(root, "Scripts", "stelvio_route.json")
    if os.path.exists(gpx):
        real = route(load(gpx))
        assert len(real["points"]) == STELVIO_POINTS, len(real["points"])
        assert len(real["hairpins"]) == 48, len(real["hairpins"])
        assert abs(real["hairpins"][0]["km"] - STELVIO_FIRST_KM) < 0.02, real["hairpins"][0]
        assert abs(real["hairpins"][-1]["km"] - STELVIO_LAST_KM) < 0.02, real["hairpins"][-1]
        # 107.4: hardly a change of direction of more than 3 deg from one point to the next (722 before)
        turn = turns_deg(real["points"])
        zigzags = sum(1 for a, b in zip(turn, turn[1:]) if a * b < 0 and min(abs(a), abs(b)) > 3.0)
        assert zigzags < 20, zigzags
        # The pass works its way up by folding back: every Kehre turns the other way than the one below
        sides = [h["side"] for h in real["hairpins"]]
        assert all(sides[k] == -sides[k - 1] for k in range(1, len(sides))), sides
        assert os.path.exists(out), out + " is missing, run gpx_route.py"
        with open(out, encoding="utf-8") as f:
            assert json.load(f) == json.loads(json.dumps(real)), out + " is stale"
    print("selftest ok")


def _write_gpx(path, points):
    """Writes local (x, y, z) metres as lat/lon/ele around a fixed origin."""
    lat0, lon0 = 46.60, 10.60
    cos = math.cos(math.radians(lat0))
    body = "".join('    <trkpt lat="%.7f" lon="%.7f"><ele>%.1f</ele></trkpt>\n'
                   % (lat0 + y / EARTH_M_PER_DEG, lon0 + x / (EARTH_M_PER_DEG * cos), z)
                   for x, y, z in points)
    with open(path, "w") as f:
        f.write('<gpx version="1.1"><trk><trkseg>\n%s</trkseg></trk></gpx>\n' % body)


def _walk(legs):
    """Metres walked at one-metre steps; a leg is (length_m, sweep_deg, dz_per_m), the sweep first.

    A sweep turns on a 6 m radius, a degree at a time, so the turns are as sharp as on the road.
    """
    heading, x, y, z = 0.0, 0.0, 0.0, 1000.0
    out = [(x, y, z)]
    for length, sweep, dz in legs:
        for _ in range(int(abs(sweep))):
            heading += 1.0 if sweep > 0 else -1.0
            x += 6.0 * math.radians(1.0) * math.sin(math.radians(heading))
            y += 6.0 * math.radians(1.0) * math.cos(math.radians(heading))
            z += dz
            out.append((x, y, z))
        for _ in range(int(length)):
            x += math.sin(math.radians(heading))
            y += math.cos(math.radians(heading))
            z += dz
            out.append((x, y, z))
    return out


def _selftest_sections(folder):
    """The cut at the summit, and the difference between a Kehre and an ordinary corner."""
    # A hill: up 600 m, round the turn, another 100 m to the top, then down. The ascent ends at the top,
    # not in the middle of the file, and the turn keeps its 25 m of road on both sides
    hill = os.path.join(folder, "hill.gpx")
    _write_gpx(hill, _walk([(600.0, 0.0, 0.1), (0.0, 180.0, 0.0), (100.0, 0.0, 0.1), (700.0, 0.0, -0.1)]))
    climbed = to_local(load(hill))
    data = route(load(hill))
    summit = max(range(len(climbed)), key=lambda i: climbed[i][2])
    top = round(climbed[summit][2], 2)
    assert data["points"][-1][2] == top, (data["points"][-1][2], top)
    # the cut is what is tested here, not the end of the file: the descent is longer than the ascent
    assert len(climbed) - summit > 400, (summit, len(climbed))
    assert len(data["hairpins"]) == 1, data["hairpins"]

    # A right angle is no Kehre, however sharp it looks: the pass has plenty of those
    corner = os.path.join(folder, "corner.gpx")
    _write_gpx(corner, _walk([(400.0, 0.0, 0.0), (0.0, 90.0, 0.0), (400.0, 0.0, 0.0)]))
    assert hairpins(to_local(load(corner))) == []


def _selftest_drops_duplicates(folder):
    """A track point repeated on the spot is one place, not a zero-length step."""
    case = os.path.join(folder, "duplicate.gpx")
    with open(case, "w") as f:
        f.write('<gpx version="1.1"><trk><trkseg>'
                '<trkpt lat="46.6" lon="10.6"><ele>1000</ele></trkpt>'
                '<trkpt lat="46.6" lon="10.6"><ele>1000</ele></trkpt>'
                '<trkpt lat="46.61" lon="10.6"><ele>1010</ele></trkpt>'
                '</trkseg></trk></gpx>')
    assert len(load(case)) == 2, load(case)


def _selftest_cleaning():
    """The road out of the recording (74.5): knots out, even step, wobble out, corners rounded."""
    straight = [(float(i) * 10.0, 0.0, 1000.0) for i in range(20)]
    assert resample(straight, 2.0)[3] == (6.0, 0.0, 1000.0), resample(straight, 2.0)[3]
    # a length that is a whole multiple of the step gets no duplicate point at the end, and no stub
    # shorter than half a step either, or the spline would kink on that short neighbour
    exact = resample([(0.0, 0.0, 0.0), (10.0, 0.0, 0.0)], 2.0)
    assert len(exact) == 6 and exact[-1] == (10.0, 0.0, 0.0), exact
    assert distance_m(resample([(0.0, 0.0, 0.0), (10.3, 0.0, 0.0)], 2.0)[-2],
                      (10.3, 0.0, 0.0)) >= 1.0
    wobbly = [(i * 4.0, 0.6 if i % 2 else -0.6, 1000.0) for i in range(40)]
    cleaned = smooth(wobbly, 12.0, 4.0)
    assert max(abs(p[1]) for p in cleaned[1:-1]) < 0.2, max(abs(p[1]) for p in cleaned[1:-1])
    assert cleaned[0] == wobbly[0] and cleaned[-1] == wobbly[-1]   # the ends stay where they were
    assert all(abs(p[2] - 1000.0) < 1e-9 for p in cleaned)   # the height does not move
    assert min_radius(straight, 6.5) == straight             # nothing to round on a straight

    # A 4 m loop out and back: the receiver's knot. Its two ends lie 4 m apart, so a switchback cannot
    # be meant, and the cleaning must take the loop out and leave the run along the line
    spiked = [(0.0, 0.0, 0.0), (20.0, 0.0, 0.0), (23.0, 1.5, 0.0), (23.5, -1.5, 0.0), (24.0, 0.0, 0.0),
              (40.0, 0.0, 0.0)]
    fixed = despike(spiked, close_m=10.0, path_m=5.0)
    assert len(fixed) < len(spiked), fixed
    assert all(abs(p[1]) < 1e-9 for p in fixed), fixed

    # A hairpin: legs 12 m apart, apex a 2 m hook. Rounded, its apex must fit a several-metre radius —
    # more than the 2 m hook before, less than the 6 m it aims at, because the legs bound it
    def apex_radius(line):
        worst = float("inf")
        for i in range(1, len(line) - 1):
            _, r = _circumcircle(line[i - 1], line[i], line[i + 1])
            worst = min(worst, r)
        return worst

    hairpin = [(x * 4.0 - 40.0, 0.0, 0.0) for x in range(11)]          # in to x = 0
    hairpin += [(0.0, 2.0, 0.0), (-1.0, 3.5, 0.0), (0.0, 5.0, 0.0)]    # the hook
    hairpin += [(-(x * 4.0) if x < 11 else 0.0, 12.0, 0.0) for x in range(11)]  # back out 12 m away
    rounded = min_radius(resample(despike(hairpin, close_m=10.0), 2.0), 6.5)
    assert apex_radius(rounded) > 2.5 * apex_radius(resample(hairpin, 2.0)), apex_radius(rounded)
    assert [round(p[0], 2) for p in rounded[:2]] == [round(p[0], 2) for p in resample(hairpin, 2.0)[:2]]

    # A 5 % ring with 2 m of climb packed into 12 m of one turn: 50 % there. Spread over ±30 m, no step
    # may be steeper than 9 %, the climb stays, and the two ends — one place in the world — keep the
    # same height
    ring = [(38.2 * math.cos(i * math.pi / 30.0), 38.2 * math.sin(i * math.pi / 30.0),
             0.2 * min(i, 60 - i) + (2.0 if 28 <= i <= 31 else 0.0)) for i in range(60)]
    spread = spread_climb(ring, 30.0, 4.0)
    step = [abs(b[2] - a[2]) / distance_m(a, b) for a, b in zip(spread, spread[1:] + spread[:1])]
    assert max(step) < 0.09, max(step)
    # the climb is only moved, not added or taken away: the mean height of the ring stays put
    assert abs(sum(p[2] for p in spread) / 60 - sum(p[2] for p in ring) / 60) < 0.05
    assert spread[0][2] == spread[-1][2]

    # An open climb with a 2 m step in it: spread, but its start and its top keep their height
    climb = [(i * 4.0, 0.0, i * 0.3 + (2.0 if i >= 20 else 0.0)) for i in range(40)]
    level = spread_climb(climb, 30.0, 4.0, closed=False)
    assert level[0][2] == climb[0][2] and level[-1][2] == climb[-1][2], (level[0], level[-1])
    assert max(abs(b[2] - a[2]) for a, b in zip(level, level[1:])) < 0.6

    # Degenerate input leaves the line alone instead of dividing by zero or reading past the end
    assert smooth([], 12.0, 4.0) == [] and spread_climb([], 30.0, 4.0) == []
    pair = [(0.0, 0.0, 0.0), (4.0, 0.0, 0.0)]
    assert smooth(pair, 12.0, 0.0) == pair and spread_climb(pair, 30.0, 0.0) == pair


def _selftest_straighten():
    """102.1: the wander of a straight comes out, bends stay, and no kink appears where they meet."""
    # straights of 400 m joined by bends of every size, 4 m steps, 0.8 m of wander 64 m long throughout
    line, x, y, h = [], 0.0, 0.0, 0.0
    bends = []
    for radius, degrees in ((40.0, 90.0), (80.0, -60.0), (20.0, 120.0), (300.0, -40.0), (12.0, 170.0)):
        for _ in range(100):
            line.append((x, y, 0.1 * len(line)))
            x, y = x + 4.0 * math.cos(h), y + 4.0 * math.sin(h)
        steps = max(1, int(round(math.radians(abs(degrees)) * radius / 4.0)))
        bends.append((len(line), len(line) + steps))
        for _ in range(steps):
            line.append((x, y, 0.1 * len(line)))
            h += math.radians(degrees) / steps
            x, y = x + 4.0 * math.cos(h), y + 4.0 * math.sin(h)
    line += [(x + 4.0 * i * math.cos(h), y + 4.0 * i * math.sin(h), 0.0) for i in range(100)]
    headings = [math.atan2(b[1] - a[1], b[0] - a[0]) for a, b in zip(line, line[1:])]
    headings.append(headings[-1])
    wander = [0.8 * math.sin(2.0 * math.pi * i * 4.0 / 64.0) for i in range(len(line))]
    noisy = [(p[0] - w * math.sin(a), p[1] + w * math.cos(a), p[2]) for p, w, a in zip(line, wander, headings)]
    fixed = straighten(noisy, 4.0)
    members = [i for i, bend in enumerate(bend_deg(line, 4.0)) if bend < STRAIGHT_DEG]
    before, after = wobble_deg(noisy, members), wobble_deg(fixed, members)
    assert len(fixed) == len(noisy) and all(a[2] == b[2] for a, b in zip(fixed, noisy))
    assert before > 1.0 and after < 0.4 * before, (before, after)
    assert not new_kinks(noisy, fixed), new_kinks(noisy, fixed)
    for begin, end in bends:
        assert all(distance_m(fixed[i], noisy[i]) <= 3.15 for i in range(begin, end))
    # literal limits: against the module's own constants a wrong constant would pass
    assert all(distance_m(fixed[i], noisy[i]) <= 0.53 for i in range(*bends[-1]))
    assert distance_m(fixed[0], noisy[0]) < 0.01 and distance_m(fixed[-1], noisy[-1]) < 0.01
    # a line that cannot be brought into the corridor is refused, not returned
    with mock.patch.object(sys.modules[__name__], "STRAIGHTEN_ROUNDS", 1):
        try:
            straighten(noisy, 4.0)
        except ValueError as error:
            assert "does not settle" in str(error), error
        else:
            raise AssertionError("straighten must refuse a line outside its corridor")
    # the kink measure itself: one bent point on a straight is found
    flat = [(4.0 * i, 0.0, 0.0) for i in range(40)]
    assert new_kinks(flat, flat[:20] + [(80.0, 1.0, 0.0)] + flat[21:])
    assert straighten([], 4.0) == [] and straighten(flat[:3], 4.0) == flat[:3]


def _selftest_bends():
    """A Kehre whose legs part from 6 m: refused as it is, opened and rounded it passes the check."""
    legs = [(x * 2.0 - 60.0, 0.0, 0.0) for x in range(31)] + [(0.0, 3.0, 0.0)]
    legs += [(-(x * 2.0), 6.0 + x * 1.0, 0.0) for x in range(31)]   # the upper leg climbs away
    try:
        check_bends(legs)
    except ValueError as error:
        assert "tighter than 5.0 m" in str(error), error
    else:
        raise AssertionError("a 3 m Kehre must not pass")
    opened = min_radius(spread_legs(legs, HAIRPIN_GAP_M, 2.0), ROUND_M)
    check_bends(opened)
    # far from the turn the legs keep their line: the start does not move
    assert distance_m(opened[0], legs[0]) < 0.5, opened[0]
    assert all(p[2] == 0.0 for p in opened)
    # Four stacked legs 6 m apart, the summit's Kehren: refused for the close legs even where no radius
    # shows it, and once spread no leg may jump over the next — a crossing that pushing apart holds
    stack = []
    for k in range(4):
        run = [(x * 2.0, k * 6.0, 0.0) for x in range(40)]
        stack += run if k % 2 == 0 else run[::-1]
    try:
        check_bends(stack)
    except ValueError as error:
        assert "tighter" in str(error) or "closer" in str(error), error
    else:
        raise AssertionError("stacked Kehren 6 m apart must not pass")
    spread = spread_legs(_even(stack, 2.0), HAIRPIN_GAP_M, 2.0)
    # (the two ends are held, 6 m from their neighbour leg; between them no two legs come within LEG_GAP_M)
    inner = [d for d in close_legs(spread) if 20.0 < d < cumulative_m(spread)[-1] - 20.0]
    assert inner == [], inner[:5]
    assert spread[0] == stack[0] and spread[-1] == stack[-1]       # the ends stay put
    # a closed ring: its end lies next to its start, which is no leg to push away
    ring = [(50.0 * math.cos(i * math.pi / 40.0), 50.0 * math.sin(i * math.pi / 40.0), 0.0) for i in range(80)]
    assert spread_legs(ring, HAIRPIN_GAP_M, 3.9, closed=True) == ring
    check_bends(ring, closed=True)
    # a straight has nothing to push or round, and a gentle 100 m curve passes untouched
    straight = [(float(i) * 4.0, 0.0, 0.0) for i in range(50)]
    assert spread_legs(straight, HAIRPIN_GAP_M, 4.0) == straight
    arc = [(100.0 * math.cos(i * 0.04), 100.0 * math.sin(i * 0.04), 0.0) for i in range(40)]
    assert tight_bends(arc) == []


def _selftest_rejects(folder):
    """Every track that cannot become a course raises, and the message says which point is wrong."""
    cases = {
        "empty.gpx": ('<gpx version="1.1"><trk><trkseg></trkseg></trk></gpx>',
                      "at least two points"),
        "no-ele.gpx": ('<gpx version="1.1"><trk><trkseg>'
                       '<trkpt lat="46.6" lon="10.6"/><trkpt lat="46.7" lon="10.6"/>'
                       '</trkseg></trk></gpx>',
                       "without elevation"),
        "no-lat.gpx": ('<gpx version="1.1"><trk><trkseg>'
                       '<trkpt lat="46.6" lon="10.6"><ele>1000</ele></trkpt>'
                       '<trkpt lon="10.6"><ele>1010</ele></trkpt>'
                       '</trkseg></trk></gpx>',
                       "without position"),
        "two-segments.gpx": ('<gpx version="1.1"><trk>'
                             '<trkseg><trkpt lat="46.6" lon="10.6"><ele>1000</ele></trkpt>'
                             '<trkpt lat="46.7" lon="10.6"><ele>1010</ele></trkpt></trkseg>'
                             '<trkseg><trkpt lat="46.8" lon="10.6"><ele>1020</ele></trkpt>'
                             '<trkpt lat="46.9" lon="10.6"><ele>1030</ele></trkpt></trkseg>'
                             '</trk></gpx>',
                             "track segments"),
        "descent.gpx": ('<gpx version="1.1"><trk><trkseg>'
                        '<trkpt lat="46.6" lon="10.6"><ele>2000</ele></trkpt>'
                        '<trkpt lat="46.61" lon="10.6"><ele>1000</ele></trkpt>'
                        '</trkseg></trk></gpx>',
                        "does not ascend"),
    }
    for name, (body, expected) in cases.items():
        case = os.path.join(folder, name)
        with open(case, "w") as f:
            f.write(body)
        try:
            route(load(case))
        except ValueError as error:
            assert expected in str(error), "%s: %s" % (name, error)
        else:
            raise AssertionError("%s must raise" % name)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
