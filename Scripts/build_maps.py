"""Builds the start map /Game/Maps/Menu and the route maps Jungle, City, Alps, Coast, Villages,
Desert, Ice, Neon, Station, Stelvio and Sella.

Prerequisite: Scripts/import_assets.py ran before.
Call (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/build_maps.py -unattended -nullrhi
Single maps only: WL_MAPS=City (comma-separated list, otherwise all twelve).
A download world (Plugins/Worlds/<Id>/, 69.3) is built into its plugin as /<Id>/Maps/<Id>; its builder has the
same name. The editor mounts the plugin folder by itself (69.6).
"""
import json
import math
import os
import re
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dem  # noqa: E402  (122: the ground under the recorded passes)
import gpx_route  # noqa: E402
import jungle_giant  # noqa: E402  (shared with make_jungle_models.py)
import terrace  # noqa: E402  (shared with check_placement.py)
from world_path import map_path  # noqa: E402

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
registry = unreal.AssetRegistryHelpers.get_asset_registry()
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def new_map(name):
    """New empty level for a builder. A failed new_level would leave the previous map open and the builder
    would save its actors into that one, so it stops the run."""
    path = map_path(name)
    if not levels.new_level(path, False):
        unreal.log_error("WL cannot create %s" % path)
        unreal.SystemLibrary.quit_editor()
        raise SystemExit(1)


def ph(*ids):
    """All meshes of the Poly Haven models (a rock set, for example, contains several stones)."""
    out = []
    for asset_id in ids:
        # Skip LOD1+ meshes: Nanite only needs the full model
        found = [unreal.load_asset(str(d.package_name)) for d in registry.get_assets_by_path("/Game/PolyHaven/Models/" + asset_id, recursive=True)
                 if str(d.asset_class_path.asset_name) == "StaticMesh" and not re.search(r"LOD[1-9]$", str(d.asset_name))]
        if not found:
            unreal.log_warning("WL missing: PolyHaven/%s" % asset_id)
        out += found
    return out


def fab_plant(plant, *variants):
    """94.5: chosen variants of a Megascans plant (hand-downloaded from Fab, import_assets.py). The packs mix
    clumps of a few thousand triangles with bushes of 800 000, so the variants are named, not all taken.
    Empty when the download is missing; the callers fall back to the Poly Haven scans then."""
    out = []
    found = registry.get_assets_by_path("/Game/Fab/Plants/" + plant, recursive=True)
    for d in found:
        name = str(d.asset_name)
        if str(d.asset_class_path.asset_name) == "StaticMesh" and any(name.endswith("_Var" + v) for v in variants):
            out.append(unreal.load_asset(str(d.package_name)))
    if not found:
        unreal.log_warning("WL missing: Fab/Plants/%s" % plant)
    elif not out:
        unreal.log_warning("WL missing: Fab/Plants/%s has none of the variants %s" % (plant, ", ".join(variants)))
    return out


def mesh(asset_id, name):
    """A single mesh of a Poly Haven model when the file contains several parts (e.g. a hydrant with caps)."""
    return [unreal.load_asset("/Game/PolyHaven/Models/%s/StaticMeshes/%s" % (asset_id, name))]


def facades(*names):
    return [unreal.load_asset("/Game/City/SM_" + n) for n in names]


def houses(*names):
    """87.1: real buildings from the Poly Haven facade kits (make_city_buildings.py) instead of the stone facade cubes; real
    size, so scale 1 and no stretch. The glass towers stay cubes, no kit has them."""
    return ph(*("city_%s_merged" % n for n in names))


def clutter(*names):
    """95.4: the street clutter of make_street_clutter.py, imported into /Game/City/Clutter."""
    out = []
    for name in names:
        asset = unreal.load_asset("/Game/City/Clutter/%s/StaticMeshes/%s" % (name, name))
        if not asset:
            unreal.log_warning("WL city: street clutter %s missing (blender run of make_street_clutter.py?)" % name)
        out.append(asset)
    return out


def landmarks(*names):
    """113.4: the landmarks and stepped towers of make_landmarks.py, imported into /Game/City/Landmarks."""
    out = []
    for name in names:
        asset = unreal.load_asset("/Game/City/Landmarks/%s/StaticMeshes/%s" % (name, name))
        if asset:
            out.append(asset)
        else:
            unreal.log_warning("WL city: landmark %s missing (blender run of make_landmarks.py?)" % name)
    return out


def segment(name, kind, start, end, revision=0):
    """Timed segment of the lap: start and finish arch, live timer, best time. revision: raise it when the road under it
    was rebuilt, old best times then no longer count (113.5)."""
    s = unreal.WLSegmentDef()
    s.set_editor_property("name", name)
    s.set_editor_property("kind", kind)
    s.set_editor_property("start_fraction", start)
    s.set_editor_property("end_fraction", end)
    s.set_editor_property("revision", revision)
    return s


def hairpin(h, points, number=None, detail=""):
    """Switchback of the recorded route (71.3): its point on the track in cm, its turn direction and the
    route's number. The record carries only x and y, so the elevation comes from the nearest track point.
    122: `number` in place of the route's own, `detail` is the second line; "%d" in it becomes the height in m."""
    x, y = h["x"] * 100.0, h["y"] * 100.0
    at = min(points, key=lambda p: (p.x - x) ** 2 + (p.y - y) ** 2)
    s = unreal.WLHairpin()
    s.set_editor_property("at", unreal.Vector(x, y, at.z))
    s.set_editor_property("side", h["side"])
    s.set_editor_property("number", h["nr"] if number is None else number)
    s.set_editor_property("detail", detail.replace("%d", str(round(at.z / 100.0))))
    return s


def lap_km_of(route, mark_km):
    """The route's kilometre of a mark. The Sella tables were measured on the 74.5 lap; 102.1 took 0.16 km of
    receiver wander out of it, so the marks are carried over between the anchors both laps share (start, the
    four pass tops, end): 2 m off in the median, 9 m at most. A route without `mark_anchors` has its own marks."""
    anchors = route.get("mark_anchors")
    if not anchors:
        return mark_km
    for (m0, k0), (m1, k1) in zip(anchors, anchors[1:]):
        if mark_km <= m1:
            break
    return k0 + (mark_km - m0) * (k1 - k0) / (m1 - m0)


def track_point(route, km):
    """Point of the recorded track at a kilometre (71.4). The point list's kilometre, not the spline's: the two
    run up to 0.15 km apart over the lap. Linear between the two neighbouring points, in cm like the spline."""
    points = route["points"]
    left = lap_km_of(route, km) * 1000.0
    for i in range(len(points) - 1):
        x0, y0, z0 = points[i]
        x1, y1, z1 = points[i + 1]
        # Along the ground, like the kilometres of `passes`: gpx_loop counts x and y, not the climb, so the
        # height would put every board on an ascent up to 38 m early
        seg = ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
        if 0.0 < seg and left <= seg:
            f = left / seg
            return unreal.Vector((x0 + (x1 - x0) * f) * 100.0, (y0 + (y1 - y0) * f) * 100.0,
                                  (z0 + (z1 - z0) * f) * 100.0)
        left -= seg
    x, y, z = points[-1]
    return unreal.Vector(x * 100.0, y * 100.0, z * 100.0)


def road_sign(kind, route, km, text, detail=""):
    """Signpost of the ring (71.4) at a kilometre of the recorded track: pass summit, town entrance, direction
    or information board. The text stands on the board, the detail on its second line."""
    s = unreal.WLRoadSign()
    s.set_editor_property("at", track_point(route, km))
    s.set_editor_property("kind", kind)
    s.set_editor_property("text", text)
    s.set_editor_property("detail", detail)
    return s


def sella(name):
    """One building or detail of the Sella villages (72.2-72.5) out of /Game/Sella/Houses. The glTF import puts
    every mesh in a folder of its own, so the asset path carries the name twice."""
    path = "/Game/Sella/Houses/%s/StaticMeshes/%s" % (name, name)
    mesh = unreal.load_asset(path)
    assert mesh, "missing mesh " + path
    return mesh


def vehicle_mesh(name):
    """75.2 A vehicle of the pass squares: the built ones out of the Sella set, the coach out of the city pack
    (/Game/Vehicles, make_car_models.py)."""
    if name == "bus":
        path = "/Game/Vehicles/vehicle_bus/StaticMeshes/vehicle_bus"
        mesh = unreal.load_asset(path)
        assert mesh, "missing mesh " + path
        return mesh
    if name.startswith("vehicle_"):  # 122: vans and cars of the traffic
        mesh = unreal.load_asset("/Game/Vehicles/%s/StaticMeshes/%s" % (name, name))
        assert mesh, "missing vehicle " + name
        return mesh
    return sella(name)


def village(*names):
    """The houses of one village style (79.1-79.3) out of /Game/Villages/Houses, loaded like the Sella set."""
    out = []
    for name in names:
        path = "/Game/Villages/Houses/%s/StaticMeshes/%s" % (name, name)
        mesh = unreal.load_asset(path)
        assert mesh, "missing mesh " + path
        out.append(mesh)
    return out


def coast_house(*names):
    """106.18: the Mediterranean houses of the coast towns (make_coast_models.py) out of /Game/Coast/Houses,
    loaded like the Sella set."""
    out = []
    for name in names:
        path = "/Game/Coast/Houses/%s/StaticMeshes/%s" % (name, name)
        mesh = unreal.load_asset(path)
        assert mesh, "missing mesh " + path
        out.append(mesh)
    return out


def coast_prop(*names):
    """125.3: plants, walls, boats and birds of make_coast_props.py; a missing one is logged and left out."""
    return fab_mesh(*["Coast/Props/%s/StaticMeshes/%s" % (name, name) for name in names])


def ground(world, x, y, z, span=10000.0):
    """Height of the landscape under a map point in cm, found by a ray down from `span` above the road. The
    scatter takes the same height in C++ (TerrainHeight); a piece placed by hand needs the ray, otherwise it
    hangs in the air on a slope. Without a hit the road's own height stays. `span` reaches 100 m by default;
    a piece far from its reference kilometre needs a wider one."""
    hit = ground_hit(world, x, y, z, span)
    return z if hit is None else hit


def ground_hit(world, x, y, z, span):
    """The same ray, but None where it misses the landscape: `ground` keeps the seed height there, which is
    right for a house on a plateau and hides a backdrop that stands off the landscape entirely."""
    world = world or unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    hit = unreal.SystemLibrary.line_trace_single(
        world, unreal.Vector(x, y, z + span), unreal.Vector(x, y, z - span),
        unreal.TraceTypeQuery.ECC_VISIBILITY, False, [], unreal.DrawDebugTrace.NONE, True)
    d = hit.to_dict() if hit else {}
    return d["location"].z if d.get("blocking_hit") else None


def road_frame(route, km):
    """Point, left normal and direction of the recorded route at a kilometre, as unit vectors."""
    p = track_point(route, km)
    a, b = track_point(route, km - 0.005), track_point(route, km + 0.005)
    dx, dy = b.x - a.x, b.y - a.y
    length = math.hypot(dx, dy) or 1.0
    return p, -dy / length, dx / length, dx / length, dy / length


def footprint_ground(world, mesh, x, y, yaw, scale, z, rule=min, span=10000.0):
    """Ground under the turned footprint of `mesh`, traced at its four corners from the route's height.
    `span` widens the probe for pieces far down the shoulder (74.1: the masts of a lift)."""
    bounds = mesh.get_bounds()
    hx, hy = bounds.box_extent.x * scale, bounds.box_extent.y * scale
    cos_yaw, sin_yaw = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    return rule(ground(world, x + sx * hx * cos_yaw - sy * hy * sin_yaw,
                       y + sx * hx * sin_yaw + sy * hy * cos_yaw, z, span)
                for sx in (-1.0, 1.0) for sy in (-1.0, 1.0))


SNOW_BANK_STEP_M = 3.7  # 118.2: the banks of make_ice_models.py are 4 m long, so the closed run overlaps by 0.3 m

# ponytail: legs closer than OTHER_LEG_KM along the lap go unchecked; drop the window and test every point once
# each row keeps OTHER_LEG_CLEAR_M from its own road too
OTHER_LEG_KM = 0.15   # a stretch of the route further along than this is another leg, not the piece's own road
OTHER_LEG_CLEAR_M = 5.0  # half the 6.5 m road, the 1 m verge and about 0.75 m the spline runs off the record


def clear_of_other_legs(route, km, x, y, yaw, bounds, scale, name):
    """76.3: a piece is placed off the road at its own kilometre, but in a hairpin the next leg can run
    closer behind it — the Colfosco barn stood 47 m off its road and 5 m off the leg below. The four corners
    of its turned footprint have to keep OTHER_LEG_CLEAR_M from every recorded point further along than
    OTHER_LEG_KM. Points every 4 m, so the distance is to the points, not the segments: up to 0.5 m short."""
    if "_along" not in route:
        pts, along = route["points"], [0.0]
        for a, b in zip(pts, pts[1:]):
            along.append(along[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
        route["_along"] = along
    hx, hy = bounds.box_extent.x * scale, bounds.box_extent.y * scale
    ox, oy = bounds.origin.x * scale, bounds.origin.y * scale
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    corners = [(x / 100.0 + ((ox + sx * hx) * c - (oy + sy * hy) * s) / 100.0,
                y / 100.0 + ((ox + sx * hx) * s + (oy + sy * hy) * c) / 100.0)
               for sx in (-1.0, 1.0) for sy in (-1.0, 1.0)]
    lap = route["_along"][-1] / 1000.0
    own = lap_km_of(route, km)
    # the lap is closed: its end and its start are the same road
    worst = min((math.hypot(px - cx, py - cy), at)
                for (px, py, _), at in zip(route["points"], route["_along"])
                if min(abs(at / 1000.0 - own), lap - abs(at / 1000.0 - own)) > OTHER_LEG_KM
                for cx, cy in corners)
    assert worst[0] >= OTHER_LEG_CLEAR_M, "%s at km %.3f: a corner %.1f m from the road at km %.2f" % (
        name, km, worst[0], worst[1] / 1000.0)


def place(route, km, side, offset, mesh, world=None, scale=1.0, bearing=None, level=None,
          span=10000.0, turn=0.0):
    """One house, landmark or detail of the ring (72.5) at a kilometre of the recorded route: `offset` metres
    off the road centre on `side` (+1 left of the direction of travel, -1 right) and turned to the road. It
    stands on the lowest ground under its footprint, the rule the scatter uses, so a house on a slope is cut
    into it instead of floating. `bearing` takes the place of `side`: an outward unit vector for a piece that
    does not stand square to the road (a lift line picks its direction from the ground, 74.1). `level` makes
    the piece a terrace instead (74.1): its model plane at that height, 0 being the ground plane, sits on the
    HIGHEST ground under the footprint, and its stone base stands on the slope — a gravel square on the lowest
    corner would sink most of its surface into the shoulder of the pass. `span` widens the ground probe for a
    piece far down the shoulder (74.1: the station 300 m out on a lift line). `turn` degrees on the spot, for a
    model whose front is not +Y in Blender (120.2: the Poly Haven rock faces)."""
    p, nx, ny, _, _ = road_frame(route, km)
    ux, uy = bearing if bearing else (nx * side, ny * side)
    x, y = p.x + ux * offset * 100.0, p.y + uy * offset * 100.0
    # the front of a Blender model is +Y, which Unreal imports as -Y: turning +Y away from the road puts the
    # facade on it. Keywords, because unreal.Rotator's positional order is roll, pitch, yaw — the angle in
    # the second slot tilts the house onto its nose
    yaw = math.degrees(math.atan2(-ux, uy)) + turn
    # on a diagonal slope the downhill corner is the lowest point; a terrace takes the highest instead
    z = footprint_ground(world, mesh, x, y, yaw, scale, p.z, max if level is not None else min, span)
    bounds = mesh.get_bounds()
    if bearing is None:  # a lift station checks its own line (clear_line in place_lift)
        clear_of_other_legs(route, km, x, y, yaw, bounds, scale, mesh.get_name())
    # `level` anchors the model's own ground plane, everything else its lowest vertex
    anchor = (bounds.origin.z - bounds.box_extent.z) * scale
    if level is not None:
        anchor = level * scale
    actor = spawn(unreal.StaticMeshActor)
    actor.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    actor.set_actor_location(unreal.Vector(x, y, z - anchor - 5.0), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    return actor


def layer(mesh_list, spacing, offset, scale, align=False, section=(0.0, 1.0), stretch=(1.0, 1.0), ground=False,
          material=None, along=False, run=False, height=(0.0, 0.0), branches=True, one_side=False, sand=False,
          sea_side=False, row_gap=None, keep_out=0.0, wall_inset=0.0, left=False, lap=True,
          follow_slope=False, overhang=False, front_yaw=0.0, only_branch=-1, cull=0.0, sand_limit=0.0):
    """ground=True: grass/undergrowth, density and view distance follow the detail level.
    material overrides the mesh's own material for the whole layer (23.4, e.g. plain cubes as ice).
    along=True: the piece follows the road direction exactly (78.1, cars, barriers, fence panels) instead of
    the quarter turn of align=True.
    run=True: a closed row of pieces with exactly spacing between them (78.1, fence panels, barriers).
    height=(min, max): the ground the piece stands on lies in between, in m (73.3, the tree line).
    branches=False: the layer stays on the lap (79.4, the three village styles would otherwise repeat on
    every ring, since a section counts along whichever path the layer runs).
    one_side=True: only on the right of the direction of travel (87.5, one power line instead of two).
    sand=True: only on a sand island (105.10, the palm forest of Isola dei Pini); every other layer keeps off it.
    row_gap: a closed row of houses with this many metres between the neighbours (113.2, see house_row).
    keep_out: the piece keeps only this many metres from crowd and boards instead of its half width (113.2, avenue trees).
    wall_inset: metres from the bounds back to the cornice of a house with awnings (113.3), for the boards on its wall.
    left=True: only on the left (117.3, the canal lies on the right). lap=False: only along the side paths (117.3).
    sea_side=True: on a lap with a coast only the pieces nearer the water than the road (118.2, shore ice).
    follow_slope=True: the piece tilts with the ground along the road (118.2, snow banks).
    overhang=True: trees that hold their crown over the road, only the trunk keeps clear of it (119.2, WLCanopy.h).
    front_yaw: turns a piece of a closed row or along the road by this much more (121.4: 180 for a front on -Y).
    only_branch: only along this side path, the section counts along it (121.4).
    cull: not drawn beyond this many metres, 0 = 6 km (125.4). sand_limit: the layer grows down the beach of a network coast to
    this height in m, thinning out (125.4, marram grass)."""
    l = unreal.WLScatterLayer()
    l.set_editor_property("ground_cover", ground)
    l.set_editor_property("height_stretch", unreal.Vector2D(stretch[0], stretch[1]))
    l.set_editor_property("start_fraction", section[0])
    l.set_editor_property("end_fraction", section[1])
    l.set_editor_property("meshes", mesh_list)
    l.set_editor_property("spacing_m", spacing)
    l.set_editor_property("min_offset_m", offset[0])
    l.set_editor_property("max_offset_m", offset[1])
    l.set_editor_property("min_scale", scale[0])
    l.set_editor_property("max_scale", scale[1])
    l.set_editor_property("align_to_road", align)
    l.set_editor_property("along_road", along)
    l.set_editor_property("run", run)
    l.set_editor_property("branches", branches)
    l.set_editor_property("one_side", one_side)
    l.set_editor_property("left_only", left)
    l.set_editor_property("branch_only", not lap)
    l.set_editor_property("on_sand", sand)
    l.set_editor_property("sea_side", sea_side)
    if row_gap is not None:
        l.set_editor_property("closed_row", True)
        l.set_editor_property("row_gap_m", row_gap)
    l.set_editor_property("keep_out_m", keep_out)
    l.set_editor_property("wall_inset_m", wall_inset)
    l.set_editor_property("follow_slope", follow_slope)
    l.set_editor_property("overhang", overhang)
    l.set_editor_property("front_yaw_deg", front_yaw)
    l.set_editor_property("only_branch", only_branch)
    l.set_editor_property("cull_m", cull)
    l.set_editor_property("sand_limit_m", sand_limit)
    # 73.3: the tree line — a piece stands only between these ground heights in m, 0 = no limit
    l.set_editor_property("min_height_m", height[0])
    l.set_editor_property("max_height_m", height[1])
    if material:
        l.set_editor_property("material", material)
    return l


def house_row(houses, setback, section, gap=-0.65, scale=(1.0, 1.0), stretch=(1.0, 1.0), wall_inset=0.0, play=0.4,
              front_yaw=0.0, only_branch=-1, branches=True, lap=True):
    """113.2: houses side by side with their doors to the street, their fronts setback metres behind the road edge.
    The 40 cm of play let every front stand a little before or behind the next, so the cornices that reach into each
    other never lie in one plane. gap: -0.65 lets the walls of the kit houses meet, metres make detached houses. It is the
    knob for the frame rate: gap 5 instead of -0.65 is a quarter of the houses less. play: metres a front may stand further back (121.4)."""
    return layer(houses, 1, (setback, setback + play), scale, True, section=section, stretch=stretch, row_gap=gap,
                 wall_inset=wall_inset, front_yaw=front_yaw, only_branch=only_branch, branches=branches, lap=lap)


def zone(route, start_km, end_km, layers, fade_m=250, fade_in=True, fade_out=True):
    """Decoration zone of the lap (71.5) at kilometre marks of the recorded route, the marks of the concept's
    table. Its layers stand between the two marks; next to a mark the density ramps over fade_m, and the
    neighbouring zone ramps the other way in the same band, so a tree line cross-fades into the scree instead
    of both stopping on a straight seam. The first zone turns the fade-in off (start/finish gate), the last one
    the fade-out.
    The marks are fractions of the recorded route's length, the same lap fraction the C++ side uses. On the
    Sella the built spline runs about 0.3 % longer (49.8 against 49.64 km), so a mark lands that much later in
    the world. An out-and-back world would have to double the length, because its spline runs the route twice."""
    lap_km = route["length_m"] / 1000.0
    z = unreal.WLRoadsideZone()
    z.set_editor_property("start_fraction", lap_km_of(route, start_km) / lap_km)
    z.set_editor_property("end_fraction", lap_km_of(route, end_km) / lap_km)
    z.set_editor_property("fade_fraction", fade_m / (lap_km * 1000.0))
    z.set_editor_property("fade_in", fade_in)
    z.set_editor_property("fade_out", fade_out)
    z.set_editor_property("layers", layers)
    return z


def edge_stones(*ids):
    """23.8 Stones at the road edge: the boulder models (1-3 m) scaled down to 20-120 cm, so they read as kerb stones."""
    return layer(ph(*ids), 9, (0.2, 2.5), (0.15, 0.35))


def fab_mesh(*paths):
    """5b: assets that Fab delivered as .uasset (German Forest — the pack sits at its authored mount path,
    Content/German_Forest, so its own material and texture references resolve). Loaded under /Game/, a missing
    one is logged like the Poly Haven helpers do."""
    out = []
    for path in paths:
        m = unreal.load_asset("/Game/" + path)
        if m is None:
            unreal.log_warning("WL missing: %s" % path)
        else:
            out.append(m)
    return out


def fab_forest(spacing=9.0, offset=(8, 80), height=(0.0, 0.0)):
    """5b: the Fab wood — the German Forest kit, whose trees carry trunk and leaves in one mesh (7.5-19 m).
    Mixed in beside the Poly Haven conifers rather than replacing them, so the slopes keep their familiar
    silhouette: one tree per `spacing` metres of road, `offset` metres off it, the six variants picked at
    random per instance. 7 850 trees in the Alps, and the frame rate at km 1.0 stays inside the run-to-run
    scatter (34.5 vs 37.8 fps, GPU 25.4 vs 25.9 ms across two runs).
    The kit must sit at /Game/German_Forest — its materials look up their textures there, and the meshes ship
    with empty slots that setup_materials.setup_fab_trees() fills. Empty when the pack is missing; the worlds
    then look as before.
    The pine imposter pack of the same Fab batch is *not* used: its 6.3 m cards are scatter-aligned billboards,
    so every card seen from the side renders as a black splinter (checked against a build without them)."""
    broadleaf = fab_mesh(
        "German_Forest/Mesh/Trees/SM_Tree1_Big", "German_Forest/Mesh/Trees/SM_Tree1_Mid",
        "German_Forest/Mesh/Trees/SM_Tree2_Big", "German_Forest/Mesh/Trees/SM_Tree2_Mid",
        "German_Forest/Mesh/Trees/SM_Tree3_Big", "German_Forest/Mesh/Trees/SM_Tree4_Big")
    if not broadleaf:
        return []
    return [layer(broadleaf, spacing, offset, (0.9, 1.3), height=height)]


def fab_rock():
    """5b: the scanned rock field of the Pyrenees (Fab, CC BY) from RawAssets/Models/Fab, 40 m across and 10 m
    high, its 8K maps scaled to 4K on the way. Stands above the tree line in Sella. Empty when it is missing."""
    rock = fab_mesh("Fab/Models/fab_cliff_rock/StaticMeshes/fab_cliff_rock")
    if not rock:
        return []
    return [layer(rock, 120, (40, 300), (1.0, 2.0))]


def fab_big_tree(height=(0.0, 0.0)):
    """5b: the high-poly Fab tree (CC BY, 12 m) from RawAssets/Models/Fab as a lone broadleaf near the road —
    one every 45 m, so it reads as a single tree and not as a forest of clones."""
    tree = fab_mesh("Fab/Models/fab_tree/StaticMeshes/fab_tree")
    if not tree:
        return []
    return [layer(tree, 45.0, (4, 60), (0.8, 1.2), height=height)]


def pale_rock():
    """122: the grey rock of the passes for scans that carry the colour of their own country."""
    return unreal.load_asset("/Game/Materials/M_Rock_Pale")


def alpine_rock(pale=None):
    """70.7 The bare rock of the Dolomites, which the painted ground does not carry: walls standing above the
    road, and boulders and stone fields on the slope. The scans are metres across (an 8 m cliff chunk, a 0.6 m
    boulder, a 0.3 m stone), so the scale decides the size in the world; sparse spacing keeps the count in the
    thousands against the trees beside them.
    122: with the material `pale` everything takes it, and the walls are smaller and fewer: at full size one stood upright
    in the meadow like a board."""
    return [
        layer(ph("rock_face_01", "rock_face_02"), 140, (60, 700), (0.8, 1.6), material=pale) if pale
        else layer(ph("rock_face_01", "rock_face_02"), 100, (60, 700), (2.0, 3.5)),
        # The scan of the Namaqualand cliff is a hollow shell: from its open back it shows a dark cavity inside the
        # slope (the pass square of Sella, 16.12.2026), and the scatter's random yaw turns it that way in three of
        # four placements. Gone; the rock faces and the boulders carry the walls.
        # layer(ph("namaqualand_cliff_01"), 150, (100, 900), (2.0, 4.0)),
        layer(ph("namaqualand_boulders_01"), 20, (2, 80), (1.5, 3.0), material=pale),
        layer(ph("namaqualand_rocks_01", "rock_07", "rock_09"), 10, (1, 40), (3.0, 6.0), material=pale),
        layer(ph("namaqualand_stones_01"), 12, (0.5, 30), (3.0, 6.0), material=pale),
    ]


def alpine_grass():
    """94.5: the grass layer of the alpine worlds, same spacing and so the same instance count as the Poly Haven
    grass it replaces: tall tundra, rough meadow and cocksfoot clumps of 0.6-1.7 m at about their own size
    (Megascans are scanned to scale, the Poly Haven grass had to be stretched 1.5-3x). Only with all three
    downloads, otherwise the old layer stays.
    One clump per 0.8 m spread over a 20 m band is one per 16 m² — the verge read as bare lawn, old grass and
    new alike. Now the same count in a 6 m band, and only the tall clumps (0.6-1.7 m): the low tundra and wild
    grass rendered, but in the same hue as the grass photo of the ground, and nothing of it could be told apart
    (a before/after diff showed the blades everywhere).
    ponytail: a lush meadow needs far more clumps than the budget allows when they are scattered along the whole
    lap — one per 0.35 m cost 5.5 % fps in the Alps and still read thin; the upgrade is dense grass scattered
    only around the camera (Landscape grass type or a moving HISM ring)."""
    kinds = [fab_plant("tundra_grass_wk2oaeyqx", "B", "C", "F", "G"),
             fab_plant("rough_meadow_grass_skfjj", "A", "B", "C", "E"),
             fab_plant("cocksfoot_grass_tcfoejcr", "C", "D", "E", "F")]
    grass = sum(kinds, [])
    if not all(kinds):
        return layer(ph("grass_medium_02", "grass_medium_01"), 0.8, (0, 20), (1.5, 3.0), ground=True)
    return layer(grass, 0.8, (0, 6), (0.9, 1.3), ground=True)


def coastal_grass(spacing=0.7, band=(0, 20)):
    """104.26: the scanned coastal grass of the cliff roads — rough meadow and cocksfoot (105.5) at 0.7 m spacing
    over the first 10 m, at 0.8-1.2x their scanned size (they are modelled to scale). Falls back to the Poly
    Haven grass when the Megascans plants are not downloaded."""
    # 105.5: without the tundra grass — its straw colour was half of the steppe the user saw
    kinds = [fab_plant("rough_meadow_grass_skfjj", "A", "B", "C", "E"),
             fab_plant("cocksfoot_grass_tcfoejcr", "C", "D", "E", "F")]
    grass = sum(kinds, [])
    if not all(kinds):
        return layer(ph("grass_medium_02", "grass_medium_01"), spacing, band, (0.7, 3.0), ground=True)
    # 104.30: a wider band and a wider size range — the verge of the start read as mown lawn
    return layer(grass, spacing, band, (0.7, 3.0), ground=True)


def fab_model(*stems):
    """105.5: the scans and palms of make_fab_models.py (/Game/Fab/Models/<stem>), one mesh each; a missing one
    is logged and left out."""
    return fab_mesh(*["Fab/Models/%s/StaticMeshes/%s" % (stem, stem) for stem in stems])


# 105.5: the coastal roads of the holiday coast with the stretch along their sand (coast_plan.py BEACHES and
# the default sand shore of nord1); on capo only the shingle of Cala Bianca between the two cliff sections
COAST_BEACH_EDGES = {"nord1": (0.02, 0.98), "nord2": (0.02, 0.98), "capo": (0.42, 0.82), "lido": (0.02, 0.98),
                     "saline": (0.02, 0.98), "west": (0.02, 0.98), "ost": (0.02, 0.98), "westsud": (0.02, 0.98)}


def alpine_meadow(flower_top=0.0):
    """70.7 The photoreal meadow of a mountain verge: weeds, low shrubs, dandelions and dry branches. All
    ground cover, so density and view distance follow the detail level (60 m and a quarter of it at the
    lowest). The plants are 0.1–0.6 m scans, scaled up to 0.2–1 m like the grass that is already there; the
    grass itself joins the existing grass layer of the alpine worlds, so it costs no extra instances.
    94.5: with the Megascans download the same four layers carry real meadow plants instead — cocksfoot and
    toad rush for the weeds, dwarf willow and spindle for the shrubs, poppies for the dandelions — at the same
    spacing, so the instance count stays; the dry branches stay Poly Haven.
    122: flower_top: no poppies above this height in m, 0 = no limit."""
    weeds = fab_plant("cocksfoot_grass_tcfoejcr", "A", "B", "C", "D", "E", "F") + fab_plant(
        "toad_rush_vdtmcbeia", "C", "D", "G", "H")
    shrubs = fab_plant("downy_willow_wknlfiuqx", "B", "C") + fab_plant(
        "bush_europeanspindle_set_01_wk1ncbxja", "G", "H", "I")
    flowers = fab_plant("field_poppy_vmcobd0ja", "A", "B", "D", "E", "G", "H")
    if weeds and shrubs and flowers:
        return [
            layer(weeds, 1.5, (0.5, 8), (1.0, 1.4), ground=True),
            layer(shrubs, 4.0, (2, 25), (0.7, 1.1), ground=True),
            layer(flowers, 2.5, (0.5, 8), (1.0, 1.3), ground=True, height=(0.0, flower_top)),
            layer(ph("dry_branches_medium_01"), 50, (1, 40), (1.0, 1.8), ground=True),
        ]
    return [
        layer(ph("weed_plant_02"), 1.5, (1, 15), (1.5, 3.0), ground=True),
        layer(ph("shrub_03", "shrub_04"), 4.0, (2, 25), (2.0, 3.5), ground=True),
        layer(ph("dandelion_01"), 2.5, (1, 12), (1.2, 2.2), ground=True, height=(0.0, flower_top)),
        layer(ph("dry_branches_medium_01"), 50, (1, 40), (1.0, 1.8), ground=True),
    ]


def spawn(cls, rotation=None):
    return actors.spawn_actor_from_class(cls, unreal.Vector(0, 0, 0), rotation or unreal.Rotator(0, 0, 0))


def grading(saturation, contrast, gain, exposure_bias, exposure=None):
    vol = spawn(unreal.PostProcessVolume)
    vol.set_editor_property("unbound", True)
    settings = vol.get_editor_property("settings")
    for key, value in (("color_saturation", unreal.Vector4(saturation, saturation, saturation, 1)),
                       ("color_contrast", unreal.Vector4(contrast, contrast, contrast, 1)),
                       ("color_gain", unreal.Vector4(gain[0], gain[1], gain[2], 1)),
                       ("auto_exposure_bias", exposure_bias),
                       ("motion_blur_amount", 0.2)):  # default 0.5 smears plants at the screen edge
        settings.set_editor_property("override_" + key, True)
        settings.set_editor_property(key, value)
    if exposure is not None:
        # Fixed exposure: in a scene that is mostly black the auto exposure would open up until the lit
        # deck clips to white. Min = max pins it (higher brightness = darker image; 1.0 is a sunny scene)
        for key in ("auto_exposure_min_brightness", "auto_exposure_max_brightness"):
            settings.set_editor_property("override_" + key, True)
            settings.set_editor_property(key, exposure)
    vol.set_editor_property("settings", settings)


def environment(sun_pitch, sun_yaw, sun_intensity, sun_color, fog_density, fog_color):
    sun = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=sun_pitch, yaw=sun_yaw))
    sun.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    light = sun.get_component_by_class(unreal.DirectionalLightComponent)
    light.set_editor_property("atmosphere_sun_light", True)
    light.set_editor_property("intensity", sun_intensity)
    light.set_editor_property("light_color", sun_color)

    spawn(unreal.SkyAtmosphere)
    spawn(unreal.VolumetricCloud)

    sky = spawn(unreal.SkyLight)
    sky.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky.get_component_by_class(unreal.SkyLightComponent).set_editor_property("real_time_capture", True)

    fog = spawn(unreal.ExponentialHeightFog)
    fog_comp = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    fog_comp.set_editor_property("fog_density", fog_density)
    fog_comp.set_editor_property("fog_inscattering_luminance", fog_color)

    spawn(unreal.PlayerStart)


def space_environment():
    """26.1 Space station: no atmosphere, no clouds, no fog — the deck floats in the void, lit by one star.
    26.3 adds the dome with the star sky (Milky Way, nebulae, spiral galaxy; 124: stars and the planet below) and a sky light that takes
    its ambient light from it."""
    sun = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=-42, yaw=25))
    sun.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    light = sun.get_component_by_class(unreal.DirectionalLightComponent)
    light.set_editor_property("atmosphere_sun_light", False)
    light.set_editor_property("intensity", 3.0)
    # 124: by name, unreal.Color takes b, g, r, a: the swapped channels made the light orange
    light.set_editor_property("light_color", unreal.Color(r=255, g=248, b=236, a=255))
    light.set_editor_property("forward_shading_priority", 1)

    # Dome: the engine sphere seen from inside (the material is two-sided and unlit); M_Sky works
    # from the view direction alone. Scale 5000 = 5 km across, well outside
    # the ring (about 1 km). No shadows, no collision: it must not darken the scene
    dome = spawn(unreal.StaticMeshActor)
    dome.set_actor_scale3d(unreal.Vector(5000, 5000, 5000))
    dome_comp = dome.static_mesh_component
    dome_comp.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Sphere"))
    dome_comp.set_material(0, unreal.load_asset("/Game/Materials/M_Sky"))
    dome_comp.set_editor_property("cast_shadow", False)
    dome_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

    # Fill from below: the light of the planet the station hangs above, on the undersides and the inside of the helix
    fill = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=25, yaw=205))
    fill.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    fill_light = fill.get_component_by_class(unreal.DirectionalLightComponent)
    fill_light.set_editor_property("atmosphere_sun_light", False)
    fill_light.set_editor_property("cast_shadows", False)
    fill_light.set_editor_property("intensity", 1.2)
    fill_light.set_editor_property("light_color", unreal.Color(r=130, g=165, b=255, a=255))
    # The star stays the light that forward shading and translucency use; without this the engine warns
    fill_light.set_editor_property("forward_shading_priority", 0)

    # Ambient from the dome itself. 124: the planet fills its lower half and lights from there
    sky = spawn(unreal.SkyLight)
    sky.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky_light = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_light.set_editor_property("real_time_capture", True)
    sky_light.set_editor_property("intensity", 3.0)
    sky_light.set_editor_property("lower_hemisphere_is_black", False)

    # The upper sky is black, so nothing lights what the star does not reach: the turns of the helix shadow
    # each other and would read as holes. A dim cool light from the other side, as from a nebula, stands in
    # for the bounce light the void cannot give
    haze = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=-28, yaw=200))
    haze.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    haze_light = haze.get_component_by_class(unreal.DirectionalLightComponent)
    haze_light.set_editor_property("atmosphere_sun_light", False)
    haze_light.set_editor_property("cast_shadows", False)
    haze_light.set_editor_property("intensity", 1.5)
    haze_light.set_editor_property("light_color", unreal.Color(r=150, g=175, b=255, a=255))
    haze_light.set_editor_property("forward_shading_priority", 0)

    spawn(unreal.PlayerStart)


