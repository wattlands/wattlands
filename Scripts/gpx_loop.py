"""Turns the Sella Ronda GPX track into the closed point list the world builder builds the lap from.

The recording is a lollipop: it rides the stem Mazzin-Corvara junction out, the circuit over Sella,
Gardena, Campolongo and Pordoi, and the stem back. A closed spline cannot carry one road twice — it
would lay two ribbons, two rows of guard rails and spectator lines on top of each other — so the stem
is cut and the world is the circuit alone. The cut sits at the measured junction (km 12.41 of the
recording); where the ride comes back onto the circuit is found by proximity, and the round trip
aborts if the track never comes back. Output JSON:

    {"points": [[x, y, z], ...],
     "length_m": 49636.4,
     "climbing_m": 1612.9,
     "stem_m": 12417.3,            # the stem once, from the start of the recording to the junction
     "cut_m": 24070.3,             # what leaves the track: out and back
     "passes": [{"km": 5.29, "z": 2204.4, "prom": 415.1}, ...],
     "hairpins": [{"nr": 91, "km": 0.6, "x": 12.0, "y": 34.0, "side": 1}, ...]}

`points` is the cleaned circuit every 4 m — that is the road which gets built, so the hairpins are
counted on it too (91, where the raw track folds back 94 times). The cleaning is what gives it the
length of a road and not of the recording: of the 1.75 km between the 74.5 lap and the Douglas-Peucker
line built until 74.5, 886 m are wobble, 578 m folds, 251 m rounding and 32 m the even-step passes
(the raw lap runs 76 m longer than that line); 102.1 took another 160 m of wander out. The height follows the cleaned line as well — the
recording climbs on through a hairpin, so its rise sat on the ten metres the turn is long.

Usage:
  python3 -I Scripts/gpx_loop.py Assets/Sella_Ronda/sella_ronda.gpx Scripts/sella_route.json
  python3 -I Scripts/gpx_loop.py --selftest
"""
import argparse
import json
import os
import sys
from unittest import mock

# python3 -I also drops the script's own folder from sys.path, so the sibling import needs the hint
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gpx_route import (HAIRPIN_GAP_M, LEVEL_M, STEP_M, STRAIGHT_DEG, bend_deg, check_bends, cumulative_m, despike,  # noqa: E402
                       distance_m, hairpins, load, min_radius, new_kinks, resample, smooth, spread_climb, spread_legs,
                       straighten, to_local, wobble_deg)

# The lap the builder gets is not the recording: the receiver wriggles and lays folds into the line where
# the road doubles back (knots of a couple of points, but also thirty-metre loops where the ride circled a
# junction), which an eight-metre ribbon cannot follow without folding over itself. Cleaning order: drop
# the spans that fold back, put the line on an even step
# (the spline overshoots on uneven points), smooth out the wobble, round every corner tighter than the road
# allows, and take the climb back out of the turn — a hairpin is ten metres long but the recording climbs
# on through it, so 2 m of height sat in the turn at a 45 % grade. The step is a trade: small enough for
# the spline to follow the line, large enough that the point list stays short of a metre-by-metre track.
SPIKE_CLOSE_M = 10.0   # a span that comes back this close after five metres of riding folds back on itself
SMOOTH_M = 12.0        # the receiver's wobble over this many metres is noise, the bends are not
MIN_RADIUS_M = 6.5     # what a rounded corner aims at, bounded by how far its legs are apart


