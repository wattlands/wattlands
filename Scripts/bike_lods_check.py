"""Checks the three detail levels of the bike models built by make_bike_models.py (41.1).

Unreal stacks the levels as the LODs of one static mesh per part (import_assets.py), so every part needs
all three files, each level's material slots must be among the next finer level's (the slots are matched
by name, and a slot only the coarse level had would point into the deleted temporary import), and the
contact points must not move between levels: the rider sits, holds and pedals on them, and the ground
touches the tyres. Reads the GLBs directly (stdlib only), so it runs without Blender:
  python3 -I Scripts/bike_lods_check.py [RawAssets/Models/Bikes]
Skips only when the whole folder is missing (RawAssets is not in the repository).
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bike_contacts import BIKES, LAMP_FRONT, LAMP_REAR  # noqa: E402
from rider_lods_check import accessor, read_gltf  # noqa: E402

PARTS = ("frame", "steered", "rear_wheel", "front_wheel", "crank")
LEVELS = (("low", "_lod2"), ("mid", "_lod1"), ("high", ""))
# Whole bike per level; they catch a broken level, not a few percent of modelling
TRI_RANGES = {"low": (7000, 12000), "mid": (15000, 60000), "high": (60000, 250000)}
# AWLBike::LoadBikeMeshes colors a slot by one of these words in its material name (Tyre and Carbon are the
# slots of 47.1: the tyre carries the sidewall print, the carbon fork and seatpost the weave)
SLOT_WORDS = ("White", "Black", "Rim", "Metal", "Rotor", "Saddle", "Tyre", "Carbon")
# Slots whose texture spans one turn of a wheel: U (the angle) has to run from 0 to 1, otherwise the print
# is cut at the seam or repeats somewhere
WHEEL_SLOTS = ("Rim", "Tyre")
# Contact measures per part (meters) and how far a finer level may differ from low
TOLERANCE = 0.008


def load(path):
    """Triangles, material names, vertex positions (glTF: X right, Y up, Z back) and the UV range per slot of
    one GLB."""
    gltf, blob = read_gltf(path)
    tris, points, uv_range = 0, [], {}
    for node in gltf["nodes"]:
        if "mesh" not in node:
            continue
        assert "rotation" not in node and "scale" not in node, path + ": node with rotation or scale"
        offset = node.get("translation", (0.0, 0.0, 0.0))
        for prim in gltf["meshes"][node["mesh"]]["primitives"]:
            tris += gltf["accessors"][prim["indices"]]["count"] // 3
            points += [tuple(p[k] + offset[k] for k in range(3)) for p in accessor(gltf, blob, prim["attributes"]["POSITION"])]
            # The materials of 47.1 sample UV0. A primitive without it would read texel (0, 0) everywhere
            assert "TEXCOORD_0" in prim["attributes"], path + ": primitive without UVs"
            slot = gltf["materials"][prim["material"]]["name"]
            lo, hi = uv_range.get(slot, ([1e9, 1e9], [-1e9, -1e9]))
            for uv in accessor(gltf, blob, prim["attributes"]["TEXCOORD_0"]):
                for k in (0, 1):
                    lo[k], hi[k] = min(lo[k], uv[k]), max(hi[k], uv[k])
            uv_range[slot] = (lo, hi)
    return tris, [m["name"] for m in gltf.get("materials", [])], points, uv_range


def measures(part, points):
    """The points the rider and the road touch, as numbers that must match between the levels."""
    if part == "frame":
        return {"saddle top": max(p[1] for p in points)}
    if part == "steered":
        # 128.3: forward reach (glTF -Z) too, the time trial bar once stayed 11 cm longer on the low level
        return {"bar half width": max(abs(p[0]) for p in points), "bar reach": max(-p[2] for p in points)}
    radius = max(math.hypot(p[1], p[2]) for p in points)  # wheels and crankset turn around the X axis
    if part == "crank":
        # the game turns the crankset by the crank angle and expects the right arm forward (glTF -Z) as built
        arm = [p for p in points if p[0] > 0.02 and math.hypot(p[1], p[2]) > 0.15]
        forward = sum(p[2] for p in arm) / len(arm) if arm else 1.0
        return {"crank reach": radius, "crank width": max(abs(p[0]) for p in points), "right arm forward": float(forward < -0.1)}
    return {"tyre radius": radius}


def check_bike(folder, slug):
    totals = {}
    previous = {}
    base = {}
    for level, suffix in LEVELS:
        totals[level] = 0
        for part in PARTS:
            path = os.path.join(folder, "bike_%s_%s%s.glb" % (slug, part, suffix))
            assert os.path.exists(path), "missing " + path
            tris, slots, points, uv_range = load(path)
            totals[level] += tris
            for slot in slots:
                assert any(w in slot for w in SLOT_WORDS), "%s: slot %s has no color word" % (path, slot)
                if any(w in slot for w in WHEEL_SLOTS):
                    lo, hi = uv_range[slot]
                    assert -0.01 <= lo[0] and hi[0] <= 1.01 and hi[0] - lo[0] > 0.9, (
                        "%s: %s spans U %.2f..%.2f, want one turn 0..1" % (path, slot, lo[0], hi[0]))
            if part in previous:
                lost = set(previous[part]) - set(slots)
                assert not lost, "%s: slots %s of the coarser level missing" % (path, sorted(lost))
            previous[part] = slots
            for name, value in measures(part, points).items():
                ref = base.setdefault((part, name), value)
                # the low level leaves the brake levers out, up to 3 cm ahead of the bar
                assert abs(value - ref) <= (0.035 if name == "bar reach" else TOLERANCE), "bike_%s %s %s: %s %.3f m, low %.3f m" % (
                    slug, part, level, name, value, ref)
        low, high = TRI_RANGES[level]
        assert low <= totals[level] <= high, "bike_%s %s: %d triangles, budget %d-%d" % (slug, level, totals[level], low, high)
    assert totals["low"] < totals["mid"] < totals["high"], "bike_%s: levels not finer step by step %s" % (slug, totals)
    return totals


def check_lamps(folder):
    """126.1: the two lamps lie inside the boxes the mounts are checked with (bike_contacts.lamps), arm aside, and carry
    a Lens slot, which the game lets glow."""
    for name, spec in (("front", LAMP_FRONT), ("rear", LAMP_REAR)):
        path = os.path.join(folder, "bike_lamp_%s.glb" % name)
        assert os.path.exists(path), "missing " + path
        tris, slots, points, _ = load(path)
        assert tris < 2000, "%s: %d triangles" % (path, tris)
        assert sum("Lens" in s for s in slots) == 1 and all(any(w in s for w in SLOT_WORDS + ("Lens",)) for s in slots), (path, slots)
        y0, y1, half_x, half_z = spec["box"]
        for x, up, back in points:
            if up > 0.6 * half_z:
                continue  # the arm leaves the housing just under its top
            assert abs(x) <= half_x + 0.001 and up >= -half_z - 0.001 and y0 - 0.001 <= -back <= y1 + 0.001, (path, x, -back, up)


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "RawAssets", "Models", "Bikes")
    if not os.path.isdir(folder):
        print("bike LODs: not built yet, skipped")
        return
    for slug in BIKES:
        totals = check_bike(folder, slug)
        print("bike_%s: %d / %d / %d triangles" % (slug, totals["low"], totals["mid"], totals["high"]))
    check_lamps(folder)
    print("bike LODs: ok")


if __name__ == "__main__":
    main()