def ground_rvt(r):
    """94.3: two runtime virtual texture volumes over the landscape. The ground and road materials write
    their colour, normal, roughness and world height into them (setup_materials.py), props sample them to
    blend into the surface they stand on. The component's box is its transform, so the volume takes the
    landscape bounds; the Station has no landscape and gets none."""
    land = r.get_editor_property("landscape")
    if not land:
        return
    origin, extent = land.get_actor_bounds(False)
    for path in ("/Game/Materials/RVT_Ground", "/Game/Materials/RVT_Height"):
        vol = spawn(unreal.RuntimeVirtualTextureVolume)
        comp = vol.get_component_by_class(unreal.RuntimeVirtualTextureComponent)
        comp.set_editor_property("virtual_texture", unreal.load_asset(path))
        vol.set_actor_location(origin - extent, False, False)
        vol.set_actor_scale3d(unreal.Vector(extent.x * 2.0, extent.y * 2.0, extent.z * 2.0))
    unreal.log("WL RVT: %.2f x %.2f km over the landscape" % (extent.x * 2.0 / 100000.0, extent.y * 2.0 / 100000.0))


def road(prepare=None, **props):
    """prepare(road) sets what needs the finished lines (clearings, signs) before the landscape is baked (121.4)."""
    r = spawn(unreal.WLRoad)
    r.set_editor_property("road_material", unreal.load_asset("/Game/Materials/M_Road"))
    r.set_editor_property("water_material", unreal.load_asset("/Game/Materials/M_Water"))
    for key, value in props.items():
        r.set_editor_property(key, value)
    # What the actor really carries: the map is the only place the segments live, and no automation test
    # can see them (the shape test builds its own road)
    segments = props.get("segments")
    if segments:
        unreal.log("WL segments: " + ", ".join(
            "%s %s %.3f-%.3f" % (s.get_editor_property("name"), s.get_editor_property("kind"),
                                 s.get_editor_property("start_fraction"), s.get_editor_property("end_fraction"))
            for s in segments))
    if prepare:
        prepare(r)
    r.bake_landscape()
    ground_rvt(r)
    return r


def jungle_model(name):
    """119.2: a model of make_jungle_models.py; None and a warning if it is missing."""
    found = fab_mesh("Jungle/%s/StaticMeshes/%s" % (name, name))
    return found[0] if found else None


def piece(mesh, fraction, offset, yaw=0.0, scale=1.0, shift=(0.0, 0.0, 0.0), pitch=0.0, anchor="GROUND", keep=0.0):
    """119.2: a single piece beside the lap (AWLRoad::LapPieces): share of the lap, metres right of the middle of the road, turn
    against the direction of the road; shift = metres along, right, up from there; anchor GROUND, ROAD or WATER; keep = radius
    in m that the scatter leaves free. A list, empty without the mesh."""
    if mesh is None:
        return []
    p = unreal.WLLapPiece()
    for key, value in (("mesh", mesh), ("fraction", fraction), ("offset_m", offset), ("shift_m", unreal.Vector(*shift)),
                       ("rotation", unreal.Rotator(roll=0.0, pitch=pitch, yaw=yaw)), ("scale", unreal.Vector(scale, scale, scale)),
                       ("anchor", getattr(unreal.WLPieceAnchor, anchor)), ("keep_out_m", keep)):
        p.set_editor_property(key, value)
    return [p]


JUNGLE_GIANT = (0.475, 11.0)  # share of the lap and metres right of the middle of the road


def jungle_pieces():
    """119.2 / 119.4: giant tree, jetty and boats, resting animals."""
    at, off = JUNGLE_GIANT
    out = piece(jungle_model("giant_trunk"), at, off, keep=7.0)
    if out:
        for x, y, z, yaw, lean, scale in jungle_giant.crown():
            # a negative pitch tips the tree towards its yaw
            out += piece(ph("tree_small_02")[0], at, off, yaw, scale, (x, y, z), pitch=-lean)
        # Parrots and a toucan on the limbs, 40 cm above their middle
        for name, limb, f, yaw in (("macaw_sit", 2, 0.45, 160.0), ("macaw_sit", 2, 0.56, 200.0), ("macaw_sit", 3, 0.5, 230.0),
                                   ("toucan_sit", 1, 0.5, 190.0)):
            x, y, z = jungle_giant.limb_point(limb, f)
            out += piece(jungle_model(name), at, off, yaw, 1.0, (x, y, z + 0.40))
    # Landing stage across the inner bank (the river runs 17 to 31 m right of the road), boats
    out += piece(jungle_model("jetty"), 0.135, 17.5, 90.0, anchor="WATER", keep=3.0)
    dugout = jungle_model("dugout")
    out += piece(dugout, 0.135, 21.5, 86.0, 1.0, (2.1, 0.0, 0.0), anchor="WATER")
    out += piece(dugout, 0.19, 17.0, 70.0, 1.0, (0.0, 0.0, 0.18), pitch=-8.0, anchor="WATER", keep=2.5)
    out += piece(dugout, 0.33, 28.0, 10.0, anchor="WATER")
    for name, fraction, offset, yaw, along in (
            ("capybara", 0.155, 13.6, 200.0, 0.0), ("capybara_lying", 0.155, 14.6, 140.0, 1.7), ("capybara", 0.155, 14.4, 20.0, 3.6),
            ("capybara_lying", 0.21, 13.4, 250.0, 0.0), ("capybara", 0.21, 14.5, 170.0, 1.8),
            ("capybara", 0.36, 14.0, 210.0, 0.0), ("capybara_lying", 0.36, 13.2, 160.0, 1.6), ("capybara_lying", 0.36, 14.8, 330.0, 2.6)):
        out += piece(jungle_model(name), fraction, offset, yaw, 1.0, (along, 0.0, 0.0), keep=0.8)
    # On the near parapet of the bridge at the falls (AddWaterfall: bridge 7 m before the end of the river, parapet 1.23 m
    # beside its middle, top 1.87 m above the road)
    out += piece(jungle_model("toucan_sit"), 0.42, 0.0, 160.0, 1.0, (-8.23, 9.8, 1.87), anchor="ROAD")
    out += piece(ph("root_cluster_01")[0], 0.5, -6.2, 30.0, 1.0)
    out += piece(jungle_model("snake_coiled"), 0.5, -5.0, 0.0, 1.3, keep=0.6)
    return out


def build_jungle():
    new_map("Jungle")
    # Under the closed canopy little sun reaches the road: low intensity and a warm sun. 119.1: the green veil is gone, the
    # haze is thin and grey-green, the colours come from leaves and ground (a trace of green stays in WLLook::ColorGain).
    # Channels by name: unreal.Color takes its values in the order b, g, r, a
    environment(-28, 40, 4.2, unreal.Color(r=255, g=238, b=216, a=255), 0.012, unreal.LinearColor(0.075, 0.105, 0.10, 1))
    grading(1.05, 1.05, (1.0, 1.0, 1.0), -0.35)
    islands = ph("island_tree_01", "island_tree_02", "island_tree_03")
    trees = islands + ph("tree_small_02")
    # Houseplant species scaled up to jungle size
    leaves = ph("calathea_orbifolia_01", "anthurium_botany_01", "fern_02")
    ferns = ph("fern_02")
    flowers = ph("anthurium_botany_01")
    palms = fab_model("palm_coconut", "tropical_palm_a", "tropical_palm_b", "tropical_palm_c")
    banana, ear = ([m] if m else [] for m in (jungle_model("banana"), jungle_model("elephant_ear")))
    moss_rocks = ph("rock_moss_set_01", "rock_moss_set_02")
    # 119.2: the lap leads through four forests: palms and flowers at the village, the river, the old forest, rock and flowers
    river, old, rocky = (0.08, 0.42), (0.42, 0.72), (0.72, 0.94)
    village = ((0.0, 0.08), (0.94, 1.0))
    layers = [
        # 119.2 Closed canopy: tree_small_02 stands 2 to 4.5 m beside the road and holds its crown 7 to 9 m over it from both
        # sides. The section leaves the start/finish gate free (1.5 % of the lap each side)
        layer(ph("tree_small_02"), 14, (2.0, 4.5), (3.7, 4.8), section=(0.015, 0.985), overhang=True),
        # A second row that leans over the water
        layer(ph("tree_small_02"), 22, (9, 12), (3.5, 4.4), section=(0.09, 0.41), one_side=True, overhang=True),
        # Behind them: a front of broad trees, more of them in the old forest, a belt, the far bank and a thin end. The
        # distance is covered by M_Ground (FarAmount)
        layer(islands, 3.5, (1, 14), (2.4, 4.2)),
        layer(islands, 6, (1, 14), (3.0, 4.6), section=old),
        layer(trees, 3.2, (14, 40), (2.2, 3.9)),
        layer(trees, 5, (31, 60), (2.4, 4.0), section=river, one_side=True),
        layer(trees, 6, (40, 70), (2.4, 4.0)),
        layer(ph("jacaranda_tree"), 14, (6, 200), (0.75, 1.15)),
        # The haze hides everything past ~250 m, so the far bands stay sparse: they cost Nanite
        # clusters and shadow work without showing through the fog
        layer(trees, 2.8, (60, 250), (2.5, 4.2)),
        layer(trees, 4.5, (250, 700), (3.5, 5.2)),
        # Understory at the roadside: big houseplant leaves, ferns, flowers and little grass; ground cover
        # follows the detail level in density and view distance. 43.2: three storeys instead of one
        # carpet - shoulder plants, mid-story ferns and shrubs at eye level, and the ground cover
        # behind them - so the roadside reads as depth and not as a mowed verge
        layer(ferns, 0.9, (0.0, 1.6), (0.5, 0.9), ground=True),  # 119.1: small ferns right at the edge
        layer(leaves, 1.1, (0, 20), (2.2, 4.2), ground=True),
        layer(ferns, 1.0, (0, 18), (1.8, 3.4), ground=True),
        layer(ferns, 3.0, (2, 20), (2.6, 4.2), ground=True),
        layer(ph("shrub_02"), 2.6, (0, 60), (1.0, 2.0)),
        layer(ph("shrub_02"), 1.5, (1.0, 14), (1.2, 2.2), ground=True),
        layer(ph("shrub_02"), 2.8, (2, 18), (1.8, 3.2), ground=True),
        layer(ph("grass_medium_02"), 1.2, (0, 30), (2.2, 4.2), ground=True),
        # No flowers in the old forest
        layer(flowers, 3.0, (1.5, 20), (1.2, 2.2), ground=True, section=(0.0, old[0])),
        layer(flowers, 3.0, (1.5, 20), (1.2, 2.2), ground=True, section=(old[1], 1.0)),
        layer(moss_rocks + ph("boulder_01"), 25, (0.5, 80), (1.0, 2.5)),
        edge_stones("rock_moss_set_01", "boulder_01"),
        layer(ph("root_cluster_01", "dead_tree_trunk", "tree_stump_01"), 18, (0.5, 40), (1.0, 1.6)),
        # River forest: big leaves, elephant ears on the bank, stones at the edge instead of a rail
        layer(ph("calathea_orbifolia_01"), 8, (1, 12), (2.2, 4.2), ground=True, section=river),
        layer(moss_rocks, 6, (0.6, 1.4), (0.18, 0.4), section=river, one_side=True),
        # Old forest: roots, dead wood and moss
        layer(ph("root_cluster_01", "dead_tree_trunk"), 18, (0.5, 14), (1.0, 1.6), section=old),
        layer(moss_rocks, 12, (0.5, 14), (0.5, 1.2), section=old),
        # Rock and flowers
        layer(moss_rocks + ph("boulder_01"), 7, (1, 25), (1.2, 3.0), section=rocky),
        layer(ph("rock_face_02"), 45, (6, 25), (1.5, 2.5), section=rocky),
        layer(flowers, 2.0, (1, 14), (1.2, 2.2), ground=True, section=rocky),
    ]
    if banana:
        layers.append(layer(banana, 8, (1, 12), (0.9, 1.3), section=river))
    if ear:
        layers.append(layer(ear, 2.5, (6, 11), (0.9, 1.3), section=river, one_side=True))
    for part in village:
        if palms:
            layers.append(layer(palms, 9, (2, 30), (0.8, 1.1), section=part))
        layers.append(layer(flowers, 5.0, (1, 10), (1.4, 2.4), ground=True, section=part))
    giant = JUNGLE_GIANT[0]
    road(
        seed=7,
        # Segments: sprint along the river, climb over the hills, lap from the start arch
        segments=[
            segment("Dschungel-Sprint", unreal.WLSegmentKind.SPRINT, 0.12, 0.17),
            segment("Tempelberg", unreal.WLSegmentKind.CLIMB, 0.51, 0.61),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        # Living world: spectators on climbs above 2.5 % (the hills are shallow), circling birds
        spectator_grade_pct=2.5,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        bird_flocks=4,
        animal_set=1,  # monkeys, macaws and snakes (23.7)
        length_km=8.0,
        hill_height_m=70.0,
        hill_frequency=3.0,
        curviness=0.35,
        road_width_m=7.0,
        hill_amplitude_m=18.0,
        mountain_height_m=260.0,
        mountain_start_m=350.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Jungle"),
        center_line=True,
        scatter_layers=layers,
        river_width_m=14.0,
        river_offset_m=24.0,
        # Per metre of depth: murky, green-brown, the 1.1 m deep bed only shows near the bank. 109.3: the old values
        # were per centimetre in effect, a coat of paint
        river_color=unreal.LinearColor(0.25, 0.32, 0.17, 1),
        river_absorption=unreal.LinearColor(1.6, 1.3, 2.6, 1),
        river_rocks=ph("rock_moss_set_01", "boulder_01"),
        river_start_fraction=0.08,
        river_end_fraction=0.42,
        # Waterfall over a rock wall at the end of the river, 119.2: it comes out of a hill; a stepped pyramid on the other bank
        # with a stone bridge
        waterfall_rock=ph("mountainside")[0],
        waterfall_material=unreal.load_asset("/Game/Materials/M_Waterfall"),
        ruins=True,
        ruins_fraction=0.25,
        waterfall_hill_m=8.5,
        natural_bank=True,
        # 119.1: no rail along the water, wooden beams where the ground falls away; one ad board at a time, none in the old forest
        river_rail=False,
        timber_rail=True,
        ads_one_side=True,
        no_ad_sections=[unreal.Vector2D(*old)],
        # Views to the right: from the crest of the climb, over the river to the pyramid, at the giant tree
        view_sections=[unreal.Vector2D(0.602, 0.611), unreal.Vector2D(0.226, 0.246), unreal.Vector2D(giant - 0.003, giant + 0.003)],
        view_depth_m=60.0,
        # What the canopy costs is saved at the ground cover
        ground_cover_cull_m=200.0,
        ground_cover_density_scale=0.75,
        cheap_ground_cover=True,
        canopy_litter=True,
        liana_mesh=jungle_model("liana"),
        liana_section=unreal.Vector2D(*old),
        wild_props=ph("rock_face_01", "rock_face_02", "boulder_01", "mountainside", "shrub_02", "fern_02", "anthurium_botany_01"),
        lap_pieces=jungle_pieces(),
        cave_tunnel=True,
        # Three side paths as gravel trails: the old one at 0.6-0.8, a loop before the bridge
        # (0.44-0.54) and one behind the tunnel (0.84-0.96). The river section 0.08-0.42 stays free,
        # otherwise a path would run through the riverbed. The sections do not overlap: two trails
        # crossing each other would turn the junction into asphalt with a crosswalk.
        branch_trail=True,
        trail_material=unreal.load_asset("/Game/Materials/M_Trail"),
        branch_start_fractions=[0.6, 0.44, 0.84],
        branch_end_fractions=[0.8, 0.54, 0.96],
        branch_bulges_m=[80, 150, 200],
        # Stream crossing the route with a bridge, a tunnel through the hill behind it
        river_crossing=True,
        river_crossing_fraction=0.55,
        river_crossing_width_m=10.0,
        tunnel=True,
        tunnel_fraction=0.72,
        tunnel_length_m=80.0,
    )
    levels.save_current_level()


ROADWORKS = (0.665, 0.685)  # the site in the works district of the City, as section


def off_site(meshes, spacing, offset, scale, section=(0.0, 1.0), **more):
    """113.2: a kerb layer of the City without the roadworks site, where a bench stood inside the barrier. The scatter
    tests only the middle of a piece, so the gap is 4.5 m longer at both ends (a covered car is 4.6 m long)."""
    end = 0.00015
    return [layer(meshes, spacing, offset, scale, section=part, **more)
            for part in ((section[0], ROADWORKS[0] - end), (ROADWORKS[1] + end, section[1]))]


def build_city():
    new_map("City")
    # 113.2: channels by name. unreal.Color takes its values in the memory order of FColor, which is b, g, r, a: written as
    # (255, 250, 240) the warm white sun went into the map as r 240, b 255
    environment(-50, 130, 9.0, unreal.Color(r=255, g=250, b=240, a=255), 0.0015, unreal.LinearColor(0.32, 0.4, 0.5, 1))
    grading(1.05, 1.0, (1.0, 1.02, 0.99), 0.0)
    # 113.4: cubes of the City's own, whose windows are lit one by one at night (CITY_TOWERS in setup_materials.py), and
    # stepped shapes in brick, grey stone and glass. Far away the grey and the glass ones only: a brick tower of 400 m
    # does not exist. The lists are the knob for the skyline, one component per type
    glass = facades("City_001", "City_005", "City_006")
    towers = glass + landmarks("tower_step_brick", "tower_step_grey", "tower_shift_glass", "tower_shift_dark")
    skyline = glass + landmarks("tower_step_grey", "tower_shift_glass")
    # 113.2: one mix of houses per district. Colours in CITY_PLASTER: a cream, b sage, c slate blue, d and g light
    # grey, e and f brick red; the factory kit is brick
    # 113.3: the versions with shops stand in the front rows downtown; the second row and the homes keep the plain ones
    blocks = houses("apartments_a", "apartments_b", "apartments_d", "apartments_e")
    centre = houses("apartments_a_shops", "apartments_b_shops", "apartments_d_shops", "apartments_e_shops")
    old_town = houses("apartments_a_shops", "factory_b_shops", "apartments_c_shops", "apartments_e_shops",
                      "factory_c_shops", "apartments_b_shops")
    boulevard = houses("apartments_a_shops", "apartments_g_shops", "apartments_b_shops", "apartments_d_shops")
    awning = 0.75  # how far awnings and fire escapes reach past the cornice (OUT in make_city_buildings.py less its 0.33)
    works = houses("factory_a", "factory_b", "factory_c")
    homes = houses("apartments_a", "apartments_c", "apartments_b", "apartments_g", "apartments_e", "apartments_c",
                   "apartments_f", "apartments_g")
    street_trees = ph("tree_small_02")
    road(
        seed=3,
        # Segments: sprint past the harbour, climb in the residential district, lap from the start arch
        segments=[
            segment("Hafen-Sprint", unreal.WLSegmentKind.SPRINT, 0.56, 0.62),
            # 113.5: from the foot to the top of the climb hill below, km 23.6 to 24.9; the descent is not timed.
            # Revision 2: times from the flat road of before do not compare
            segment("Stadtberg", unreal.WLSegmentKind.CLIMB, 0.77, 0.811, revision=2),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0, revision=2),
        ],
        # 113.5: the hill of the Stadtberg, 25 m high, 2.9 % at most, back on the flat at 0.854. The next side path leaves at
        # 0.8615, 1,542 m from the top: more than radius + 232 m (82 m of flat strip, 150 m blend band)
        climb_height_m=25.0,
        climb_radius_m=1300.0,
        climb_top_fraction=0.81,
        bird_flocks=3,  # pigeons; cars drive on the cross streets
        # Race course: spectators around the whole lap (jumping through M_PersonSkin/M_PersonCloth), banners on both roadsides
        race_course=True,
        # 113.3: a dancing group with two photographers, twice at the plaza and five times on the boulevard
        crowd_scenes=[0.285, 0.314, 0.35, 0.385, 0.42, 0.455, 0.49],
        lamp_lights=True,  # 113.4: light under the nearest street lamps at night
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        length_km=30.0,
        # The city is five times as large; 5 m tiles keep the landscape affordable (12 km edge length)
        landscape_quad_m=5.0,
        hill_height_m=20.0,
        hill_frequency=2.0,
        curviness=0.15,
        road_width_m=14.0,
        hill_amplitude_m=4.0,
        # Flat up to 75 m beside the road: cross streets (67 m), plaza (60 m) and harbour (77 m) would tilt otherwise
        flat_width_m=75.0,
        blend_width_m=150.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_City"),
        center_line=True,
        sidewalks=True,
        # 113.2: slabs on the sidewalk; behind it the ground itself is paved to the houses (no lawn patches) downtown and
        # in the works district, and closed lawn with the meadow ring in the park
        sidewalk_material=unreal.load_asset("/Game/Materials/M_City_Slabs"),
        lawn_section=unreal.Vector2D(0.5, 0.62),
        paved_sections=[unreal.Vector2D(0.0, 0.5), unreal.Vector2D(0.62, 0.74), unreal.Vector2D(0.95, 1.0)],
        # No guard rails: the harbour lies 6 m deep and they would end up on the sidewalk
        guard_rails=False,
        # Crossings with traffic lights downtown, plaza with fountain, harbour in the park, elevated railway in the works district
        cross_streets=10,
        cross_streets_end_fraction=0.5,
        plaza_fraction=0.3,
        plaza_props=ph("painted_wooden_bench"),
        # 87.4: scanned statue on the fountain and cast-iron manhole covers instead of the drain boxes; a missing
        # asset passes None and keeps the old column and boxes
        plaza_statue=(ph("gothic_statue") or [None])[0],
        drain_mesh=(ph("water_manhole_cover_merged") or [None])[0],
        # 113.2: in the park (km 18.1), so the Hafen-Sprint passes it. The road there falls 14 cm over the 180 m round the
        # basin, bends with a radius of 2.5 km, and the ground is flat up to 82 m from its middle; 1.1 km to the tunnel,
        # 1.9 km to the nearest side path (AddHarbor logs both). The slabs of the quay are sidewalk_material
        harbor_fraction=0.59,
        harbor_boats=ph("dutch_ship_medium"),
        harbor_props=ph("street_lamp_01", "modular_street_seating_merged", "outdoor_table_chair_set_01_merged",
                        "planter_box_02", "lifebuoy", "wooden_crate_01"),
        # 113.4: a tower of 400 m in the financial district (km 1.7, on the outside of a bend: it stands over the road from
        # the start on), the wheel beside the promenade (km 18.0), the brick water tower in the works district (km 19.9)
        landmark_meshes=landmarks("tower_crown", "landmark_tower_trim", "water_tower", "wheel_stand", "wheel_rotor", "wheel_gondola"),
        tower_site=unreal.Vector2D(0.0545, 47.0),
        wheel_site=unreal.Vector2D(0.5868, 46.0),
        water_tower_site=unreal.Vector2D(0.65, 24.0),
        rail_start_fraction=0.62,
        rail_end_fraction=0.74,
        # 113.4 / 113.3: railway and bus stop of make_transit_models.py. AddBusStops looks for a free place every 1.5 km
        # (no scatter layer: the waiting people and the gap in crowd, boards and parked cars have to know it first)
        rail_meshes=clutter("rail_support", "rail_span", "rail_buffer", "rail_station", "rail_car_end", "rail_car_mid"),
        bus_stop_mesh=clutter("bus_stop")[0],
        bus_stop_every_m=1500.0,
        # Car tunnel: 120 m of road in a hill of the park, with portals and lamps
        tunnel=True,
        tunnel_fraction=0.55,
        tunnel_length_m=120.0,
        # Six additional routes through the city, each one a separate route. The last two are
        # cross connections through the centre (negative bulge = inward); they cross each other.
        branch_start_fractions=[0.08, 0.33, 0.66, 0.86, 0.02, 0.13],
        branch_end_fractions=[0.18, 0.43, 0.75, 0.96, 0.24, 0.36],
        branch_bulges_m=[900, 1300, 700, 1500, 200, -200],
        scatter_layers=[
            # 113.2: districts along the lap, each front row closed. Financial district: glass towers with wide paving in
            # front (the towers are 1 m cubes, footprint = scale)
            house_row(towers, 10, (0.0, 0.12), gap=6.0, scale=(24, 32), stretch=(2.5, 6.0)),
            # Old town: brick and plaster wall to wall; plaza; boulevard: light plaster, set back for two rows of trees
            house_row(old_town, 7.2, (0.12, 0.27), wall_inset=awning),
            house_row(centre, 7.2, (0.27, 0.33), wall_inset=awning),
            house_row(boulevard, 14, (0.33, 0.5), wall_inset=awning),
            # Works district: brick factories with a yard between them. Residential district: coloured houses with gardens
            house_row(works, 7.2, (0.62, 0.74), gap=3.0, wall_inset=awning),
            house_row(homes, 7.2, (0.74, 0.95), gap=5.0),
            # Back downtown before the finish
            house_row(centre, 7.2, (0.95, 1.0), wall_inset=awning),
            # Second row: thin, it shows only through the side streets and yards. The spacing is the knob
            layer(towers, 45, (60, 80), (24, 32), True, section=(0.0, 0.12), stretch=(3.0, 7.0)),
            layer(blocks, 100, (45, 55), (1.0, 1.0), True, section=(0.12, 0.5)),
            layer(works, 80, (40, 50), (1.0, 1.0), True, section=(0.62, 0.74)),
            layer(homes, 80, (40, 50), (1.0, 1.0), True, section=(0.74, 0.95)),
            # Skyline over the roofs, taller towards the back
            layer(skyline, 70, (90, 120), (28, 36), True, section=(0.0, 0.6), stretch=(4.0, 9.0)),
            # Park and waterfront; 113.2: up to 0.62, a little wider apart, so the number of plants stays
            layer(street_trees, 9.6, (2, 100), (1.5, 2.2), section=(0.5, 0.62)),
            layer(ph("jacaranda_tree"), 36, (10, 100), (0.6, 0.9), section=(0.5, 0.62)),
            # Not shrub_02: its twigs are so thin that its leaves float over the lawn
            layer(ph("shrub_03", "shrub_04", "grass_medium_02"), 2.4, (0, 80), (0.8, 1.5), section=(0.5, 0.62), ground=True),
            # Flower beds in the park (23.8), no stones: the park is tended, the roadside is not
            layer(ph("anthurium_botany_01"), 6, (2, 40), (0.45, 0.85), section=(0.5, 0.62), ground=True),
            # 113.2: street trees by district (one layer every 16 m before). The crown reaches 2.9 m at scale 1, so
            # before a front at 7.2 m it stays under 1.6 (the lopsided side can still touch a wall). Boulevard: two straight rows at even steps, the trunks 6.3 m
            # and 10.8 m from the road, behind the race boards; one scale, or the rows would sway
            layer(street_trees, 24, (0.5, 2), (1.6, 2.0), section=(0.0, 0.12)),
            layer(street_trees, 45, (0, 0.4), (1.1, 1.4), section=(0.12, 0.27)),
            layer(street_trees, 16, (0, 0.6), (1.2, 1.5), section=(0.27, 0.33)),
            layer(street_trees, 14, (2.4, 2.5), (1.35, 1.35), section=(0.33, 0.5), stretch=(0.95, 1.2), run=True,
                  keep_out=0.3),
            layer(street_trees, 14, (6.9, 7.0), (1.35, 1.35), section=(0.33, 0.5), stretch=(0.95, 1.2), run=True,
                  keep_out=0.3),
            layer(street_trees, 45, (0, 0.4), (1.1, 1.4), section=(0.62, 0.74)),
            layer(street_trees, 16, (0, 0.8), (1.2, 1.5), section=(0.74, 1.0)),
            # Roadside: street lamps, hydrants, planter boxes
            # 113.4: one lamp every 20 m, as many as the two layers before. The second one held street_lamp_02, which is
            # a wall lantern without a post and stood 1.7 m high on the pavement
            layer(ph("street_lamp_01"), 20, (0.3, 0.5), (1.0, 1.0), True),
            *off_site(mesh("fire_hydrant", "fire_hydrant"), 70, (0.5, 1), (1.0, 1.0)),
            layer(ph("planter_box_01"), 40, (2, 3), (1.5, 2.0), section=(0.0, 0.6)),
            # 78.1: the everyday street — litter bins, benches and planters along the sidewalks, a café terrace
            # beside the plaza, a roadworks site in the works district, covered cars, refuse bags and crates
            # among the factories. The kits (bin, bench, café set, car) are merged into one mesh each by
            # merge_gltf_parts.py; the fence is the complete panel of its kit, repeated into a run
            # 113.2: benches at the kerb, bins and planters behind them: the layers do not know each other, and a bin
            # stood in the middle of a bench
            *off_site(ph("metal_trash_can_merged"), 45, (1.35, 1.5), (1.0, 1.0)),
            *off_site(ph("modular_street_seating_merged"), 35, (0.35, 0.45), (1.0, 1.0), along=True),
            *off_site(ph("planter_box_02", "planter_box_03"), 30, (1.3, 1.5), (1.0, 1.0), along=True),
            layer(ph("outdoor_table_chair_set_01_merged"), 12, (0.2, 0.6), (1.0, 1.0), section=(0.283, 0.317)),
            # Roadworks site: the barriers stand in a closed row behind the street lamps, the chainlink run 1.7 m from
            # the kerb. Everything else at the kerb leaves the site out (off_site). Both steps match the piece length, so a row has no gaps
            layer(ph("concrete_road_barrier"), 1.55, (0.95, 1.0), (1.0, 1.0), along=True, run=True, section=ROADWORKS),
            layer(mesh("modular_chainlink_fence", "modular_chainlink_fence_double"), 1.92, (1.72, 1.82), (1.0, 1.0),
                  along=True, run=True, section=ROADWORKS),
            # Parked at the curb in front of the houses: the scatter offsets from the road edge by the piece's
            # depth (78.1), so a small offset lays the car's whole 1.8 m depth onto the slabs
            *off_site(ph("covered_car_merged"), 90, (0.15, 0.3), (1.0, 1.0), along=True, section=(0.62, 0.95)),
            *off_site(ph("trashbag"), 25, (1.0, 1.8), (1.0, 1.0), section=(0.62, 0.95)),
            # 113.2: in the works district, at the kerb and against the factory fronts. Only the one-piece crate: ph()
            # would strew the lids and latches of the wooden ones as pieces of their own
            *off_site(ph("plastic_crate_01"), 40, (1.2, 2.0), (1.0, 1.0), section=(0.62, 0.74)),
            layer(ph("plastic_crate_01"), 14, (4.5, 6), (1.0, 1.4), section=(0.62, 0.74)),
            # Skyline in the background
            layer(skyline, 60, (170, 550), (35, 50), True, stretch=(4.0, 10.0)),
            # 95.2: the front-yard strip of the residential district, between the kerb furniture (1–2 m) and
            # the house fronts (near edge 14.2 m): utility cabinets, bins, sacks and crates, planters, a bench at
            # the entrance, a dense low hedge and the odd tree. The offset stops at 5 m (rear edge ~12.8 m), so
            # even the wide utility cabinet keeps clear of the block fronts — a courtyard behind the facades
            # would stand inside a house every other time
            layer(ph("utility_box_01", "utility_box_02"), 45, (2.5, 5), (1.0, 1.0), section=(0.62, 0.95)),
            layer(ph("metal_trash_can_merged"), 60, (2.5, 4.5), (1.0, 1.0), section=(0.62, 0.95)),
            layer(ph("trashbag", "plastic_crate_01"), 22, (2.5, 5), (1.0, 1.0), section=(0.62, 0.95)),
            layer(ph("planter_box_02", "planter_box_03"), 34, (2.5, 4.5), (1.0, 1.0), section=(0.74, 0.95)),
            layer(ph("painted_wooden_bench"), 65, (2.5, 4), (1.0, 1.0), True, section=(0.74, 0.95)),
            # Ground cover skips the soft keep-out (herds, river banks) but not the hard one, which holds a
            # spectator group each: the hedge still thins out where the crowd stands, and shrub_02 (2 m) is
            # over the 1.5 m a low ground-cover piece may be
            layer(ph("shrub_02", "shrub_03", "shrub_04"), 9, (3, 5), (0.8, 1.2), section=(0.74, 0.95),
                  ground=True),
            # The trunk stands at 10–12.8 m, in front of the blocks; deeper and it stands in the closed row
            layer(ph("tree_small_02"), 45, (0.5, 2), (0.9, 1.3), section=(0.74, 0.95)),
            # 95.4: the three models of make_street_clutter.py, strewn `along=True`: they are built with their
            # long side along the front, and a quarter turn would push the playground's seesaw into a house.
            # Footprints start 5 cm behind the sidewalk edge (9.35 m) and reach 10.05 m (racks), 10.60 m
            # (containers) and 11.10 m (playground) from the middle: clear of the raised 2.3 m sidewalk (the
            # scatter lifts a piece by its pivot only, the verge behind it is 26 cm lower), just touching the
            # hedge band (near edge ~11 m) and far from the blocks (fronts 14.2 m)
            layer(clutter("bike_rack"), 110, (2.35, 2.6), (1.0, 1.0), along=True, section=(0.74, 0.95)),
            layer(clutter("dumpster"), 160, (2.35, 2.6), (1.0, 1.0), along=True, section=(0.62, 0.95)),
            layer(clutter("playground_corner"), 900, (2.35, 2.4), (1.0, 1.0), along=True, section=(0.74, 0.95)),
        ],
    )
    levels.save_current_level()