def circuit(points, stem_km=12.41, close_m=30.0, min_gap_m=1000.0):
    """The lap without its stem, plus what it costs: length, climbing, passes and hairpins.

    The cut is a measured point, not a search: the junction sits at km 12.41 of the recording, and a
    run that looks for "close to the other half of the track" finds nothing usable — through Canazei
    the two directions take different roads and step up to 203 m apart. `min_gap_m` keeps the search
    for the return off the cut's own surroundings, `close_m` is the widest seam we would still close.
    """
    local = to_local(points)
    dist = cumulative_m(local)
    if stem_km <= 0.0:
        start, join, stem, cut = 0, len(local) - 1, 0.0, 0.0
        gap = distance_m(local[0], local[-1])
        if gap > close_m:
            raise ValueError("track does not close: %.0f m between start and end, no loop here" % gap)
    else:
        start = next((i for i in range(len(local)) if dist[i] >= stem_km * 1000.0), len(local) - 1)
        if start >= len(local) - 1:
            raise ValueError("a %.2f km stem leaves no circuit in a %.2f km track"
                             % (stem_km, dist[-1] / 1000.0))
        later = [j for j in range(start + 1, len(local)) if dist[j] >= dist[start] + min_gap_m]
        if not later:
            raise ValueError("track does not close: no point %.0f m past the cut" % min_gap_m)
        join = min(later, key=lambda j: distance_m(local[start], local[j]))
        gap = distance_m(local[start], local[join])
        if gap > close_m:
            raise ValueError("track does not close: %.0f m gap at the cut, no loop here" % gap)
        stem = dist[start]
        cut = dist[start] + (dist[-1] - dist[join])
    lap = local[start:join + 1]
    lap_dist = [d - dist[start] for d in dist[start:join + 1]]
    # The recording's barometer drifts: the stem is ridden twice, and at the same places the way back
    # lies 4.6 to 8.8 m higher. The lap ends where it begins, so the end is levelled onto the start over
    # the whole lap — a straight ramp, no step at the seam (6 m over the 8.8 m gap read as a 70 % wall)
    drift = lap[-1][2] - lap[0][2]
    if lap_dist[-1] > 0.0 and drift:
        lap = [(x, y, z - drift * d / lap_dist[-1]) for (x, y, z), d in zip(lap, lap_dist)]
    # 102.1: the boxcar leaves the 30-100 m wander; straighten takes it out of the straight stretches
    smoothed = smooth(resample(despike(lap, close_m=SPIKE_CLOSE_M), STEP_M), SMOOTH_M, STEP_M)
    built = min_radius(spread_legs(straighten(smoothed, STEP_M), HAIRPIN_GAP_M, STEP_M, closed=True), MIN_RADIUS_M)
    # Rounding pulls the points of a turn into each other and shortens it; the step and the grade have to
    # come back out of that before the line is written
    built = spread_climb(resample(built, STEP_M), LEVEL_M, STEP_M)
    check_bends(built, closed=True)
    built_dist = cumulative_m(built)
    return {"points": [[round(x, 2), round(y, 2), round(z, 2)] for x, y, z in built],
            "length_m": round(built_dist[-1], 1),
            "climbing_m": round(sum(max(0.0, built[i + 1][2] - built[i][2]) for i in range(len(built) - 1)), 1),
            "stem_m": round(stem, 1),
            "cut_m": round(cut, 1),
            "passes": passes(built, built_dist),
            "hairpins": hairpins(built)}


def passes(points, dist, window_m=300.0, min_z=1800.0, spacing_m=800.0, min_prominence_m=50.0):
    """The summits of the lap: local maxima, kept apart, and only where the road really climbs.

    Without the prominence filter the rule also finds the bumps on a climb — on this track a 2 m
    hump at km 12.89 of the Gardena ascent would pass for a fifth pass. Prominence is the height
    above the highest col on the way to the next higher point, left and right, the larger of the two.
    """
    maxima = []
    for i in range(len(points)):
        lo, hi = i, i
        while lo > 0 and dist[i] - dist[lo - 1] < window_m:
            lo -= 1
        while hi + 1 < len(points) and dist[hi + 1] - dist[i] < window_m:
            hi += 1
        if points[i][2] < max(p[2] for p in points[lo:hi + 1]) or points[i][2] <= min_z:
            continue
        if maxima and dist[i] - dist[maxima[-1]] < spacing_m:
            continue
        maxima.append(i)
    out = []
    for i in maxima:
        z = points[i][2]
        col_left = col_right = z
        for j in range(i - 1, -1, -1):
            col_left = min(col_left, points[j][2])
            if points[j][2] > z:
                break
        for j in range(i + 1, len(points)):
            col_right = min(col_right, points[j][2])
            if points[j][2] > z:
                break
        prominence = z - max(col_left, col_right)
        if prominence > min_prominence_m:
            out.append({"km": round(dist[i] / 1000.0, 2), "z": round(z, 1),
                        "prom": round(prominence, 1)})
    return out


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
    data = circuit(load(args.gpx))
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=1)
    print("%d points, %.2f km, %.0f m of climbing, stem %.2f km (%.2f km cut), %d passes"
          % (len(data["points"]), data["length_m"] / 1000.0, data["climbing_m"],
             data["stem_m"] / 1000.0, data["cut_m"] / 1000.0, len(data["passes"])))
    return 0


# --- selftest -------------------------------------------------------------

