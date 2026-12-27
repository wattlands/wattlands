"""Dump every world's ground and roads as one JSON per map, for the mini map painter (104.31).

Runs inside the editor (headless is enough). The terrain comes from the baked landscape, the roads from the
road actor's splines, so every world works the same way — the Coast's network as well as the lap worlds, which
build their ground inside build_maps.py and have no design file a script could read.

Usage:
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/dump_world_maps.py -unattended -nullrhi
  WL_MAPS=Alps,Sella ...   # only those (the list build_all.sh hands on)
Writes Saved/MapPreview/<Map>.json, painted by make_minimaps.py --world <Map>.
"""
import json
import os
import sys

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Scripts"))
from world_path import all_maps, map_path  # noqa: E402
OUT = os.path.join(ROOT, "Saved", "MapPreview")
# 106.3: 512 instead of 192 — the painted maps are 512 px too, so the terrain is drawn at its own resolution
# (the roads come from the splines at full detail either way). Each map costs a good minute of ray traces.
GRID = int(os.environ.get("WL_MINIMAP_GRID", "512"))
MARGIN_M = 300.0


def ground(world, x, y, ignore, top, bottom):
    hit = unreal.SystemLibrary.line_trace_single(
        world, unreal.Vector(x, y, top), unreal.Vector(x, y, bottom),
        unreal.TraceTypeQuery.ECC_VISIBILITY, True, ignore,
        unreal.DrawDebugTrace.NONE, True)
    d = hit.to_dict() if hit else {}
    return d["location"].z if d.get("blocking_hit") else None


def road_splines(road):
    return [s for s in road.get_components_by_class(unreal.SplineComponent) if s]


def dump_map(name):
    unreal.EditorLoadingAndSavingUtils.load_map(map_path(name))
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    road = next((a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
                 if a.get_class().get_name() == "WLRoad"), None)
    if road is None:
        if name != "Menu":  # only the start map has none; a world without its road is a broken build
            unreal.log_error("WL world maps: %s has no road" % name)
            return False
        unreal.log("WL world maps: %s has no road, skipped" % name)
        return False
    splines = road_splines(road)
    pts = []
    roads = []
    for spline in splines:
        length = spline.get_spline_length()
        steps = max(2, int(length / 2000.0))  # a point every 20 m
        line = []
        for i in range(steps + 1):
            p = spline.get_location_at_distance_along_spline(length * i / steps, coordinate_space=unreal.SplineCoordinateSpace.WORLD)
            line.append([round(p.x / 100.0, 1), round(p.y / 100.0, 1)])
            pts.append((p.x, p.y))
        roads.append(line)
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    x0, x1 = min(xs) - MARGIN_M * 100.0, max(xs) + MARGIN_M * 100.0
    y0, y1 = min(ys) - MARGIN_M * 100.0, max(ys) + MARGIN_M * 100.0
    # a square around the middle: the grid is square, so the shorter axis is centred instead of cut
    span = max(x1 - x0, y1 - y0)
    cx, cy = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
    x0, y0 = cx - 0.5 * span, cy - 0.5 * span
    step = span / GRID
    top = 200000.0 + max([s.get_location_at_distance_along_spline(0.0, coordinate_space=unreal.SplineCoordinateSpace.WORLD).z for s in splines] + [0.0])
    bottom = top - 400000.0
    # only the landscape answers: a city's roofs and a jungle's trees are not the ground this map shows.
    # Water planes go too — the sea bed below is negative, and the painter colours it as water anyway
    ignore = [a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
              if a.get_class().get_name() != "Landscape"]
    grid = []
    for j in range(GRID):
        y = y0 + (j + 0.5) * step
        row = []
        for i in range(GRID):
            x = x0 + (i + 0.5) * step
            z = ground(world, x, y, ignore, top, bottom)
            row.append(-9999 if z is None else round(z / 100.0, 1))
        grid.append(row)
    data = dict(world=name, step_m=round(step / 100.0, 2), origin=[round(x0 / 100.0, 1), round(y0 / 100.0, 1)],
                size=GRID, grid=grid, roads=roads)
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, name + ".json"), "w") as f:
        json.dump(data, f, separators=(",", ":"))
    unreal.log("WL world maps: %s, %d px, %.1f km span, %d road splines" % (name, GRID, (x1 - x0) / 100000.0, len(roads)))
    return True


maps = os.environ.get("WL_MAPS", "").replace(",", " ").split()
if not maps:
    maps = all_maps()
done = [name for name in maps if dump_map(name)]
unreal.log("WL world maps: %d map(s) written to %s" % (len(done), OUT))