# 120.2 The Alps by kilometre along the ground (km_at) or fraction of the lap; side +1 is the right of the rider here.
# The valley village Oberwatt stands on the level left side of the valley road: (model, km before the start line, m to
# the middle). No house within 25 m of the arches at -1.29, -0.39 and 0
ALPS_VILLAGE = (
    ("village_a", -0.91, 13.0), ("village_b", -0.85, 16.0), ("farmhouse_b", -0.79, 14.0), ("village_c", -0.73, 13.0),
    ("church_corvara", -0.63, 26.0), ("village_a", -0.55, 15.0), ("hotel_small", -0.47, 17.0), ("village_b", -0.31, 13.0),
    ("village_c", -0.25, 16.0), ("farmhouse_c", -0.19, 14.0), ("village_a", -0.13, 13.0), ("farmhouse_a", -0.07, 18.0),
    # second row
    ("village_b", -0.82, 42.0), ("village_c", -0.69, 46.0), ("farmhouse_b", -0.51, 44.0), ("village_a", -0.27, 40.0),
    ("stadel_a", -0.21, 44.0), ("stadel_b", -0.11, 42.0),
    # details
    ("well", -0.59, 8.5), ("shrine", -0.99, 8.0), ("wood_stack", -0.775, 9.0),
)
ALPS_FENCES = ((-0.97, -1, 22.0, 6), (-0.09, -1, 30.0, 6))  # km before the start line, side, m, panels of 4 m
# The highest point of the lap as a fraction (build_alps checks it): the terraces are baked before a point can be asked
ALPS_SUMMIT = 0.4693
# Three alpine farms: fraction, side, m to the middle of the shelf, house, barn
# m beside the road: near enough to be seen over the verge (the shelf lies at most 9 m lower, FindTerraces)
ALPS_ALMS = ((0.170, -1, 30.0, "farmhouse_a", "stadel_a"), (0.263, 1, 30.0, "farmhouse_b", "stadel_b"),
             (0.310, 1, 30.0, "farmhouse_c", "stadel_a"))
ALPS_ALM_RADIUS = 16.0
# Rock cut into the uphill bank: the fraction, and which of the scans below. mountainside has 153 000 triangles, so twice
ALPS_ROCKS = ((0.035, 0), (0.078, 1), (0.115, 2), (0.155, 0), (0.195, 1), (0.235, 0), (0.285, 1), (0.335, 0), (0.385, 2),
              (0.425, 1), (0.56, 0), (0.68, 1), (0.80, 0))
# model, scale, m sunk into the ground: the big one is an open sheet, its back must not show from the leg above.
# rock_face_01 leans back at 45 degrees and would vanish in the bank, which is as steep
ALPS_ROCK_SCANS = (("rock_face_02", 3.2, 0.0), ("rock_face_02", 3.8, 0.0), ("mountainside", 0.9, 2.5))
ALPS_HERDS = (
    (0.006, -1, 24.0, 9.0, ("Cow", "Cow", "Cow", "Stag", "Cow")),
    (0.050, -1, 30.0, 11.0, ("Cow", "Cow", "Bull", "Cow", "Stag")),
    # at the farms
    (0.1695, -1, 25.0, 7.0, ("Cow",) * 4),
    (0.2625, 1, 25.0, 7.0, ("Cow", "Cow", "Bull", "Cow", "Cow")),
    (0.3095, 1, 25.0, 7.0, ("Cow",) * 4),
)


def build_alps():
    new_map("Alps")
    # High sun and thin haze: over kilometres, dense fog would paint the shaded slopes dark blue
    # 120.2: the light by name, unreal.Color's positional order is b, g, r, a
    environment(-52, 160, 9.0, unreal.Color(r=255, g=246, b=232, a=255), 0.0004, unreal.LinearColor(0.5, 0.58, 0.7, 1))
    grading(1.0, 1.05, (0.98, 1.0, 0.98), 0.0)
    conifers = ph("fir_tree_01", "pine_tree_01")
    r = road(
        seed=11,
        spectator_grade_pct=6.0,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        # 120.2: the crowd is dense at the finish of the climb, on the pass and in the village
        spectator_peaks=[unreal.Vector2D(0.235, 0.252), unreal.Vector2D(0.462, 0.480), unreal.Vector2D(0.955, 1.006)],
        bird_flocks=3,
        raptor_fractions=[0.31, 0.47],
        # Segments: climb on the middle part of the ascent, sprint on the valley road, lap from the start arch
        segments=[
            segment("Pass-KOM", unreal.WLSegmentKind.CLIMB, 0.10, 0.25),
            segment("Talsprint", unreal.WLSegmentKind.SPRINT, 0.95, 0.985),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        # Mountain pass: 960 m of climbing at 8 % in hairpins, back down on the mirrored side
        pass_road=True,
        pass_height_m=960.0,
        pass_grade_pct=8.0,
        branch=False,
        road_width_m=6.5,
        # 120.2: level ground to 5.5 m, past the shoulder, or the 2 m grid cuts it; the corridor stays narrow, because
        # two legs are 24 m apart at a hairpin and a wide transition would create steps between them
        flat_width_m=2.25,
        blend_width_m=7.0,
        hill_amplitude_m=4.0,  # the noise is strong between nearby legs; more would create steep bumps
        hill_scale_m=300.0,
        # 120.2: a low ring further out, so the real mountains of alps_backdrop stand over it
        mountain_height_m=700.0,
        mountain_start_m=700.0,
        slope_wave_m=5.0,
        slope_wave_scale_m=70.0,
        # The shelves of the pass square and the farms: fraction, m to the right, radius
        terraces=[unreal.Vector(ALPS_SUMMIT, -34.0, 26.0)] + [
            unreal.Vector(f, side * offset, ALPS_ALM_RADIUS) for f, side, offset, _, _ in ALPS_ALMS],
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Alps"),
        center_line=True,
        pass_furniture=True,
        roadside_walls=True,
        walls_near_bends_m=35.0,
        # The village is a place: no boards and no rails in it
        manhole_sections=[unreal.Vector2D(0.955, 1.0)],
        scatter_layers=[
            # 120.2 the height zones. Coniferous forest (trees 18-20 m) on the lower slope, sparser behind, thin up to
            # the tree line at 720 m; German forest only down in the valley
            layer(conifers, 4.0, (3, 60), (0.8, 1.2), height=(0.0, 480.0)),
            layer(conifers, 9.0, (3, 60), (0.8, 1.2), height=(480.0, 720.0)),
            layer(conifers, 7.0, (60, 300), (0.9, 1.3), height=(0.0, 480.0)),
            layer(conifers, 16.0, (60, 300), (0.9, 1.3), height=(480.0, 760.0)),
            layer(ph("pine_sapling_medium"), 10, (2, 40), (0.6, 1.0), height=(0.0, 720.0)),
            # Ground: young firs, grass, alpine flowers, rocks, stumps
            layer(ph("fir_sapling"), 2.5, (1, 25), (1.0, 2.0), ground=True, height=(0.0, 720.0)),
            alpine_grass(),
            layer([sella("alpenrose")], 8.0, (1, 15), (0.6, 1.0), ground=True, height=(500.0, 0.0)),
            layer([sella("gentian"), sella("autumn_crocus")], 6.0, (1, 12), (0.7, 1.0), ground=True),
            layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 15, (1, 60), (1.0, 3.0)),
            edge_stones("rock_moss_set_01", "boulder_01"),
            layer(ph("tree_stump_01", "dead_tree_trunk"), 30, (1, 40), (1.0, 1.4), height=(0.0, 720.0)),
            # Above the trees: rock walls, boulders and stones
            layer(ph("rock_face_01", "rock_face_02"), 45, (15, 200), (2.0, 3.5), height=(650.0, 0.0)),
            layer(ph("namaqualand_boulders_01"), 10, (2, 60), (1.5, 3.5), height=(680.0, 0.0)),
            layer(ph("namaqualand_stones_01"), 8, (0.5, 12), (1.5, 3.0), ground=True, height=(680.0, 0.0)),
        ] + alpine_rock() + alpine_meadow()
        + power_line((0.94, 1.0))[1:]  # the cabinets alone, the poles stand in power_line_placed
        + fab_forest(9.0, height=(0.0, 380.0)) + fab_big_tree(height=(0.0, 380.0)) + forest_floor(height=(0.0, 600.0)),
    )
    route = route_of(r)
    summit = summit_km(route)
    assert abs(summit - km_at(route, ALPS_SUMMIT)) < 0.01, "ALPS_SUMMIT is %.4f, the summit is at km %.3f of %.3f" % (
        ALPS_SUMMIT, summit, route["length_m"] / 1000.0)
    # Everything placed by hand, first as rows: the road has to know the clearings
    lap_km = route["length_m"] / 1000.0
    pieces = [(sella(m), lap_km + km, -1, off) for m, km, off in ALPS_VILLAGE]
    pieces.append((ph("painted_wooden_bench")[0], lap_km - 0.60, -1, 7.4))
    fences = [(lap_km + km, side, offset, panels) for km, side, offset, panels in ALPS_FENCES]
    clearings = []
    for f, side, offset, house, barn in ALPS_ALMS:
        km = km_at(route, f)
        pieces += [(sella(house), km, side, offset + 7.0), (sella(barn), km + 0.013, side, offset),
                   (sella("wood_stack"), km + 0.0075, side, offset + 7.0)]
        fences.append((km - 0.008, side, offset - 12.0, 5))
        clearings.append(clearing(route, km, side, offset, 18.0))
    pieces.append((sella("shrine"), km_at(route, 0.215), 1, 8.0))
    pieces += [(sella("mountain_hut"), summit + 0.014, -1, 31.0), (sella("cross"), summit + 0.035, -1, 46.0)]
    rocks = rock_faces(route)
    clearings += [clearing_of(route, km, side, offset, mesh) for mesh, km, side, offset in pieces]
    clearings += [clearing_of(route, km, side, offset, mesh, scale) for mesh, km, side, offset, scale, _ in rocks]
    # the gravel, and the car park with every place the lift station can take
    clearings += [clearing(route, summit, -1, 12.5, 12.5), clearing(route, summit - 0.045, -1, 38.0, 40.0)]
    place_pastures(r, ALPS_HERDS, clearings=clearings, road_signs=[
        road_sign(unreal.WLRoadSignKind.TOWN, route, lap_km - 1.03, "Oberwatt"),
        road_sign(unreal.WLRoadSignKind.PASS, route, summit - 0.04, "Wattjoch", "960 m"),
    ])
    for mesh, km, side, offset in pieces:
        place(route, km, side, offset, mesh)
    for km, side, offset, panels in fences:
        for i in range(panels):
            place(route, km + i * 0.004, side, offset, sella("fence"))
    for mesh, km, side, offset, scale, sink in rocks:
        # the scanned side of these models is glTF +Z (measured on their triangles), the back of a house
        rock = place(route, km, side, offset, mesh, scale=scale, turn=180.0)
        rock.add_actor_world_offset(unreal.Vector(0.0, 0.0, -sink * 100.0), False, False)
    count = place_wattjoch(route, summit)
    poles = power_line_placed(route, lap_km - 1.53, lap_km - 0.01)
    # The mountains of Zermatt round the map (make_sella_models.py), in map coordinates like the Sella backdrop
    backdrop = spawn(unreal.StaticMeshActor)
    backdrop.static_mesh_component.set_static_mesh(sella("alps_backdrop"))
    backdrop.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    backdrop.static_mesh_component.set_editor_property("cast_shadow", False)
    origin, extent = backdrop.get_actor_bounds(False)
    unreal.log("WL Alps backdrop: %.0f x %.0f km, %.0f..%.0f m" % (
        extent.x / 50000.0, extent.y / 50000.0, (origin.z - extent.z) / 100.0, (origin.z + extent.z) / 100.0))
    unreal.log("WL Alps places: %d houses and details, %d fence panels, %d rock faces, %d pieces on the pass at km %.2f, "
               "%d poles" % (
                   len(pieces), sum(f[3] for f in fences), len(rocks), count, summit, poles))
    levels.save_current_level()


def forest_floor(height):
    """120.2: fallen trunks and bushes of the German Forest kit; its meshes carry their materials already."""
    trunks = fab_mesh("German_Forest/Mesh/Trees/SM_LayingTrunk1", "German_Forest/Mesh/Trees/SM_LayingTrunk2")
    bushes = fab_mesh(*["German_Forest/Mesh/Bushes/SM_Bush%d" % i for i in (1, 2, 3)])
    return ([layer(trunks, 60.0, (4, 40), (0.9, 1.2), height=height)] if trunks else []) + (
        [layer(bushes, 25.0, (3, 40), (0.8, 1.2), height=height)] if bushes else [])


def summit_km(route):
    """120.2: the middle of the points within half a metre of the highest one."""
    top = max(p[2] for p in route["points"])
    high = [at for p, at in zip(route["points"], route["_along"]) if p[2] > top - 0.5]
    return (high[0] + high[-1]) / 2000.0


def rock_faces(route, world=None):
    """120.2: ALPS_ROCKS as (mesh, km, side, offset, scale, sink): on the side whose ground is higher 15 m out, the
    front 2.5 m behind the road edge. A place within 40 m of a hairpin's apex is left out."""
    out = []
    for fraction, scan in ALPS_ROCKS:
        km = km_at(route, fraction)
        a, b = road_frame(route, km - 0.05), road_frame(route, km + 0.05)
        if a[3] * b[3] + a[4] * b[4] < 0.0:  # the road turns back within 50 m either way
            unreal.log_warning("WL Alps rock face at %.3f left out: a hairpin" % fraction)
            continue
        p, nx, ny, _, _ = road_frame(route, km)
        side = max((1, -1), key=lambda s: ground(world, p.x + nx * s * 1500.0, p.y + ny * s * 1500.0, p.z))
        name, scale, sink = ALPS_ROCK_SCANS[scan]
        mesh = ph(name)[0]
        bounds = mesh.get_bounds()
        front = (bounds.origin.y + bounds.box_extent.y) * scale / 100.0  # +Y looks at the road after the half turn
        out.append((mesh, km, side, 3.25 + 2.5 + front, scale, sink))
    return out


def place_wattjoch(route, summit, world=None):
    """120.2: the pass square on the plateau left of the summit: gravel, car park, benches, motorbikes and the lift. The lift finds
    its own bearing, up to 45 degrees off the square one, so it starts 45 m before the summit: from there no bearing
    reaches the hut or the car park."""
    gravel, lot = sella("pass_ground"), sella("parking")
    # `level` is in cm of the model: about 20 cm over the highest ground, so no grass comes through
    terraces = [(place(route, summit, -1, 12.5, gravel, world, 0.85, level=-30.0), gravel, 0.85),
                (place(route, summit - 0.030, -1, 13.0, lot, world, level=-25.0), lot, 1.0)]
    bench = ph("painted_wooden_bench")[0]
    for km in (summit - 0.006, summit + 0.006):
        park(route, km, -1, 8.0, bench, 0.0, world, terraces)
    for i in range(3):
        park(route, summit - 0.0309 + i * 0.0009, -1, 14.8, sella("motorbike"), 90.0, world, terraces)
    return 7 + place_lift(route, summit - 0.045, 46.0, 3, 70.0, world)


def power_line_placed(route, start_km, end_km, world=None):
    """120.2: the power line of the Alps valley with its wires: a pole every 40 m on the right, every eighth with a
    transformer, and one power_span from pole to pole, stretched and pitched to fit."""
    plain, transformer = ph("pole_crossarm_merged")[0], ph("pole_transformer_merged")[0]
    wires = sella("power_span")
    scale, tops = 1.4, []
    for i in range(int((end_km - start_km) / 0.04) + 1):
        p, nx, ny, dx, dy = road_frame(route, start_km + i * 0.04)
        x, y = p.x + nx * 625.0, p.y + ny * 625.0
        mesh = transformer if i % 8 == 7 else plain
        z = ground(world, x, y, p.z) - 5.0
        pole = spawn(unreal.StaticMeshActor)
        pole.set_actor_scale3d(unreal.Vector(scale, scale, scale))
        pole.set_actor_location(unreal.Vector(x, y, z), False, False)
        # the crossarm lies along the model's X, across the road
        pole.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=math.degrees(math.atan2(ny, nx))), False)
        pole.static_mesh_component.set_static_mesh(mesh)
        # the wires end on the insulators, 5.85 m up the model, and hang 0.8 m over the pivot of power_span there
        tops.append((x, y, z + 585.0 * scale - 80.0))
    for (x0, y0, z0), (x1, y1, z1) in zip(tops, tops[1:]):
        run = math.hypot(x1 - x0, y1 - y0)
        span = spawn(unreal.StaticMeshActor)
        span.set_actor_scale3d(unreal.Vector(math.hypot(run, z1 - z0) / 4000.0, 1.0, 1.0))
        span.set_actor_location(unreal.Vector((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0), False, False)
        span.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=math.degrees(math.atan2(z1 - z0, run)),
                                              yaw=math.degrees(math.atan2(y1 - y0, x1 - x0))), False)
        span.static_mesh_component.set_static_mesh(wires)
    return len(tops)


def power_line(*sections, front_yaw=0.0):
    """87.5: a wooden power line on the right of the road, a pole every 40 m (the kit's poles are 6 m, scaled to
    8.4), and a street cabinet now and then at the kerb, both in the given sections of the lap.
    ponytail: no wires between the scattered poles; power_line_placed (Alps, 120.2) has them,
    and front_yaw=90 turns the arms across the road, as the wires of power_wires=True need them (121.4)."""
    poles = ph("pole_crossarm_merged", "pole_crossarm_merged", "pole_transformer_merged")
    boxes = ph("utility_box_01", "utility_box_02")
    out = []
    for section in sections:
        out.append(layer(poles, 40, (3.0, 3.0), (1.4, 1.4), section=section, along=True, run=True, branches=False,
                         one_side=True, front_yaw=front_yaw))
        out.append(layer(boxes, 250, (0.6, 1.2), (1.0, 1.0), section=section, along=True, branches=False))
    return out


# 122: the Stelvio. Kilometres of the recorded climb (24.84 km), side +1 is the right of the rider going up, metres off the
# road centre; every building stands on a level pad at the height of the road beside it
STELVIO_CLIMB_KM = 24.84293
STELVIO_LAP_KM = 2.0 * STELVIO_CLIMB_KM
STELVIO_PRAD = (0.10, 1.40)
STELVIO_TRAFOI = (7.56, 8.42)
STELVIO_SQUARE = (24.60, 24.843)
# model, km, side, offset, turn in degrees (0 = the front to the road)
STELVIO_HOUSES = (
    # Prad: farms with their barns, two houses, a chapel
    ("village_a", 0.14, -1, 12.0, 0), ("farmhouse_a", 0.22, 1, 20.0, 0), ("stadel_a", 0.236, 1, 29.0, 0),
    ("village_c", 0.36, -1, 12.0, 0), ("farmhouse_b", 0.50, -1, 22.0, 0), ("stadel_b", 0.516, -1, 31.0, 0),
    ("chapel", 0.62, -1, 10.0, 0), ("farmhouse_c", 0.78, 1, 24.0, 0), ("stadel_a", 0.796, 1, 33.0, 0),
    ("farmhouse_a", 1.02, -1, 20.0, 0), ("stadel_b", 1.036, -1, 29.0, 0), ("farmhouse_b", 1.32, -1, 24.0, 0),
    ("stadel_a", 1.336, -1, 33.0, 0),
    ("chapel", 3.20, -1, 10.0, 0),
    # Trafoi
    ("farmhouse_a", 7.62, 1, 13.0, 0), ("village_a", 7.68, -1, 12.0, 0), ("village_b", 7.74, 1, 12.5, 0),
    ("farmhouse_b", 7.80, -1, 14.0, 0), ("village_c", 7.86, 1, 11.5, 0), ("village_a", 7.91, -1, 12.0, 0),
    ("church_corvara", 8.00, 1, 24.0, 90), ("hotel_small", 8.02, -1, 17.0, 0), ("village_b", 8.10, -1, 12.0, 0),
    ("village_c", 8.16, 1, 12.0, 0), ("farmhouse_c", 8.22, -1, 14.0, 0), ("wood_restaurant", 8.28, 1, 14.0, 0),
    ("bus_stop", 7.945, 1, 8.0, 0),
    # on the way: the hotel of the Franzenshoehe and the hut above it, lookouts
    ("hotel_small", 14.05, -1, 20.0, 0), ("mountain_hut", 17.05, 1, 13.0, 0),
    ("parking", 9.70, 1, 11.5, 0), ("parking", 14.10, 1, 11.5, 0), ("parking", 20.60, 1, 11.5, 0),
)
STELVIO_DETAILS = (
    ("shrine", 7.585, -1, 8.5), ("wood_stack", 7.715, -1, 8.5), ("wood_stack", 7.885, 1, 8.0), ("wood_stack", 8.245, -1, 8.5),
    ("well", 0.30, -1, 8.5), ("cross", 3.27, -1, 9.0),
)
STELVIO_FENCES = ((7.53, 1, 22.0, 6), (8.33, 1, 26.0, 6), (8.31, -1, 22.0, 6))
STELVIO_PASS = {
    "aprons": ((24.805, 1, 12.5, 0.75), (24.775, -1, 11.5, 0.60), (24.725, -1, 12.0, 0.70)),
    "buildings": (
        ("hotel_big", 24.810, -1, 28.0), ("hotel_small", 24.750, -1, 36.0), ("mountain_hut", 24.735, 1, 17.0),
        ("souvenir_shop", 24.770, 1, 15.0), ("souvenir_shop", 24.750, -1, 14.0), ("rest_stop", 24.690, -1, 32.0)),
    "details": (("parking", 24.700, -1, 12.0),),
    "furniture": (
        ("painted_wooden_bench", 24.790, 1, 7.4), ("painted_wooden_bench", 24.822, 1, 7.4),
        ("painted_wooden_bench", 24.763, -1, 7.4), ("painted_wooden_bench", 24.738, -1, 7.4),
        ("metal_trash_can_merged", 24.815, 1, 6.6), ("metal_trash_can_merged", 24.766, -1, 6.6)),
    "people": (
        ("male", "stand", 24.801, 1, 9.5, None), ("female", "stand", 24.805, 1, 10.5, None), ("male", "eat", 24.803, 1, 12.5, None),
        ("female", "photo", 24.809, 1, 14.0, "ortler"), ("male", "photo", 24.807, 1, 15.0, "ortler"),
        ("male", "stand", 24.772, -1, 9.2, None), ("female", "eat", 24.776, -1, 10.4, None), ("male", "stand", 24.778, -1, 9.0, None),
        ("female", "stand", 24.722, -1, 9.6, None), ("male", "stand", 24.727, -1, 10.4, None),
        ("male", "rider", 24.6965, -1, 10.9, None), ("female", "rider", 24.7012, -1, 10.7, None)),
    "vehicles": (
        ("motorbike", 24.6955, -1, 13.8, 90), ("motorbike_blue", 24.6964, -1, 13.8, 90), ("motorbike_grey", 24.6973, -1, 13.8, 90),
        ("motorbike_blue", 24.7003, -1, 13.8, 90), ("motorbike", 24.7012, -1, 13.8, 90), ("motorbike_grey", 24.7021, -1, 13.8, 90),
        ("vehicle_sf_shvan", 24.7005, -1, 9.6, 0), ("vehicle_van", 24.725, -1, 15.0, 0)),
    "lifts": (),
}
# at the lookouts: model, km, side, offset, turn
STELVIO_PARKED = (("vehicle_van", 9.698, 1, 13.4, 0), ("vehicle_sf_shvan", 14.098, 1, 13.4, 0), ("vehicle_sf_compact", 20.602, 1, 13.4, 0),
                  ("motorbike", 20.5955, 1, 13.4, 90), ("motorbike_blue", 20.5966, 1, 13.4, 90))
# Brook on the valley side, 144 m a run: km and side; the offset is the same for all
STELVIO_BROOK_M = 26.0
STELVIO_BROOKS = ((1.64, -1), (3.10, -1), (3.244, -1), (3.95, -1))
# the three gentlest slopes above the wood, 10 to 25 %
STELVIO_HERDS = ((14.65, -1, 34.0, 9.0), (17.70, -1, 34.0, 9.0), (18.35, 1, 34.0, 9.0))


def build_stelvio():
    new_map("Stelvio")
    # The pass from the recorded tour: 24.9 km and 1 841 m of climbing, down the same road again. The point
    # list comes from Scripts/gpx_route.py; AWLRoad appends the way back and builds only the way up.
    path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()),
                        "Scripts", "stelvio_route.json")
    with open(path) as f:
        route = json.load(f)
    # 122: zone() takes its fractions of the lap, which runs the route twice
    route["length_m"], route["out_and_back"] = STELVIO_LAP_KM * 1000.0, True
    # x east, y north, z elevation — the file is in metres, the spline wants centimetres
    points = [unreal.Vector(x * 100.0, y * 100.0, z * 100.0) for x, y, z in route["points"]]
    unreal.log("WL Stelvio: %d shape points, %d hairpins" % (len(points), len(route["hairpins"])))
    # High sun and thin haze like the Alps: over kilometres, dense fog paints the shaded slopes dark blue
    # 122: the light by name, unreal.Color's positional order is b, g, r, a; and no green filter
    environment(-52, 160, 9.0, unreal.Color(r=255, g=246, b=232, a=255), 0.0004, unreal.LinearColor(0.5, 0.58, 0.7, 1))
    grading(1.0, 1.05, (0.98, 1.0, 0.94), 0.0)
    conifers, pale = ph("fir_tree_01", "pine_tree_01"), pale_rock()

    def section(km):
        return unreal.Vector2D(km[0] / STELVIO_LAP_KM, km[1] / STELVIO_LAP_KM)

    # 122: the height zones of the climb. The trees end at 2 200 m (km 18.5); behind 200 m the backdrop carries the forest
    top = (0.0, 2200.0)

    def wood(near, far, reach=60):
        return [
            layer(conifers, near, (3, reach), (0.8, 1.2), height=top),
            layer(conifers, far, (60, 200), (0.9, 1.3), height=top),
            layer(ph("pine_sapling_medium"), 10, (2, 40), (0.6, 1.0), height=top),
            layer(ph("fir_sapling"), 2.5, (1, 25), (1.0, 2.0), ground=True, height=top),
            layer(ph("tree_stump_01", "dead_tree_trunk"), 30, (1, 40), (1.0, 1.4), height=top),
        ]
    # the orchards of the Vinschgau: straight rows of low trees on the valley floor
    orchard = [layer(ph("tree_small_02"), 6.0, (o, o + 0.5), (1.5, 1.8), along=True, run=True, height=(0.0, 1000.0),
                     section=(0.3 / STELVIO_LAP_KM, 1.3 / STELVIO_LAP_KM)) for o in (14.0, 20.0, 26.0)]
    valley = [layer(conifers, 25.0, (30, 120), (0.8, 1.2)), layer(ph("shrub_03", "shrub_04"), 12.0, (3, 40), (2.0, 3.5), ground=True)]
    village = [layer(conifers, 25.0, (25, 60), (0.8, 1.2)), layer(conifers, 7.0, (60, 200), (0.9, 1.3))]
    scree = [
        layer(ph("rock_face_01", "rock_face_02"), 60, (15, 200), (0.8, 1.8), material=pale),
        layer(ph("namaqualand_boulders_01"), 14, (2, 60), (1.5, 3.5), material=pale),
        layer(ph("namaqualand_stones_01"), 8, (0.5, 12), (1.5, 3.0), ground=True, material=pale),
        layer([sella("snow_patch")], 120, (15, 200), (0.8, 1.4), height=(2550.0, 0.0)),
    ]
    zones = [
        zone(route, 0.0, 1.5, valley, fade_in=False),
        zone(route, 1.5, 7.5, wood(3.0, 7.0)),
        zone(route, 7.5, 8.5, village),
        zone(route, 8.5, 15.1, wood(3.0, 7.0)),
        zone(route, 15.1, 18.5, wood(6.0, 14.0)),
        zone(route, 18.5, STELVIO_CLIMB_KM, scree, fade_out=False),
    ]
    houses = [(sella(m), km, side, offset, turn) for m, km, side, offset, turn in STELVIO_HOUSES]
    pads = pass_pads(route, STELVIO_PASS) + [level_pad(route, km, side, offset, mesh, turn=turn) for mesh, km, side, offset, turn in houses]
    clearings = [clearing_of(route, km, side, offset, mesh) for mesh, km, side, offset, _ in houses]
    clearings += [clearing_of(route, km, side, offset, sella(m)) for m, km, side, offset in STELVIO_PASS["buildings"] + STELVIO_PASS["details"]]
    brook = [clearing(route, km + 0.072, side, STELVIO_BROOK_M, 0.0) for km, side in STELVIO_BROOKS]
    kinds = unreal.WLRoadSignKind
    r = road(
        seed=11,
        shape_points=points,
        shape_is_out_and_back=True,
        shape_road_half=0.5,
        # Segments: the KOM from the start of the hairpins (km 9.0 of the lap, just above Trafoi) to the
        # summit at the middle of the lap — 16 km and 1 350 m of climbing — and the lap from the start arch
        segments=[
            segment("Stelvio KOM", unreal.WLSegmentKind.CLIMB, 0.18, 0.5),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        spectator_grade_pct=6.0,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        # 122: the crowd stands at Trafoi, in the bends above it, below the tree line and at the pass, thin between
        spectator_peaks=[section(km) for km in ((7.6, 8.7), (12.1, 14.7), (17.9, 19.5), (23.1, 24.84))],
        bird_flocks=3,
        branch=False,
        road_width_m=6.5,
        # Narrow verge, wide transition: 8 m turned the 10-16 m offset between the smoothed road height and
        # the shelf into a 125-200 % wall below the edge (60.6), 25 m spreads it into an embankment
        # 122: 1.5 m instead of 1, or the 4 m grid of the ground cuts the shoulder into a sawtooth
        flat_width_m=1.5,
        blend_width_m=25.0,
        hill_amplitude_m=4.0,
        hill_scale_m=300.0,
        # The ground follows the course itself (TerrainHeight), so no separate mountain massif
        mountain_height_m=0.0,
        # 14 x 13 km of ground: 2 m would be 45 M vertices, 4 m a quarter of that
        landscape_quad_m=4.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Stelvio"),
        center_line=True,
        # 122: the signs of a pass: bends 48 to 1 with their height, towns, summit, kilometres
        pass_furniture=True,
        hairpin_signs=[hairpin(h, points, detail="%d m") for h in route["hairpins"]],
        sticker_material=unreal.load_asset("/Game/Materials/MI_Pass_Stickers"),
        road_signs=[
            road_sign(kinds.TOWN, route, 0.35, "Prad"),
            road_sign(kinds.INFO, route, 0.70, "Stilfser Joch", "24,8 km / 1841 hm / 48 Kehren"),
            road_sign(kinds.DIRECTION, route, 1.20, "Stilfser Joch", "Trafoi / Bormio"),
            road_sign(kinds.TOWN, route, 7.55, "Trafoi"),
            road_sign(kinds.PASS, route, 24.80, "Passo dello Stelvio", "2751 m"),
        ],
        # 122: stone parapets from km 13 on, steel only over a real drop
        roadside_walls=True,
        stone_edge_from_fraction=13.0 / STELVIO_LAP_KM,
        manhole_sections=[section(km) for km in (STELVIO_PRAD, STELVIO_TRAFOI, STELVIO_SQUARE)],
        power_wires=True,
        level_pads=pads,
        clearings=clearings,
        stream_spots=[unreal.Vector(c.x, c.y, track_point(route, km + 0.072).z) for c, (km, _) in zip(brook, STELVIO_BROOKS)],
        scatter_layers=[
            alpine_grass(),
            layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 15, (1, 60), (1.0, 3.0), height=(0.0, 2300.0)),
            edge_stones("rock_moss_set_01", "boulder_01"),
        ] + alpine_meadow(flower_top=1700.0) + orchard
        + power_line((0.3 / STELVIO_LAP_KM, 1.4 / STELVIO_LAP_KM), front_yaw=90.0),
        roadside_zones=zones,
        # 122: the real ground
        **relief("stelvio"),
    )
    lookouts = []
    for mesh, km, side, offset, turn in houses:
        # a lookout is a terrace like the car parks of the passes
        if mesh.get_name() == "parking":
            lookouts.append((place(route, km, side, offset, mesh, level=0.0), mesh, 1.0))
        else:
            place(route, km, side, offset, mesh, turn=turn)
    for model, km, side, offset in STELVIO_DETAILS:
        place(route, km, side, offset, sella(model))
    for km, side, offset, panels in STELVIO_FENCES:
        for i in range(panels):
            place(route, km + i * 0.004, side, offset, sella("fence"))
    print_on(place(route, 24.838, 1, 9.0, sella("cima_coppi")), "MI_Pass_Coppi", (1.1, 0.28), 125.0, 17.0)
    print_on(place(route, 0.12, 1, 6.5, sella("end_stone")), "MI_Pass_Start", (0.8, 0.2), 70.0, 19.0)
    for model, km, side, offset, turn in STELVIO_PARKED:
        park(route, km, side, offset, vehicle_mesh(model), turn, terraces=lookouts)
    squares = place_pass(route, STELVIO_PASS, label="Stelvio")
    courses = sum(place_course(route, km, side, STELVIO_BROOK_M, sella("stream"), 12) for km, side in STELVIO_BROOKS)
    place_pastures(r, [(fraction_at(r, route, km), side, offset, radius, ("Cow", "Cow", "Bull", "Cow", "Cow"))
                       for km, side, offset, radius in STELVIO_HERDS], clearings=clearings)
    spawn_backdrops("Stelvio", "stelvio_backdrop_near", "stelvio_backdrop")
    unreal.log("WL Stelvio places: %d houses, %d details, %d pieces on the pass, %d pieces of the brook, %d level pads" % (
        len(houses), len(STELVIO_DETAILS), squares, courses, len(pads)))
    levels.save_current_level()