def selftest():
    from gpx_route import _walk, _write_gpx
    import tempfile

    folder = tempfile.TemporaryDirectory()
    # 600 m out, a 2 km square loop, a U-turn and 600 m back to the start: one stem, ridden twice
    stick = os.path.join(folder.name, "stick.gpx")
    _write_gpx(stick, _walk([(600.0, 0.0, 0.02),
                             (500.0, 0.0, 0.01), (0.0, 90.0, 0.0), (500.0, 0.0, 0.01), (0.0, 90.0, 0.0),
                             (500.0, 0.0, 0.01), (0.0, 90.0, 0.0), (500.0, 0.0, 0.01), (0.0, 90.0, 0.0),
                             (0.0, 180.0, 0.0), (600.0, 0.0, -0.02)]))
    stick_data = circuit(load(stick), stem_km=0.6)
    assert abs(stick_data["stem_m"] - 600.0) < 30.0, stick_data["stem_m"]
    assert abs(stick_data["cut_m"] - 1218.0) < 30.0, stick_data["cut_m"]
    assert abs(stick_data["length_m"] - 2038.0) < 60.0, stick_data["length_m"]
    assert stick_data["passes"] == [], stick_data["passes"]

    # a closed loop has no stem: every metre stays, and nothing is cut
    ring = os.path.join(folder.name, "ring.gpx")
    _write_gpx(ring, _walk([(750.0, 0.0, 0.0), (0.0, 90.0, 0.0), (750.0, 0.0, 0.0), (0.0, 90.0, 0.0),
                            (750.0, 0.0, 0.0), (0.0, 90.0, 0.0), (750.0, 0.0, 0.0), (0.0, 90.0, 0.0)]))
    ring_data = circuit(load(ring), stem_km=0.0)
    assert ring_data["stem_m"] == 0.0 and ring_data["cut_m"] == 0.0, ring_data
    assert abs(ring_data["length_m"] - 3038.0) < 60.0, ring_data["length_m"]

    # the window is metres of distance, not points: with one point every 150 m a window of 300 points
    # would reach 45 km and swallow the higher summit, a window of 300 m stops short of it
    sparse = [[0.0, 0.0, float(z)] for z in (800, 850, 1000, 900, 800, 800, 800, 900, 1000, 1100, 1000, 900)]
    found = passes(sparse, [i * 150.0 for i in range(len(sparse))], min_z=0.0)
    assert [(p["km"], p["z"]) for p in found] == [(0.3, 1000.0), (1.35, 1100.0)], found

    # a track whose two ends never meet is no loop, and building it would draw a shortcut
    open_track = os.path.join(folder.name, "open.gpx")
    _write_gpx(open_track, _walk([(1000.0, 0.0, 0.0), (0.0, 90.0, 0.0), (300.0, 0.0, 0.0),
                                  (0.0, 90.0, 0.0), (1000.0, 0.0, 0.0)]))
    try:
        circuit(load(open_track), stem_km=1.0)
    except ValueError as error:
        assert "does not close" in str(error), error
    else:
        raise AssertionError("an open track must not become a loop")
    # and the same track offered as if it already were the loop is still checked
    try:
        circuit(load(open_track), stem_km=0.0)
    except ValueError as error:
        assert "does not close" in str(error), error
    else:
        raise AssertionError("an open track without a stem must not become a loop")

    # the real track: four passes, 49.6 km, a stem of 12.41 km
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    gpx = os.path.join(root, "Assets", "Sella_Ronda", "sella_ronda.gpx")
    if not os.path.exists(gpx):         # the public release has no recording, only sella_route.json
        return
    with mock.patch.object(sys.modules[__name__], "straighten", wraps=straighten) as spy:
        real = circuit(load(gpx))
    assert len(real["passes"]) == 4, real["passes"]
    assert abs(real["length_m"] / 1000.0 - 49.80) < 0.25, real["length_m"]      # 0.5 %: 102.1 takes 0.16 km of wander out
    assert abs(real["climbing_m"] - 1613.0) < 5.0, real["climbing_m"]
    assert abs(real["stem_m"] / 1000.0 - 12.41) < 0.05, real["stem_m"]
    assert abs(len(real["hairpins"]) - 92) <= 2, len(real["hairpins"])
    # 102.1: judged on the points that were straight before, so the set cannot shrink to its best part
    wavy = spy.call_args.args[0]
    fixed = straighten(wavy, STEP_M)
    members = [i for i, bend in enumerate(bend_deg(wavy, STEP_M)) if bend < STRAIGHT_DEG]
    before, after = wobble_deg(wavy, members), wobble_deg(fixed, members)
    assert len(members) > 1000 and before > 0.45 and after < 0.3, (len(members), before, after)
    assert not new_kinks(wavy, fixed), new_kinks(wavy, fixed)
    # the recorded lap ends 6.2 m above where it starts; the levelling must leave the seam level
    assert abs(real["points"][0][2] - real["points"][-1][2]) <= 0.1, real["points"][-1][2]
    route = os.path.join(root, "Scripts", "sella_route.json")
    if os.path.exists(route):           # main() writes it; the check comes once it is there
        with open(route, encoding="utf-8") as f:
            assert json.load(f) == json.loads(json.dumps(real)), "sella_route.json is stale"


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