# 72.5: the four places of the ring with the houses of the object list (items 17-52), at the kilometres of
# the concept's table, moved to the cleaned lap's scale in 74.5. Every house is (km, side, metres off the
# road centre), side +1 = left of the direction of travel. The rows stand dense enough to read as a place
# and begin below the descents, so a fast descent stays clear; the village house models take turns along
# the row.
# The kilometres of all SELLA_ tables and of build_sella count along the 74.5 lap: its pass tops and its length
SELLA_MARK_PASSES_KM = (5.30, 16.04, 31.06, 43.65)
SELLA_MARK_LAP_KM = 49.7958
SELLA_PLACES = (
    ("Plan de Gralba", 8, ((9.34, 1, 11.0), (9.42, -1, 10.5), (9.54, 1, 14.0), (9.64, -1, 12.5),
                           (9.88, 1, 10.0), (9.98, -1, 13.5), (10.14, 1, 11.5), (10.26, -1, 10.0))),
    ("Colfosco", 9, ((22.28, -1, 10.5), (22.38, 1, 14.0), (22.68, -1, 12.5), (22.80, 1, 10.0),
                     (22.86, -1, 14.0), (23.12, 1, 11.5), (23.22, -1, 10.0), (23.28, 1, 15.0),
                     (23.45, -1, 12.0))),
    ("Corvara", 10, ((23.87, -1, 10.5), (23.97, 1, 14.0), (24.09, -1, 12.0), (24.29, 1, 9.5),
                     (24.39, -1, 14.5), (24.49, 1, 11.0), (24.60, -1, 10.0), (24.68, 1, 14.0),
                     (24.78, -1, 13.0), (24.88, 1, 10.5))),
    ("Arabba", 9, ((33.54, -1, 10.5), (33.61, 1, 13.5), (33.77, -1, 11.0), (33.88, 1, 15.0),
                   (33.99, -1, 12.5), (34.15, 1, 10.0), (34.29, -1, 14.0), (34.43, 1, 12.0),
                   (34.59, -1, 10.5))),
)
SELLA_HOUSES = ("village_a", "village_b", "village_c", "farmhouse_b", "village_a", "farmhouse_c")

# The big buildings of the places (72.4), each at the mark the concept gives it: the chapel on the road into
# Plan de Gralba, the ski rental at the entrance of Colfosco, the arcade house in its street row opposite
# the apartment house, and in Corvara the block beside the church above the middle of the village.
SELLA_LANDMARKS = (
    ("chapel", 9.76, 1, 8.5),
    ("ski_rental", 22.52, -1, 11.5),
    ("arcade_house", 22.98, 1, 10.8),
    ("apartment_colfosco", 23.38, -1, 13.0),
    ("church_corvara", 24.21, 1, 17.0),
    ("block_corvara", 24.52, 1, 12.5),
)

# Farmhouses and barns (items 6 and 7) in the meadows between the places, a barn behind each house.
SELLA_FARMS = (
    (6.65, 1, 32.0, "farmhouse_a", "stadel_a"),
    (7.85, -1, 45.0, "farmhouse_c", "stadel_b"),
    # 122: at 21.60 a corner of the house stood 1.2 m from the middle of its own bend, which clear_of_other_legs does not see
    (21.85, 1, 26.0, "farmhouse_b", "stadel_a"),
    (25.98, -1, 34.0, "farmhouse_a", "stadel_b"),
    (26.65, 1, 34.0, "farmhouse_c", "stadel_a"),
    (32.08, 1, 40.0, "farmhouse_b", "stadel_b"),
    (35.88, -1, 36.0, "farmhouse_a", "stadel_a"),
)

# The details of the courtyards and the roadside (items 12-16 of 5.1, 15 and 16 of 5.3): the well at three
# village edges, the churn by the stable doors, the shelter of the valley stop, the wayside shrines at the
# entrances and the crosses at the meadow edges.
SELLA_DETAILS = (
    ("well", 10.30, 1, 7.5),
    ("well", 23.91, -1, 8.0),
    ("well", 34.65, 1, 7.5),
    ("milk_churn", 9.56, 1, 6.0),
    ("milk_churn", 22.82, 1, 5.5),
    ("milk_churn", 24.11, -1, 5.5),
    ("milk_churn", 24.45, 1, 8.0),
    ("milk_churn", 24.80, -1, 6.0),
    ("milk_churn", 34.31, -1, 6.0),
    ("bus_stop", 34.07, 1, 8.0),
    ("shrine", 9.24, 1, 9.0),
    ("shrine", 23.74, -1, 9.0),
    ("shrine", 34.80, 1, 8.5),
    ("cross", 8.10, -1, 22.0),
    ("cross", 26.46, 1, 26.0),
    ("cross", 35.33, -1, 18.0),
    ("wood_stack", 10.04, -1, 8.5),
    ("wood_stack", 24.14, 1, 8.0),
    ("wood_stack", 34.45, -1, 8.0),
)

# 73.2 The water courses of section 5.5, each at its kilometre with the side (+1 left of the direction of
# travel, -1 right) and the distance off the road centre, and in pieces of 12 m: the brook of the Val
# Gardena descent, the brook at the Pordoi and the dry bed there. A course follows the slope, so it may
# sit in a dip; the pieces tilt by the grade between their two ends (place_course)
SELLA_COURSES = (
    (6.95, -1, 26.0, "stream", 6),
    (41.77, 1, 24.0, "stream", 5),
    (42.84, -1, 18.0, "dry_bed", 4),
)

# 76.4 The summits the photographers of the pass squares aim at (SELLA_PASS_PEOPLE), in map metres. Since
# 76.4 the far ground is the real relief around the ring (make_sella_models.build_backdrop, one actor at the
# origin), so the groups stand where they really are: Piz Boe for the Sella group, the Sassolungo and the
# Sass Pordoi, converted from their latitude and longitude like the GPX track (Scripts/dem.py).
SELLA_SUMMITS = (
    ("sella_group", 9691.0, 5577.0),
    ("sassolungo", 2279.0, 7089.0),
    ("pordoi_ridge", 8468.0, 4421.0),
    ("ortler", -4050.0, -12350.0),  # 122: on the Stelvio map
)
# 74.3 (measured on the built backdrops of 73.3, which 76.4 replaced) The sight axes from the pass squares to
# their group, measured on the built map with the eye 1.6 m
# over the square, and the summit and foot of the backdrop as its bounding box gives them: Sella -> Sella
# group 5.0 km, summit 10 deg over the horizon; Gardena -> Sella group 3.8 km, 15 deg; Plan de Gralba
# (km 7.75, the road there; no pass square) -> Sassolungo 3.3 km, 18 deg; Pordoi -> Pordoi ridge 2.0 km,
# 19 deg. The terrain never rises over the line eye -> summit (0 blocked samples at 25 m spacing on every
# axis). Scanned are the placed actors and the components of the road, the gate posts and beams included.
# What stands over the horizon inside the wedges (half widths 15 to 46 deg): at the Sella one spectator 5 m
# off (2 deg) and two sign cubes 26 m off (0.5 deg), at the Gardena two sign cubes 8 m off (6 deg) and two
# spectators 1.5 and 4 m off (5 and 2 deg), at the Campolongo, which the examples do not name and which has
# no naming group of its own, thirteen pines and firs 38 to 120 m off and up to 8 deg high, with one
# sapling and one fir near the middle of the wedge, and one spectator 3 m off. Pordoi and Gralba carry
# nothing. At the Sella the red KOM finish gate stands on the road 13 m from the near square and 22 deg
# over the horizon, 29 deg beside the axis against a half width of 20 deg, so it is outside the wedge; the
# axis picture is taken from the road at that gate and aims 17 deg beside the group, which puts the gate
# beside it instead of over it. Nothing here had to move; the four pictures of the step are shot with
# `-wlpostcard -wlarm=<cm> -wlarmyaw=<deg> -wlarmpitch=<deg>` (commands in the private review log), the fifth,
# Campolongo, with the same recipe; that one is no axis of the card (no naming group of its own) and its
# picture keeps the group behind the sapling and the fir.

# Fence panels along the meadows (item 15 of 5.3): first panel, side, metres off the road, panel count.
# They follow the curve because each panel is turned to the road where it stands.
SELLA_FENCES = (
    (7.77, -1, 26.0, 6),
    (9.36, 1, 20.0, 6),
    (25.69, -1, 21.0, 7),
    (31.91, 1, 22.0, 6),
)

# 74.1 The four pass squares, at the summit kilometres of the point list (5.33 Sella, 16.07 Gardena,
# 31.12 Campolongo, 43.72 Pordoi). The gravel aprons first: (km, side, metres off the road, scale). The
# kerb of the model lies on its roadside edge, which `place` turns to the road. The scale keeps it off the
# carriageway: the slab is 14 m deep across the road, so its roadside edge lies at offset - 7.125 * scale,
# which has to stay beyond the shoulder. On the straights that leaves 7.0-7.3 m to the centre, on the curves
# of the recorded track only 5.5 m (Gardena), still outside the 4.25 m road and verge. At scale 1.1 the first
# try lay over the left lane. Both the apron and the car parks are terraces (level=0): the shoulder of a
# pass falls at up to 35 %, so the paving has to stand on its highest corner with the stone base of the model
# going down the slope — on the lowest corner most of the slab vanished into the hillside.
SELLA_APRONS = (
    (5.33, 1, 12.5, 0.75),
    (5.26, -1, 11.0, 0.55),
    (16.07, 1, 12.0, 0.70),
    (31.12, 1, 11.5, 0.60),
    (31.20, -1, 11.0, 0.55),
    (43.72, 1, 13.0, 0.85),
    (43.80, -1, 11.0, 0.55),
)
# The pass buildings (72.3 built them) at the places section 5.3 gives them: the big hotel at Sella and
# Pordoi, the small one at Gardena and Campolongo, the hut at three passes, the souvenir shop at Sella and
# Pordoi, the rest stop at the Pordoi; the lift stations come with the lift lines below.
SELLA_PASS_BUILDINGS = (
    ("hotel_big", 5.16, 1, 27.0),
    ("mountain_hut", 5.37, 1, 17.0),
    ("souvenir_shop", 5.50, 1, 15.0),
    ("hotel_small", 15.95, 1, 30.0),
    ("village_a", 16.11, -1, 12.5),
    ("mountain_hut", 16.21, -1, 21.0),
    ("hotel_small", 31.05, 1, 24.0),
    ("wood_restaurant", 31.26, -1, 16.0),
    ("hotel_big", 43.58, 1, 28.0),
    ("mountain_hut", 43.64, -1, 17.0),
    ("souvenir_shop", 43.80, 1, 16.0),
    ("rest_stop", 43.94, 1, 30.0),
)
# The car parks of Sella and Campolongo (item 15 of 5.1) and the Coppi monument at the Pordoi (item 12 of
# 5.2): (model, km, side, metres off the road)
SELLA_PASS_DETAILS = (
    ("parking", 5.42, 1, 12.0),
    # 74.1: at 32.16 the near corner of the lot reached 3.1 m to the centreline, 17 cm inside the asphalt
    # where the recorded track loops at the summit; 32.19 kept 8 m to the centre. The mark is 31.09 since
    # 74.5 moved the table to the cleaned lap's scale
    ("parking", 31.09, 1, 12.0),
    ("coppi", 43.66, -1, 6.5),  # 122: at the road, not behind the photographers
)
# Benches and bins at every square, on the gravel shoulder beside the road rather than on the paving, the
# Poly Haven street kit the city already uses
SELLA_PASS_FURNITURE = (
    ("painted_wooden_bench", 5.24, 1, 7.4),
    ("painted_wooden_bench", 5.42, 1, 7.4),
    ("metal_trash_can_merged", 5.29, 1, 6.6),
    ("painted_wooden_bench", 16.01, -1, 7.2),
    # 74.1: the Gardena bin stood at 16.74 km, where the recorded track's 6 m summit loop turns the road
    # frame across itself — 6.6 m off that frame is the carriageway. 16.63 km was on the straight leg; on
    # the cleaned lap (74.5) they are 16.11 and 16.00 km
    ("metal_trash_can_merged", 16.00, -1, 6.6),
    ("painted_wooden_bench", 31.04, 1, 7.2),
    ("painted_wooden_bench", 31.22, -1, 7.2),
    ("metal_trash_can_merged", 31.14, 1, 6.6),
    ("painted_wooden_bench", 43.60, -1, 7.4),
    ("painted_wooden_bench", 43.84, 1, 7.4),
    ("metal_trash_can_merged", 43.70, 1, 6.6),
)
# 74.2 The people on the pass squares (concept 5.6, items 1 and 2): standing onlookers, eaters and
# photographers, all from /Game/People (42.1). One line each: man or woman (pass_cast picks the figure), activity, km,
# side, metres off the road, and where they look — None at the road, "away" away from it (the side the
# Coppi monument stands on at the Pordoi) or the name of a summit of SELLA_SUMMITS. The pack has no pose
# for eating or photographing, so both wear the hold pose (hands in front of the chest) and the sandwich or
# the camera in those hands tells them apart. The spots keep clear of SELLA_PASS_FURNITURE and of the loops
# the recorded track runs at the Gardena summit (16.106-16.115 km), where the road frame turns across.
SELLA_PASS_PEOPLE = (
    # The aprons are 20 x 14 m before the scale of SELLA_APRONS, so the figures stand within their paving:
    # a few metres along the road of the apron's kilometre and inside its roadside kerb. Sella: the square
    # on both aprons, the photographers turned to the Sella group
    ("male", "stand", 5.322, 1, 9.5, None),
    ("female", "stand", 5.326, 1, 11.5, None),
    ("female", "stand", 5.330, 1, 9.0, None),
    ("male", "stand", 5.257, -1, 8.6, None),
    ("male", "eat", 5.328, 1, 13.0, None),
    ("male", "photo", 5.259, -1, 10.5, "sella_group"),
    ("female", "photo", 5.263, -1, 12.0, "sella_group"),
    # Gardena: the square on the left apron, an eater at the bench on the right
    ("male", "stand", 16.068, 1, 9.0, None),
    ("female", "stand", 16.072, 1, 10.5, None),
    ("male", "stand", 16.076, 1, 8.5, None),
    ("female", "eat", 16.070, 1, 12.5, None),
    ("male", "eat", 16.014, -1, 8.8, None),
    ("male", "photo", 16.075, 1, 14.5, "sella_group"),
    # Campolongo: on the car park and both aprons, the photographer on the side of the peaks
    ("female", "stand", 31.088, 1, 10.0, None),
    ("male", "stand", 31.116, 1, 9.2, None),
    ("female", "stand", 31.121, 1, 11.5, None),
    ("male", "eat", 31.119, 1, 13.5, None),
    ("female", "eat", 31.200, -1, 9.0, None),
    ("male", "photo", 31.196, -1, 12.0, "sella_group"),
    # Pordoi: on the left apron and the right one, an eater at the bench, two beside the Coppi monument, and one who
    # photographs the Pordoi ridge from the left apron
    ("male", "stand", 43.716, 1, 9.0, None),
    ("male", "stand", 43.721, 1, 10.5, None),
    ("female", "stand", 43.725, 1, 9.2, None),
    ("male", "stand", 43.798, -1, 10.0, None),
    ("female", "eat", 43.722, 1, 12.5, None),
    ("male", "eat", 43.601, -1, 8.8, None),
    ("male", "photo", 43.655, -1, 7.8, "pordoi_ridge"),
    ("female", "stand", 43.6655, -1, 7.4, None),
    ("male", "photo", 43.718, 1, 14.0, "pordoi_ridge"),
    # 75.2: the motorcyclists beside their bikes (SELLA_VEHICLES), the helmet in both hands: two on the
    # Sella car park, one each at the Gardena and on the right Pordoi apron
    ("male", "rider", 5.4138, 1, 10.6, None),
    ("female", "rider", 5.4153, 1, 10.3, None),
    ("male", "rider", 16.0670, 1, 12.6, None),
    ("male", "rider", 43.8022, -1, 10.3, None),
) + tuple(
    # 122: four at each food stop of the car-free day, two at the table, two with their backs to it
    (sex, "eat", km + along, 1, 6.7, look) for km in (5.290, 16.030, 31.160, 43.760)
    for sex, along, look in (("male", -0.0015, "away"), ("female", -0.0005, None), ("male", 0.0006, None), ("female", 0.0016, "away")))
# 122: the food stops themselves: km, side, metres off the road
SELLA_FOOD = ((5.290, 1, 9.3), (16.030, 1, 9.3), (31.160, 1, 9.3), (43.760, 1, 9.3))
# 122: a banner over the road where it enters each of the four places
SELLA_BANNERS = (9.17, 22.17, 23.72, 33.38)
# 122: flags of the passes: a row at the hut of the Gardena, a field of nine at the Campolongo
SELLA_FLAGS = tuple((16.183 + 0.006 * i, -1, 10.5) for i in range(4)) + tuple(
    (31.176 + 0.007 * i, 1, 10.5 + 5.0 * k) for i in range(3) for k in range(3))
SELLA_TERRACE = (5.46, 16.0)  # km and metres off the road of the view deck, on the side of the Sassolungo
PEOPLE_POSES = {"stand": "stand", "eat": "hold", "photo": "hold", "rider": "hold"}
PEOPLE_PROPS = {"eat": "snack", "photo": "camera", "rider": "helmet"}
# 75.2 The vehicles of the pass squares (concept 5.6, items 3, 6 and 7): model, km, side, metres off the road
# and the turn on the spot (0 along the road, 90 across it). The car parks are 14 x 8 m with five bays on their
# far side (12-16 m off the road at offset 12) and the lane on the near one; the bays are 2.6 m apart, 1 m of
# km is 1 m along the road. The motorbikes stand across in a bay, three to a bay; a van takes the lane
# of the Sella lot and the bays of the Campolongo one, along the road; the coach (the city pack's bus) waits on
# the far strip of the big Pordoi apron, behind the photographer. None of them stands in a row of
# SELLA_PASS_PEOPLE.
# 122: six motorbikes in three paints instead of fourteen red ones, vans instead of the built camper
SELLA_VEHICLES = (
    # 0.9 m apart: the bars are 0.80 m wide
    ("motorbike", 5.4139, 1, 13.8, 90),
    ("motorbike_blue", 5.4148, 1, 13.8, 90),
    ("motorbike_grey", 5.4157, 1, 13.8, 90),
    ("vehicle_sf_shvan", 5.4210, 1, 9.6, 0),
    ("motorbike", 16.0644, 1, 14.8, 90),
    ("motorbike_blue", 16.0653, 1, 14.8, 90),
    ("vehicle_van", 31.0930, 1, 13.6, 0),
    ("bus", 43.7200, 1, 17.3, 0),
    ("motorbike_grey", 43.8030, -1, 12.5, 90),
)
# 75.3, 122: the herds of the pastures above 1 600 m: km, side, metres off the road to the middle of the herd, its radius in
# metres, and the animals: grazing cows of the Quaternius pack. The cows graze the open slopes of the Sella descent above
# the tree line (2 160 and 2 000 m) and the Campolongo meadows (1 790 m). The built sheep, goats and dog are gone
SELLA_HERDS = (
    (6.30, 1, 45.0, 14.0, ("Cow", "Cow", "Bull", "Cow", "Cow", "Cow")),
    (8.10, -1, 40.0, 12.0, ("Cow",) * 4),
    # 32.40 left: at 32.10 right the Arabba hairpin brought the road at 32.00 under one cow and the Stadel of
    # the farm at 32.08 over another (review of 75.3)
    (32.40, -1, 38.0, 12.0, ("Cow", "Cow", "Bull", "Cow", "Cow")),
)
# 75.3 The jackdaws circle over the rock walls above the tree line: the Sella top, the Gardena top and the last
# stretch of the Pordoi (the scree zones of build_sella), in km of the recorded lap
SELLA_BIRDS_KM = (3.90, 17.20, 42.30)
# The lift lines: (km, metres off the road of the station on the square, pylon count, spacing between
# them). The direction is measured in place_lift — a lift has to run up the slope, not into it. Line length
# is the station offset plus one spacing per pylon plus one more to the far station (about 250-300 m).
SELLA_LIFTS = (
    (5.54, 22.0, 4, 55.0),
    (16.13, 22.0, 3, 60.0),
    (43.62, 24.0, 4, 55.0),
)
SELLA_PASS = {"aprons": SELLA_APRONS, "buildings": SELLA_PASS_BUILDINGS, "details": SELLA_PASS_DETAILS, "furniture": SELLA_PASS_FURNITURE,
              "people": SELLA_PASS_PEOPLE, "vehicles": SELLA_VEHICLES, "lifts": SELLA_LIFTS}  # 122: for place_pass
# 122: with WL_HILLSIDE_TEST=1 two kilometres of the Pordoi climb (km 40.5 to 42.5) lie on the real hillside (dem.PORDOI_TEST),
# to compare it with the old ground; off in the map that is played. The backdrop has its own near part for it
HILLSIDE_TEST = os.environ.get("WL_HILLSIDE_TEST") == "1"
# The cable masts of the two stations as build_pass stands them: (metres to the side, metres behind the
# centre of the station). The cables end on their tops, so these two numbers have to follow that builder.
STATION_MASTS = {
    "summit_station": (2.25, 4.7),
    "valley_station": (3.0, 5.2),
}


def place_course(route, km, side, offset, mesh, pieces, length_m=12.0, world=None):
    """73.2 A water course beside the road, laid piece by piece from `km`: every piece takes its end height
    from the ground under its two ends and tilts by that grade, so the ribbon follows the slope instead of
    stepping down it the way level pieces of the fence runs do."""
    z_first = z_last = 0.0
    for i in range(pieces):
        # Each end takes the road normal where it stands, not the chord's: on a curve the chord's normal
        # points off the road, and neighbouring pieces then tear apart at the joint
        ends = []
        for k in (km + i * length_m / 1000.0, km + (i + 1) * length_m / 1000.0):
            p = track_point(route, k)
            a, b = track_point(route, k - 0.005), track_point(route, k + 0.005)
            dx, dy = b.x - a.x, b.y - a.y
            n = math.hypot(dx, dy) or 1.0
            nx, ny = -dy / n, dx / n  # left of the direction of travel
            ends.append((p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0, p.z, nx, ny))
        (x0, y0, za, nx0, ny0), (x1, y1, zb, nx1, ny1) = ends
        length = math.hypot(x1 - x0, y1 - y0) or 1.0
        # Both ends are probed at their two edges as well: on a cross slope the downhill edge would show a
        # gap under a ribbon that is laid level across
        half = 120.0
        z0 = min(ground(world, x0 + nx0 * half, y0 + ny0 * half, za),
                 ground(world, x0, y0, za),
                 ground(world, x0 - nx0 * half, y0 - ny0 * half, za))
        z1 = min(ground(world, x1 + nx1 * half, y1 + ny1 * half, zb),
                 ground(world, x1, y1, zb),
                 ground(world, x1 - nx1 * half, y1 - ny1 * half, zb))
        if i == 0:
            z_first = z0
        z_last = z1
        actor = spawn(unreal.StaticMeshActor)
        actor.set_actor_location(
            unreal.Vector((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0 - 8.0), False, False)
        # pitch lifts the model's +X, which yaw has turned onto the direction of travel: positive pitch is
        # the climb, so a course running uphill follows the ground. X stretches onto the end distance, so
        # the pieces butt together instead of leaving a gap wherever the road curves
        actor.set_actor_scale3d(unreal.Vector(length / (length_m * 100.0), 1.0, 1.0))
        actor.set_actor_rotation(unreal.Rotator(roll=0.0,
                                               pitch=math.degrees(math.atan2(z1 - z0, length)),
                                               yaw=math.degrees(math.atan2(y1 - y0, x1 - x0))), False)
        actor.static_mesh_component.set_static_mesh(mesh)
    if pieces:
        unreal.log("WL water course: %.2f km %s, %.2f m off the road, ground %.2f -> %.2f m over %d pieces" % (
            km, "left" if side > 0 else "right", offset, z_first / 100.0, z_last / 100.0, pieces))
    return pieces


def place_lift(route, km, offset, pylons, spacing, world=None, cables=None, avoid=()):
    """74.1: a lift line from a pass square up the ridge — the station beside the road, `pylons` masts and the
    far station at the top, the two cables of the line stretched over them. The direction of the line is
    measured, not declared: the ground around a pass square falls away on every side (measured on the built
    map, all four summits are local crests), so the line takes the bearing on which the ground drops least —
    the shoulder of the saddle. Bearings along the road are skipped and so is every line that would come
    within 12 m of the track (at the Sella switchback the highest shoulder ran the first mast into the verge
    and both cables over the asphalt); the near station stands at the pass, the far one down the shoulder.
    A lift whose shoulder lies below the pass runs downhill from it — the station at the pass is then the
    summit station, the far one the valley station. 122: the points of both cables join the list `cables`, the second one
    backwards, as the cabins run (AWLRoad::CableLines). No bearing whose station would stand in one of the circles `avoid`
    ((x, y, radius) in m), the houses of the square."""
    p, _, _, rx, ry = road_frame(route, km)
    far = offset + spacing * (pylons + 1)
    # distance of the line from the recorded track, in cm: the point list is in metres, the map in cm. The
    # track is measured against its segments, not its points — a line crossing between two points 32 m apart
    # would keep 16 m to both and slip through
    track_pts = [(x * 100.0, y * 100.0) for x, y, _ in route["points"]]
    road_segments = list(zip(track_pts, track_pts[1:]))
    clearance = 1200.0

    def clear_line(px, py, ux, uy):
        """Smallest distance from the line's stations and masts to the track, cm."""
        best = float("inf")
        # from the near station (offset out) to the far one; the road beside the station is 22 m off. 5 m
        # steps, not 25: a crossing up to 12.5 m from a sample passed the 12 m test between two samples
        for t in range(int(offset), int(far) + 1, 5):
            x, y = px + ux * t * 100.0, py + uy * t * 100.0
            for (ax, ay), (bx, by) in road_segments:
                ex, ey = bx - ax, by - ay
                seg = ex * ex + ey * ey
                f = 0.0 if seg <= 0.0 else max(0.0, min(1.0, ((x - ax) * ex + (y - ay) * ey) / seg))
                dx, dy = x - (ax + ex * f), y - (ay + ey * f)
                best = min(best, dx * dx + dy * dy)
                if best < clearance * clearance:
                    return best
        return best

    bearings = []
    for i in range(24):
        angle = math.radians(i * 15.0)
        ux, uy = math.cos(angle), math.sin(angle)
        if abs(ux * rx + uy * ry) > 0.7:  # along the road, not up its shoulder
            continue
        if clear_line(p.x, p.y, ux, uy) < clearance * clearance:
            continue
        if any(math.hypot(p.x / 100.0 + ux * offset - x, p.y / 100.0 + uy * offset - y) < reach + 8.0 for x, y, reach in avoid):
            continue
        # a miss has no landscape under the far end: the seed height would be the highest value and win the
        # max below (found in review of 74.1). The span matches the far station's own ground probe
        top = ground_hit(world, p.x + ux * far * 100.0, p.y + uy * far * 100.0, p.z, 30000.0)
        if top is not None:
            bearings.append((top, ux, uy))
    assert bearings, "%.2f km: no bearing keeps the lift line off the road" % km
    top_z, ux, uy = max(bearings)  # away from the road, along the shoulder
    # the masts carry the arm across the line, so the model's +Y (the cable) runs along u
    yaw = math.degrees(math.atan2(uy, ux)) - 90.0
    arm = (math.cos(math.radians(yaw)), math.sin(math.radians(yaw)))  # the two cables hang here
    cable_mesh = sella("lift_cable")
    pylon_mesh = sella("lift_pylon")

    def cable(x0, y0, z0, x1, y1, z1):
        span = math.hypot(x1 - x0, y1 - y0)
        actor = spawn(unreal.StaticMeshActor)
        actor.set_actor_location(unreal.Vector((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0),
                                 False, False)
        # the model is one metre long along +X and stretched to the span, like the water courses (73.2);
        # the span is the sloped one, the actor hangs pitched by the grade
        actor.set_actor_scale3d(unreal.Vector(math.hypot(x1 - x0, y1 - y0, z1 - z0) / 100.0, 1.0, 1.0))
        actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=math.degrees(math.atan2(z1 - z0, span)),
                                               yaw=math.degrees(math.atan2(y1 - y0, x1 - x0))), False)
        actor.static_mesh_component.set_static_mesh(cable_mesh)

    def anchors(x, y, z_top):
        """Both cable points of one mast, on the two sheave trains of its arm."""
        return [(x + ax * 155.0, y + ay * 155.0, z_top) for ax, ay in (arm, (-arm[0], -arm[1]))]

    below = top_z < p.z - 1000.0
    summit, valley = "summit_station", "valley_station"
    near_name, far_name = (summit, valley) if below else (valley, summit)
    near = place(route, km, None, offset, sella(near_name), world, bearing=(ux, uy))
    # the flipped bearing also flips the offset, hence the negative one: the station keeps its place and
    # only turns its masts toward the line. The far station stands ~300 m down the shoulder, outside the
    # reach of the default ground probe — its footprint would fall back to the pass height and float
    top = place(route, km, None, -far, sella(far_name), world, bearing=(-ux, -uy), span=30000.0)

    def mast_ends(station, name, out):
        """The tops of the two masts behind a station; `out` is the way the line leaves the building."""
        side, back = STATION_MASTS[name]
        loc = station.get_actor_location()
        return [(loc.x + out[0] * back * 100.0 + ax * side * 100.0,
                 loc.y + out[1] * back * 100.0 + ay * side * 100.0, loc.z + 800.0)
                for ax, ay in (arm, (-arm[0], -arm[1]))]

    start = mast_ends(near, near_name, (ux, uy))
    end = mast_ends(top, far_name, (-ux, -uy))
    # the masts stand at their own ground; the cable hangs 10.75 m over it, under the sheaves of the arm
    tops = []
    for i in range(pylons):
        dist = offset + spacing * (i + 1)
        x, y = p.x + ux * dist * 100.0, p.y + uy * dist * 100.0
        z = footprint_ground(world, pylon_mesh, x, y, yaw, 1.0, p.z, span=20000.0)
        actor = spawn(unreal.StaticMeshActor)
        actor.set_actor_location(unreal.Vector(x, y, z), False, False)
        actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
        actor.static_mesh_component.set_static_mesh(pylon_mesh)
        tops.append(anchors(x, y, z + 1075.0))
    if cables is not None:
        line = [start] + tops + [end]
        cables.append([mast[0] for mast in line])
        cables.append([mast[1] for mast in reversed(line)])
    spans = list(zip([start] + tops, tops + [end]))
    for lo, hi in spans:
        for (x0, y0, z0), (x1, y1, z1) in zip(lo, hi):
            cable(x0, y0, z0, x1, y1, z1)
    unreal.log("WL Sella lift: %.2f km, bearing %.0f deg, %d masts over %.0f m, near station %s at the "
               "pass, far station %s, %.0f m off the road, near end %.0f m, far end %.0f m"
               % (km, math.degrees(math.atan2(uy, ux)) % 360.0, pylons, far, near_name, far_name,
                  math.sqrt(clear_line(p.x, p.y, ux, uy)) / 100.0,
                  start[0][2] / 100.0, end[0][2] / 100.0))
    return 1 + pylons + 1 + 2 * len(spans)


def people(figure, pose):
    """74.2 One pack figure of /Game/People (42.1): a static mesh per figure and pose, the near level with
    the far one as LOD1, imported by import_assets.py."""
    stem = "people_%s_%s_near" % (figure, pose)
    path = "/Game/People/%s/StaticMeshes/%s" % (stem, stem)
    mesh = unreal.load_asset(path)
    assert mesh, "missing figure " + path
    return mesh


def people_ready():
    """The street figures need the Human Base Meshes, which build_all.sh may have to skip (the Blender
    mirror refuses scripted downloads now and then); without them the pass squares stay empty."""
    return bool(pass_cast())


# 110.3: who stands on the pass squares: the Rocketbox adults, in turn, or the own two figures without them. In
# the order of SELLA_PASS_PEOPLE, so any seven men or five women in a row are different people
PASS_CAST = ({"male": ("rb_polo", "rb_denim", "rb_senior", "rb_afro", "rb_track", "rb_red", "rb_plaid"),
              "female": ("rb_pink", "rb_tee", "rb_hoodie", "rb_green", "rb_top")},
             {"male": ("male",), "female": ("female",)})


def pass_cast():
    """The first cast whose figures are all imported in both poses with everything they wear, or None."""
    exists = unreal.EditorAssetLibrary.does_asset_exist

    def there(figure, pose):
        stem = "people_%s_%s_near" % (figure, pose)
        if not exists("/Game/People/%s/StaticMeshes/%s" % (stem, stem)):
            return False
        slots = [str(m.material_slot_name) for m in people(figure, pose).static_materials]
        return all(exists(PACK_MATERIALS[s.split("_")[0]]) and exists("/Game/People/Textures/" + s.split("_", 1)[1])
                   for s in slots if s.split("_")[0] in PACK_MATERIALS)
    return next((cast for cast in PASS_CAST if all(
        there(figure, pose) for figures in cast.values() for figure in figures for pose in ("stand", "hold"))), None)


PACK_MATERIALS = {"Atlas": "/Game/Materials/M_PersonAtlas", "Hair": "/Game/Materials/M_PersonHair"}


def dress(component, mesh):
    """110.3: the Rocketbox meshes carry only slot names, Atlas_<texture> and Hair_<texture>; the crowd is dressed at
    runtime (PackMaterial in WLRoadLife.cpp), a placed figure here, with one saved material instance per slot."""
    lib = unreal.MaterialEditingLibrary
    for index, entry in enumerate(mesh.static_materials):
        slot = str(entry.material_slot_name)
        kind, _, key = slot.partition("_")
        if kind not in PACK_MATERIALS:
            continue  # the own figures bring their colours along
        folder, name = "/Game/Materials/People", "MI_" + slot
        path = "%s/%s" % (folder, name)
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            instance = unreal.load_asset(path)
        else:
            instance = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        lib.set_material_instance_parent(instance, unreal.load_asset(PACK_MATERIALS[kind]))
        texture = "/Game/People/Textures/" + key
        lib.set_material_instance_texture_parameter_value(instance, "BaseColorTexture", unreal.load_asset(texture))
        if kind == "Atlas" and unreal.EditorAssetLibrary.does_asset_exist(texture + "_N"):
            lib.set_material_instance_texture_parameter_value(instance, "NormalTexture", unreal.load_asset(texture + "_N"))
            lib.set_material_instance_scalar_parameter_value(instance, "RoughnessFactor", 0.6 if key.endswith("_head") else 0.85)
        unreal.EditorAssetLibrary.save_loaded_asset(instance)
        component.set_material(index, instance)


def terrace_top(terraces, x, y):
    """74.2 Height of the paving over a point, or None where no square covers it (Scripts/terrace.py)."""
    for actor, mesh, scale in terraces:
        bounds = mesh.get_bounds()
        top = terrace.top_over(x, y, actor.get_actor_location(), actor.get_actor_rotation().yaw,
                               bounds.origin, bounds.box_extent, scale, mesh.get_name())
        if top is not None:
            return top
    return None


def place_person(route, km, side, offset, figure, pose, look=None, world=None, terraces=()):
    """74.2 A figure on a pass square: it stands on the paving of the square where one covers it and on the
    ground otherwise, and looks at the road by default, away from it with `look="away"`, or at one of the
    summits of SELLA_SUMMITS, whose name it takes. The pack has no pose for eating or photographing,
    so both wear the hold pose — hands in front of the chest — and the prop in `hold` tells them apart.
    Returns the actor and whether it stands on the paving of a square (for the count in the log)."""
    p, nx, ny, _, _ = road_frame(route, km)
    ux, uy = nx * side, ny * side
    x, y = p.x + ux * offset * 100.0, p.y + uy * offset * 100.0
    lx, ly = -ux, -uy
    if look == "away":
        lx, ly = ux, uy
    elif look:
        target = [(mx, my) for name, mx, my in SELLA_SUMMITS if name == look]
        assert target, "unknown summit in SELLA_PASS_PEOPLE: %s" % look
        dx, dy = target[0][0] * 100.0 - x, target[0][1] * 100.0 - y
        reach = math.hypot(dx, dy)
        lx, ly = dx / reach, dy / reach
    # the figures look along their local -Y (WLRoadLife), so the yaw comes from the wanted look direction
    yaw = math.degrees(math.atan2(lx, -ly))
    mesh = people(figure, pose)
    # A figure stands where its middle stands: the lowest corner of the footprint would sink its feet into the
    # slope (8-14 cm on a pass shoulder), and the highest would hang the downhill foot in the air
    top = terrace_top(terraces, x, y)
    z = top if top is not None else ground(world, x, y, p.z)
    actor = spawn(unreal.StaticMeshActor)
    # the figure's origin lies on the ground (make_people_models)
    actor.set_actor_location(unreal.Vector(x, y, z - 2.0), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    dress(actor.static_mesh_component, mesh)
    return actor, top is not None


def hold_grips():
    """96.3: where each figure's hold pose has its hands (the middle of ik_grip_l/r), ahead and up from the feet in cm.
    110.3: read from the game's own table (CardGrips in WLRoadLife.cpp), so there is one copy to keep."""
    path = os.path.join(ROOT, "Source", "Wattlands", "WLRoadLife.cpp")
    with open(path, encoding="utf-8") as f:
        rows = re.findall(r'\{ TEXT\("(\w+)"\), ([\d.]+)f, ([\d.]+)f, [\d.]+f, [\d.]+f \}', f.read())
    assert len(rows) >= 23, "CardGrips not found in " + path
    return {figure: (float(ahead) * 100.0, float(up) * 100.0) for figure, ahead, up in rows}


HOLD_GRIP = hold_grips()


def hold(person, mesh, figure):
    """74.2 A snack or a camera in the hands of a figure in the hold pose (96.3: HOLD_GRIP, the hands 0.50 m
    apart). The prop's middle goes at hand height and on the hands, turned with the figure — the camera's lens
    (Unreal -Y after the import) points where the figure looks."""
    loc = person.get_actor_location()
    yaw = person.get_actor_rotation().yaw
    look = (math.sin(math.radians(yaw)), -math.cos(math.radians(yaw)))
    ahead, up = HOLD_GRIP[figure]
    bounds = mesh.get_bounds()
    actor = spawn(unreal.StaticMeshActor)
    actor.set_actor_location(unreal.Vector(loc.x + look[0] * ahead, loc.y + look[1] * ahead,
                                           loc.z + up - bounds.origin.z), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    return actor


def park(route, km, side, offset, mesh, turn, world=None, terraces=()):
    """75.2 A vehicle on a pass square: turned to the road like `place` and `turn` degrees further, on the paving
    where a square covers its middle (the paving carries no collision, a ground ray would find the slope
    under it) and on the lowest ground of its footprint otherwise. The lowest vertex of the model is its base."""
    p, nx, ny, _, _ = road_frame(route, km)
    x, y = p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0
    yaw = math.degrees(math.atan2(-nx * side, ny * side)) + turn
    top = terrace_top(terraces, x, y)
    z = top if top is not None else footprint_ground(world, mesh, x, y, yaw, 1.0, p.z)
    bounds = mesh.get_bounds()
    clear_of_other_legs(route, km, x, y, yaw, bounds, 1.0, mesh.get_name())
    actor = spawn(unreal.StaticMeshActor)
    actor.set_actor_location(unreal.Vector(x, y, z - (bounds.origin.z - bounds.box_extent.z)), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    return actor


def herd_spots(route, km, side, offset, radius, count):
    """75.3 Where the animals of a herd stand: a sunflower spiral over the disc of `radius` m around the herd's
    middle, so they keep a few metres apart without a random draw, each turned its own way. Plain numbers,
    so the clearing can be asked for before the road is built: (x, y, yaw) in cm and degrees, and the road
    height at the kilometre for the ground ray."""
    p, nx, ny, _, _ = road_frame(route, km)
    cx, cy = p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0
    spots = []
    for i in range(count):
        r = radius * 100.0 * math.sqrt((i + 0.5) / count)
        a = math.radians(i * 137.508)
        spots.append((cx + r * math.cos(a), cy + r * math.sin(a), (i * 97.0 + km * 61.0) % 360.0))
    return spots, p.z


HERD_ROAD_CLEAR_M = 15.0   # an animal keeps this far from every point of the lap, whatever leg it belongs to
HERD_HOUSE_CLEAR_M = 8.0   # ...and this far from the middle of every house, farm and detail of the ring


def herd_obstacles(route):
    """75.3 The middles of everything place_details and place_pass stand on the ground at a kilometre, in cm:
    the herds have to keep out of them (review of 75.3: a cow stood in the Stadel of a farm)."""
    def at(km, side, offset):
        p, nx, ny, _, _ = road_frame(route, km)
        return p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0
    out = [at(*row) for _, _, rows in SELLA_PLACES for row in rows]
    out += [at(km, side, offset) for _, km, side, offset in SELLA_LANDMARKS + SELLA_DETAILS + SELLA_PASS_BUILDINGS]
    for km, side, offset, _, _ in SELLA_FARMS:
        out += [at(km, side, offset), at(km + 0.012, side, offset + 9.0)]
    return out


def check_herds(route):
    """75.3: no animal in a house (place_pastures checks the distance to every leg of the road)."""
    houses = herd_obstacles(route)
    for km, side, offset, radius, animals in SELLA_HERDS:
        for x, y, _ in herd_spots(route, km, side, offset, radius, len(animals))[0]:
            house_m = min(math.hypot(hx - x, hy - y) for hx, hy in houses) / 100.0
            assert house_m >= HERD_HOUSE_CLEAR_M, "the herd at km %.2f: %.1f m from a house" % (km, house_m)


# 87.7 The grazing animals of the Quaternius pack (Scripts/import_animals.py), on the generated roads of Alps and
# Villages. The GLB armature carries a 100x scale *and* its animation a large root transform, so the animated
# mesh is about 54 km tall at actor scale 1 and hangs about 53 km below the actor origin (measured in the editor
# with `update_joints_from_animation`). The scale brings each to storey height, the lift puts the hooves on the
# ground: at the final scale the feet sit one body height below the actor.
ANIMAL_PATH = "/Game/Quaternius/Animals/%s/SkeletalMeshes/%s"
# kind -> (actor scale, lift in cm)
ANIMAL_SIZE = {"Cow": (0.0000276, 147.1), "Bull": (0.0000289, 155.2), "Horse": (0.0000337, 162.4),
               "Donkey": (0.0000352, 137.9), "Alpaca": (0.0000202, 108.6), "Stag": (0.0000345, 147.8)}


def animal_mesh(kind):
    path = ANIMAL_PATH % (kind, kind)
    return unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None


def animal_anim(kind, pose="Eating"):
    path = ANIMAL_PATH % (kind, kind + pose)
    return unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None


def route_of(road_actor):
    """120.2: a generated road as a route like the recorded ones, so place(), park(), place_lift(), road_sign() and
    the rest work on it: a point every 4 m of the longest spline in m, `length_m` along the ground. On the built
    road side +1 is the RIGHT of the rider and -1 the left."""
    main = max(road_actor.get_components_by_class(unreal.SplineComponent), key=lambda s: s.get_spline_length())
    length = main.get_spline_length()
    n = int(round(length / 400.0))
    points = []
    for i in range(n + 1):
        q = main.get_location_at_distance_along_spline(length * i / n, unreal.SplineCoordinateSpace.WORLD)
        points.append((q.x / 100.0, q.y / 100.0, q.z / 100.0))
    along = [0.0]
    for a, b in zip(points, points[1:]):
        along.append(along[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
    return {"points": points, "length_m": along[-1], "_along": along}


def km_at(route, fraction):
    """The kilometre along the ground of a fraction of the lap, which the road counts along the spline: at 8 % the
    kilometres of the two run up to 85 m apart."""
    at = fraction * (len(route["points"]) - 1)
    i = min(int(at), len(route["points"]) - 2)
    a, b = route["_along"][i], route["_along"][i + 1]
    return (a + (b - a) * (at - i)) / 1000.0


def clearing(route, km, side, offset, radius):
    """120.2: one entry of AWLRoad::Clearings at a kilometre, offset and radius in m."""
    p, nx, ny, _, _ = road_frame(route, km)
    return unreal.Vector(p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0, radius * 100.0)


def clearing_of(route, km, side, offset, mesh, scale=1.0):
    """The clearing of one placed piece: half the diagonal of its footprint, its pivot off the middle, plus 2 m."""
    b = mesh.get_bounds()
    reach = math.hypot(b.box_extent.x, b.box_extent.y) + math.hypot(b.origin.x, b.origin.y)
    return clearing(route, km, side, offset, reach * scale / 100.0 + 2.0)


def place_pastures(road_actor, herds, world=None, clearings=(), road_signs=(), more_clearings=()):
    """87.7 Herds on a generated road (Alps, Villages): one herd per (fraction of the lap, side, offset to the
    middle in m, radius in m, animals), animals standing on a sunflower spiral as on the Sella pastures. The
    road's spline gives the middle and its normal; the clearings are set first so the second build keeps the
    tall scatter (trees, boulders, houses) out of the herd, then each animal is placed on the ground with an
    Eating or Idle loop. `clearings` and `road_signs` (120.2) are what else the builder wants on the road: every
    property set here rebuilds it. more_clearings (118.2): (fraction, side,
    offset, radius) of other places to keep free."""
    splines = sorted(road_actor.get_components_by_class(unreal.SplineComponent),
                     key=lambda s: s.get_spline_length(), reverse=True)
    if not splines:
        unreal.log_warning("WL pastures: the road has no spline")
        return 0
    main = splines[0]
    length = main.get_spline_length()
    # every path's points, so an animal keeps off the other legs of the road as well
    pts = []
    for s in splines:
        n = int(s.get_spline_length() / 200.0) + 1
        for i in range(n + 1):
            q = s.get_location_at_distance_along_spline(min(i * 200.0, s.get_spline_length()),
                                                        unreal.SplineCoordinateSpace.WORLD)
            pts.append((q.x / 100.0, q.y / 100.0))
    centers, clearings = [], list(clearings)
    for fraction, side, offset, radius, animals in herds:
        at = min(max(fraction, 0.0), 1.0) * length
        p = main.get_location_at_distance_along_spline(at, unreal.SplineCoordinateSpace.WORLD)
        d = main.get_direction_at_distance_along_spline(at, unreal.SplineCoordinateSpace.WORLD)
        nx, ny = -d.y, d.x
        cx, cy = p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0
        centers.append((cx, cy, p.z, radius, animals))
        clearings.append(unreal.Vector(cx, cy, (radius + 4.0) * 100.0))
    if road_signs:
        road_actor.set_editor_property("road_signs", list(road_signs))
    for fraction, side, offset, radius in more_clearings:
        p = main.get_location_at_distance_along_spline(fraction * length, unreal.SplineCoordinateSpace.WORLD)
        d = main.get_direction_at_distance_along_spline(fraction * length, unreal.SplineCoordinateSpace.WORLD)
        clearings.append(unreal.Vector(p.x - d.y * side * offset * 100.0, p.y + d.x * side * offset * 100.0, radius * 100.0))
    road_actor.set_editor_property("clearings", clearings)  # rebuilds the scatter with the herds kept free
    count, warned = 0, set()
    for cx, cy, z0, radius, animals in centers:
        for i, animal in enumerate(animals):
            kind = animal
            scale, lift = ANIMAL_SIZE[kind]
            mesh, anim = animal_mesh(kind), animal_anim(kind, "Eating" if i % 3 else "Idle")
            if not mesh or not anim:
                if kind not in warned:
                    warned.add(kind)
                    unreal.log_warning("WL pastures: %s is not imported (Scripts/import_animals.py)" % kind)
                continue
            r = radius * 100.0 * math.sqrt((i + 0.5) / len(animals))
            a = math.radians(i * 137.508)
            x, y = cx + r * math.cos(a), cy + r * math.sin(a)
            road_m = min(math.hypot(px - x / 100.0, py - y / 100.0) for px, py in pts)
            assert road_m >= HERD_ROAD_CLEAR_M, "%s of the herd at %.0f/%.0f: %.1f m from the road" % (
                kind, cx, cy, road_m)
            z = ground(world, x, y, z0, 20000.0)
            # the animation root leaves the mesh one body height below the actor: lift it onto the trace
            actor = spawn(unreal.SkeletalMeshActor)
            actor.set_actor_location(unreal.Vector(x, y, z + lift), False, False)
            actor.set_actor_rotation(unreal.Rotator(0.0, 0.0, (i * 97.0 + cx * 0.01) % 360.0), False)
            actor.set_actor_scale3d(unreal.Vector(scale, scale, scale))
            comp = actor.skeletal_mesh_component
            comp.set_skeletal_mesh(mesh)
            comp.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
            # the Eating loop from a different phase per animal, so the herd does not chew in lockstep
            comp.override_animation_data(anim, True, True, (i * 0.37) % (anim.get_play_length() or 1.0), 1.0)
            count += 1
    unreal.log("WL pastures: %d animals in %d herds" % (count, len(herds)))
    return count


def fraction_at(road_actor, route, km):
    """122: the fraction of the built lap at a kilometre of the recorded track; out and back it is the way up."""
    main = max(road_actor.get_components_by_class(unreal.SplineComponent), key=lambda s: s.get_spline_length())
    length = main.get_spline_length()
    at = main.get_distance_along_spline_at_location(track_point(route, km), unreal.SplineCoordinateSpace.WORLD)
    return (min(at, length - at) if route.get("out_and_back") else at) / length


def level_pad(route, km, side, offset, mesh, scale=1.0, own_height=False, margin=2.0, turn=0.0):
    """122: level ground (AWLRoad::LevelPads) under a piece that place() will stand there: its footprint and `margin` m
    more, 8 cm below the road at its kilometre, or at the height the ground has in the middle (own_height, for a farm that
    stands off the road)."""
    p, nx, ny, _, _ = road_frame(route, km)
    ux, uy = nx * side, ny * side
    yaw = math.degrees(math.atan2(-ux, uy)) + turn
    b = mesh.get_bounds()
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    ox, oy = b.origin.x * scale, b.origin.y * scale
    pad = unreal.WLLevelPad()
    pad.set_editor_property("at", unreal.Vector(p.x + ux * offset * 100.0 + ox * c - oy * s,
                                               p.y + uy * offset * 100.0 + ox * s + oy * c, p.z - 8.0))
    pad.set_editor_property("yaw_deg", yaw)
    pad.set_editor_property("half_m", unreal.Vector2D(b.box_extent.x * scale / 100.0 + margin, b.box_extent.y * scale / 100.0 + margin))
    pad.set_editor_property("ground_height", own_height)
    return pad


def pass_pads(route, tables):
    """122: the pads of a table set of place_pass: gravel, buildings and car parks."""
    return ([level_pad(route, km, side, offset, sella("pass_ground"), scale, margin=1.0) for km, side, offset, scale in tables["aprons"]]
            + [level_pad(route, km, side, offset, sella(m), margin=3.0) for m, km, side, offset in tables["buildings"]]
            + [level_pad(route, km, side, offset, sella(m), margin=1.0) for m, km, side, offset in tables["details"]])


def relief(world, box=None, fade=0.0):
    """122: the properties of AWLRoad that lay the real ground of Scripts/dem.py under a recorded course. The sink band is
    the one the backdrops are built with (make_sella_models.SINK_M)."""
    origin, columns, heights = dem.relief_grid(world, box)
    unreal.log("WL relief %s: %d x %d points" % (world, columns, len(heights) // columns))
    return dict(relief_dm=heights, relief_columns=columns, relief_origin_m=unreal.Vector2D(*origin), relief_step_m=20.0,
                relief_fade_m=fade, relief_sink_from_m=250.0, relief_sink_to_m=450.0)


def spawn_backdrops(world, *names):
    """76.4: the real ground around a recorded course in map coordinates and real heights, so the actors stand at the
    origin; the landscape hides what lies below it."""
    for name in names:
        backdrop = spawn(unreal.StaticMeshActor)
        backdrop.static_mesh_component.set_static_mesh(sella(name))
        # nothing rides or stands on it, and its triangles would only catch the ground rays
        backdrop.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        origin, extent = backdrop.get_actor_bounds(False)
        unreal.log("WL %s backdrop: %s %.0f x %.0f km, %.0f..%.0f m" % (
            world, name, extent.x / 50000.0, extent.y / 50000.0, (origin.z - extent.z) / 100.0, (origin.z + extent.z) / 100.0))


def spawn_cube(x, y, z, yaw, size_m, material):
    cube = spawn(unreal.StaticMeshActor)
    cube.set_actor_scale3d(unreal.Vector(*size_m))
    cube.set_actor_location(unreal.Vector(x, y, z), False, False)
    cube.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    comp = cube.static_mesh_component
    comp.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Cube"))
    comp.set_material(0, material)
    comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    cube.set_actor_label("printed_board")  # check_placement: it hangs on something else
    return cube


def print_on(actor, material, size_m, up_cm, front_cm):
    """122: a printed plate (make_race_boards.py, pass_boards) on the front of a placed piece."""
    at, yaw = actor.get_actor_location(), actor.get_actor_rotation().yaw
    # the front of a model is local -Y after the import
    x, y = at.x + math.sin(math.radians(yaw)) * front_cm, at.y - math.cos(math.radians(yaw)) * front_cm
    return spawn_cube(x, y, at.z + up_cm, yaw, (size_m[0], 0.03, size_m[1]), unreal.load_asset("/Game/Materials/" + material))


def road_banner(route, km, material, world=None):
    """122: a cloth over the road between two posts, 5.2 m up its lower edge."""
    p, nx, ny, _, _ = road_frame(route, km)
    yaw = math.degrees(math.atan2(ny, nx))
    steel = unreal.load_asset("/Game/Materials/M_Stone_Wall")
    top = p.z + 640.0
    for side in (-1.0, 1.0):
        x, y = p.x + nx * side * 520.0, p.y + ny * side * 520.0
        foot = ground(world, x, y, p.z) - 20.0
        spawn_cube(x, y, (top + foot) / 2.0, yaw, (0.14, 0.14, (top - foot) / 100.0), steel)
    spawn_cube(p.x, p.y, top - 60.0, yaw, (10.2, 0.05, 1.2), unreal.load_asset("/Game/Materials/" + material))


def place_pass(route, tables, world=None, label="Sella", cables=None):
    """122: `tables` holds the rows of one world (SELLA_PASS, STELVIO_PASS): aprons, buildings, details, furniture, people,
    vehicles, lifts.
    74.1: the four pass squares — the gravel aprons, the pass buildings of section 5.3, the car parks,
    the Coppi monument, the benches and bins, and the three lift lines up the slope. 74.2 adds the people
    of the squares after the furniture. The paving and the car parks are kept as terraces: their surfaces
    carry no collision, so a ground ray passes through them and finds the slope under the terrace wall — a
    figure standing on a square takes its height from `terrace_top` instead."""
    count = 0
    paving = sella("pass_ground")
    lot = sella("parking")
    terraces = []
    for km, side, offset, scale in tables["aprons"]:
        terraces.append((place(route, km, side, offset, paving, world, scale, level=0.0), paving, scale))
        count += 1
    for model, km, side, offset in tables["buildings"]:
        place(route, km, side, offset, sella(model), world)
        count += 1
    for model, km, side, offset in tables["details"]:
        # the car parks are terraces like the aprons; the monument stands on its own base
        actor = place(route, km, side, offset, sella(model), world, level=0.0 if model == "parking" else None)
        if model == "parking":
            terraces.append((actor, lot, 1.0))
        count += 1
    kits = {}
    for model, _, _, _ in tables["furniture"]:
        kits.setdefault(model, ph(model))
    for model, km, side, offset in tables["furniture"]:
        assert kits[model], "missing Poly Haven model " + model
        place(route, km, side, offset, kits[model][0], world)
        count += 1
    activities = {}
    props = {}
    paved = 0
    pass_people = tables["people"] if people_ready() else ()
    if not pass_people:
        unreal.log_warning("WL " + label + " pass people: no figures in /Game/People (base meshes missing, see "
                           "Scripts/build_all.sh), the squares stay empty")
    cast, seen = pass_cast(), {"male": 0, "female": 0}
    for sex, activity, km, side, offset, look in pass_people:
        figure = cast[sex][seen[sex] % len(cast[sex])]
        seen[sex] += 1
        person, on_paving = place_person(route, km, side, offset, figure, PEOPLE_POSES[activity], look,
                                         world, terraces)
        paved += on_paving
        activities[activity] = activities.get(activity, 0) + 1
        if activity in PEOPLE_PROPS:
            model = PEOPLE_PROPS[activity]
            hold(person, sella(model), figure)
            props[model] = props.get(model, 0) + 1
            count += 1
        count += 1
    # The split guards against a row that misses its apron: a figure under the paving is invisible to
    # check_placement (its ray passes through the paving), while the log shows the numbers at once
    unreal.log("WL " + label + " pass people: %d figures — %d standing, %d eating (%d snacks), %d photographing "
               "(%d cameras), %d motorcyclists (%d helmets), %d on the paving, %d on the ground"
               % (len(pass_people), activities.get("stand", 0), activities.get("eat", 0),
                  props.get("snack", 0), activities.get("photo", 0), props.get("camera", 0),
                  activities.get("rider", 0), props.get("helmet", 0),
                  paved, len(pass_people) - paved))
    # 75.2: the motorbikes, campers and the coach, after the squares so they stand on the paving
    vehicles = {}
    tris = {}
    for model, km, side, offset, turn in tables["vehicles"]:
        mesh = vehicle_mesh(model)
        park(route, km, side, offset, mesh, turn, world, terraces)
        vehicles[model] = vehicles.get(model, 0) + 1
        tris[model] = mesh.get_num_triangles(0)
        count += 1
    unreal.log("WL " + label + " vehicles: %s; triangles per model: %s" % (
        ", ".join("%d %s" % (n, m) for m, n in sorted(vehicles.items())),
        ", ".join("%s %d" % (m, t) for m, t in sorted(tris.items()))))
    built = [clearing_of(route, km, side, offset, sella(m)) for m, km, side, offset in tables["buildings"]]
    avoid = [(c.x / 100.0, c.y / 100.0, c.z / 100.0) for c in built]
    for km, offset, pylons, spacing in tables["lifts"]:
        count += place_lift(route, km, offset, pylons, spacing, world, cables, avoid)
    return count


def place_details(route, world=None):
    """72.5: the houses of the four places, their landmarks, the farms of the meadows and the details of the
    courtyards, each at its kilometre of the recorded route and turned to the road."""
    count = 0
    for name, houses, rows in SELLA_PLACES:
        assert len(rows) == houses, "%s: %d houses in the table, %d in the concept" % (
            name, len(rows), houses)
        for i, (km, side, offset) in enumerate(rows):
            model = SELLA_HOUSES[i % len(SELLA_HOUSES)]
            place(route, km, side, offset, sella(model), world, 0.92 + 0.04 * (i % 5))
            count += 1
    for model, km, side, offset in SELLA_LANDMARKS:
        place(route, km, side, offset, sella(model), world)
        count += 1
    for km, side, offset, house, barn in SELLA_FARMS:
        place(route, km, side, offset, sella(house), world)
        # the barn stands 12 m on and 9 m further behind the house, as on every South Tyrolean farm
        place(route, km + 0.012, side, offset + 9.0, sella(barn), world)
        count += 2
    for model, km, side, offset in SELLA_DETAILS:
        place(route, km, side, offset, sella(model), world)
        count += 1
    for km, side, offset, panels in SELLA_FENCES:
        # 4 m to the panel: the panel is 3.9 m long, so the line closes without a gap
        for i in range(panels):
            place(route, km + i * 0.004, side, offset, sella("fence"), world)
    return count


def view_deck(route):
    """122: kilometre, side and offset of the view deck: on the side of the road where the Sassolungo stands."""
    km, offset = SELLA_TERRACE
    p, nx, ny, _, _ = road_frame(route, km)
    x, y = next((mx * 100.0 - p.x, my * 100.0 - p.y) for name, mx, my in SELLA_SUMMITS if name == "sassolungo")
    return km, 1 if x * nx + y * ny > 0.0 else -1, offset


def sella_pads(route):
    """122: level ground under every house of the ring; a farm keeps the height of its meadow."""
    pads = pass_pads(route, SELLA_PASS)
    for _, _, rows in SELLA_PLACES:
        pads += [level_pad(route, km, side, offset, sella(SELLA_HOUSES[i % len(SELLA_HOUSES)]), 0.92 + 0.04 * (i % 5))
                 for i, (km, side, offset) in enumerate(rows)]
    pads += [level_pad(route, km, side, offset, sella(model)) for model, km, side, offset in SELLA_LANDMARKS]
    for km, side, offset, house, barn in SELLA_FARMS:
        pads += [level_pad(route, km, side, offset, sella(house), own_height=True),
                 level_pad(route, km + 0.012, side, offset + 9.0, sella(barn), own_height=True)]
    pads += [level_pad(route, km, side, offset, sella("food_stop"), margin=1.0) for km, side, offset in SELLA_FOOD]
    pads.append(level_pad(route, *view_deck(route), sella("view_terrace"), margin=1.0))
    return pads


def place_bike_day(route, world=None):
    """122: the car-free day of the ring: a banner over the road into each place, a food stop on each pass; and the flags and
    the view deck of the passes."""
    for km in SELLA_BANNERS:
        road_banner(route, km, "MI_Pass_Banner", world)
    for km, side, offset in SELLA_FOOD:
        stop = place(route, km, side, offset, sella("food_stop"), world)
        print_on(stop, "MI_Pass_Food", (2.4, 0.42), 252.0, 134.0)
    for km, side, offset in SELLA_FLAGS:
        place(route, km, side, offset, sella("pass_flag"), world)
    place(route, *view_deck(route), sella("view_terrace"), world)


def build_sella():
    new_map("Sella")
    # The Sella Ronda: Sella, Gardena, Campolongo and Pordoi as one ring, without the stem Mazzin-Canazei
    # that the recording rides twice (Scripts/gpx_loop.py). No mirrored half — the lap is the whole road,
    # and AWLRoad closes the last piece over the 9 m between the junction and the return
    path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()),
                        "Scripts", "sella_route.json")
    with open(path) as f:
        route = json.load(f)
    assert len(route["passes"]) == len(SELLA_MARK_PASSES_KM), "the marks are anchored on the four passes"
    route["mark_anchors"] = [(0.0, 0.0)] + [(m, h["km"]) for m, h in zip(SELLA_MARK_PASSES_KM, route["passes"])] + [
        (SELLA_MARK_LAP_KM, route["length_m"] / 1000.0)]
    # x east, y north, z elevation — the file is in metres, the spline wants centimetres
    points = [unreal.Vector(x * 100.0, y * 100.0, z * 100.0) for x, y, z in route["points"]]
    unreal.log("WL Sella: %d shape points, %d passes, %.2f km"
               % (len(points), len(route["passes"]), route["length_m"] / 1000.0))
    # The same light as the Alps and the Stelvio: high sun and thin haze, so the shaded slopes stay readable
    environment(-52, 160, 9.0, unreal.Color(r=255, g=246, b=232, a=255), 0.0004, unreal.LinearColor(0.5, 0.58, 0.7, 1))
    # 122: the light by name (positional order is b, g, r, a) and no green filter
    grading(1.0, 1.05, (0.98, 1.0, 0.94), 0.0)
    # 73.4, after the user's verdict: fewer, but believable. The wood is the Poly Haven scan and nothing
    # else. A self-built conifer stays a smooth cone at every distance where its branches still show — the
    # 10.11.2026 review found one standing on the crest above the tree line at km 3,7 —, and the built
    # band 60–300 m out spilled over that crest from the fading wood zone. The scans reach 200 m; beyond
    # that the slopes stay meadow, which is what the wood of the ring needs anyway
    fir_near = ph("fir_tree_01", "pine_tree_01")
    # The four climbs and the lap as segments. The kilometre marks are the point list's (concept doc,
    # section 3); the fractions refer to the lap the same way the other worlds' do, and the built lap is
    # 0.3 % longer, so an arch stands up to 0.15 km late in built kilometres. The Sella KOM starts at 1.53 km,
    # not at the route start: a mark at 0 is only crossed when the lap wraps, and its arch would stand on
    # the start gate
    lap_km = route["length_m"] / 1000.0

    def at(mark_km):
        return lap_km_of(route, mark_km) / lap_km

    segments = [
        segment("Sella KOM", unreal.WLSegmentKind.CLIMB, at(1.53), at(5.33)),
        segment("Gardena KOM", unreal.WLSegmentKind.CLIMB, at(10.52), at(16.07)),
        segment("Campolongo KOM", unreal.WLSegmentKind.CLIMB, at(25.11), at(31.12)),
        segment("Pordoi KOM", unreal.WLSegmentKind.CLIMB, at(34.99), at(43.72)),
        segment("Runde", unreal.WLSegmentKind.LAP, 0.00, 1.00),
    ]
    # 71.5: the wood of the lap in zones at the kilometre marks of the concept's table (section 4). Above the
    # tree line (about 2 000 m) no tree stands: the Sella summit from 2.44 km, the Gardena top from 16.07 km
    # and the last stretch of the Pordoi from 40.87 km carry scree instead. Two marks are derived rather than
    # taken from the table: 18.30 km ends the Gardena stone fields before the table's 19.26 km because the
    # descent already drops back into the wood, and 40.87 km is where the Pordoi climb leaves the trees.
    # 74.5 moved every mark of the table onto the cleaned lap's scale: the same places, up to 1.6 km closer
    # to the start by the end of the lap, because the cleaned lap is about 3 % shorter than the recorded
    # track the marks were measured on (mostly receiver wobble and folds; the rounding costs 0.25 km). The
    # marks are the recorded route's, like the segments and the signs; the spline runs a few metres apart
    # from them
    # 73.3: nothing of the wood stands above the tree line at 1 900 m, whatever the zone says — the crest
    # above a wood zone reaches higher than the road it was marked from, and the scan followed it into the
    # scree
    tree_line = (0.0, 1900.0)
    woods = [
        layer(fir_near, 4.0, (3, 60), (0.8, 1.2), height=tree_line),
        layer(fir_near, 10, (60, 200), (0.9, 1.4), height=tree_line),
        layer(ph("pine_sapling_medium"), 10, (2, 40), (0.6, 1.0), height=tree_line),
        layer(ph("fir_sapling"), 2.5, (1, 25), (1.0, 2.0), ground=True, height=tree_line),
        layer(ph("tree_stump_01", "dead_tree_trunk"), 30, (1, 40), (1.0, 1.4), height=tree_line),
    ]
    # Descents through wood and meadow: the trees stand wider apart than in the wood of a climb
    open_woods = [
        layer(fir_near, 10.0, (3, 60), (0.8, 1.3), height=tree_line),
        layer(fir_near, 18, (60, 200), (0.9, 1.4), height=tree_line),
        layer(ph("pine_sapling_medium"), 20, (2, 40), (0.6, 1.0), height=tree_line),
        layer(ph("fir_sapling"), 8.0, (1, 25), (1.0, 2.0), ground=True, height=tree_line),
    ]
    # Above the tree line: the rock walls stand closer than the lap-wide ones (alpine_rock), and the boulders
    # collect in the stone fields the larches leave behind. 73.2 adds the snow in the gullies and the stone field of the same table (section 5.5) as
    # ground cover. 122: pale rock, snow only in single patches from 2 150 m on, the passes are green in summer; the built wall
    # pieces and scree fans of 73.2 are gone, beside the scans they looked like concrete blocks
    pale = pale_rock()
    scree = [
        layer(ph("rock_face_01", "rock_face_02"), 45, (15, 200), (0.8, 1.8), material=pale),
        layer(ph("namaqualand_boulders_01"), 12, (2, 60), (1.5, 3.5), material=pale),
        layer([sella("snow_patch")], 250, (15, 240), (0.8, 1.4), height=(2150.0, 0.0)),
        layer(ph("namaqualand_stones_01"), 8, (0.5, 12), (1.5, 3.0), ground=True, material=pale),
        # 5b: the scanned Pyrenees rock field (40 m across, Fab CC BY) as an outcrop among the walls
    ] + fab_rock() + [
        # 122: single firs carry the tree line on into the meadows, so the wood does not end on a seam
        layer(fir_near, 25, (6, 90), (0.6, 0.95), height=(1880.0, 2060.0))]
    zones = [
        zone(route, 0.00, 2.44, woods, fade_in=False),  # ascent to the Sella through the larches, gate in the wood
        zone(route, 2.44, 5.37, scree),         # above the tree line to the Sella summit (2 205 m)
        zone(route, 5.37, 10.52, open_woods),   # descent to Plan de Gralba: larches, meadows
        zone(route, 10.52, 16.07, woods),       # climb to the Gardena through larches and rock
        zone(route, 16.07, 18.30, scree),       # Gardena top (2 087 m): stone fields
        zone(route, 18.30, 22.70, woods),       # hairpins down through Colfosco in conifer wood
        zone(route, 22.70, 25.10, open_woods),  # open meadows into Corvara
        zone(route, 25.10, 31.10, woods),       # climb to the Campolongo through larches
        zone(route, 31.10, 35.04, open_woods),  # descent to Arabba: hairpins, meadows
        zone(route, 35.04, 40.87, woods),       # the long Pordoi climb through the wood
        zone(route, 40.87, 43.70, scree),       # above the tree line to the Pordoi summit (2 196 m)
        zone(route, 43.70, SELLA_MARK_LAP_KM, woods, fade_out=False),  # descent through the wood back to the fork
    ]
    # 71.4: the signage of the ring — a pass sign at each summit, the four villages at their entrances, the
    # direction board and the information board at the fork. Kilometres are the point list's (concept doc, 4)
    pass_names = ("Passo Sella", "Passo Gardena", "Passo Campolongo", "Passo Pordoi")
    assert len(pass_names) == len(route["passes"]), "one name per pass"
    signs = [road_sign(unreal.WLRoadSignKind.PASS, route, km, name, "%d m" % round(h["z"]))
             for km, h, name in zip(SELLA_MARK_PASSES_KM, route["passes"], pass_names)]
    # Colfosco lies at 1 645 m, which the point list reaches at km 22.60 — 6.5 km below the Gardena summit and
    # just before the Campolongo climb, where the town sign of the other villages also stands before the centre
    for km, name in ((9.74, "Plan de Gralba"), (22.60, "Colfosco"), (24.19, "Corvara"), (33.86, "Arabba")):
        signs.append(road_sign(unreal.WLRoadSignKind.TOWN, route, km, name))
    signs.append(road_sign(unreal.WLRoadSignKind.DIRECTION, route, 0.48, "Passo Sella", "Canazei / Arabba"))
    signs.append(road_sign(unreal.WLRoadSignKind.INFO, route, 0.88, "Sella Ronda",
                           "%.1f km / %d hm" % (lap_km, round(route["climbing_m"]))))
    # 122: every climb counts its bends down to 1, with the pass and the height under the number
    numbers = gpx_route.climb_numbers(route["points"], [h["km"] for h in route["hairpins"]], [h["km"] for h in route["passes"]])
    bends = [hairpin(h, points, number, "%s %%d m" % pass_names[i].split()[-1]) for h, (number, i) in zip(route["hairpins"], numbers)]
    # 112.4: the four places and the pass squares have neither rails nor boards
    places = [(9.17, 10.35), (22.17, 23.55), (23.72, 24.95), (33.38, 34.75)] + [(km - 0.12, km + 0.12) for km in (5.33, 16.07, 31.12, 43.72)]
    pads = sella_pads(route)
    pieces = [(m, km, side, offset) for m, km, side, offset in SELLA_LANDMARKS + SELLA_PASS_BUILDINGS + SELLA_PASS_DETAILS]
    clearings = [clearing_of(route, km, side, offset, sella(m)) for m, km, side, offset in pieces]
    if HILLSIDE_TEST:
        unreal.log("WL Sella: TEST of the real hillside on km 40.5 to 42.5, not the map to play")
    r = road(
        seed=11,
        shape_points=points,
        shape_is_out_and_back=False,
        segments=segments,
        spectator_grade_pct=6.0,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        # 75.3: the jackdaws over the rock walls above the tree line instead of three flocks spread over the lap
        bird_fractions=[at(km) for km in SELLA_BIRDS_KM],
        # 122: the crowd stands on the last 1.5 km of every climb, thin elsewhere
        spectator_peaks=[unreal.Vector2D(at(km - 1.5), at(km)) for km in (5.33, 16.07, 31.12, 43.72)],
        manhole_sections=[unreal.Vector2D(at(a), at(b)) for a, b in places],
        level_pads=pads,
        clearings=clearings,
        branch=False,
        road_width_m=6.5,
        # Narrow verge, wide transition: as at Stelvio, 8 m turned the offset between the smoothed road
        # height and the shelf into a steep wall below the edge
        # 122: 1.5 m instead of 1, or the 4 m grid of the ground cuts the shoulder into a sawtooth
        flat_width_m=1.5,
        blend_width_m=25.0,
        hill_amplitude_m=4.0,
        hill_scale_m=300.0,
        # The ground follows the course itself (TerrainHeight), so no separate mountain massif
        mountain_height_m=0.0,
        # 10 x 8 km of ring: 4 m keeps the vertices down the way it does at Stelvio
        landscape_quad_m=4.0,
        # 71.1, 122: meadow up to the passes, scree above 2 250 m, snow on the summits only
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Sella"),
        center_line=True,
        # 71.2: stone walls along the verge — retaining walls in three heights and dry stone borders where the
        # ground rises, a stone parapet where it falls away and no steel rail stands
        roadside_walls=True,
        # 71.3: the roadside of a pass — a numbered sign and two curve arrows at each of the route's switchbacks,
        # delineator posts along the edge and snow poles above 1 900 m
        pass_furniture=True,
        hairpin_signs=bends,
        sticker_material=unreal.load_asset("/Game/Materials/MI_Pass_Stickers"),
        # 71.4: pass summits, town entrances, the direction board and the information board at the fork
        road_signs=signs,
        # 74.4: the works of the Pordoi descent - the gallery at km 48.77 (60 m open, then 20 m underpass
        # beneath the pass shoulder, concrete portals at both ends), the bridge above the road at km 49.27
        # and the concrete parapet with the red-white band from the end of the underpass to the finish
        gallery_fraction=at(48.77),
        gallery_length_m=60.0,
        underpass_length_m=20.0,
        overpass_fraction=at(49.27),
        parapet_start_fraction=at(48.87),
        parapet_end_fraction=1.0,
        # Alpine decoration as a placeholder until phases 72 and 73 build the rock and the villages at
        # their kilometre marks; the wood itself is in the zones above (71.5) and is the Poly Haven scan
        # since 73.4
        scatter_layers=[
            alpine_grass(),
            layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 15, (1, 60), (1.0, 3.0)),
            edge_stones("rock_moss_set_01", "boulder_01"),
        ] + alpine_rock(pale) + alpine_meadow(flower_top=1700.0),
        roadside_zones=zones,
        cabin_mesh=landmarks("wheel_gondola")[0],
        **(relief("sella", dem.PORDOI_TEST, dem.PORDOI_TEST_FADE_M) if HILLSIDE_TEST else {}),
    )
    # 72.5: the villages, farms and details stand at their kilometre marks, after the road baked its
    # landscape — the ground ray needs the terrain that exists by then
    placed = place_details(route)
    # 74.1: the pass squares, after the bake like the houses — their ground ray needs the terrain
    cables = []
    squares = place_pass(route, SELLA_PASS, cables=cables)
    place_bike_day(route)
    # 122: the cabins of the lifts run on the cables that hang now
    lines = []
    for line in cables:
        entry = unreal.WLCableLine()
        entry.set_editor_property("points", [unreal.Vector(*q) for q in line])
        lines.append(entry)
    r.set_editor_property("cable_lines", lines)
    # 75.3: the herds of the pastures, after the bake for the ground ray
    check_herds(route)
    animals = place_pastures(r, [(fraction_at(r, route, km), side, offset, radius, animals)
                                 for km, side, offset, radius, animals in SELLA_HERDS], clearings=clearings)
    # 73.2: the water courses, laid after the terrain exactly like the houses, so they follow the ground
    courses = sum(place_course(route, km, side, offset, sella(model), pieces)
                  for km, side, offset, model, pieces in SELLA_COURSES)
    # 76.4: the real ground around the ring: the near part in 25 m, the far one in 100 m, sunk under the near one; 122: the Sella
    # group and the Sassolungo in 10 m
    spawn_backdrops("Sella", "sella_backdrop_near_test" if HILLSIDE_TEST else "sella_backdrop_near", "sella_backdrop",
                    "sella_backdrop_rock_1", "sella_backdrop_rock_2")
    unreal.log("WL Sella places: %d houses, landmarks, farms and details, %d fence panels" % (
        placed, sum(panels for _, _, _, panels in SELLA_FENCES)))
    unreal.log("WL Sella water: %d pieces in %d courses" % (courses, len(SELLA_COURSES)))
    unreal.log("WL Sella pass squares: %d pieces, %d lifts" % (squares, len(SELLA_LIFTS)))
    unreal.log("WL Sella pastures: %d animals" % animals)
    levels.save_current_level()


def coast_place_zones(network, place, span_m, layers, reach_m=400.0):
    """104.13: decoration zones on the data edges near a place, each from span_m before to span_m after the edge's
    nearest point. The zone's fractions count along that edge, which the C++ side finds by the edge id. Returns
    (zone, edge id) pairs (104.18: the farm zones keep clear of the place's edges). 105.6: every edge that passes
    within reach_m, not only the nearest one — a town sits where its roads meet, and one ±260 m stretch of the
    first edge left Portavela's other two roads bare."""
    out = []
    for e in network["edges"]:
        if e.get("bridge"):
            continue
        n = len(e["points"])
        if n < 2 or e["length_m"] <= 0.0:
            continue
        d, i = min((math.dist(pt[:2], (place["x"], place["y"])), i) for i, pt in enumerate(e["points"]))
        if d > reach_m:
            continue
        along, length = i / (n - 1) * e["length_m"], e["length_m"]
        z = unreal.WLRoadsideZone()
        z.set_editor_property("edge", e["id"])
        z.set_editor_property("start_fraction", max(0.0, (along - span_m) / length))
        z.set_editor_property("end_fraction", min(1.0, (along + span_m) / length))
        z.set_editor_property("fade_fraction", 60.0 / length)
        z.set_editor_property("fade_in", False)
        z.set_editor_property("fade_out", False)
        z.set_editor_property("layers", layers)
        out.append((z, e["id"]))
    return out


def coast_edge_zone(network, edge_id, layers, start=0.03, end=0.97):
    """104.13: a decoration zone over most of one named edge (the vineyards)."""
    e = next((e for e in network["edges"] if e["id"] == edge_id), None)
    if not e:
        return None
    z = unreal.WLRoadsideZone()
    z.set_editor_property("edge", edge_id)
    z.set_editor_property("start_fraction", start)
    z.set_editor_property("end_fraction", end)
    z.set_editor_property("fade_fraction", 100.0 / e["length_m"])
    z.set_editor_property("fade_in", True)
    z.set_editor_property("fade_out", True)
    z.set_editor_property("layers", layers)
    return z


# 125.4: vineyards of the vigne edge (fractions), their rows in m from the asphalt. The knobs for their cost: 15 rows on both
# sides are 7 500 pieces per km, drawn to VINE_CULL_M
VINE_SECTIONS, VINE_ROWS, VINE_CULL_M = ((0.08, 0.22), (0.38, 0.52), (0.76, 0.90)), [14.0 + 3.5 * i for i in range(15)], 500.0
# 125.4: inland edges with runs of dry stone wall, one of WALL_RUN_M every WALL_EVERY_M, the sides in turn
WALL_EDGES, WALL_EVERY_M, WALL_RUN_M, WALL_CULL_M = ("pass1", "pass2", "monte", "tal", "sud2", "nord2", "ost"), 1250.0, (150.0, 300.0), 300.0
# 125.4: place, building on its square, its spot on the square (along the road, towards the road)
COAST_SQUARES = (("Portavela", "coast_church", (-2.0, -1.0)), ("Calafonda", "coast_church", (-2.0, -1.0)),
                 ("Borgo Serra", "coast_chapel", (0.0, -5.0)), ("Capo Nord", "coast_chapel", (0.0, -5.0)))
# The rest of a square: mesh, spot, turn (0 = front to the road)
COAST_SQUARE_PIECES = (("street_lamp_01", (-11.0, 11.0), 0), ("street_lamp_01", (11.0, 11.0), 0), ("street_lamp_01", (-11.0, -8.0), 180),
                       ("street_lamp_01", (11.0, -8.0), 180), ("painted_wooden_bench", (-4.0, 10.6), 0), ("painted_wooden_bench", (4.0, 10.6), 0),
                       ("outdoor_table_chair_set_01_merged", (-9.4, 3.0), 20), ("outdoor_table_chair_set_01_merged", (-9.4, 6.6), 75),
                       ("palm_date", (10.2, 1.5), 40))
COAST_SQUARE_OFFSET_M = 31.0  # from the middle of the road to the middle of the square of 24 m


def coast_spots(network, place, offset_m, clear_m, shore_m, first_m=60, last_m=300, reach_m=400.0):
    """125.4: places for a ground beside the roads of a place: its middle offset_m from its road, clear_m from every other point
    of all roads and shore_m from the shore. Yields (x, y, z of the road in m, yaw that turns a front on -Y to the road)."""
    roads = [pt for e in network["edges"] for pt in e["points"]]
    shore = [pt for land in network["land"] for pt in land["points"]]
    for e in network["edges"]:
        pts = e["points"]
        if e.get("bridge") or len(pts) < 3:
            continue
        d, i = min((math.dist(pt[:2], (place["x"], place["y"])), i) for i, pt in enumerate(pts))
        if d > reach_m:
            continue
        step = e["length_m"] / (len(pts) - 1)
        for away in range(int(first_m), int(last_m), 10):
            for k in (i - int(away / step), i + int(away / step)):
                if not 0 < k < len(pts) - 1:
                    continue
                dx, dy = pts[k + 1][0] - pts[k - 1][0], pts[k + 1][1] - pts[k - 1][1]
                n = math.hypot(dx, dy)
                for side in (-1.0, 1.0):
                    x, y = pts[k][0] - dy / n * side * offset_m, pts[k][1] + dx / n * side * offset_m
                    if (min(math.dist(p[:2], (x, y)) for p in roads) >= clear_m
                            and min(math.dist(p[:2], (x, y)) for p in shore) >= shore_m):
                        yield x, y, pts[k][2], math.degrees(math.atan2(dy, dx)) + (180.0 if side < 0.0 else 0.0)


def coast_stand(mesh, x, y, z, yaw, scale=1.0, level=False):
    """A mesh as an actor of the map, its lowest point (level: its own ground plane) at z; cm."""
    bounds = mesh.get_bounds()
    actor = spawn(unreal.StaticMeshActor)
    actor.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    actor.set_actor_location(unreal.Vector(x, y, z - (0.0 if level else (bounds.origin.z - bounds.box_extent.z) * scale)), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    return actor


def flattest(mesh, spots):
    """The spot where the ground under the mesh is most even: (rise, highest, x, y, yaw) in cm. The slabs reach 1.6 m down."""
    best = None
    for x, y, z, yaw in spots:
        x, y, z = x * 100.0, y * 100.0, z * 100.0
        high = footprint_ground(None, mesh, x, y, yaw, 1.0, z, max)
        found = (high - footprint_ground(None, mesh, x, y, yaw, 1.0, z, min), high, x, y, yaw)
        best = min(best, found) if best else found
    return best


def place_coast_squares(r, network):
    """125.4: a paved square with church or chapel in four places, a lay-by with a bench at both capes. The square waits for the
    bake, because the most even ground decides; the clearings then rebuild the scatter without a house on it."""
    square, layby = coast_prop("village_square_coast"), coast_prop("parking_layby")
    clearings = []
    for name, building, spot in COAST_SQUARES if square else ():
        place = next(p for p in network["places"] if p["name"] == name)
        found = flattest(square[0], coast_spots(network, place, COAST_SQUARE_OFFSET_M, COAST_SQUARE_OFFSET_M - 1.0, 74.0, reach_m=900.0))
        assert found, "WL coast: no room for the square of " + name
        rise, high, x, y, yaw = found
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))

        def on_square(at):  # local X, and -Y towards the road
            return x + (c * at[0] + s * at[1]) * 100.0, y + (s * at[0] - c * at[1]) * 100.0
        coast_stand(square[0], x, y, high, yaw, level=True)
        coast_stand(coast_house(building)[0], *on_square(spot), high + 8.0, yaw)
        for mesh_name, at, turn in COAST_SQUARE_PIECES:
            for mesh in fab_model(mesh_name) if mesh_name.startswith("palm") else ph(mesh_name):
                coast_stand(mesh, *on_square(at), high + 8.0 - (15.0 if mesh_name.startswith("palm") else 0.0), yaw + turn, 0.75 if mesh_name.startswith("palm") else 1.0)
        clearings.append(unreal.Vector(x, y, 2600.0))
        unreal.log("WL coast square: %s at (%.0f, %.0f) m, ground uneven by %.1f m" % (name, x / 100.0, y / 100.0, rise / 100.0))
        if rise > 160.0:
            unreal.log_warning("WL coast square: %s stands on a slope, its slab does not reach the ground" % name)
    # The lay-by lies opposite the parapet, which stands on the sea side of the cliff roads
    for name in ("Capo Nord", "Capo Sud") if layby else ():
        place = next(p for p in network["places"] if p["name"] == name)
        found = flattest(layby[0], coast_spots(network, place, 6.6, 6.5, 12.0, first_m=20, last_m=500, reach_m=900.0))
        if not found:
            unreal.log_warning("WL coast lay-by: no room at " + name)
            continue
        rise, high, x, y, yaw = found
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        coast_stand(layby[0], x, y, high, yaw, level=True)
        for mesh_name, at in (("painted_wooden_bench", (-3.0, -1.6)), ("metal_trash_can_merged", (-1.0, -1.7))):
            for mesh in ph(mesh_name):
                coast_stand(mesh, x + (c * at[0] + s * at[1]) * 100.0, y + (s * at[0] - c * at[1]) * 100.0, high + 5.0, yaw)
        clearings.append(unreal.Vector(x, y, 1000.0))
        unreal.log("WL coast lay-by: %s at (%.0f, %.0f) m, ground uneven by %.1f m" % (name, x / 100.0, y / 100.0, rise / 100.0))
    r.set_editor_property("clearings", clearings)


def coast_bird_fractions(network):
    """125.4: gulls at the harbours, along the lido, at the two large bridges and over the salt pans; fractions of the length of
    all edges one after the other (AWLRoad::AddBirds)."""
    edges, total = network["edges"], sum(e["length_m"] for e in network["edges"])
    start, at = {}, 0.0
    for e in edges:
        start[e["id"]] = at
        at += e["length_m"]
    spots = []
    for place in network["places"]:
        if place["kind"] in ("town", "village", "harbour") and place["name"] != "Borgo Serra":
            d, e, i = min(((math.dist(pt[:2], (place["x"], place["y"])), e, i) for e in edges if not e.get("bridge")
                           for i, pt in enumerate(e["points"])), key=lambda f: f[0])
            spots.append((e["id"], i / (len(e["points"]) - 1)))
    spots += [("lido", 0.3), ("lido", 0.5), ("lido", 0.7), ("ponte", 0.5), ("sospeso", 0.5), ("saline", 0.35), ("saline", 0.65), ("capo", 0.6)]
    length = {e["id"]: e["length_m"] for e in edges}
    return [(start[edge] + f * length[edge]) / total for edge, f in spots]


def coast_walls(network, place_spans):
    """125.4: runs of dry stone wall 5 m beside the inland roads, about one gate each. Zones of their own, so the farms stay."""
    walls, gate = coast_prop("drystone_wall_a", "drystone_wall_b"), coast_prop("drystone_gate")
    zones, pieces = [], 0
    for edge_id in WALL_EDGES if walls else ():
        length = next(e["length_m"] for e in network["edges"] if e["id"] == edge_id)
        layers = []
        for i in range(int(length / WALL_EVERY_M)):
            run = WALL_RUN_M[0] + (WALL_RUN_M[1] - WALL_RUN_M[0]) * ((i * 37) % 10) / 9.0
            a = (0.35 + i) * WALL_EVERY_M
            section = (a / length, (a + run) / length)
            if any(section[0] < e and section[1] > s for s, e in place_spans.get(edge_id, [])):
                continue
            layers.append(layer(walls * 20 + gate, 4.0, (5, 5), (1.0, 1.0), section=section, along=True, run=True, follow_slope=True,
                                one_side=i % 2 == 0, left=i % 2 == 1, cull=WALL_CULL_M))
            pieces += int(run / 4.0)
        z = coast_edge_zone(network, edge_id, layers, 0.0, 1.0) if layers else None
        if z:
            zones.append(z)
    assert pieces < 5000, "WL coast walls: %d pieces" % pieces
    unreal.log("WL coast walls: %d pieces on %d edges" % (pieces, len(zones)))
    return zones


def build_coast():
    """104.8: the island coast, a road network from Scripts/coast_network.json (Scripts/coast_plan.py).
    First bake: ground, beach, sea and the asphalt of every edge; scatter, harbours and the towns follow
    with 104.9 and 104.12-104.14."""
    new_map("Coast")
    # 105.4: a holiday sky — a high, nearly white sun and clear, blue air. The haze of 104.23/104.27 (0.0016) and
    # the yellow cast of the grade (blue gain 0.96) made the coast read dusty, like a steppe at evening
    # 105.12: thinner and bluer haze (0.0008 grey-blue in 105.4–105.11), the horizon over the sea read milky
    environment(-62, 200, 10.5, unreal.Color(r=255, g=250, b=242, a=255), 0.0005, unreal.LinearColor(0.32, 0.5, 0.9, 1))
    # 106.17: Lumen reflection screen traces stay ON. Off (105.11) the water only reflected the sky: the beach
    # is landscape and the palms and towns are HISMs, neither reaches the Lumen scene without screen traces
    grading(1.08, 1.06, (0.99, 1.0, 1.03), 0.0)  # 105.11: less neon green, a cooler white
    # Deciduous trees instead of pines: the conifers show individual PRESERVE_AREA patches against the sky.
    # 105.5: the island trees of the jungle (3-5 m, scaled to 6-12 m), so the hills read green and lush; the small
    # deciduous tree stood alone on the lawn like an acacia and made the first rebuild a savanna
    trees = ph("island_tree_01", "island_tree_02", "island_tree_03")
    # 105.5: the holiday palms — coconut (14 m) and date palms (11 m) at their real height, Megascans palm
    # bushes, marram grass at the dune edge and the pale Thai beach rocks (make_fab_models.py)
    tall_palms = fab_model("palm_coconut", "palm_date")
    palm_bushes = fab_model("tropical_palm_a", "tropical_palm_b", "tropical_palm_c")
    fab_shrubs = fab_plant("downy_willow_wknlfiuqx", "B", "C") + fab_plant(
        "bush_europeanspindle_set_01_wk1ncbxja", "G", "H", "I")
    poppies = fab_plant("field_poppy_vmcobd0ja", "A", "B", "D", "E", "G", "H")
    marram = fab_model("marram_grass_a", "marram_grass_b", "marram_grass_d", "marram_grass_e")
    beach_rock = fab_model("thai_beach_rock")
    # 104.23: palms on the coastal roads only — their zones name their edge, so the mountains stay palm-free
    # 125.4: only the two scanned palms; the five old ones stood black against the evening sky
    palms = [unreal.load_asset(str(d.package_name)) for d in registry.get_assets_by_path("/Game/Palms", recursive=True)
             if str(d.asset_class_path.asset_name) == "StaticMesh"]
    palms = [p for p in palms if p.get_name().startswith("palm_fab_")] or palms
    pines, cypress, agave = coast_prop("umbrella_pine_a", "umbrella_pine_b"), coast_prop("cypress"), coast_prop("agave")
    if not palms:
        unreal.log_warning("WL palms missing: run make_palm_models.py and import_assets.py")
    # 104.13: houses around the places (plastered village houses in rows, three since 105.6, street lamps) and vineyards on
    # the vigne edge. The zones name their data edge, so each decorates that stretch of the network only
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "coast_network.json")) as f:
        network = json.load(f)
    # 106.18: real houses (make_coast_models.py) instead of the cube facades: whitewashed or pale pink
    # plaster, Aegean-blue or rose shutters and doors, a terracotta tile roof or a whitewashed Cycladic one.
    # No yellow — the user does not like it
    houses = coast_house("coast_white_blue_a", "coast_white_blue_b", "coast_white_rose", "coast_pink_blue",
                         "coast_pink_rose", "coast_pergola", "coast_balcony", "coast_terrace")  # 125.4: eight kinds
    # 125.4: closed rows of houses, their fronts to the street behind the 3.5 m of paving that AddNetworkTowns lays with its
    # lamps, benches, tables, palms and cars. Knobs for the frame rate: the gaps of the three rows
    town_layers = [
        layer(palm_bushes or ph("shrub_02"), 10, (4.5, 15), (0.8, 1.3)),
        layer(ph("crystalline_iceplant"), 1.5, (4.5, 14), (1.0, 1.8), ground=True),
        layer(tall_palms, 30, (14, 28), (0.85, 1.15)),
        house_row(houses, 4.0, (0.0, 1.0), gap=4.0, scale=(0.95, 1.05), stretch=(0.95, 1.08), front_yaw=180.0),
        house_row(houses, 30.0, (0.0, 1.0), gap=10.0, scale=(0.95, 1.05), stretch=(0.95, 1.08), play=12.0, front_yaw=180.0),
        house_row(houses, 62.0, (0.0, 1.0), gap=14.0, scale=(0.9, 1.05), stretch=(0.95, 1.08), play=24.0, front_yaw=180.0),
        layer(ph("jacaranda_tree"), 25, (16, 60), (0.6, 0.9)),
        *([layer(cypress, 40, (16, 60), (0.7, 1.0))] if cypress else []),
    ]
    zones = []
    # 104.26: palms only at the lido promenade; the cliff roads of the north and west carry coastal scrub.
    # 105.5: every beach road is a palm coast — groves of tall coconut and date palms, the old palms between
    # them, palm bushes, marram grass where the ground falls to the beach, and pale rocks at the dune edge (the
    # scatter keeps everything off the sand itself, WLRoad.cpp SandTopCm). The lido's bushes start behind the
    # promenade railing (6.9 m from the centre), not on the paved walk
    for edge_id, (start, end) in COAST_BEACH_EDGES.items():
        bush_from = 4.0 if edge_id == "lido" else 2.0
        beach = [
            # 125.4: stone pines instead of palms along the south west
            layer(pines, 9, (4, 60), (0.85, 1.2)) if edge_id == "westsud" and pines else layer(tall_palms, 9, (4, 45), (0.8, 1.25)),
            layer(palms if edge_id != "westsud" or not pines else [], 45, (3, 30), (0.7, 1.0)),
            layer(palm_bushes, 6, (bush_from, 35), (0.9, 1.6)),
            layer(marram, 1.0, (6, 70), (0.9, 1.4), ground=True, sand_limit=1.4),  # 125.4: frays into the sand
            layer(beach_rock, 45, (15, 55), (1.0, 2.5)),
        ]
        z = coast_edge_zone(network, edge_id, [l for l in beach if l.get_editor_property("meshes")], start, end)
        if z:
            zones.append(z)
    # 105.10: the sand island of Isola dei Pini is a palm forest — dense tall palms beside its sand tracks, the old
    # palms and the tall ones further in, palm bushes and marram grass between. Sand layers stand only on the
    # island (and every other layer keeps off it). The bridges only touch the island at one end: sospeso lands on
    # it after 3.6 of its 4.1 km, laguna leaves it after 0.5 of 12.2 km — the zones cover just those stretches
    pini_palms = [l for l, m in (
        (layer(tall_palms, 3.5, (7, 60), (0.75, 1.3), sand=True), tall_palms),  # 105.11: clumps, not a hedge
        (layer(palms, 12, (20, 250), (0.7, 1.0), sand=True), palms),  # 125.4: palm_fab_cluster has 188 000 triangles
        (layer(tall_palms, 6, (20, 250), (0.9, 1.3), sand=True), tall_palms),
        (layer(tall_palms, 20 if pines else 10, (250, 600), (0.9, 1.3), sand=True), tall_palms),
        (layer(pines, 20, (250, 600), (0.9, 1.2), sand=True), pines),
        (layer(palm_bushes, 3, (2, 25), (0.9, 1.6), sand=True), palm_bushes),
        (layer(marram, 1.0, (6, 50), (0.9, 1.4), ground=True, sand=True), marram),
    ) if m]
    for edge_id, start, end in (("piniost", 0.0, 1.0), ("piniwest", 0.0, 1.0), ("sospeso", 0.85, 1.0),
                                ("laguna", 0.0, 0.05)):
        z = coast_edge_zone(network, edge_id, pini_palms, start, end)
        if z:
            zones.append(z)
    place_spans = {}  # 104.18: the farm zones keep clear of the places and their house rows
    for place in network["places"]:
        if place["kind"] in ("town", "village", "harbour"):
            # 105.6: ±320 m (was 260) — the three house rows need room past the junction on every edge
            for z, edge in coast_place_zones(network, place, 320.0, town_layers):
                z.set_editor_property("owns_roadside", True)  # 125.4: no boulders and scrub of the world in the front gardens
                zones.append(z)
                place_spans.setdefault(edge, []).append((z.get_editor_property("start_fraction"),
                                                         z.get_editor_property("end_fraction")))
    # 104.18: a farmhouse or villa every 160 m along every road (bridges stay free), so the long stretches
    # between the places are lived-in instead of empty. The places' own stretches keep their town rows, and
    # the vineyard and promenade edges keep their own decoration
    # 105.6: a low villa every 700 m in the same whitewashed and accent houses as the places, instead of a white
    # or yellow block every 160 m — the lone blocks in the fields were part of the bleak look
    # 106.23: scale and stretch are for the 7.4-9 m real houses, not the old 1 m cube facades that took 9-12
    # (9-12 m wide, stretch 0.45-0.6): with the real meshes those villas spanned 67-108 m in wall width and
    # stood 28-58 m high
    farm_layers = [
        layer(houses, 700, (25, 60), (0.85, 1.0), True, stretch=(0.85, 1.0)),
        layer(ph("crystalline_iceplant"), 4, (0.5, 6), (1.0, 1.8), ground=True),
    ]
    for e in network["edges"]:
        if e.get("bridge") or e["id"] in ("vigne", "lido"):
            continue
        spans = sorted(place_spans.get(e["id"], []))
        start = 0.04
        for a, b in spans:
            if a > start:
                z = coast_edge_zone(network, e["id"], farm_layers, start=start, end=a)
                if z:
                    zones.append(z)
            start = max(start, b)
        if start < 0.96:
            z = coast_edge_zone(network, e["id"], farm_layers, start=start, end=0.96)
            if z:
                zones.append(z)
    # 104.13: vineyard rows as lines of low shrubs at fixed distances, each item turned with the road
    # (along=True) so the pieces form rows parallel to it; no vine model exists in the Poly Haven set,
    # and the rows stand too far from the road to see leaves up close
    # 125.4: a vine model at last: closed rows on trellises in three vineyards, a winery behind an avenue of cypresses at the end
    # of the last one and a hut in the middle of the second
    rows = coast_prop("vine_row")
    vineyard = [layer(rows, 4.0, (D, D), (1.0, 1.0), section=section, along=True, run=True, follow_slope=True, cull=VINE_CULL_M)
                for section in VINE_SECTIONS for D in VINE_ROWS] if rows else [
        layer(ph("shrub_02"), 2.6, (D, D), (0.7, 0.95), along=True) for D in (14, 24, 34, 44, 54, 64)]
    vigne_m = next(e["length_m"] for e in network["edges"] if e["id"] == "vigne")
    winery, hut = VINE_SECTIONS[2][1] + 0.003, sum(VINE_SECTIONS[1]) / 2.0
    vineyard += [
        layer(ph("grass_medium_02"), 2.2, (12, 66), (1.0, 1.5), ground=True),
        house_row(coast_house("coast_balcony", "coast_terrace", "coast_pergola"), 9.0, (winery, winery + 70.0 / vigne_m), gap=6.0, front_yaw=180.0),
        # one house on each side: the section is just long enough for one
        house_row(coast_house("coast_white_blue_b"), 3.0, (hut, hut + 14.0 / vigne_m), front_yaw=180.0)]
    if cypress:
        vineyard.append(layer(cypress, 9, (2.5, 2.5), (0.85, 1.1), section=(winery - 200.0 / vigne_m, winery), run=True, along=True))
    vine = coast_edge_zone(network, "vigne", vineyard)
    if vine:
        zones.append(vine)
    zones += coast_walls(network, place_spans)
    # 125.4: the capes: agaves and pale rock
    for place in network["places"]:
        if place["kind"] == "cape":
            cape = ([layer(agave, 7, (2, 25), (0.8, 1.3))] if agave else []) + ([layer(beach_rock, 30, (8, 60), (1.5, 3.0))] if beach_rock else [])
            zones += [z for z, _ in coast_place_zones(network, place, 1200.0, cape, reach_m=900.0)] if cape else []
    # 104.14: lamps and benches along the promenade (the C++ side lays the paving and the railing on the
    # sea side of the lido edge), off the asphalt on the walk
    promenade = coast_edge_zone(network, "lido", [
        # Offsets count from the asphalt edge (3.5 m): lamps land at 5.0-5.4 m, benches at 4.6-5.0 m from the
        # centre, inside the 3.7-6.7 m walk and clear of the railing at 6.9 m
        # 105.11: sea_side — the walk is on the sea side only, opposite stood tables and crates on the lawn
        layer(ph("street_lamp_01"), 35, (1.2, 1.6), (1.0, 1.0), sea_side=True),
        layer(ph("painted_wooden_bench"), 90, (0.5, 0.9), (1.0, 1.0), True, sea_side=True),
        layer(ph("outdoor_table_chair_set_01_merged"), 70, (1.1, 1.7), (1.0, 1.0), True, sea_side=True),  # 125.4: whole sets
        # 105.11: a low palm bush instead of the empty dark planter crate
        layer(palm_bushes or ph("shrub_02"), 25, (1.2, 1.6), (0.5, 0.7), sea_side=True),
    ], start=0.21, end=0.79)  # only where the C++ walk is paved (3.5 km margin each end)
    if promenade:
        zones.append(promenade)
    r = road(
        lined_road_material=unreal.load_asset("/Game/Materials/M_Road_Coast"),  # 125.1: lines and worn tracks in the asphalt
        # 125.4: what AddNetworkTowns, the quays, beaches and salt pans take by name
        wild_props=coast_prop("surfboard", "surf_rack", "flamingo_stand", "flamingo_feed", "gull_body", "gull_wing", "gull_sitting",
                              "salt_heap", "sails_set"),
        harbor_props=ph("street_lamp_01", "painted_wooden_bench", "outdoor_table_chair_set_01_merged", "dead_tree_trunk") + tall_palms,
        harbor_sailboats=coast_prop("sailboat"),
        houses_keep_out=True,  # no palm in a wall, no house in another
        lamp_lights=True,  # 125.5: light under the nearest lamps; -wlnolamps measures it
        # 4 m keeps the beach and the road edges readable; measured in 104.1: 141 s bake, 864 MB map
        network_json="Scripts/coast_network.json",
        landscape_quad_m=4.0,
        terrain_margin_m=1500.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Coast"),
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=25.0,
        center_line=True,
        bird_flocks=12,
        bird_fractions=coast_bird_fractions(network),  # 125.4: gulls where water and people are
        branch=False,  # the network replaces lap and side paths
        # 104.26: a parapet on the sea side of every cliff road (AddNetworkParapets), not the steel rail; whitewashed
        # M_Stone_Wall_Coast since 105.13
        roadside_walls=True,
        roadside_zones=zones,
        sea_clearance_m=0.0,  # the data carries the heights, the sea lies at Z 0
        # 104.11: boats and buoys find the water of the land field on every side (AddSeaBoats)
        # 105.8: a white motor cruiser instead of the 17th-century Dutch ship (the Fab boats of make_fab_models.py;
        # without the download the Poly Haven ships stay)
        sea_boats=fab_model("boat_motor") or ph("dutch_ship_medium"),
        sea_mark=(ph("lateral_sea_marker") or [None])[0],
        # 104.12: ships at the harbour quays of Portavela and Calafonda; 105.8: cruisers in the town harbour,
        # sailing dinghies at the fishing village
        harbor_boats=fab_model("boat_motor") or ph("dutch_ship_medium"),
        harbor_fishing_boats=fab_model("boat_sail") or ph("ship_pinnace"),
        # 105.6: the red and white lighthouse model at both capes; without it the towers of cubes
        lighthouse_mesh=(fab_model("lighthouse") or [None])[0],
        # 106.18: a real coast house as the keeper's house beside each lighthouse instead of a white cube
        lighthouse_house_mesh=(coast_house("coast_white_blue_b") or [None])[0],
        # 104.9: trees, shrubs and rocks along every edge of the network, not only the first.
        # 104.18: the island read bare — twice the trees, three times the undergrowth, succulents and flowers
        scatter_branches=True,
        scatter_layers=[
            # 105.5: green woods instead of an olive savanna — denser near the road, a far band out to 800 m so
            # the hills behind read green, and a jacaranda now and then for colour
            # 105.11: a little fewer and farther from the verge (an orchard row along the road before), the
            # budget goes to undergrowth and flowers
            layer(trees, 4.0, (6, 80), (1.4, 2.8)),
            layer(trees, 4, (80, 120), (1.8, 2.6)),
            layer(trees, 6, (120, 400), (1.9, 2.8)),
            layer(trees, 12, (400, 800), (2.0, 3.0)),
            layer(ph("jacaranda_tree"), 30, (8, 150), (0.5, 0.85)),  # 105.11: three times as many
            # Maquis: shrubs, grass, succulents, flowers, rocks
            layer(ph("shrub_02", "shrub_03", "shrub_04"), 1.6, (1, 40), (1.0, 2.0), ground=True),
            # 104.26: the scanned coastal grass instead of the old Poly Haven lawn (alpine_grass, 94.5). 125.4: half as many, the
            # meadow ring draws the first 32 m; 0.85 if the verge looks bald behind it
            coastal_grass(1.0, (0, 14)),
            # 105.5: ice plant only; the Karoo succulent read as desert
            layer(ph("crystalline_iceplant"), 3.0, (0.5, 12), (1.0, 1.8), ground=True),
            # 105.11: scanned willow and spindle shrubs and red poppies at the verge (no yellow dandelions)
            *([layer(fab_shrubs, 3.0, (4, 60), (1.4, 2.2), ground=True)] if fab_shrubs else []),
            *([layer(poppies, 3.0, (0.5, 15), (1.0, 1.4), ground=True)] if poppies else []),
            # 105.13: the inland read as a park — island trees on a bare lawn past 60 m. Macchia instead: a far band of
            # large shrub clumps that stays visible from the drone (non-ground, 6 km cull; ~40k instances), dense
            # scrub further into the fields as ground cover (~129k at detail 4) and poppy patches in the fields
            # (~108k at detail 4); about +8 % of the Coast decor. No cypress, stone pine or dry-stone wall mesh is
            # imported, so the scrub carries the look
            layer(ph("shrub_02", "shrub_03", "shrub_04"), 10, (60, 350), (2.2, 3.6)),
            layer(fab_shrubs + ph("shrub_02", "shrub_03", "shrub_04"), 5.0, (35, 160), (1.6, 3.0), ground=True),
            *([layer(poppies, 6.0, (15, 70), (1.2, 1.8), ground=True)] if poppies else []),
            # 104.19: coast_rocks_01 is a whole 60 x 42 m rock field, not a boulder. A field scattered every 20 m
            # is up to 150 m wide and rigid: only its lowest point touches the ground, the stones over a dip hang
            # in the air. Single rocks only
            # 105.5: without the red Namaqualand boulder of the Karoo
            layer(ph("boulder_01", "coast_rocks_05"), 30, (2, 60), (0.8, 1.5)),
        ],
    )
    place_coast_squares(r, network)
    levels.save_current_level()


# 121.4 The three places of the Villages, as sections of the lap and of their rings (-1 = lap, 0-2 = Dorf-, Mühlen-, Bergrunde).
# Offsets are metres from the middle of the road, right of the riding direction positive
CLAY_LAP, BAVARIAN_LAP, CHINESE_LAP = (0.045, 0.135), (0.38, 0.50), (0.79, 0.90)
CLAY_RING, BAVARIAN_RING, CHINESE_RING = (0.40, 0.58), ((0.36, 0.47), (0.57, 0.66)), (0.38, 0.58)
VILLAGE_HERDS = (
    (0.050, 1, 48.0, 11.0, ("Cow", "Cow", "Horse", "Cow", "Cow")),
    (0.320, -1, 50.0, 12.0, ("Cow", "Cow", "Donkey", "Cow", "Cow")),
    (0.700, 1, 50.0, 12.0, ("Horse", "Alpaca", "Cow", "Alpaca", "Horse")),
)
# Text, detail, path, fraction: 40 m before the place, on the rings before the first house
VILLAGE_SIGNS = (
    ("Lehmdorf", "", -1, 0.0418), ("Oberried", "", -1, 0.3768), ("Longshan", "", -1, 0.7868),
    ("Lehmdorf", "Dorfrunde", 0, 0.390), ("Oberried", "Mühlenrunde", 1, 0.350), ("Longshan", "Bergrunde", 2, 0.370),
)
# (path, fraction, offset, clearing radius, pieces); a piece is (mesh, metres along the road, metres further away from it,
# turn in degrees, scale), its front to the road at turn 0. A square comes first, the rest of its group stands on it
MILL = (1, 0.52, 52.0)  # the plane of the wheel; the house stands 4.95 m nearer to the road (village_props.MILL_AXLE)
VILLAGE_SITES = (
    (-1, 0.076, 11.0, 15.0, (("village_square_clay", 0, 0, 0, 1.0), ("clay_well", -7.0, 0.5, 0, 1.0),
                             ("market_stall", 1.0, -0.5, 0, 1.0), ("market_stall", 6.5, 1.0, -20, 1.0),
                             ("jacaranda_tree", -2.5, 4.5, 40, 0.55),
                             ("goat", -10.5, 2.5, 70, 1.0), ("goat", -11.5, 0.0, 200, 1.0), ("goat", 11.0, 3.5, 310, 1.0))),
    (-1, 0.433, -11.0, 15.0, (("village_square_stone", 0, 0, 0, 1.0), ("maypole", 6.0, 1.0, 0, 1.0),
                              ("painted_wooden_bench", -5.0, 2.0, 0, 1.0), ("painted_wooden_bench", -8.5, 2.0, 0, 1.0),
                              ("fab_tree", -10.5, 3.0, 0, 0.8))),
    (-1, 0.433, -29.0, 10.0, (("church_corvara", 0, 0, 0, 1.0),)),
    (-1, 0.4352, -14.5, 9.0, (("gasthaus", 0, 0, 0, 0.95), ("dog", -5.5, -6.3, 30, 1.0))),
    (-1, 0.4364, -14.5, 5.0, (("tractor", 0, 0, 75, 1.0),)),
    (-1, 0.797, 0.0, 11.0, (("paifang", 0, 0, 90, 1.0),)),
    (-1, 0.82, 16.0, 6.0, (("pavilion", 0, 0, 0, 1.0),)),
    # Hens in gaps of the clay rows, on the Dorfrunde and at the mill
    (-1, 0.098, 11.0, 4.0, (("hen", -1.5, 0, 20, 1.0), ("hen_brown", 0.4, 1.2, 140, 1.0), ("hen", 1.6, -0.6, 250, 1.0),
                            ("hen_brown", -0.6, -1.3, 300, 1.0), ("hen", 2.4, 1.4, 80, 1.0), ("hen_brown", -2.4, 1.6, 190, 1.0),
                            ("rooster", 0.2, 0.0, 35, 1.0))),
    (-1, 0.118, -11.0, 4.0, (("hen_brown", -1.5, 0, 20, 1.0), ("hen", 0.4, 1.2, 140, 1.0), ("hen_brown", 1.6, -0.6, 250, 1.0),
                             ("hen", -0.6, -1.3, 300, 1.0), ("hen_brown", 2.4, 1.4, 80, 1.0), ("hen", -2.4, 1.6, 190, 1.0),
                             ("rooster", 0.2, 0.0, 215, 1.0))),
    (0, 0.51, 11.0, 4.0, (("hen", -1.5, 0, 20, 1.0), ("hen_brown", 0.4, 1.2, 140, 1.0), ("hen_brown", 1.6, -0.6, 250, 1.0),
                          ("hen", -0.6, -1.3, 300, 1.0), ("rooster", 0.2, 0.0, 35, 1.0))),
    (1, 0.52, 34.0, 14.0, (("hen", -1.5, 0, 20, 1.0), ("hen_brown", 0.4, 1.2, 140, 1.0), ("hen", 1.6, -0.6, 250, 1.0),
                           ("hen_brown", 3.6, -1.3, 300, 1.0), ("rooster", 0.2, 0.0, 35, 1.0))),
    (1, 0.52, 18.0, 12.0, ()),  # the view of the mill
    (1, 0.52, 48.0, 11.0, ()),  # the mill house itself, which stands on the height of the water (place_mill)
    (-1, 0.60, 50.0, 12.0, (("sheep", -4.0, 0, 20, 1.0), ("sheep", 1.0, 3.5, 140, 1.0), ("sheep", 4.5, -1.5, 250, 1.0),
                            ("sheep", -1.0, -4.5, 300, 1.0), ("sheep", 6.0, 4.0, 80, 1.0))),
) + tuple((-1, fraction, side * 5.3, 0.0, ((mesh, 0, 0, 0, 1.0),)) for fraction, side, mesh in (
    (0.8460, 1, "lantern_string"), (0.8472, -1, "street_lantern"), (0.8484, -1, "lantern_string"), (0.8496, 1, "street_lantern"),
    (0.8508, 1, "lantern_string"), (0.8520, -1, "street_lantern"), (0.8532, -1, "lantern_string"), (0.8544, 1, "street_lantern"),
    (0.8556, 1, "lantern_string"), (0.8568, -1, "street_lantern")))
VILLAGE_ON_CURB = 4.5  # metres from the middle of any road that every piece keeps


class VillagePaths:
    """The lap (-1) and the side paths of a built road, in the order of branch_start_fractions; cm."""

    def __init__(self, r):
        splines = sorted(r.get_components_by_class(unreal.SplineComponent), key=lambda s: s.get_spline_length(), reverse=True)
        lap, rest = splines[0], splines[1:]
        self.paths = {-1: lap}
        for i, fraction in enumerate(r.get_editor_property("branch_start_fractions")):
            at = self.location(lap, fraction * lap.get_spline_length())
            # a side path leaves the lap at its start fraction (counted in spline points, so nearly)
            self.paths[i] = min(rest, key=lambda s: math.hypot(self.location(s, 0.0).x - at.x, self.location(s, 0.0).y - at.y))
        assert len(set(p.get_name() for p in self.paths.values())) == len(self.paths), "WL villages: side paths mixed up"
        self.points = []
        for s in self.paths.values():
            n = int(s.get_spline_length() / 200.0) + 1
            self.points += [self.location(s, s.get_spline_length() * i / n) for i in range(n + 1)]

    @staticmethod
    def location(spline, distance):
        return spline.get_location_at_distance_along_spline(distance, unreal.SplineCoordinateSpace.WORLD)

    def frame(self, path, fraction):
        """Point on the road and the riding direction as a unit vector."""
        s = self.paths[path]
        at = fraction * s.get_spline_length()
        d = s.get_direction_at_distance_along_spline(at, unreal.SplineCoordinateSpace.WORLD)
        size = math.hypot(d.x, d.y)
        return self.location(s, at), d.x / size, d.y / size

    def spot(self, path, fraction, offset, along=0.0, out=0.0):
        """Point beside the road and the yaw that turns a front on -Y to it."""
        p, dx, dy = self.frame(path, fraction)
        side = -1.0 if offset < 0.0 else 1.0
        across = offset + side * out
        yaw = math.degrees(math.atan2(dy, dx)) + (180.0 if side < 0.0 else 0.0)
        return (p.x + (dx * along - dy * across) * 100.0, p.y + (dy * along + dx * across) * 100.0, p.z, yaw)

    def clear_m(self, x, y):
        return min(math.hypot(p.x - x, p.y - y) for p in self.points) / 100.0


def village_clearings(paths):
    out = [(-1, fraction, side * offset, radius + 4.0) for fraction, side, offset, radius, _ in VILLAGE_HERDS]
    out += [(path, fraction, offset, radius) for path, fraction, offset, radius, _ in VILLAGE_SITES if radius > 0.0]
    return [unreal.Vector(*paths.spot(path, fraction, offset)[:2], radius * 100.0) for path, fraction, offset, radius in out]


def prepare_villages(r):
    """Before the bake: the fields end at the clearings, the boards stand on their points of the lines."""
    paths = VillagePaths(r)
    clearings = village_clearings(paths)  # before the first property is set: that rebuilds the road and its splines
    signs = []
    for text, detail, path, fraction in VILLAGE_SIGNS:
        s = unreal.WLRoadSign()
        s.set_editor_property("at", paths.frame(path, fraction)[0])
        s.set_editor_property("kind", unreal.WLRoadSignKind.TOWN)
        s.set_editor_property("text", text)
        s.set_editor_property("detail", detail)
        signs.append(s)
    r.set_editor_property("road_signs", signs)
    r.set_editor_property("clearings", clearings)


def village_piece(name):
    if name == "fab_tree":
        found = fab_mesh("Fab/Models/fab_tree/StaticMeshes/fab_tree") or ph("tree_small_02")
        return found[0]
    if name in ("jacaranda_tree", "painted_wooden_bench"):
        return ph(name)[0]
    if name in ("church_corvara", "goat", "sheep", "dog"):
        return sella(name)
    return village(name)[0]


def stand_village(mesh, x, y, z, yaw, scale):
    actor = spawn(unreal.StaticMeshActor)
    actor.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    actor.set_actor_location(unreal.Vector(x, y, z), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    return actor


def place_village(r):
    """Squares, church, gate, pavilion, animals and the mill of VILLAGE_SITES on the baked ground."""
    paths = VillagePaths(r)
    count = 0
    for path, fraction, offset, _, pieces in VILLAGE_SITES:
        top = None
        for name, along, out, turn, scale in pieces:
            mesh = village_piece(name)
            x, y, z, yaw = paths.spot(path, fraction, offset, along, out)
            yaw += turn
            b = mesh.get_bounds()
            low = (b.origin.z - b.box_extent.z) * scale
            if name.startswith("village_square") or low < -20.0:  # it has a foundation: on the highest ground
                ground_z = footprint_ground(None, mesh, x, y, yaw, scale, z, max) - 5.0
                if name.startswith("village_square"):
                    top = ground_z + (b.origin.z + b.box_extent.z) * scale
            elif top is not None and abs(along) < 13.0 and abs(out) < 6.0:
                ground_z = top - low - 1.0
            else:
                ground_z = footprint_ground(None, mesh, x, y, yaw, scale, z) - low - 3.0
            if name.endswith("_tree"):
                assert paths.clear_m(x, y) > 6.0, "WL villages: %s stands %.1f m from a road" % (name, paths.clear_m(x, y))
            elif name != "paifang":  # its posts stand 5 m from the middle (village_props.selftest)
                c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
                near = min(paths.clear_m(x + px * c - py * s, y + px * s + py * c)
                           for px in ((b.origin.x - b.box_extent.x) * scale, b.origin.x * scale, (b.origin.x + b.box_extent.x) * scale)
                           for py in ((b.origin.y - b.box_extent.y) * scale, (b.origin.y + b.box_extent.y) * scale))
                assert near >= VILLAGE_ON_CURB, "WL villages: %s at %.4f of path %d stands %.2f m from a road" % (name, fraction, path, near)
            stand_village(mesh, x, y, ground_z, yaw, scale)
            count += 1
    # The mill: its floor 30 cm above the water of its pond, which lies 116 cm below the road beside it (FindOasisSpots)
    path, fraction, offset = MILL
    x, y, z, yaw = paths.spot(path, fraction, offset - 4.95)
    stand_village(village("mill_house")[0], x, y, z - 86.0, yaw, 1.0)
    unreal.log("WL villages: %d pieces at %d sites" % (count + 1, len(VILLAGE_SITES)))


def path_site(path, fraction, offset, radius=40.0, kind=0):
    s = unreal.WLPathSite()
    for key, value in (("branch", path), ("fraction", fraction), ("offset_m", offset), ("radius_m", radius), ("kind", kind)):
        s.set_editor_property(key, value)
    return s


def street_zone(path, start, end, street):
    z = unreal.WLStreetZone()
    for key, value in (("branch", path), ("start_fraction", start), ("end_fraction", end), ("street", unreal.load_asset("/Game/Materials/" + street)),
                       ("yard", unreal.load_asset("/Game/Materials/M_Village_Yard"))):
        z.set_editor_property(key, value)
    return z


def build_villages():
    new_map("Villages")
    # Rolling farmland in late summer: warm sun, light haze. unreal.Color counts b, g, r, a without names (121.4)
    environment(-38, 145, 9.5, unreal.Color(r=255, g=246, b=230, a=255), 0.0013, unreal.LinearColor(0.45, 0.55, 0.62, 1))
    grading(1.0, 1.03, (1.01, 1.0, 0.97), 0.0)
    # 79.4 one style per place: clay huts in the first, Bavarian farmhouses in the second, Chinese courtyards in the third.
    # Each set is built by make_village_models.py at real size
    clay = village("clay_hut_round", "clay_courtyard", "clay_storehouse")
    bavarian = village("bauernhaus", "gasthaus", "austragshaus")
    chinese = village("chinese_house", "chinese_compound", "chinese_gate")
    trees = ph("tree_small_02")
    linden = fab_mesh("Fab/Models/fab_tree/StaticMeshes/fab_tree") or trees
    spindle = fab_plant("bush_europeanspindle_set_01_wk1ncbxja", "G", "H", "I")
    hedge = spindle or ph("shrub_03")
    shrubs = fab_plant("downy_willow_wknlfiuqx", "B", "C") + spindle or ph("shrub_03")
    poppies = fab_plant("field_poppy_vmcobd0ja", "A", "B", "D", "E", "G", "H")
    rushes = fab_plant("toad_rush_vdtmcbeia", "C", "D", "G", "H") or ph("weed_plant_02")

    def rows(houses, setback, play, gap, scale, section, **more):
        return house_row(houses, setback, section, gap, scale, stretch=(0.95, 1.08), play=play, front_yaw=180.0, branches=False, **more)

    def yard(meshes, spacing, section, scale=(1.0, 1.0), **more):
        """What stands in front of the houses, clear of asphalt and doors."""
        return layer(meshes, spacing, (1.2, 2.4), scale, section=section, along=True, branches=False, **more)

    yard_wood = [sella("wood_stack")]
    churns = [sella("milk_churn")]
    clay_goods = ph("wooden_barrels_01", "wooden_crate_01", "planter_box_01")
    benches = ph("planter_box_02", "painted_wooden_bench")
    r = road(
        prepare=prepare_villages,
        lamp_lights=True,  # 121: the lanterns of Oberried
        seed=41,
        # Segments: sprint through the first village, climb to the hill village, lap from the start arch. 121.4: the hill
        # changed climb and lap, so both start new best times
        segments=[
            segment("Dorf-Sprint", unreal.WLSegmentKind.SPRINT, 0.06, 0.11),
            segment("Hügel-KOM", unreal.WLSegmentKind.CLIMB, 0.72, 0.82, revision=1),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0, revision=1),
        ],
        bird_flocks=4,
        length_km=12.0,
        hill_height_m=55.0,
        hill_frequency=3.0,
        hill_amplitude_m=9.0,
        hill_scale_m=420.0,
        # 121.4: Longshan lies on a hill, 30 m so that the world stays an easy one
        climb_height_m=30.0,
        climb_radius_m=1100.0,
        climb_top_fraction=0.82,
        curviness=0.3,
        mountain_height_m=320.0,
        mountain_start_m=450.0,
        road_width_m=7.0,
        # 121.4: level ground for houses, squares and yards
        flat_width_m=12.0,
        blend_width_m=40.0,
        # Three places, each with a ring of its own: ride out, do a lap there, ride back. The route list
        # combines neighbouring places, so a ride goes from village to village instead of around one circle.
        branch_start_fractions=[0.10, 0.46, 0.78],
        branch_end_fractions=[0.24, 0.58, 0.90],
        branch_bulges_m=[260, 320, 280],
        branch_loop_radii_m=[180, 150, 200],
        branch_names=["Dorfrunde", "Mühlenrunde", "Bergrunde"],
        branch_max_grade_pct=15.0,  # 103.2: the Dorfrunde climbed at 24.9 %
        branch_edge_lines=True,
        # 91.3 manhole covers through the three villages; also where the lawn of the places lies and people stand. The
        # Bavarian one reaches past its orchard
        drain_mesh=(ph("water_manhole_cover_merged") or [None])[0],
        manhole_sections=[unreal.Vector2D(*CLAY_LAP), unreal.Vector2D(BAVARIAN_LAP[0], 0.527), unreal.Vector2D(*CHINESE_LAP)],
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        # Trees also along the side paths; every row of houses names its own path
        scatter_branches=True,
        houses_keep_out=True,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Villages"),
        center_line=True,
        # 121.2, 121.4: fields between the places, with maize, bales and a tractor at its plough
        fields=True,
        maize_mesh=village("maize_block")[0],
        bale_mesh=village("bale_wrapped")[0],
        tractor_mesh=village("tractor")[0],
        plough_mesh=village("plough")[0],
        power_wires=True,
        street_zones=[
            street_zone(-1, 0.070, 0.082, "M_Village_Earth"),
            street_zone(-1, 0.425, 0.440, "M_Village_Cobble"),
            street_zone(-1, 0.845, 0.857, "M_Village_Cobble"),
            street_zone(0, 0.472, 0.509, "M_Village_Earth"),
            street_zone(1, 0.400, 0.440, "M_Village_Cobble"),
            street_zone(2, 0.462, 0.499, "M_Village_Cobble"),
        ],
        # The village pond of Oberried and the mill pond in the middle of the Mühlenrunde
        pond_sites=[path_site(-1, 0.443, 62.0), path_site(1, 0.52, 62.0)],
        oasis_trees=trees,
        pond_plants=rushes,
        pond_birds=village("duck"),
        mill_site=path_site(*MILL),
        mill_wheel_mesh=village("mill_wheel")[0],
        # 121.5: the bell of the church, the roosters, the market
        sound_sites=[path_site(-1, 0.433, -29.0, kind=0), path_site(-1, 0.098, 11.0, kind=1), path_site(-1, 0.118, -11.0, kind=1),
                     path_site(0, 0.51, 11.0, kind=1), path_site(1, 0.52, 34.0, kind=1), path_site(-1, 0.076, 11.0, kind=2)],
        scatter_layers=[
            # 121.4: detached houses with their doors to the street; a looser row behind the first
            rows(clay, 3.0, 2.5, 3.5, (1.0, 1.2), CLAY_LAP),
            rows(clay, 21.0, 6.0, 10.0, (1.0, 1.2), CLAY_LAP),
            rows(bavarian, 3.5, 2.5, 5.0, (0.85, 0.95), BAVARIAN_LAP),
            rows(bavarian, 21.0, 6.0, 10.0, (0.85, 0.95), BAVARIAN_LAP),
            rows(chinese, 3.0, 1.5, 2.5, (0.9, 1.05), CHINESE_LAP),
            rows(chinese, 21.0, 6.0, 10.0, (0.9, 1.05), CHINESE_LAP),
            rows(clay, 3.0, 2.5, 6.0, (1.0, 1.2), CLAY_RING, only_branch=0),
            rows(bavarian, 3.5, 2.5, 6.0, (0.85, 0.95), BAVARIAN_RING[0], only_branch=1),
            rows(bavarian, 3.5, 2.5, 6.0, (0.85, 0.95), BAVARIAN_RING[1], only_branch=1),
            rows(chinese, 3.0, 1.5, 6.0, (0.9, 1.05), CHINESE_RING, only_branch=2),
            # Single farms between the fields
            rows(bavarian, 8.0, 10.0, 90.0, (0.9, 1.0), (0.53, 0.62)),
            layer(ph("street_lamp_01"), 35, (0.3, 0.5), (1.0, 1.0), True, section=BAVARIAN_LAP, branches=False),
            # In front of the houses, one kind per layer
            yard(yard_wood, 45, BAVARIAN_LAP),
            yard(churns, 60, BAVARIAN_LAP),
            yard([sella("shrine")], 700, BAVARIAN_LAP),
            yard(benches, 70, BAVARIAN_LAP),
            yard(clay_goods, 60, CLAY_LAP),
            yard(benches, 70, CHINESE_LAP),
            yard(clay_goods, 60, CLAY_RING, only_branch=0),
            yard(yard_wood + churns, 50, BAVARIAN_RING[0], only_branch=1),
            yard(yard_wood + churns, 50, BAVARIAN_RING[1], only_branch=1),
            yard(benches, 70, CHINESE_RING, only_branch=2),
            # Fence of the orchard, hedges at clay and Chinese houses, open at the squares and their streets
            layer([sella("fence")], 3.9, (1.0, 1.8), (1.0, 1.0), section=(0.503, 0.527), along=True, run=True, branches=False),
        ] + [layer(hedge, 1.4, (0.9, 1.4), (0.8, 1.1), section=section, branches=False)
             for section in ((CLAY_LAP[0], 0.070), (0.082, CLAY_LAP[1]), (CHINESE_LAP[0], 0.845), (0.857, CHINESE_LAP[1]))] + [
            # Trees. The plots of the fields keep about half of these free, so the spacings of the old map stay (121.4)
            layer(trees, 12, (4, 140), (0.9, 1.5)),
            layer(trees, 10, (140, 500), (1.1, 1.6)),
            layer(ph("jacaranda_tree"), 40, (8, 120), (0.35, 0.6), section=(0.0, 0.18)),
            # Avenue into Oberried, orchard behind it, poplars before and behind Longshan
            layer(linden, 14, (3.0, 3.0), (0.8, 0.9), section=(0.355, 0.374), along=True, run=True, branches=False),
        ] + [layer(trees, 7, (offset, offset), (0.6, 0.75), section=(0.505, 0.525), along=True, run=True, branches=False)
             for offset in (20.0, 27.0, 34.0, 41.0)] + [
            layer(trees, 10, (6.0, 6.0), (0.8, 0.8), section=section, stretch=(2.2, 2.6), along=True, run=True, branches=False)
            for section in ((0.745, 0.775), (0.905, 0.93))] + [
            layer(shrubs, 6, (3, 40), (0.7, 1.1), ground=True),
            # 121.4: the meadow ring draws the grass near the road; this is for the low detail levels, which have none
            layer(ph("grass_medium_02"), 6, (0, 25), (1.0, 2.0), ground=True),
            layer(rushes, 6, (0.5, 8), (1.0, 1.4), ground=True),
        ] + ([layer(poppies, 4, (0.5, 8), (1.0, 1.3), ground=True)] if poppies else []) + [
            layer(ph("boulder_01"), 60, (5, 120), (1.0, 2.2)),
            edge_stones("boulder_01"),
            # 87.5 the power line runs between the places, where no house row stands at the kerb
        ] + power_line((0.14, 0.353), (0.64, 0.742), front_yaw=90.0) + fab_forest(14.0, (10, 200)),
    )
    # 87.7 pastures in the fields behind the house rows: cattle and horses, alpacas
    place_pastures(r, VILLAGE_HERDS)
    r.set_editor_property("clearings", village_clearings(VillagePaths(r)))  # place_pastures keeps only those of its herds
    place_village(r)
    levels.save_current_level()


def desert_model(name):
    """123.3: a model of make_desert_models.py."""
    path = "/Game/Desert/Models/%s/StaticMeshes/%s" % (name, name)
    found = unreal.load_asset(path)
    assert found, "missing mesh %s: run Scripts/make_desert_models.py, then import_assets.py and setup_materials.py" % path
    return found


DESERT_CANYON = (0.482, 0.518)   # the closed rows of rock; the ground behind them rises 45 m before and after
DESERT_CAMP = (0.437, 38.0)      # share of the lap, metres right of the middle of the road (the inner side)
DESERT_FORT = (0.965, 220.0)
# Table mountains outside the lap: share of the lap, metres to the left, model. None within 700 m of the climb. The knob for the horizon
DESERT_MESAS = ((0.03, 900.0, "butte_a"), (0.12, 1100.0, "mesa_b"), (0.24, 950.0, "butte_b"), (0.33, 1150.0, "mesa_a"),
                (0.70, 900.0, "butte_a"), (0.86, 1100.0, "mesa_a"), (0.95, 950.0, "butte_b"))


def desert_pieces():
    """123.3: mountains, canyon ends, arch, camp and fort of the Desert beside the lap."""
    out = []
    for at, off, name in DESERT_MESAS:
        out += piece(desert_model(name), at, -off, 180.0)
    # The arch frames the canyon. Its road runs along the model's Y; feet reach 3 m into the ground
    out += piece(desert_model("rock_arch"), 0.4745, 0.0, 90.0, anchor="ROAD", keep=24.0)
    # The rows of rock run out to the ground at both ends. A row ends up to 22 m early where no whole piece fits: one wall
    # stands behind its last piece
    start, end = DESERT_CANYON
    for off, yaw, first, last in ((11.5, 0.0, "canyon_end_b", "canyon_end_a"), (-11.5, 180.0, "canyon_end_a", "canyon_end_b")):
        out += piece(desert_model(first), start - 0.0005, off, yaw)
        out += piece(desert_model(last), end + 0.0005, off, yaw)
        out += piece(desert_model("canyon_fill"), end - 0.0011, off, yaw, shift=(0.0, 0.2 * off, 0.0))
    # Camp: tents in a half circle open to the road, the animals between them and the fire. (model, along, out, turn)
    at, off = DESERT_CAMP
    out += piece(desert_model("fireplace"), at, off, keep=24.0)
    crate, barrels = ph("wooden_crate_01"), mesh("wooden_barrels_01", "wooden_barrels_01_barrel01")
    for model, along, across, turn in (
            (desert_model("tent_a"), -12.0, 5.0, 35.0), (desert_model("tent_b"), 0.0, 10.0, 0.0), (desert_model("tent_a"), 12.0, 5.0, -35.0),
            (desert_model("camel_rest"), -7.0, -5.0, 60.0), (desert_model("camel_rest"), -3.0, -8.0, 200.0),
            (desert_model("camel_rest"), 6.5, -6.0, 150.0), (desert_model("camel_rest"), 10.0, -3.5, 20.0),
            (desert_model("camel"), 2.5, -10.0, 170.0),
            *[(m, 6.0, 8.5, 20.0) for m in crate], *[(m, 7.2, 9.0, 75.0) for m in crate], *[(m, 6.6, 10.0, 40.0) for m in crate],
            *[(m, -6.0, 9.0, 10.0) for m in barrels]):
        # negative = nearer to the road
        out += piece(model, at, off, turn, shift=(along, across, 0.0))
    # Fort with its gate to the road, clay houses and date palms around it
    at, off = DESERT_FORT
    out += piece(desert_model("fort"), at, off, keep=50.0)
    clay = village("clay_hut_round", "clay_courtyard", "clay_storehouse")
    for kind, along, across, turn in ((0, -20.0, -13.0, 20.0), (1, -26.0, -2.0, 70.0), (2, -22.0, 9.0, 100.0), (0, -30.0, 9.0, 60.0),
                                      (1, 24.0, -9.0, -30.0), (0, 21.0, 3.0, -80.0), (2, 28.0, 5.0, -60.0), (0, 23.0, 14.0, -120.0)):
        out += piece(clay[kind], at, off, turn, shift=(along, across, 0.0))
    palms = fab_model("palm_date")
    for along, across, turn in ((-9.0, -18.0, 0.0), (-13.0, -19.0, 130.0), (12.0, -17.0, 250.0), (33.0, -4.0, 70.0), (-34.0, 1.0, 190.0)):
        out += piece(palms[0] if palms else None, at, off, turn, shift=(along, across, 0.0))
    return out


def desert_site(fraction, offset, radius, name="", drop=2.5, blend=25.0, trees=18):
    """123.3: an oasis (radius of the pond, depth, soft bank, palms) or a fire at a place beside the lap."""
    p = unreal.WLPathSite()
    for key, value in (("fraction", fraction), ("offset_m", offset), ("radius_m", radius), ("name", name), ("drop_m", drop),
                       ("blend_m", blend), ("trees", trees)):
        p.set_editor_property(key, value)
    return p


def flat_spot(fraction, offset, along, across, rim, level, salt_pan=False):
    """123.3: level ground beside the lap: half sizes and soft rim in m, height over the road."""
    p = unreal.WLFlatSpot()
    for key, value in (("fraction", fraction), ("offset_m", offset), ("half_along_m", along), ("half_across_m", across), ("rim_m", rim),
                       ("level_m", level), ("salt_pan", salt_pan)):
        p.set_editor_property(key, value)
    return p


def caravan(start, end, offset, camels):
    p = unreal.WLCaravan()
    for key, value in (("start_fraction", start), ("end_fraction", end), ("offset_m", offset), ("camels", camels)):
        p.set_editor_property(key, value)
    return p


def build_desert():
    new_map("Desert")
    # Desert: high sun, dusty haze that hides the horizon. 123.3: the warmth comes from sun and sand, not from the grading,
    # which turned the shade yellow; colours by name, the positional order is b, g, r, a
    environment(-64, 130, 10.0, unreal.Color(r=255, g=236, b=205, a=255), 0.0016, unreal.LinearColor(0.78, 0.64, 0.54, 1))
    grading(0.98, 1.05, (1.03, 1.0, 0.98), 0.0)
    boulders = ("namaqualand_boulder_02", "namaqualand_boulder_05", "namaqualand_boulder_06")
    dates, marram = fab_model("palm_date"), fab_model("marram_grass_a", "marram_grass_b", "marram_grass_d", "marram_grass_e")
    # The four lands of the lap: sand sea, quiver valley, red rock with climb and canyon, open plain
    sea, valley, rock, plain = (0.0, 0.20), (0.20, 0.45), (0.45, 0.72), (0.72, 1.0)
    # Segments: sprint through the wadi, climb through the canyon onto the mesa, lap from the start arch. 123.3: climb and lap
    # were rebuilt, their best times start anew
    r = road(
        seed=33,
        road_material=unreal.load_asset("/Game/Materials/M_Road_Desert"),  # 123.2: heat over the asphalt
        segments=[
            segment("Wüsten-Sprint", unreal.WLSegmentKind.SPRINT, 0.10, 0.16),
            segment("Mesa-KOM", unreal.WLSegmentKind.CLIMB, 0.45, 0.5627, revision=2),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0, revision=2),
        ],
        # The climb: 1.28 km with 89 m, 6.9 % on average, 9.3 % at most on both sides. 10 m more add 1.1 points to the steepest part
        climb_height_m=80.0,
        climb_radius_m=1400.0,
        climb_top_fraction=0.541,
        bird_flocks=0,
        raptor_fractions=[0.12, 0.30, 0.50, 0.535, 0.70, 0.92],  # gliding vultures
        animal_set=2,  # lizards (23.7)
        caravans=[caravan(0.893, 0.945, 45.0, 7), caravan(0.20, 0.27, 260.0, 8)],
        tumbleweeds=5,
        length_km=12.0,
        loop_aspect=0.8,
        hill_height_m=45.0,
        hill_frequency=3.0,
        # Dune ridges instead of round hills: 14 m high, 180 m apart. 123.3: half of that below the road and a wide bank
        # beside it, so one looks out over them instead of riding in a trench
        hill_amplitude_m=4.0,
        dune_height_m=14.0,
        dune_base_m=7.0,
        dune_scale_m=180.0,
        curviness=0.28,
        # Hills in the background, far out, hide the end of the landscape; the mountains are models
        mountain_height_m=180.0,
        mountain_start_m=600.0,
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=60.0,
        guard_rails=False,  # nowhere a drop of 4 m; stones line the climb
        # Three oases at places of their own, each with pond, reeds, palms and a name
        oases=True,
        oasis_count=3,
        oasis_sites=[desert_site(0.14, -50.0, 60.0, "Oase Dattelgrund"), desert_site(0.449, 56.0, 60.0, "Oase Kamelrast"),
                     desert_site(0.775, -28.0, 32.0, "Oase Palmenhain", 1.2, 7.0, 25)],
        # Without the Fab palms broad crowned trees: the island trees import without leaves and read as dead wood
        oasis_trees=dates or ph("tree_small_02", "jacaranda_tree"),
        pond_plants=fab_plant("toad_rush_vdtmcbeia", "C", "D", "G", "H"),
        oasis_grass=marram,
        oasis_bushes=fab_model("tropical_palm_a", "tropical_palm_b", "tropical_palm_c"),
        # Salt pan, camp and fort
        flat_spots=[flat_spot(0.826, 135.0, 150.0, 110.0, 30.0, -0.4, True), flat_spot(*DESERT_CAMP, 22.0, 16.0, 20.0, -0.6),
                    flat_spot(*DESERT_FORT, 45.0, 35.0, 40.0, 6.0)],
        fire_sites=[desert_site(*DESERT_CAMP, 0.0), desert_site(DESERT_FORT[0] - 0.0004, DESERT_FORT[1] - 4.0, 0.0),
                    desert_site(DESERT_FORT[0] + 0.0004, DESERT_FORT[1] - 4.0, 0.0)],
        canyon_start_fraction=0.478,
        canyon_end_fraction=0.522,
        canyon_height_m=20.0,
        lap_pieces=desert_pieces(),
        # Red soil: little in the sand sea and on the plain, most around the climb
        soil_layer=True,
        soil_sections=[unreal.Vector(*sea, 0.3), unreal.Vector(*valley, 1.1), unreal.Vector(*rock, 1.6), unreal.Vector(*plain, 0.5)],
        sand_drift_per_km=9.0,
        ad_every_m=1000.0,
        ads_one_side=True,
        own_sign_mesh=desert_model("camel_sign"),
        # Two side paths through the hinterland
        branch_start_fractions=[0.18, 0.58],
        branch_end_fractions=[0.34, 0.74],
        branch_bulges_m=[320, 420],
        branch_max_grade_pct=10.0,  # 103.2: over the dunes the second one climbed at 39.6 %. 123.3: no steeper than the climb
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Desert"),
        center_line=True,
        # 87.3: the Karoo scans of Poly Haven (Namaqualand): sandstone boulders of 1 to 9 m, quiver trees of 2 to 6 m, dry
        # rooibos and succulents as ground cover. The dead quiver trunk and branches stand upright in their scans and read
        # as posts; the scatter only turns about the vertical, so they stay out
        scatter_layers=[
            # 123.3: the canyon. Setback up to 7.5 m is the knob if a camera looks into the rock
            house_row([desert_model("canyon_wall_" + v) for v in "abc"], 4.6, DESERT_CANYON, gap=-2.0, stretch=(0.85, 1.2),
                      front_yaw=180.0, branches=False),
            layer(ph("namaqualand_stones_01"), 6, (0.6, 2.5), (0.6, 1.2), section=DESERT_CANYON, branches=False),
            # Stones along both edges from the canyon over the summit
            layer(ph(*boulders), 4.0, (0.9, 1.1), (0.22, 0.32), run=True, section=(0.525, 0.60), branches=False),
            layer(ph(*boulders), 9, (0.2, 2.5), (0.15, 0.35), section=(sea[1], 1.0)),
            # Palms over the road at the third oasis
            *([layer(dates, 9, (0.6, 5.0), (0.85, 1.15), section=(0.770, 0.780), branches=False)] if dates else []),
            # Sand sea: grass on the dunes
            *([layer(marram, 2.2, (1, 45), (0.8, 1.3), ground=True, section=sea)] if marram else []),
            layer(ph(*boulders), 90, (3, 150), (1.5, 3.5), section=sea),
            # Quiver valley
            layer(ph("quiver_tree_01", "quiver_tree_02"), 22, (3, 150), (1.5, 2.2), section=valley),
            layer(ph(*boulders), 25, (0.5, 120), (1.5, 3.5), section=valley),
            layer(ph("wild_rooibos_bush"), 7, (0, 50), (1.5, 3.0), ground=True, section=valley),
            layer(ph("cheiridopsis_succulent"), 5, (0, 30), (1.0, 2.5), ground=True, section=valley),
            layer(ph("dead_tree_trunk"), 160, (4, 60), (1.0, 1.6), section=valley),
            # Red rock
            layer(ph("namaqualand_boulder_03"), 28, (0.5, 200), (1.5, 4.0), section=rock),
            layer(ph("namaqualand_rocks_01", "namaqualand_stones_01"), 12, (0.5, 60), (0.8, 1.8), section=rock),
            layer(ph("wild_rooibos_bush"), 14, (0, 50), (1.5, 3.0), ground=True, section=rock),
            # Open plain
            layer(ph(*boulders), 110, (3, 150), (1.5, 3.5), section=plain),
            layer(ph("wild_rooibos_bush"), 18, (0, 50), (1.5, 3.0), ground=True, section=plain),
            # Boulders strewn between the dunes
            layer(ph("namaqualand_boulder_03"), 120, (150, 600), (3.0, 6.0)),
        ],
    )
    place_pastures(r, ((DESERT_CAMP[0] - 0.0005, 1, 30.0, 6.0, ("Donkey", "Donkey")),))
    # Two table mountains in the middle of the lap (m), seen from most of it
    for name, x, y, yaw in (("mesa_a", 0.0, 0.0, 0.0), ("mesa_b", -250.0, 350.0, 25.0)):
        stand(desert_model(name), x * 100.0, y * 100.0, ground(None, x * 100.0, y * 100.0, 0.0, 30000.0), yaw)
    levels.save_current_level()


# 118.2: the views over the lake: there the scatter leaves the lake side open, the snow bank is the lowest one
ICE_VIEWS = ((0.004, 0.022), (0.036, 0.052), (0.938, 0.955), (0.966, 0.984))
# Icebergs frozen into the lake: (fraction of the lap, metres out on the lake side, mesh, height in m, yaw). The path over
# the lake (0.883 to 0.985) runs up to 220 m out and passes between them
ICE_BERGS = (
    (0.010, 170.0, "moon_rock_02", 9.0, 40.0), (0.013, 250.0, "rock_face_01", 13.0, 200.0), (0.015, 330.0, "moon_rock_05", 6.0, 10.0),
    (0.026, 160.0, "moon_rock_07", 6.0, 75.0), (0.029, 230.0, "moon_rock_02", 12.0, 300.0), (0.031, 340.0, "rock_face_02", 14.0, 150.0),
    (0.043, 140.0, "moon_rock_05", 5.0, 20.0), (0.046, 260.0, "moon_rock_06", 9.0, 110.0),
    (0.058, 200.0, "moon_rock_02", 8.0, 250.0), (0.061, 320.0, "rock_face_01", 12.0, 60.0),
    (0.913, 330.0, "moon_rock_06", 7.0, 130.0), (0.918, 400.0, "rock_face_02", 13.0, 20.0),
    (0.943, 320.0, "moon_rock_02", 11.0, 80.0), (0.948, 380.0, "moon_rock_07", 7.0, 0.0), (0.950, 420.0, "rock_face_01", 14.0, 280.0),
    (0.972, 300.0, "rock_face_01", 28.0, 170.0), (0.975, 350.0, "moon_rock_05", 8.0, 45.0), (0.968, 390.0, "moon_rock_02", 12.0, 220.0),
    (0.988, 150.0, "moon_rock_06", 6.0, 95.0), (0.991, 230.0, "moon_rock_02", 10.0, 330.0), (0.993, 330.0, "rock_face_02", 12.0, 100.0))
# Huts with light in the windows: (kilometre, side, offset in m)
ICE_HUTS = ((0.12, 1, 24.0), (7.5, -1, 26.0))
ICE_HERDS = ((0.22, 1, 34.0, 10.0, ("Stag",) * 6), (0.66, -1, 36.0, 11.0, ("Stag",) * 7))
ICE_FALL = (0.67, 1, 48.0)   # frozen waterfall: fraction, side, offset
ICE_CAMP = (0.925, -1, 150.0)  # fishing camp on the lake, between the second ice stretch and the path over the lake


def ice_model(name):
    """118.2: a model of make_ice_models.py."""
    path = "/Game/Ice/Models/%s/StaticMeshes/%s" % (name, name)
    found = unreal.load_asset(path)
    assert found, "missing mesh %s: run Scripts/make_ice_models.py, then import_assets.py and setup_materials.py" % path
    return found


def lap_route(road_actor):
    """118.2: the lap of a generated road as a route of the Sella kind, one point every 5 m, so place() and road_frame() work
    on it; `paths` holds the points of the side paths as well, in m."""
    splines = sorted(road_actor.get_components_by_class(unreal.SplineComponent), key=lambda s: s.get_spline_length(), reverse=True)

    def points(spline):
        length = spline.get_spline_length()
        n = int(length / 500.0)
        at = [spline.get_location_at_distance_along_spline(length * i / n, unreal.SplineCoordinateSpace.WORLD) for i in range(n + 1)]
        return [(p.x / 100.0, p.y / 100.0, p.z / 100.0) for p in at]
    lap = points(splines[0])
    return {"points": lap, "length_m": splines[0].get_spline_length() / 100.0,
            "paths": lap + [p for s in splines[1:] if s.get_number_of_spline_points() > 1 for p in points(s)]}


def stand(mesh, x, y, z, yaw, scale=1.0, material=None):
    """118.2: a static mesh with its pivot at (x, y, z) in cm, optionally in one material."""
    actor = spawn(unreal.StaticMeshActor)
    actor.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    actor.set_actor_location(unreal.Vector(x, y, z), False, False)
    actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
    actor.static_mesh_component.set_static_mesh(mesh)
    if material:
        for index in range(actor.static_mesh_component.get_num_materials()):
            actor.static_mesh_component.set_material(index, material)
    return actor


def warm_light(x, y, z):
    """118.2: the light in front of a lit window: small, without shadows, in the peach of the street lamps."""
    lamp = spawn(unreal.PointLight)
    lamp.set_actor_location(unreal.Vector(x, y, z), False, False)
    light = lamp.get_component_by_class(unreal.PointLightComponent)
    light.set_mobility(unreal.ComponentMobility.MOVABLE)
    light.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
    light.set_editor_property("intensity", 12.0)
    light.set_editor_property("attenuation_radius", 1400.0)
    light.set_editor_property("cast_shadows", False)
    light.set_light_color(unreal.LinearColor(1.0, 0.6, 0.42, 1.0))  # LAMP_TINT in setup_materials.py


def place_ice(road_actor):
    """118.2: what stands in the Ice world on its own: herds, huts, the frozen fall, icebergs and the fishing camp."""
    route = lap_route(road_actor)
    lap_km = route["length_m"] / 1000.0
    glacier = unreal.load_asset("/Game/Materials/M_Ice_Glacier")
    pane = unreal.load_asset("/Game/Materials/MI_LampPane")
    place_pastures(road_actor, ICE_HERDS, more_clearings=[(km / lap_km, side, offset + 5.0, 18.0) for km, side, offset in ICE_HUTS]
                   + [(ICE_FALL[0], ICE_FALL[1], ICE_FALL[2] - 10.0, 14.0), (ICE_FALL[0], ICE_FALL[1], ICE_FALL[2] + 4.0, 16.0)])

    def beside(fraction, side, offset, along=0.0):
        """Point in cm, the road's height there, and the yaw that turns the front (+Y in Blender) of a model to the road."""
        p, nx, ny, dx, dy = road_frame(route, fraction * lap_km)
        ux, uy = nx * side, ny * side
        return (p.x + (ux * offset + dx * along) * 100.0, p.y + (uy * offset + dy * along) * 100.0, p.z,
                math.degrees(math.atan2(-ux, uy)))

    def road_distance(x, y):
        return min(math.hypot(px - x / 100.0, py - y / 100.0) for px, py, _ in route["paths"])

    for km, side, offset in ICE_HUTS:
        hut = place(route, km, side, offset, sella("mountain_hut"))
        for index, slot in enumerate(hut.static_mesh_component.static_mesh.static_materials):
            if str(slot.material_slot_name) == "WL_glass":
                hut.static_mesh_component.set_material(index, pane)
        place(route, km, side, offset + 14.0, sella("stadel_b"))
        place(route, km + 0.0085, side, offset, sella("wood_stack"))
        x, y, _, _ = beside(km / lap_km, side, offset - 5.5)
        warm_light(x, y, hut.get_actor_location().z + 240.0)

    # The frozen fall hangs in front of a rock of 24 m. The rock scans face -Y in Blender, our models +Y
    fraction, side, offset = ICE_FALL
    rock = ph("mountainside")[0]
    size = rock.get_bounds()
    scale = 2400.0 / (2.0 * size.box_extent.z)
    x, y, z, yaw = beside(fraction, side, offset + 4.5)
    stand(rock, x, y, footprint_ground(None, rock, x, y, yaw + 180.0, scale, z) - (size.origin.z - size.box_extent.z) * scale - 30.0,
          yaw + 180.0, scale)
    fall = ice_model("frozen_fall")
    x, y, z, yaw = beside(fraction, side, offset)
    stand(fall, x, y, footprint_ground(None, fall, x, y, yaw, 1.0, z), yaw)
    for name, along, out, high, turn in (("rock_face_02", -9.0, -1.0, 3.4, 170.0), ("rock_face_01", 9.5, -1.5, 4.2, 200.0),
                                         ("rock_face_02", 4.0, -5.0, 1.8, 140.0)):
        piece = ph(name)[0]
        b = piece.get_bounds()
        s = high * 100.0 / (2.0 * b.box_extent.z)
        x, y, z, yaw = beside(fraction, side, offset + out, along)
        stand(piece, x, y, ground(None, x, y, z) - (b.origin.z - b.box_extent.z) * s - 40.0, yaw + turn, s, glacier)

    for fraction, out, name, high, turn in ICE_BERGS:
        berg = ph(name)[0]
        b = berg.get_bounds()
        s = high * 100.0 / (2.0 * b.box_extent.z)
        x, y, _, _ = beside(fraction, -1, out)
        bed = ground(None, x, y, 0.0)
        assert bed < -100.0, "iceberg %.3f/%.0f: the bed lies at %.0f cm, not in the lake" % (fraction, out, bed)
        assert road_distance(x, y) >= 40.0, "iceberg %.3f/%.0f: %.0f m from a road" % (fraction, out, road_distance(x, y))
        # 30 % of its height lies under the ice at Z = 0
        stand(berg, x, y, -(b.origin.z - b.box_extent.z) * s - 0.3 * high * 100.0, turn, s, glacier)

    # Fishing camp: everything stands on the ice at Z = 0, a ray would find the lake bed. (model, along, out, turn)
    fraction, side, offset = ICE_CAMP
    for name, along, out, turn in (
            ("fishing_hut", 0.0, 0.0, 0.0), ("fishing_hut", -8.0, 4.0, 25.0), ("fishing_hut", 9.0, 5.0, -35.0),
            ("ice_hole", -2.5, -4.0, 20.0), ("ice_hole", 3.0, -5.0, 200.0), ("ice_hole", -7.0, -2.0, 90.0), ("ice_hole", 8.0, -1.5, 300.0),
            ("sled", 3.2, 0.5, 80.0), ("sled", -4.5, 3.0, 160.0), ("pennant", -2.2, -1.6, 0.0)):
        x, y, _, yaw = beside(fraction, side, offset + out, along)
        assert road_distance(x, y) >= 25.0, "fishing camp: %s %.0f m from a road" % (name, road_distance(x, y))
        stand(ice_model(name), x, y, 0.0, yaw + turn)
    x, y, _, yaw = beside(fraction, side, offset - 0.6, 2.2)
    for part in ph("wooden_crate_01"):
        stand(part, x, y, 0.0, yaw + 15.0)
    buoy = ph("lifebuoy")[0]
    b = buoy.get_bounds()
    x, y, _, yaw = beside(fraction, side, offset - 1.17, -0.5)  # under the window
    stand(buoy, x, y, -(b.origin.z - b.box_extent.z), yaw)
    x, y, _, _ = beside(fraction, side, offset - 2.2, -0.5)
    warm_light(x, y, 150.0)
    cast = pass_cast()
    if cast:
        # each angler looks at a hole: (figure, pose, along, out, turn of the front from the road)
        for figure, pose, along, out, turn in (
                (cast["male"][2 % len(cast["male"])], "hold", -2.5, -2.9, 0.0), (cast["male"][0], "stand", 3.0, -3.9, 0.0),
                (cast["female"][2 % len(cast["female"])], "hold", 1.2, -4.6, -90.0), (cast["male"][1 % len(cast["male"])], "stand", -5.9, -2.0, 90.0)):
            x, y, _, yaw = beside(fraction, side, offset + out, along)
            person = stand(people(figure, pose), x, y, 0.0, yaw + turn)
            dress(person.static_mesh_component, person.static_mesh_component.static_mesh)
    else:
        unreal.log_warning("WL ice: no figures imported, the fishing camp stays empty")
    unreal.log("WL ice: %d icebergs, %d huts, fishing camp %.0f m from the nearest road" % (
        len(ICE_BERGS), len(ICE_HUTS), road_distance(*beside(*ICE_CAMP)[:2])))


def build_ice():
    new_map("Ice")
    # Ice: cold sun from the low north (WLDayNight::SunHeight), blue haze; the frozen lake around the route uses M_Ice.
    # Keywords: the positional order of unreal.Color is b, g, r, a, which had made this sun warm (118.2)
    environment(-16, 210, 6.0, unreal.Color(r=225, g=238, b=255, a=255), 0.0022, unreal.LinearColor(0.55, 0.68, 0.85, 1))
    grading(0.88, 1.05, (0.9, 0.99, 1.12), 0.12)
    conifers = ph("fir_tree_01", "pine_tree_01", "pine_sapling_medium")
    # 23.4: the road is snow-covered from 1 to 2.5 % and bare ice from 2.5 to 5.5 % and 90.2 to 93.7 % of the lap (WLSoftGround.h)
    # 107.2: the glacier is rock scans in ice. One material per mesh and map: rock_face, moon_rock and
    # namaqualand_boulder_05/06 appear in Ice only with this one
    glacier = unreal.load_asset("/Game/Materials/M_Ice_Glacier")
    banks = [ice_model("snow_bank_" + n) for n in "abc"]

    def bank(meshes, start, end):
        return layer(meshes, SNOW_BANK_STEP_M, (1.0, 1.15), (1.0, 1.0), along=True, run=True, stretch=(0.8, 1.25),
                     section=(start, end), follow_slope=True)
    open_road = list(zip([0.0] + [end for _, end in ICE_VIEWS], [start for start, _ in ICE_VIEWS] + [1.0]))
    r = road(
        seed=41,
        # Segments: sprint over the bare ice, the climb to the glacier, lap from the start arch. Revision 2 (118.2): the
        # sprint moved and the climb is a new hill, so the best times of the flat course no longer count
        segments=[
            segment("Eis-Sprint", unreal.WLSegmentKind.SPRINT, 0.025, 0.055, revision=2),
            segment("Gletscher-KOM", unreal.WLSegmentKind.CLIMB, 0.37, 0.473, revision=2),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0, revision=2),
        ],
        bird_flocks=1,
        bird_color=unreal.LinearColor(0.9, 0.94, 1.0, 1),
        length_km=16.0,
        loop_aspect=0.75,
        hill_height_m=35.0,
        hill_frequency=3.0,
        hill_amplitude_m=7.0,
        hill_scale_m=380.0,
        curviness=0.22,
        # 118.2: 100 m of climbing up to the glacier, 6.3 % on average. The next side path runs 1,785 m from the top
        climb_height_m=100.0,
        climb_radius_m=1650.0,
        climb_top_fraction=0.48,
        mountain_height_m=900.0,
        mountain_start_m=300.0,
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=25.0,
        # Frozen lake: water surface replaced by ice, kept 60 m beside the road
        water_material=unreal.load_asset("/Game/Materials/M_Ice"),
        sea_clearance_m=3.0,
        coast_offset_m=60.0,
        view_sections=[unreal.Vector2D(*view) for view in ICE_VIEWS],
        # Two side paths inland, and one under snow over the lake (118.2). It ends before the lap does, a side path cannot
        # cross the start. The cap keeps its ramps at the shore below 9 %
        branch_start_fractions=[0.20, 0.60, 0.89],
        branch_end_fractions=[0.36, 0.76, 0.985],
        branch_bulges_m=[320, 460, 300],
        branch_names=["", "", "Seeweg"],
        branch_snow=[False, False, True],
        branch_max_grade_pct=9.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Ice"),
        center_line=True,
        # 118.2: ploughed snow and poles mark the edge of the road instead of guard rails
        guard_rails=False,
        pass_furniture=True,
        snow_poles=True,
        scatter_layers=[
            # Snow-covered conifers, denser near the road, none on the top of the climb. The near ones go on in two more layers below
            layer(conifers, 5.0, (4, 80), (0.9, 1.4), section=(0.0, 0.375), height=(0, 85)),
            layer(conifers, 12, (80, 300), (1.0, 1.5), height=(0, 85)),
            layer(ph("fir_sapling"), 5.0, (3, 30), (1.0, 1.8), ground=True, height=(0, 85)),
            # Rocks and dead wood at the roadside
            layer(ph("boulder_01", "rock_moss_set_01"), 30, (2, 100), (1.2, 2.8)),
            layer(ph("dead_tree_trunk", "tree_stump_01"), 60, (2, 60), (1.0, 1.5)),
            # Rock walls on the horizon; 118.2: lower, they hung over
            layer(ph("mountainside"), 700, (600, 1500), (8.0, 14.0), stretch=(0.6, 0.9)),
            # 118.2 shore: floes pushed onto the bank, where the lap runs beside the lake
            layer(ph("namaqualand_boulder_05", "namaqualand_boulder_06"), 9, (30, 56), (1.2, 3.0), stretch=(0.12, 0.28),
                  material=glacier, sea_side=True, branches=False, section=(0.0, 0.09)),
            layer(ph("namaqualand_boulder_05", "namaqualand_boulder_06"), 9, (30, 56), (1.2, 3.0), stretch=(0.12, 0.28),
                  material=glacier, sea_side=True, branches=False, section=(0.90, 1.0)),
            # 118.2: the front of the glacier along the climb, on the inside of the lap: a broken edge and the wall behind it
            layer(ph("rock_face_01", "rock_face_02"), 26, (55, 110), (3.0, 5.0), stretch=(1.0, 1.6), material=glacier,
                  one_side=True, branches=False, section=(0.385, 0.53)),
            layer(ph("rock_face_01", "rock_face_02"), 34, (120, 300), (6.0, 10.0), stretch=(1.2, 2.0), material=glacier,
                  one_side=True, branches=False, section=(0.375, 0.54)),
            # the near conifers again, thin where they would hide the glacier
            layer(conifers, 5.0, (4, 80), (0.9, 1.4), section=(0.54, 1.0), height=(0, 85)),
            layer(conifers, 14, (4, 80), (0.9, 1.4), section=(0.375, 0.54), height=(0, 85)),
        ]
        # 118.2: ploughed snow on both sides, the lowest bank alone where the view opens over the lake. If the run opens
        # gaps in the bends, lower SNOW_BANK_STEP_M (and BANK_STEP in make_ice_models.py)
        + [bank(banks, start, end) for start, end in open_road] + [bank(banks[:1], start, end) for start, end in ICE_VIEWS],
    )
    place_ice(r)
    levels.save_current_level()


def build_neon():
    new_map("Neon")
    # Neon: always night (WLDayNight, 117.1), glowing window fronts and violet haze
    environment(-30, 120, 0.4, unreal.Color(r=150, g=170, b=255, a=255), 0.02, unreal.LinearColor(0.32, 0.08, 0.5, 1))
    grading(1.15, 1.06, (1.02, 0.95, 1.1), 0.55)  # 117.3: calmer, the old one crushed the dark parts
    glass = facades("Facade001", "Facade005", "Facade006", "Facade017", "Facade025B")
    # 117.3: the quarters along the lap; their borders stand once, in AWLRoad::NeonQuarters
    canyon, market, railway, canal = list(unreal.get_default_object(unreal.WLRoad).get_editor_property("neon_quarters"))
    harbour_end = 0.93  # from here on the light canyon again, up to the finish
    awning = 0.75  # as in build_city
    podium = houses("podium_a_shops", "podium_b_shops")
    shops = houses("apartments_a_shops", "factory_b_shops", "apartments_c_shops", "apartments_e_shops", "factory_c_shops",
                   "apartments_b_shops", "apartments_g_shops")
    street = houses("apartments_e_shops", "apartments_c_shops", "factory_c_shops", "apartments_g_shops")

    def towers(spacing, offset, scale, stretch, start, end, left=False):
        return layer(glass, spacing, offset, scale, True, section=(start, end), stretch=stretch, branches=False, left=left)

    def lap_row(*args, **kwargs):
        return house_row(*args, wall_inset=awning, branches=False, **kwargs)

    layers = []
    for start, end in ((0.0, canyon), (harbour_end, 1.0)):
        # Light canyon and finish: glass towers, each on a lit row of shops
        layers += [towers(22, (7, 12), (24, 32), (3.0, 7.0), start, end),
                   lap_row(podium, 5.0, (start, end), gap=6.0),
                   towers(45, (45, 80), (28, 38), (5.0, 11.0), start, end),
                   layer(ph("planter_box_01"), 60, (2, 3), (1.4, 1.8), section=(start, end), branches=False)]
    layers += [
        # Night market: shops wall to wall. gap 5 is the knob for the frame rate
        lap_row(shops, 7.2, (canyon, market)),
        lap_row(houses("factory_b_shops", "factory_c_shops", "factory_a"), 7.2, (market, railway), gap=3.0),
        # Canal on the right: towers only on the left, benches on the quay
        towers(30, (9, 16), (24, 32), (4.0, 9.0), railway, canal, left=True),
        layer(ph("modular_street_seating_merged"), 40, (5.5, 6), (1.0, 1.0), along=True, one_side=True,
              section=(railway + 0.01, canal - 0.01), branches=False),
        # Harbour: works with yards, crates and refuse at the fronts
        lap_row(houses("factory_a", "factory_b", "factory_c"), 9.0, (canal, harbour_end), gap=8.0),
        layer(ph("plastic_crate_01"), 18, (3.5, 5.5), (1.0, 1.0), section=(canal, harbour_end), branches=False),
        layer(ph("trashbag"), 40, (3, 5), (1.0, 1.0), section=(canal, harbour_end), branches=False),
        # Behind the front rows
        towers(70, (90, 140), (28, 38), (5.0, 11.0), canyon, railway),
        towers(70, (90, 140), (28, 38), (5.0, 11.0), canal, harbour_end),
        towers(75, (120, 300), (32, 45), (6.0, 14.0), 0.0, railway),
        towers(75, (120, 300), (32, 45), (6.0, 14.0), canal, 1.0),
        towers(75, (120, 300), (32, 45), (6.0, 14.0), railway, canal, left=True),
        # The side paths: close fronts, 10.3 m from the middle, and what stands in a back street
        house_row(street, 4.3, (0.05, 0.95), gap=0.5, wall_inset=awning, lap=False),
        layer(ph("trashbag"), 35, (0.6, 1.6), (1.0, 1.0), lap=False),
        layer(ph("plastic_crate_01"), 40, (0.6, 1.6), (1.0, 1.0), lap=False),
        layer(ph("utility_box_01"), 60, (0.6, 1.6), (1.0, 1.0), lap=False),
    ]
    road(
        seed=53,
        # Segments: sprint through the light canyon, lap from the start arch
        segments=[
            segment("Neon-Sprint", unreal.WLSegmentKind.SPRINT, 0.12, 0.18),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        bird_flocks=2,  # 117.4: drones with a light bar in this world
        length_km=18.0,
        loop_aspect=0.65,
        landscape_quad_m=5.0,
        hill_height_m=12.0,
        hill_frequency=2.0,
        curviness=0.12,
        road_width_m=12.0,
        hill_amplitude_m=3.0,
        flat_width_m=40.0,
        blend_width_m=100.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Neon"),
        center_line=True,
        sidewalks=True,
        sidewalk_material=unreal.load_asset("/Game/Materials/M_City_Slabs"),  # 117.3: slabs, also on the quays
        drain_mesh=(ph("water_manhole_cover_merged") or [None])[0],  # 87.4 manhole covers, as in the city
        guard_rails=False,
        cross_streets=8,
        cross_streets_end_fraction=0.55,
        # Glowing arches and signs along the road
        neon_world=True,
        # 117.3: groups at the stalls of the night market; cross streets and gates move them on
        crowd_scenes=[0.19, 0.21, 0.23, 0.255, 0.275, 0.295, 0.325, 0.345, 0.36, 0.39],
        # 117.3: elevated railway over the left half of the road (km 6.2 to 8.5), as in the city
        rail_start_fraction=0.405,
        rail_end_fraction=0.555,
        rail_meshes=clutter("rail_support", "rail_span", "rail_buffer", "rail_station", "rail_car_end", "rail_car_mid"),
        # 117.3: canal on the right, the inside of the loop: no side path and no cross street there
        canal=True,
        river_width_m=20.0,
        river_offset_m=24.0,
        river_start_fraction=0.565,
        river_end_fraction=0.755,
        # 117.3: 700 m to the right of km 10.1, straight across the canal; its rings light up over the lap
        neon_tower_site=unreal.Vector2D(0.66, 700.0),
        # 117.3: tunnel of light before the finish (km 14.5 to 14.8), between towers and without a hill
        tunnel=True,
        tunnel_hill=False,
        tunnel_fraction=0.955,
        tunnel_length_m=300.0,
        # Two side routes through the back streets
        branch_start_fractions=[0.14, 0.58],
        branch_end_fractions=[0.30, 0.74],
        branch_bulges_m=[420, 520],
        branch_names=["Gassenrunde", "Werftrunde"],
        scatter_branches=True,
        scatter_layers=layers,
    )
    levels.save_current_level()


def build_station():
    """26.1 The former board-game world: a circular deck ring in space. No landscape — AWLRoad builds the
    deck, hull and parapets, WLWeather/WLSeason stay off and WLDayNight pins the hour."""
    new_map("Station")
    space_environment()
    # Cool and high contrast: the deck is lit by one star, metal against black space
    grading(1.08, 1.18, (0.97, 1.01, 1.07), 0.0, exposure=1.0)
    road(
        seed=61,
        # The whole ring is one lap
        segments=[
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        length_km=8.0,
        station=True,
        branch=False,  # no side path: a branch loop would hang in the void next to the tower
        # 27.2 the road itself is steel grating, not the asphalt of the Earth worlds
        road_material=unreal.load_asset("/Game/Materials/M_SpaceRoad"),
        station_deck_material=unreal.load_asset("/Game/Materials/M_Deck"),
        station_glow_material=unreal.load_asset("/Game/Materials/M_Neon"),
        hill_height_m=0.0,
        hill_frequency=0.0,
        hill_amplitude_m=0.0,
        curviness=0.0,
        road_width_m=10.0,
        center_line=True,
        sidewalks=True,
        guard_rails=False,
    )
    levels.save_current_level()


def build_menu():
    """Start map: the menu alone, no road. A lit floor under the sky and the PlayerStart for the bike."""
    new_map("Menu")
    environment(-30, 55, 6.5, unreal.Color(255, 240, 220, 255), 0.002, unreal.LinearColor(0.35, 0.42, 0.5, 1))
    floor = spawn(unreal.StaticMeshActor)
    floor.set_actor_scale3d(unreal.Vector(60, 60, 1))  # 100 cm plane, 60 m across
    floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane"))
    floor.static_mesh_component.set_material(0, unreal.load_asset("/Game/Materials/M_Road"))
    levels.save_current_level()


# new_level does not create a map on an existing path. The editor loads the Jungle map on
# start, so build_all.sh deletes the .umap files before the run.
BUILDERS = {"Menu": build_menu,
            "Jungle": build_jungle, "City": build_city, "Alps": build_alps, "Coast": build_coast,
            "Villages": build_villages, "Desert": build_desert, "Ice": build_ice, "Neon": build_neon,
            "Station": build_station, "Stelvio": build_stelvio, "Sella": build_sella}
ONLY = {m.strip() for m in os.environ.get("WL_MAPS", "").split(",") if m.strip()}
if ONLY - BUILDERS.keys():
    unreal.log_error("WL unknown map(s) in WL_MAPS: %s (known: %s)" % (", ".join(sorted(ONLY - BUILDERS.keys())), ", ".join(BUILDERS)))
    unreal.SystemLibrary.quit_editor()
    raise SystemExit(1)
for name in BUILDERS:
    path = map_path(name)
    if (not ONLY or name in ONLY) and unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.log_error("WL %s still exists. Delete its .umap first (build_all.sh and package_world.sh do)." % path)
        unreal.SystemLibrary.quit_editor()
        raise SystemExit(1)

for name, build in BUILDERS.items():
    if not ONLY or name in ONLY:
        build()
unreal.WLPipeline.finish_all_compilation()  # wait for mesh builds, otherwise the game rebuilds them on start
unreal.log("WL maps built")
unreal.SystemLibrary.quit_editor()
