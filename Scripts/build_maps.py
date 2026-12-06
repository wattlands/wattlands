"""Builds the start map /Game/Maps/Menu and the route maps Jungle, City, Alps, Coast, Villages,
Desert, Ice, Neon, Station, Stelvio and Sella.

Prerequisite: Scripts/import_assets.py ran before.
Call (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/build_maps.py -unattended -nullrhi
Single maps only: WL_MAPS=City (comma-separated list, otherwise all twelve).
A download world (Plugins/Worlds/<Id>/, 69.3) is built into its plugin as /<Id>/Maps/<Id>; its builder has the
same name, and Scripts/package_world.sh enables the plugin for the run.
"""
import json
import math
import os
import re
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import terrace  # noqa: E402  (shared with check_placement.py)

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
registry = unreal.AssetRegistryHelpers.get_asset_registry()
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def map_path(name):
    """69.3: a world with a plugin under Plugins/Worlds/<name>/ is a download world and lives in the plugin;
    the built-in worlds stay in /Game/Maps."""
    if os.path.isfile(os.path.join(ROOT, "Plugins", "Worlds", name, name + ".uplugin")):
        return "/%s/Maps/%s" % (name, name)
    return "/Game/Maps/" + name


def new_map(name):
    """New empty level for a builder. A failed new_level would leave the previous map open and the builder
    would save its actors into that one, so it stops the run (a world plugin that is not enabled fails here)."""
    path = map_path(name)
    if not levels.new_level(path, False):
        unreal.log_error("WL cannot create %s (download worlds are built by Scripts/package_world.sh)" % path)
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


def clutter(*names):
    """95.4: the street clutter of make_street_clutter.py, imported into /Game/City/Clutter."""
    out = []
    for name in names:
        asset = unreal.load_asset("/Game/City/Clutter/%s/StaticMeshes/%s" % (name, name))
        if not asset:
            unreal.log_warning("WL city: street clutter %s missing (blender run of make_street_clutter.py?)" % name)
        out.append(asset)
    return out


def segment(name, kind, start, end):
    """Timed segment of the lap: start and finish arch, live timer, best time."""
    s = unreal.WLSegmentDef()
    s.set_editor_property("name", name)
    s.set_editor_property("kind", kind)
    s.set_editor_property("start_fraction", start)
    s.set_editor_property("end_fraction", end)
    return s


def hairpin(h, points):
    """Switchback of the recorded route (71.3): its point on the track in cm, its turn direction and the
    route's number. The record carries only x and y, so the elevation comes from the nearest track point."""
    x, y = h["x"] * 100.0, h["y"] * 100.0
    at = min(points, key=lambda p: (p.x - x) ** 2 + (p.y - y) ** 2)
    s = unreal.WLHairpin()
    s.set_editor_property("at", unreal.Vector(x, y, at.z))
    s.set_editor_property("side", h["side"])
    s.set_editor_property("number", h["nr"])
    return s


def track_point(route, km):
    """Point of the recorded track at a kilometre (71.4). The point list's kilometre, not the spline's: the two
    run up to 0.15 km apart over the lap. Linear between the two neighbouring points, in cm like the spline."""
    points = route["points"]
    left = km * 1000.0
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
    # the lap is closed: its end and its start are the same road
    worst = min((math.hypot(px - cx, py - cy), at)
                for (px, py, _), at in zip(route["points"], route["_along"])
                if min(abs(at / 1000.0 - km), lap - abs(at / 1000.0 - km)) > OTHER_LEG_KM
                for cx, cy in corners)
    assert worst[0] >= OTHER_LEG_CLEAR_M, "%s at km %.3f: a corner %.1f m from the road at km %.2f" % (
        name, km, worst[0], worst[1] / 1000.0)


def place(route, km, side, offset, mesh, world=None, scale=1.0, bearing=None, level=None,
          span=10000.0):
    """One house, landmark or detail of the ring (72.5) at a kilometre of the recorded route: `offset` metres
    off the road centre on `side` (+1 left of the direction of travel, -1 right) and turned to the road. It
    stands on the lowest ground under its footprint, the rule the scatter uses, so a house on a slope is cut
    into it instead of floating. `bearing` takes the place of `side`: an outward unit vector for a piece that
    does not stand square to the road (a lift line picks its direction from the ground, 74.1). `level` makes
    the piece a terrace instead (74.1): its model plane at that height, 0 being the ground plane, sits on the
    HIGHEST ground under the footprint, and its stone base stands on the slope — a gravel square on the lowest
    corner would sink most of its surface into the shoulder of the pass. `span` widens the ground probe for a
    piece far down the shoulder (74.1: the station 300 m out on a lift line)."""
    p, nx, ny, _, _ = road_frame(route, km)
    ux, uy = bearing if bearing else (nx * side, ny * side)
    x, y = p.x + ux * offset * 100.0, p.y + uy * offset * 100.0
    # the front of a Blender model is +Y, which Unreal imports as -Y: turning +Y away from the road puts the
    # facade on it. Keywords, because unreal.Rotator's positional order is roll, pitch, yaw — the angle in
    # the second slot tilts the house onto its nose
    yaw = math.degrees(math.atan2(-ux, uy))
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
          material=None, along=False, run=False, height=(0.0, 0.0), branches=True, one_side=False):
    """ground=True: grass/undergrowth, density and view distance follow the detail level.
    material overrides the mesh's own material for the whole layer (23.4, e.g. plain cubes as ice).
    along=True: the piece follows the road direction exactly (78.1, cars, barriers, fence panels) instead of
    the quarter turn of align=True.
    run=True: a closed row of pieces with exactly spacing between them (78.1, fence panels, barriers).
    height=(min, max): the ground the piece stands on lies in between, in m (73.3, the tree line).
    branches=False: the layer stays on the lap (79.4, the three village styles would otherwise repeat on
    every ring, since a section counts along whichever path the layer runs).
    one_side=True: only on the right of the direction of travel (87.5, one power line instead of two)."""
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
    # 73.3: the tree line — a piece stands only between these ground heights in m, 0 = no limit
    l.set_editor_property("min_height_m", height[0])
    l.set_editor_property("max_height_m", height[1])
    if material:
        l.set_editor_property("material", material)
    return l


def zone(route, start_km, end_km, layers, fade_m=250, fade_in=True, fade_out=True):
    """Decoration zone of the lap (71.5) at kilometre marks of the recorded route, the marks of the concept's
    table. Its layers stand between the two marks; next to a mark the density ramps over fade_m, and the
    neighbouring zone ramps the other way in the same band, so a tree line cross-fades into the scree instead
    of both stopping on a straight seam. The first zone turns the fade-in off (start/finish gate), the last one
    the fade-out.
    The marks are fractions of the recorded route's length, the same lap fraction the C++ side uses. On the
    Sella the built spline runs about 0.3 % longer (50.0 against 49.80 km), so a mark lands that much later in
    the world. An out-and-back world would have to double the length, because its spline runs the route twice."""
    lap_km = route["length_m"] / 1000.0
    z = unreal.WLRoadsideZone()
    z.set_editor_property("start_fraction", start_km / lap_km)
    z.set_editor_property("end_fraction", end_km / lap_km)
    z.set_editor_property("fade_fraction", fade_m / (lap_km * 1000.0))
    z.set_editor_property("fade_in", fade_in)
    z.set_editor_property("fade_out", fade_out)
    z.set_editor_property("layers", layers)
    return z


def edge_stones(*ids):
    """23.8 Stones at the road edge: the boulder models (1-3 m) scaled down to 20-120 cm, so they read as kerb stones."""
    return layer(ph(*ids), 9, (0.2, 2.5), (0.15, 0.35))


def flower_bed(*ids):
    """23.8 Flowering plants at the road edge, scaled down like a bed (the anthurium is the only flower of the
    Poly Haven set): ground cover, so density and view distance follow the detail level."""
    return layer(ph(*ids), 4.0, (1.0, 15), (0.45, 0.85), ground=True)


def alpine_rock():
    """70.7 The bare rock of the Dolomites, which the painted ground does not carry: walls standing above the
    road, and boulders and stone fields on the slope. The scans are metres across (an 8 m cliff chunk, a 0.6 m
    boulder, a 0.3 m stone), so the scale decides the size in the world; sparse spacing keeps the count in the
    thousands against the trees beside them."""
    return [
        layer(ph("rock_face_01", "rock_face_02"), 100, (60, 700), (2.0, 3.5)),
        layer(ph("namaqualand_cliff_01"), 150, (100, 900), (2.0, 4.0)),
        layer(ph("namaqualand_boulders_01"), 20, (2, 80), (1.5, 3.0)),
        layer(ph("namaqualand_rocks_01", "rock_07", "rock_09"), 10, (1, 40), (3.0, 6.0)),
        layer(ph("namaqualand_stones_01"), 12, (0.5, 30), (3.0, 6.0)),
    ]


def alpine_plants():
    """73.1 The Alpenrose and the two alpine flowers of the meadows. All ground cover, so density and view
    distance follow the detail level; the models stand 42 cm and 25-30 cm tall. Called once per layer list,
    so a later change to the wood cannot move the meadow.
    73.4: the same verdict as for the trees — fewer, and out of the way. The mugo pine was the worst of
    them: a 3,4 m smooth dome at 1 m off the road read as a green tent beside the rider, and moving it out
    and down in size did not change its silhouette, so it no longer stands in the ring at all — where a
    shrub is wanted, the scanned shrubs of `alpine_meadow` do the job. The flowers stood that thick they
    looked like confetti; they now stand half as dense, further off the road and at their own size."""
    return [
        layer([sella("alpenrose")], 8.0, (1, 15), (0.6, 1.0), ground=True),
        layer([sella("gentian"), sella("autumn_crocus")], 6.0, (1, 12), (0.7, 1.0), ground=True),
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


def alpine_meadow():
    """70.7 The photoreal meadow of a mountain verge: weeds, low shrubs, dandelions and dry branches. All
    ground cover, so density and view distance follow the detail level (60 m and a quarter of it at the
    lowest). The plants are 0.1–0.6 m scans, scaled up to 0.2–1 m like the grass that is already there; the
    grass itself joins the existing grass layer of the alpine worlds, so it costs no extra instances.
    94.5: with the Megascans download the same four layers carry real meadow plants instead — cocksfoot and
    toad rush for the weeds, dwarf willow and spindle for the shrubs, poppies for the dandelions — at the same
    spacing, so the instance count stays; the dry branches stay Poly Haven."""
    weeds = fab_plant("cocksfoot_grass_tcfoejcr", "A", "B", "C", "D", "E", "F") + fab_plant(
        "toad_rush_vdtmcbeia", "C", "D", "G", "H")
    shrubs = fab_plant("downy_willow_wknlfiuqx", "B", "C") + fab_plant(
        "bush_europeanspindle_set_01_wk1ncbxja", "G", "H", "I")
    flowers = fab_plant("field_poppy_vmcobd0ja", "A", "B", "D", "E", "G", "H")
    if weeds and shrubs and flowers:
        return [
            layer(weeds, 1.5, (0.5, 8), (1.0, 1.4), ground=True),
            layer(shrubs, 4.0, (2, 25), (0.7, 1.1), ground=True),
            layer(flowers, 2.5, (0.5, 8), (1.0, 1.3), ground=True),
            layer(ph("dry_branches_medium_01"), 50, (1, 40), (1.0, 1.8), ground=True),
        ]
    return [
        layer(ph("weed_plant_02"), 1.5, (1, 15), (1.5, 3.0), ground=True),
        layer(ph("shrub_03", "shrub_04"), 4.0, (2, 25), (2.0, 3.5), ground=True),
        layer(ph("dandelion_01"), 2.5, (1, 12), (1.2, 2.2), ground=True),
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
    26.3 adds the dome with the star sky (Milky Way, nebulae, spiral galaxy, planet) and a sky light that takes
    its ambient light from it."""
    sun = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=-42, yaw=25))
    sun.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    light = sun.get_component_by_class(unreal.DirectionalLightComponent)
    light.set_editor_property("atmosphere_sun_light", False)
    light.set_editor_property("intensity", 3.0)
    light.set_editor_property("light_color", unreal.Color(255, 248, 236, 255))
    light.set_editor_property("forward_shading_priority", 1)

    # Dome: the engine sphere seen from inside (the material is two-sided and unlit); the sphere's UVs are
    # equirectangular, so the texture wraps it without distortion. Scale 5000 = 5 km across, well outside
    # the ring (about 1 km). No shadows, no collision: it must not darken the scene
    dome = spawn(unreal.StaticMeshActor)
    dome.set_actor_scale3d(unreal.Vector(5000, 5000, 5000))
    dome_comp = dome.static_mesh_component
    dome_comp.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Sphere"))
    dome_comp.set_material(0, unreal.load_asset("/Game/Materials/M_Sky"))
    dome_comp.set_editor_property("cast_shadow", False)
    dome_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

    # Fill from below: the dome is mostly black, so the sky light alone leaves the shadow side of the hull
    # black, and the stacked turns of the helix shadow each other from above. The dim blue bounce, as if
    # from a planet the station hangs above, lights the undersides and the inside of the helix
    fill = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=25, yaw=205))
    fill.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    fill_light = fill.get_component_by_class(unreal.DirectionalLightComponent)
    fill_light.set_editor_property("atmosphere_sun_light", False)
    fill_light.set_editor_property("cast_shadows", False)
    fill_light.set_editor_property("intensity", 1.2)
    fill_light.set_editor_property("light_color", unreal.Color(130, 165, 255, 255))
    # The star stays the light that forward shading and translucency use; without this the engine warns
    fill_light.set_editor_property("forward_shading_priority", 0)

    # Ambient from the dome itself: the star field is dim, the station needs more than it would give
    sky = spawn(unreal.SkyLight)
    sky.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky_light = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_light.set_editor_property("real_time_capture", True)
    sky_light.set_editor_property("intensity", 6.0)
    sky_light.set_editor_property("lower_hemisphere_is_black", True)

    # The sky itself is black, so nothing lights what the star does not reach: the turns of the helix shadow
    # each other and would read as holes. A dim cool light from the other side, as from a nebula, stands in
    # for the bounce light the void cannot give
    haze = spawn(unreal.DirectionalLight, unreal.Rotator(roll=0, pitch=-28, yaw=200))
    haze.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    haze_light = haze.get_component_by_class(unreal.DirectionalLightComponent)
    haze_light.set_editor_property("atmosphere_sun_light", False)
    haze_light.set_editor_property("cast_shadows", False)
    haze_light.set_editor_property("intensity", 3.5)
    haze_light.set_editor_property("light_color", unreal.Color(150, 175, 255, 255))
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


def road(**props):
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
    r.bake_landscape()
    ground_rvt(r)
    return r


def build_jungle():
    new_map("Jungle")
    # Under the closed canopy little sun reaches the road: low intensity, humid haze that keeps the
    # distance green instead of blue, and the grading pulls red and blue down so the light reads as
    # filtered through leaves (auto exposure would otherwise brighten it back)
    environment(-28, 40, 4.2, unreal.Color(255, 230, 195, 255), 0.02, unreal.LinearColor(0.16, 0.24, 0.15, 1))
    grading(1.12, 1.05, (0.68, 0.86, 0.58), -0.35)
    trees = ph("island_tree_01", "island_tree_02", "island_tree_03", "tree_small_02")
    # Houseplant species scaled up to jungle size
    leaves = ph("calathea_orbifolia_01", "anthurium_botany_01", "fern_02")
    ferns = ph("fern_02")
    flowers = ph("anthurium_botany_01")
    # Own model (make_jungle_models.py), no vine among the Poly Haven assets
    liana_path = "/Game/Jungle/liana/StaticMeshes/liana"
    liana = [unreal.load_asset(liana_path)] if unreal.EditorAssetLibrary.does_asset_exist(liana_path) else []
    layers = [
        # 43.2 Closed canopy: tall trees whose crowns lean over the road edge (offset -2..2 m, the
        # crown reaches into the asphalt, the trunk stays well off it) and a second row right behind
        # them, so the crowns meet over the lane and the sky remains a strip above it. The section
        # leaves the start/finish gate (1.5 % of the lap each side) free of overhanging crowns so
        # they cannot cut through the gate beam; the rows below keep that stretch green.
        layer(trees, 5.0, (-2.0, 2.0), (3.4, 4.8), section=(0.015, 0.985)),
        layer(trees, 2.5, (0.0, 12.0), (2.8, 4.4)),
        # Rainforest: closed canopy at the roadside (trees 3-5 m, scaled 2-3.7x), denser in the
        # middle of the lap, thinner at the river. Sparser behind; the distance is covered by
        # M_Ground (FarAmount).
        layer(trees, 1.0, (0.5, 60), (2.2, 3.7), section=(0.3, 0.8)),
        layer(trees, 2.0, (0.5, 60), (2.0, 3.4)),
        layer(ph("jacaranda_tree"), 9, (6, 200), (0.75, 1.15)),
        # The haze hides everything past ~250 m, so the far bands stay sparse: they cost Nanite
        # clusters and shadow work without showing through the fog
        layer(trees, 2.8, (60, 250), (2.5, 4.2)),
        layer(trees, 4.5, (250, 700), (3.5, 5.2)),
        # Understory at the roadside: big houseplant leaves, ferns, flowers and grass; ground cover
        # follows the detail level in density and view distance. 43.2: three storeys instead of one
        # carpet - shoulder plants, mid-story ferns and shrubs at eye level, and the ground cover
        # behind them - so the roadside reads as depth and not as a mowed verge
        layer(leaves, 0.8, (0, 20), (2.2, 4.2), ground=True),
        layer(ferns, 0.7, (0, 18), (1.8, 3.4), ground=True),
        layer(ferns, 3.0, (2, 20), (2.6, 4.2), ground=True),
        layer(flowers, 3.0, (1.5, 20), (1.2, 2.2), ground=True),
        layer(ph("shrub_02"), 2.6, (0, 60), (1.0, 2.0)),
        layer(ph("shrub_02"), 1.1, (1.0, 14), (1.2, 2.2), ground=True),
        layer(ph("shrub_02"), 2.0, (2, 18), (1.8, 3.2), ground=True),
        layer(ph("grass_medium_02"), 0.5, (0, 30), (2.2, 4.2), ground=True),
        layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 25, (0.5, 80), (1.0, 2.5)),
        edge_stones("rock_moss_set_01", "boulder_01"),
        layer(ph("root_cluster_01", "dead_tree_trunk", "tree_stump_01"), 18, (0.5, 40), (1.0, 1.6)),
    ]
    if liana:
        # Not ground cover: a vine curtain of roughly 3-6 m (model 3.3-4.2 m) has to stay visible like a tree.
        # 43.2: more of them and closer to the road, but not taller: past 1.4x the bare stem reads as a
        # bamboo pole instead of a hanging vine
        layers.append(layer(liana, 6, (1.0, 25), (0.9, 1.4)))
    else:
        unreal.log_warning("WL missing: Jungle/liana (Scripts/make_jungle_models.py)")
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
        river_color=unreal.LinearColor(0.03, 0.04, 0.02, 1),  # scattering per metre: murky, green-brown
        river_absorption=unreal.LinearColor(0.35, 0.3, 0.6, 1),
        river_start_fraction=0.08,
        river_end_fraction=0.42,
        # Waterfall over a rock wall at the end of the river, temple ruin on the other bank with a stone bridge
        waterfall_rock=ph("mountainside")[0],
        waterfall_material=unreal.load_asset("/Game/Materials/M_Waterfall"),
        ruins=True,
        ruins_fraction=0.25,
        ruin_mesh=unreal.load_asset("/Game/City/SM_Stone_Temple"),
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


def build_city():
    new_map("City")
    environment(-50, 130, 9.0, unreal.Color(255, 250, 240, 255), 0.0015, unreal.LinearColor(0.32, 0.4, 0.5, 1))
    grading(1.05, 1.0, (1.0, 1.02, 0.99), 0.0)
    glass = facades("Facade001", "Facade005", "Facade006")
    # 87.1: real buildings from the Poly Haven facade kits (make_city_buildings.py) instead of the stone facade
    # cubes; real size, so scale 1 and no stretch. The glass towers stay cubes, no kit has them
    blocks = ph("city_apartments_a_merged", "city_apartments_b_merged", "city_apartments_d_merged",
                "city_apartments_e_merged")
    houses = ph("city_apartments_a_merged", "city_apartments_b_merged", "city_apartments_c_merged",
                "city_apartments_d_merged")
    works = houses + ph("city_factory_a_merged", "city_factory_b_merged")
    # 95.1: between the brick apartments a few other houses of the same kits — more silhouettes (the small low
    # corner house, two apartments with their own window patterns) and the grey works blocks. List entries are
    # the weights, so every fourth house is one of them; brick keeps the street's face
    mixed = houses + houses + houses + houses + ph("city_apartments_e_merged", "city_apartments_f_merged",
                                                   "city_apartments_g_merged", "city_factory_a_merged",
                                                   "city_factory_c_merged")
    street_trees = ph("tree_small_02")
    road(
        seed=3,
        # Segments: sprint past the harbour, climb in the residential district, lap from the start arch
        segments=[
            segment("Hafen-Sprint", unreal.WLSegmentKind.SPRINT, 0.56, 0.62),
            segment("Stadtberg", unreal.WLSegmentKind.CLIMB, 0.786, 0.886),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        bird_flocks=3,  # pigeons; cars drive on the cross streets
        # Race course: spectators around the whole lap (jumping through M_PersonSkin/M_PersonCloth), banners on both roadsides
        race_course=True,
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
        # No guard rails: the harbour lies 6 m deep and they would end up on the sidewalk
        guard_rails=False,
        # Crossings with traffic lights downtown, plaza with fountain, harbour and elevated railway in the residential district
        cross_streets=10,
        cross_streets_end_fraction=0.5,
        plaza_fraction=0.3,
        plaza_props=ph("painted_wooden_bench"),
        # 87.4: scanned statue on the fountain and cast-iron manhole covers instead of the drain boxes; a missing
        # asset passes None and keeps the old column and boxes
        plaza_statue=(ph("gothic_statue") or [None])[0],
        drain_mesh=(ph("water_manhole_cover_merged") or [None])[0],
        harbor_fraction=0.8,
        harbor_boats=ph("dutch_ship_medium"),
        rail_start_fraction=0.62,
        rail_end_fraction=0.74,
        # Car tunnel: 120 m of road in the hill between downtown and the residential district, with portals and lamps
        tunnel=True,
        tunnel_fraction=0.55,
        tunnel_length_m=120.0,
        # Six additional routes through the city, each one a separate route. The last two are
        # cross connections through the centre (negative bulge = inward); they cross each other.
        branch_start_fractions=[0.08, 0.33, 0.66, 0.86, 0.02, 0.13],
        branch_end_fractions=[0.18, 0.43, 0.75, 0.96, 0.24, 0.36],
        branch_bulges_m=[900, 1300, 700, 1500, 200, -200],
        scatter_layers=[
            # Downtown: apartment blocks at the street, glass high-rises behind them, taller towards the back
            layer(blocks, 30, (6, 10), (1.0, 1.0), True, section=(0.0, 0.5)),
            # (the towers are 1 m cubes, footprint = scale)
            layer(glass, 35, (45, 70), (24, 32), True, section=(0.0, 0.5), stretch=(3.0, 7.0)),
            layer(glass, 50, (90, 120), (28, 36), True, section=(0.0, 0.6), stretch=(4.0, 9.0)),
            # Park
            layer(street_trees, 8, (2, 100), (1.5, 2.2), section=(0.5, 0.6)),
            layer(ph("jacaranda_tree"), 30, (10, 100), (0.6, 0.9), section=(0.5, 0.6)),
            layer(ph("shrub_02", "grass_medium_02"), 2, (0, 80), (1.0, 2.5), section=(0.5, 0.6), ground=True),
            # Flower beds in the park (23.8), no stones: the park is tended, the roadside is not
            layer(ph("anthurium_botany_01"), 5, (2, 40), (0.45, 0.85), section=(0.5, 0.6), ground=True),
            # Residential district: apartment houses with 3 to 8 storeys, brick works in the second row
            layer(mixed, 22, (6, 9), (1.0, 1.0), True, section=(0.6, 0.95)),
            layer(works, 24, (40, 50), (1.0, 1.0), True, section=(0.6, 0.95)),
            # Back downtown before the finish
            layer(blocks, 30, (6, 10), (1.0, 1.0), True, section=(0.95, 1.0)),
            # Roadside: trees, street lamps, hydrants, planter boxes
            layer(street_trees, 16, (1, 2), (1.6, 2.0)),
            layer(ph("street_lamp_01"), 30, (0.3, 0.5), (1.0, 1.0), True),
            layer(mesh("fire_hydrant", "fire_hydrant"), 70, (0.5, 1), (1.0, 1.0)),
            layer(ph("planter_box_01"), 40, (2, 3), (1.5, 2.0), section=(0.0, 0.6)),
            # 78.1: the everyday street — litter bins, benches and planters along the sidewalks, a café terrace
            # beside the plaza, a roadworks site in the residential district, covered cars, refuse bags and crates
            # at the harbour. The kits (bin, bench, café set, car) are merged into one mesh each by
            # merge_gltf_parts.py; the fence is the complete panel of its kit, repeated into a run
            layer(ph("metal_trash_can_merged"), 45, (0.5, 0.9), (1.0, 1.0)),
            layer(ph("modular_street_seating_merged"), 35, (0.4, 0.9), (1.0, 1.0), along=True),
            layer(ph("planter_box_02", "planter_box_03"), 30, (0.6, 1.2), (1.0, 1.0)),
            layer(ph("street_lamp_02"), 60, (0.3, 0.5), (1.0, 1.0), True),
            layer(ph("outdoor_table_chair_set_01_merged"), 12, (0.2, 0.6), (1.0, 1.0), section=(0.283, 0.317)),
            # Roadworks site: the barriers stand at the kerb in a closed row, the chainlink run 1.6 m behind
            # them on the pavement. Both steps match the piece length, so a row has no gaps
            layer(ph("concrete_road_barrier"), 1.55, (0.4, 0.5), (1.0, 1.0), along=True, run=True,
                  section=(0.665, 0.685)),
            layer(mesh("modular_chainlink_fence", "modular_chainlink_fence_double"), 1.92, (1.6, 1.7), (1.0, 1.0),
                  along=True, run=True, section=(0.665, 0.685)),
            # Parked at the curb in front of the houses: the scatter offsets from the road edge by the piece's
            # depth (78.1), so a small offset lays the car's whole 1.8 m depth onto the slabs
            layer(ph("covered_car_merged"), 90, (0.15, 0.3), (1.0, 1.0), along=True, section=(0.6, 0.95)),
            layer(ph("trashbag"), 25, (1.0, 1.8), (1.0, 1.0), section=(0.6, 0.95)),
            layer(ph("plastic_crate_01"), 20, (1.2, 2.0), (1.0, 1.0), section=(0.77, 0.83)),
            # Skyline in the background
            layer(glass, 60, (170, 550), (35, 50), True, stretch=(4.0, 10.0)),
            # 95.2: the front-yard strip of the residential district, between the kerb furniture (1–2 m) and
            # the house fronts (near edge 13 m): utility cabinets, bins, sacks and crates, planters, a bench at
            # the entrance, a dense low hedge and the odd tree. The offset stops at 5 m (rear edge ~12.8 m), so
            # even the wide utility cabinet keeps clear of the block fronts — a courtyard behind the facades
            # would stand inside a house every other time
            layer(ph("utility_box_01", "utility_box_02"), 45, (2.5, 5), (1.0, 1.0), section=(0.6, 0.95)),
            layer(ph("metal_trash_can_merged"), 60, (2.5, 4.5), (1.0, 1.0), section=(0.6, 0.95)),
            layer(ph("trashbag", "plastic_crate_01"), 22, (2.5, 5), (1.0, 1.0), section=(0.6, 0.95)),
            layer(ph("planter_box_02", "planter_box_03"), 34, (2.5, 4.5), (1.0, 1.0), section=(0.6, 0.95)),
            layer(ph("painted_wooden_bench"), 65, (2.5, 4), (1.0, 1.0), True, section=(0.6, 0.95)),
            # Ground cover skips the soft keep-out (herds, river banks) but not the hard one, which holds a
            # spectator group each: the hedge still thins out where the crowd stands, and shrub_02 (2 m) is
            # over the 1.5 m a low ground-cover piece may be
            layer(ph("shrub_02", "shrub_03", "shrub_04"), 9, (3, 5), (0.8, 1.2), section=(0.6, 0.95),
                  ground=True),
            # The trunk stands at 10–12.8 m, in front of the blocks; deeper and it stands in the closed row
            layer(ph("tree_small_02"), 45, (0.5, 2), (0.9, 1.3), section=(0.6, 0.95)),
            # 95.4: the three models of make_street_clutter.py, strewn `along=True`: they are built with their
            # long side along the front, and a quarter turn would push the playground's seesaw into a house.
            # Footprints start 5 cm behind the sidewalk edge (9.35 m) and reach 10.05 m (racks), 10.60 m
            # (containers) and 11.10 m (playground) from the middle: clear of the raised 2.3 m sidewalk (the
            # scatter lifts a piece by its pivot only, the verge behind it is 26 cm lower), just touching the
            # hedge band (near edge ~11 m) and far from the blocks (fronts 13 m)
            layer(clutter("bike_rack"), 110, (2.35, 2.6), (1.0, 1.0), along=True, section=(0.6, 0.95)),
            layer(clutter("dumpster"), 160, (2.35, 2.6), (1.0, 1.0), along=True, section=(0.6, 0.95)),
            layer(clutter("playground_corner"), 900, (2.35, 2.4), (1.0, 1.0), along=True, section=(0.6, 0.95)),
        ],
    )
    levels.save_current_level()


def build_alps():
    new_map("Alps")
    # High sun and thin haze: over kilometres, dense fog would paint the shaded slopes dark blue
    environment(-52, 160, 9.0, unreal.Color(255, 246, 232, 255), 0.0004, unreal.LinearColor(0.5, 0.58, 0.7, 1))
    grading(1.1, 1.05, (0.98, 1.04, 0.94), 0.0)
    conifers = ph("fir_tree_01", "pine_tree_01")
    r = road(
        seed=11,
        spectator_grade_pct=6.0,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        bird_flocks=3,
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
        # Narrow verges: the slope is steep, wide transitions would create steps between the legs
        flat_width_m=1.0,
        blend_width_m=8.0,
        hill_amplitude_m=4.0,  # the noise is strong between nearby legs; more would create steep bumps
        hill_scale_m=300.0,
        mountain_height_m=2600.0,
        mountain_start_m=300.0,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Alps"),
        center_line=True,
        scatter_layers=[
            # Coniferous forest (trees 18-20 m) on the slope, sparser behind
            layer(conifers, 3.0, (3, 60), (0.8, 1.2)),
            layer(conifers, 7.0, (60, 300), (0.9, 1.3)),
            layer(ph("pine_sapling_medium"), 10, (2, 40), (0.6, 1.0)),
            # Ground: young firs, grass, a few flower beds, rocks, stumps
            layer(ph("fir_sapling"), 2.5, (1, 25), (1.0, 2.0), ground=True),
            alpine_grass(),
            flower_bed("anthurium_botany_01"),
            layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 15, (1, 60), (1.0, 3.0)),
            edge_stones("rock_moss_set_01", "boulder_01"),
            layer(ph("tree_stump_01", "dead_tree_trunk"), 30, (1, 40), (1.0, 1.4)),
        # 87.5 power line last, so the rock and meadow layers keep their random streams (Seed*7919 + index)
        ] + alpine_rock() + alpine_meadow() + power_line((0.94, 1.0)),
    )
    # 87.7 the alpine pastures: the sunny meadow beside the start arch, two more on the climb, two in the valley
    place_pastures(r, (
        (0.006, -1, 24.0, 9.0, ("Cow", "Cow", "Cow", "Stag", "Cow")),
        (0.050, -1, 30.0, 11.0, ("Cow", "Cow", "Bull", "Cow", "Stag")),
        (0.100, -1, 34.0, 12.0, ("Cow", "Cow", "Cow", "Stag", "Cow")),
        (0.945, -1, 30.0, 10.0, ("Bull", "Cow", "Cow", "Stag", "Cow")),
        (0.970, -1, 34.0, 12.0, ("Cow", "Cow", "Stag", "Cow", "Bull")),
    ))
    levels.save_current_level()


def power_line(*sections):
    """87.5: a wooden power line on the right of the road, a pole every 40 m (the kit's poles are 6 m, scaled to
    8.4), and a street cabinet now and then at the kerb, both in the given sections of the lap.
    ponytail: no wires between the poles; a sagging cable ribbon per span in C++ if the gap shows."""
    poles = ph("pole_crossarm_merged", "pole_crossarm_merged", "pole_transformer_merged")
    boxes = ph("utility_box_01", "utility_box_02")
    out = []
    for section in sections:
        out.append(layer(poles, 40, (3.0, 3.0), (1.4, 1.4), section=section, along=True, run=True, branches=False,
                         one_side=True))
        out.append(layer(boxes, 250, (0.6, 1.2), (1.0, 1.0), section=section, along=True, branches=False))
    return out


def build_stelvio():
    new_map("Stelvio")
    # The pass from the recorded tour: 25.0 km and 1 841 m of climbing, down the same road again. The point
    # list comes from Scripts/gpx_route.py; AWLRoad appends the way back and builds only the way up.
    path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()),
                        "Scripts", "stelvio_route.json")
    with open(path) as f:
        route = json.load(f)
    # x east, y north, z elevation — the file is in metres, the spline wants centimetres
    points = [unreal.Vector(x * 100.0, y * 100.0, z * 100.0) for x, y, z in route["points"]]
    unreal.log("WL Stelvio: %d shape points, %d hairpins" % (len(points), len(route["hairpins"])))
    # High sun and thin haze like the Alps: over kilometres, dense fog paints the shaded slopes dark blue
    environment(-52, 160, 9.0, unreal.Color(255, 246, 232, 255), 0.0004, unreal.LinearColor(0.5, 0.58, 0.7, 1))
    grading(1.1, 1.05, (0.98, 1.04, 0.94), 0.0)
    conifers = ph("fir_tree_01", "pine_tree_01")
    road(
        seed=11,
        shape_points=points,
        shape_is_out_and_back=True,
        shape_road_half=0.5,
        # Segments: the KOM from the start of the hairpins (km 9,1 of the lap, just above Trafoi) to the
        # summit at the middle of the lap — 16 km and 1 350 m of climbing — and the lap from the start arch
        segments=[
            segment("Stelvio KOM", unreal.WLSegmentKind.CLIMB, 0.18, 0.5),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        spectator_grade_pct=6.0,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        bird_flocks=3,
        branch=False,
        road_width_m=6.5,
        # Narrow verge, wide transition: 8 m turned the 10-16 m offset between the smoothed road height and
        # the shelf into a 125-200 % wall below the edge (60.6), 25 m spreads it into an embankment
        flat_width_m=1.0,
        blend_width_m=25.0,
        hill_amplitude_m=4.0,
        hill_scale_m=300.0,
        # The ground follows the course itself (TerrainHeight), so no separate mountain massif
        mountain_height_m=0.0,
        # 14 x 13 km of ground: 2 m would be 45 M vertices, 4 m a quarter of that
        landscape_quad_m=4.0,
        # Snow only near the pass (2 100 m), not from 1 400 m like the Alps world (60.6)
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Stelvio"),
        center_line=True,
        scatter_layers=[
            # Coniferous forest (trees 18-20 m) on the slope, sparser behind
            layer(conifers, 3.0, (3, 60), (0.8, 1.2)),
            layer(conifers, 7.0, (60, 300), (0.9, 1.3)),
            layer(ph("pine_sapling_medium"), 10, (2, 40), (0.6, 1.0)),
            # Ground: young firs, grass, a few flower beds, rocks, stumps
            layer(ph("fir_sapling"), 2.5, (1, 25), (1.0, 2.0), ground=True),
            alpine_grass(),
            flower_bed("anthurium_botany_01"),
            layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 15, (1, 60), (1.0, 3.0)),
            edge_stones("rock_moss_set_01", "boulder_01"),
            layer(ph("tree_stump_01", "dead_tree_trunk"), 30, (1, 40), (1.0, 1.4)),
        ] + alpine_rock() + alpine_meadow(),
    )
    levels.save_current_level()


# 72.5: the four places of the ring with the houses of the object list (items 17-52), at the kilometres of
# the concept's table, moved to the cleaned lap's scale in 74.5. Every house is (km, side, metres off the
# road centre), side +1 = left of the direction of travel. The rows stand dense enough to read as a place
# and begin below the descents, so a fast descent stays clear; the village house models take turns along
# the row.
SELLA_PLACES = (
    ("Plan de Gralba", 8, ((9.34, 1, 11.0), (9.42, -1, 10.5), (9.54, 1, 14.0), (9.64, -1, 12.5),
                           (9.88, 1, 10.0), (9.98, -1, 13.5), (10.14, 1, 11.5), (10.26, -1, 10.0))),
    ("Colfosco", 9, ((22.28, -1, 10.5), (22.38, 1, 14.0), (22.68, -1, 12.5), (22.80, 1, 10.0),
                     (22.86, -1, 14.0), (23.12, 1, 11.5), (23.22, -1, 10.0), (23.28, 1, 15.0),
                     (23.45, -1, 12.0))),
    ("Corvara", 10, ((23.87, -1, 10.5), (23.97, 1, 14.0), (24.09, -1, 12.0), (24.29, 1, 9.5),
                     (24.39, -1, 14.5), (24.49, 1, 11.0), (24.60, -1, 10.0), (24.68, 1, 14.0),
                     (24.78, -1, 13.0), (24.88, 1, 10.5))),
    ("Arabba", 9, ((33.49, -1, 10.5), (33.61, 1, 13.5), (33.77, -1, 11.0), (33.88, 1, 15.0),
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
    ("arcade_house", 22.98, 1, 9.8),
    ("apartment_colfosco", 23.38, -1, 13.0),
    ("church_corvara", 24.21, 1, 17.0),
    ("block_corvara", 24.52, 1, 12.5),
)

# Farmhouses and barns (items 6 and 7) in the meadows between the places, a barn behind each house.
SELLA_FARMS = (
    (6.65, 1, 32.0, "farmhouse_a", "stadel_a"),
    (7.85, -1, 45.0, "farmhouse_c", "stadel_b"),
    # 76.3: 20 m, not 38 — the farm stands in the meadow between two legs of the Colfosco hairpins, and at
    # 38 m its barn stood 5 m from the leg below (built km 21.26)
    (21.60, 1, 20.0, "farmhouse_b", "stadel_a"),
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
    ("coppi", 43.66, -1, 9.5),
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
# photographers, all from the pack figures of /Game/People (42.1). One line each: figure, activity, km,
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
    # Pordoi: on the left apron and the right one, an eater at the bench, and two photographers in front of
    # the base of the Coppi monument, who look at it (the monument is on the right, away from the road
    # centre, and they stand at its kilometre); the third photographs the Pordoi ridge from the left apron
    ("male", "stand", 43.716, 1, 9.0, None),
    ("male", "stand", 43.721, 1, 10.5, None),
    ("female", "stand", 43.725, 1, 9.2, None),
    ("male", "stand", 43.798, -1, 10.0, None),
    ("female", "eat", 43.722, 1, 12.5, None),
    ("male", "eat", 43.601, -1, 8.8, None),
    ("male", "photo", 43.658, -1, 7.9, "away"),
    ("female", "photo", 43.661, -1, 8.2, "away"),
    ("male", "photo", 43.718, 1, 14.0, "pordoi_ridge"),
    # 75.2: the motorcyclists beside their bikes (SELLA_VEHICLES), the helmet in both hands: two on the
    # Sella car park, one each at the Gardena and on the right Pordoi apron
    ("male", "rider", 5.4138, 1, 10.6, None),
    ("female", "rider", 5.4153, 1, 10.3, None),
    ("male", "rider", 16.0670, 1, 12.6, None),
    ("male", "rider", 43.8022, -1, 10.3, None),
    # 75.3: the walker with the little dog on the leash, on the Sella apron a few metres from the others
    ("female", "dog", 5.3352, 1, 11.0, None),
)
PEOPLE_POSES = {"stand": "stand", "eat": "hold", "photo": "hold", "rider": "hold", "dog": "hold"}
PEOPLE_PROPS = {"eat": "snack", "photo": "camera", "rider": "helmet"}
# 75.2 The vehicles of the pass squares (concept 5.6, items 3, 6 and 7): model, km, side, metres off the road
# and the turn on the spot (0 along the road, 90 across it). The car parks are 14 x 8 m with five bays on their
# far side (12-16 m off the road at offset 12) and the lane on the near one; the bays are 2.6 m apart, 1 m of
# km is 1 m along the road. The motorbikes stand across in a bay, three to a bay; the camper takes the lane
# of the Sella lot and the bays of the Campolongo one, along the road; the coach (the city pack's bus) waits on
# the far strip of the big Pordoi apron, behind the photographer. None of them stands in a row of
# SELLA_PASS_PEOPLE.
SELLA_VEHICLES = (
    # 0.9 m apart: the bars are 0.80 m wide
    ("motorbike", 5.4139, 1, 13.8, 90),
    ("motorbike", 5.4148, 1, 13.8, 90),
    ("motorbike", 5.4157, 1, 13.8, 90),
    ("camper", 5.4210, 1, 9.8, 0),
    ("motorbike", 5.4247, 1, 13.8, 90),
    ("motorbike", 5.4256, 1, 13.8, 90),
    ("motorbike", 16.0644, 1, 14.8, 90),
    ("motorbike", 16.0653, 1, 14.8, 90),
    ("motorbike", 16.0662, 1, 14.8, 90),
    ("motorbike", 31.0839, 1, 13.8, 90),
    ("motorbike", 31.0848, 1, 13.8, 90),
    ("motorbike", 31.0857, 1, 13.8, 90),
    ("camper", 31.0930, 1, 13.8, 0),
    ("bus", 43.7200, 1, 17.3, 0),
    ("motorbike", 43.8030, -1, 12.5, 90),
    ("motorbike", 43.8039, -1, 12.5, 90),
)
# 75.3 The herds of the pastures above 1 600 m (concept 5.6, items 8-10): km, side, metres off the road to the
# middle of the herd, its radius in metres, and the animals. The cows graze the open slopes of the Sella
# descent above the tree line (2 160 and 2 000 m) and the Campolongo meadows (1 790 m), the sheep the Gardena
# top, the goats the scree under the Sella and the Pordoi. The clearing of each herd (its radius plus 4 m)
# keeps trees and boulders out of it (AWLRoad::Clearings).
SELLA_HERDS = (
    (6.30, 1, 45.0, 14.0, ("cow_brown", "cow_grey", "cow_brown", "cow_brown", "cow_grey", "cow_grey")),
    (8.10, -1, 40.0, 12.0, ("cow_grey", "cow_brown", "cow_grey", "cow_brown")),
    # 32.40 left: at 32.10 right the Arabba hairpin brought the road at 32.00 under one cow and the Stadel of
    # the farm at 32.08 over another (review of 75.3)
    (32.40, -1, 38.0, 12.0, ("cow_brown", "cow_brown", "cow_grey", "cow_brown", "cow_grey")),
    (17.30, -1, 35.0, 10.0, ("sheep",) * 9),
    (4.10, 1, 30.0, 7.0, ("goat",) * 4),
    (42.10, -1, 32.0, 7.0, ("goat",) * 5),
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
        unreal.log("WL Sella water: %.2f km %s, %.2f m off the road, ground %.2f -> %.2f m over %d pieces" % (
            km, "left" if side > 0 else "right", offset, z_first / 100.0, z_last / 100.0, pieces))
    return pieces


def place_lift(route, km, offset, pylons, spacing, world=None):
    """74.1: a lift line from a pass square up the ridge — the station beside the road, `pylons` masts and the
    far station at the top, the two cables of the line stretched over them. The direction of the line is
    measured, not declared: the ground around a pass square falls away on every side (measured on the built
    map, all four summits are local crests), so the line takes the bearing on which the ground drops least —
    the shoulder of the saddle. Bearings along the road are skipped and so is every line that would come
    within 12 m of the track (at the Sella switchback the highest shoulder ran the first mast into the verge
    and both cables over the asphalt); the near station stands at the pass, the far one down the shoulder.
    A lift whose shoulder lies below the pass runs downhill from it — the station at the pass is then the
    summit station, the far one the valley station."""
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
    stem = "people_male_stand_near"
    return unreal.EditorAssetLibrary.does_asset_exist("/Game/People/%s/StaticMeshes/%s" % (stem, stem))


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
    return actor, top is not None


# 96.3: where the own figures' hold pose has its hands (the middle of ik_grip_l/r), ahead and up from the feet
# in cm: make_people_models.py's "WL people grip <figure> hold" print, near LOD, as WLRoadLife's CardGrips
HOLD_GRIP = {"male": (40.1, 130.4), "female": (35.5, 128.0)}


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


def walk_dog(person, figure, world=None, terraces=()):
    """75.3 The little dog in front of a walker in the hold pose, 1.1 m towards where the figure looks and
    0.3 m to its right, standing across the look; the leash runs from the hands (HOLD_GRIP) to the
    collar, the lift cable model stretched over the gap and thinned to 1.5 cm."""
    loc = person.get_actor_location()
    yaw = person.get_actor_rotation().yaw
    look = (math.sin(math.radians(yaw)), -math.cos(math.radians(yaw)))
    x, y = loc.x + look[0] * 110.0 - look[1] * 30.0, loc.y + look[1] * 110.0 + look[0] * 30.0
    top = terrace_top(terraces, x, y)
    z = top if top is not None else ground(world, x, y, loc.z)
    # the figure looks along its local -Y, so its right hand is +X; the dog's head (+X) turns to its left hand,
    # across the look
    dog_yaw = math.degrees(math.atan2(-look[0], look[1]))
    dog = spawn(unreal.StaticMeshActor)
    dog.set_actor_location(unreal.Vector(x, y, z - 2.0), False, False)
    dog.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=dog_yaw), False)
    dog.static_mesh_component.set_static_mesh(sella("dog"))
    # the collar sits 0.24 m ahead of the dog's middle and 0.40 m up (make_sella_models.build_life)
    head = (math.cos(math.radians(dog_yaw)), math.sin(math.radians(dog_yaw)))
    ahead, up = HOLD_GRIP[figure]
    x0, y0, z0 = loc.x + look[0] * ahead, loc.y + look[1] * ahead, loc.z + up
    x1, y1, z1 = x + head[0] * 24.0, y + head[1] * 24.0, z + 40.0
    span = math.hypot(x1 - x0, y1 - y0)
    leash = spawn(unreal.StaticMeshActor)
    leash.set_actor_location(unreal.Vector((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0), False, False)
    leash.set_actor_scale3d(unreal.Vector(math.hypot(span, z1 - z0) / 100.0, 0.15, 0.15))
    leash.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=math.degrees(math.atan2(z1 - z0, span)),
                                            yaw=math.degrees(math.atan2(y1 - y0, x1 - x0))), False)
    leash.static_mesh_component.set_static_mesh(sella("lift_cable"))
    leash.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    return 2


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


def herd_clearings(route):
    """75.3 One clearing per herd for AWLRoad::Clearings: its middle and its radius plus 4 m, in cm."""
    out = []
    for km, side, offset, radius, _ in SELLA_HERDS:
        p, nx, ny, _, _ = road_frame(route, km)
        out.append(unreal.Vector(p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0,
                                 (radius + 4.0) * 100.0))
    return out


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


def place_herds(route, world=None):
    """75.3 The cattle, sheep and goats of SELLA_HERDS, each on the mean ground of its footprint — a 2.4 m cow on
    a 30 % meadow buries the uphill hooves a little and lifts the downhill ones as much, rather than burying
    one end by 70 cm."""
    count = 0
    houses = herd_obstacles(route)
    for km, side, offset, radius, animals in SELLA_HERDS:
        spots, z = herd_spots(route, km, side, offset, radius, len(animals))
        for (x, y, yaw), model in zip(spots, animals):
            mesh = sella(model)
            bounds = mesh.get_bounds()
            # every leg of the lap, not only the far ones: clear_of_other_legs skips the 150 m around the
            # herd's own kilometre, and a hairpin there ran the road under a cow (review of 75.3)
            road_m = min(math.hypot(px * 100.0 - x, py * 100.0 - y) for px, py, _ in route["points"]) / 100.0
            assert road_m >= HERD_ROAD_CLEAR_M, "%s of the herd at km %.2f: %.1f m from the road" % (model, km, road_m)
            house_m = min(math.hypot(hx - x, hy - y) for hx, hy in houses) / 100.0
            assert house_m >= HERD_HOUSE_CLEAR_M, "%s of the herd at km %.2f: %.1f m from a house" % (
                model, km, house_m)
            ground_z = footprint_ground(world, mesh, x, y, yaw, 1.0, z, lambda zs: sum(zs) / 4.0, 20000.0)
            actor = spawn(unreal.StaticMeshActor)
            actor.set_actor_location(unreal.Vector(x, y, ground_z - (bounds.origin.z - bounds.box_extent.z) - 3.0),
                                     False, False)
            actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw), False)
            actor.static_mesh_component.set_static_mesh(mesh)
            count += 1
    unreal.log("WL Sella herds: %d animals in %d herds — %s" % (count, len(SELLA_HERDS), ", ".join(
        "%d %s" % (sum(1 for h in SELLA_HERDS for m in h[4] if m == kind), kind)
        for kind in ("cow_brown", "cow_grey", "sheep", "goat"))))
    return count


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


def place_pastures(road_actor, herds, world=None):
    """87.7 Herds on a generated road (Alps, Villages): one herd per (fraction of the lap, side, offset to the
    middle in m, radius in m, animals), animals standing on a sunflower spiral as on the Sella pastures. The
    road's spline gives the middle and its normal; the clearings are set first so the second build keeps the
    tall scatter (trees, boulders, houses) out of the herd, then each animal is placed on the ground with an
    Eating or Idle loop."""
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
    centers, clearings = [], []
    for fraction, side, offset, radius, animals in herds:
        at = min(max(fraction, 0.0), 1.0) * length
        p = main.get_location_at_distance_along_spline(at, unreal.SplineCoordinateSpace.WORLD)
        d = main.get_direction_at_distance_along_spline(at, unreal.SplineCoordinateSpace.WORLD)
        nx, ny = -d.y, d.x
        cx, cy = p.x + nx * side * offset * 100.0, p.y + ny * side * offset * 100.0
        centers.append((cx, cy, p.z, radius, animals))
        clearings.append(unreal.Vector(cx, cy, (radius + 4.0) * 100.0))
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


def place_pass(route, world=None):
    """74.1: the four pass squares — the gravel aprons, the pass buildings of section 5.3, the car parks,
    the Coppi monument, the benches and bins, and the three lift lines up the slope. 74.2 adds the people
    of the squares after the furniture. The paving and the car parks are kept as terraces: their surfaces
    carry no collision, so a ground ray passes through them and finds the slope under the terrace wall — a
    figure standing on a square takes its height from `terrace_top` instead."""
    count = 0
    paving = sella("pass_ground")
    lot = sella("parking")
    terraces = []
    for km, side, offset, scale in SELLA_APRONS:
        terraces.append((place(route, km, side, offset, paving, world, scale, level=0.0), paving, scale))
        count += 1
    for model, km, side, offset in SELLA_PASS_BUILDINGS:
        place(route, km, side, offset, sella(model), world)
        count += 1
    for model, km, side, offset in SELLA_PASS_DETAILS:
        # the car parks are terraces like the aprons; the monument stands on its own base
        actor = place(route, km, side, offset, sella(model), world, level=0.0 if model == "parking" else None)
        if model == "parking":
            terraces.append((actor, lot, 1.0))
        count += 1
    kits = {}
    for model, _, _, _ in SELLA_PASS_FURNITURE:
        kits.setdefault(model, ph(model))
    for model, km, side, offset in SELLA_PASS_FURNITURE:
        assert kits[model], "missing Poly Haven model " + model
        place(route, km, side, offset, kits[model][0], world)
        count += 1
    activities = {}
    props = {}
    paved = 0
    pass_people = SELLA_PASS_PEOPLE if people_ready() else ()
    if not pass_people:
        unreal.log_warning("WL Sella pass people: no figures in /Game/People (base meshes missing, see "
                           "Scripts/build_all.sh), the squares stay empty")
    for figure, activity, km, side, offset, look in pass_people:
        person, on_paving = place_person(route, km, side, offset, figure, PEOPLE_POSES[activity], look,
                                         world, terraces)
        paved += on_paving
        activities[activity] = activities.get(activity, 0) + 1
        if activity in PEOPLE_PROPS:
            model = PEOPLE_PROPS[activity]
            hold(person, sella(model), figure)
            props[model] = props.get(model, 0) + 1
            count += 1
        if activity == "dog":
            count += walk_dog(person, figure, world, terraces)
        count += 1
    # The split guards against a row that misses its apron: a figure under the paving is invisible to
    # check_placement (its ray passes through the paving), while the log shows the numbers at once
    unreal.log("WL Sella pass people: %d figures — %d standing, %d eating (%d snacks), %d photographing "
               "(%d cameras), %d motorcyclists (%d helmets), %d with a dog, %d on the paving, %d on the ground"
               % (len(pass_people), activities.get("stand", 0), activities.get("eat", 0),
                  props.get("snack", 0), activities.get("photo", 0), props.get("camera", 0),
                  activities.get("rider", 0), props.get("helmet", 0), activities.get("dog", 0),
                  paved, len(pass_people) - paved))
    # 75.2: the motorbikes, campers and the coach, after the squares so they stand on the paving
    vehicles = {}
    tris = {}
    for model, km, side, offset, turn in SELLA_VEHICLES:
        mesh = vehicle_mesh(model)
        park(route, km, side, offset, mesh, turn, world, terraces)
        vehicles[model] = vehicles.get(model, 0) + 1
        tris[model] = mesh.get_num_triangles(0)
        count += 1
    unreal.log("WL Sella vehicles: %s; triangles per model: %s" % (
        ", ".join("%d %s" % (n, m) for m, n in sorted(vehicles.items())),
        ", ".join("%s %d" % (m, t) for m, t in sorted(tris.items()))))
    for km, offset, pylons, spacing in SELLA_LIFTS:
        count += place_lift(route, km, offset, pylons, spacing, world)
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


def build_sella():
    new_map("Sella")
    # The Sella Ronda: Sella, Gardena, Campolongo and Pordoi as one ring, without the stem Mazzin-Canazei
    # that the recording rides twice (Scripts/gpx_loop.py). No mirrored half — the lap is the whole road,
    # and AWLRoad closes the last piece over the 9 m between the junction and the return
    path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()),
                        "Scripts", "sella_route.json")
    with open(path) as f:
        route = json.load(f)
    # x east, y north, z elevation — the file is in metres, the spline wants centimetres
    points = [unreal.Vector(x * 100.0, y * 100.0, z * 100.0) for x, y, z in route["points"]]
    unreal.log("WL Sella: %d shape points, %d passes, %.2f km"
               % (len(points), len(route["passes"]), route["length_m"] / 1000.0))
    # The same light as the Alps and the Stelvio: high sun and thin haze, so the shaded slopes stay readable
    environment(-52, 160, 9.0, unreal.Color(255, 246, 232, 255), 0.0004, unreal.LinearColor(0.5, 0.58, 0.7, 1))
    grading(1.1, 1.05, (0.98, 1.04, 0.94), 0.0)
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
    segments = [
        segment("Sella KOM", unreal.WLSegmentKind.CLIMB, 1.53 / lap_km, 5.33 / lap_km),
        segment("Gardena KOM", unreal.WLSegmentKind.CLIMB, 10.52 / lap_km, 16.07 / lap_km),
        segment("Campolongo KOM", unreal.WLSegmentKind.CLIMB, 25.11 / lap_km, 31.12 / lap_km),
        segment("Pordoi KOM", unreal.WLSegmentKind.CLIMB, 34.99 / lap_km, 43.72 / lap_km),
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
    # scree. The flowers below (alpine_plants) are the cushions of the bare slope and stay without a limit
    tree_line = (0.0, 1900.0)
    woods = [
        layer(fir_near, 4.0, (3, 60), (0.8, 1.2), height=tree_line),
        layer(fir_near, 10, (60, 200), (0.9, 1.4), height=tree_line),
        layer(ph("pine_sapling_medium"), 10, (2, 40), (0.6, 1.0), height=tree_line),
        layer(ph("fir_sapling"), 2.5, (1, 25), (1.0, 2.0), ground=True, height=tree_line),
        layer(ph("tree_stump_01", "dead_tree_trunk"), 30, (1, 40), (1.0, 1.4), height=tree_line),
    ] + alpine_plants()
    # Descents through wood and meadow: the trees stand wider apart than in the wood of a climb
    open_woods = [
        layer(fir_near, 10.0, (3, 60), (0.8, 1.3), height=tree_line),
        layer(fir_near, 18, (60, 200), (0.9, 1.4), height=tree_line),
        layer(ph("pine_sapling_medium"), 20, (2, 40), (0.6, 1.0), height=tree_line),
        layer(ph("fir_sapling"), 8.0, (1, 25), (1.0, 2.0), ground=True, height=tree_line),
    ] + alpine_plants()
    # Above the tree line: the rock walls stand closer than the lap-wide ones (alpine_rock), and the boulders
    # collect in the stone fields the larches leave behind. 73.2 adds the built Dolomite — the 12 m wall
    # pieces, the scree fans under them, the snow in the gullies and what is left of it at the shaded verge —
    # and the stone field of the same table (section 5.5) as ground cover
    scree = [
        layer(ph("rock_face_01", "rock_face_02"), 45, (15, 200), (2.0, 3.5)),
        layer(ph("namaqualand_boulders_01"), 12, (2, 60), (1.5, 3.5)),
        layer([sella("dolomite_wall")], 70, (35, 400), (0.7, 1.3)),
        layer([sella("scree_fan")], 45, (12, 90), (0.9, 1.6)),
        layer([sella("snow_patch")], 80, (15, 240), (0.8, 1.4)),
        layer([sella("snow_edge")], 60, (6, 22), (0.8, 1.2)),
        layer(ph("namaqualand_stones_01"), 8, (0.5, 12), (1.5, 3.0), ground=True),
    ]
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
        zone(route, 43.70, lap_km, woods, fade_out=False),  # descent through the wood back to the fork
    ]
    # 71.4: the signage of the ring — a pass sign at each summit, the four villages at their entrances, the
    # direction board and the information board at the fork. Kilometres are the point list's (concept doc, 4)
    pass_names = ("Passo Sella", "Passo Gardena", "Passo Campolongo", "Passo Pordoi")
    assert len(pass_names) == len(route["passes"]), "one name per pass"
    signs = [road_sign(unreal.WLRoadSignKind.PASS, route, h["km"], name, "%d m" % round(h["z"]))
             for h, name in zip(route["passes"], pass_names)]
    # Colfosco lies at 1 645 m, which the point list reaches at km 22.60 — 6.5 km below the Gardena summit and
    # just before the Campolongo climb, where the town sign of the other villages also stands before the centre
    for km, name in ((9.74, "Plan de Gralba"), (22.60, "Colfosco"), (24.19, "Corvara"), (33.86, "Arabba")):
        signs.append(road_sign(unreal.WLRoadSignKind.TOWN, route, km, name))
    signs.append(road_sign(unreal.WLRoadSignKind.DIRECTION, route, 0.48, "Passo Sella", "Canazei / Arabba"))
    signs.append(road_sign(unreal.WLRoadSignKind.INFO, route, 0.88, "Sella Ronda",
                           "%.1f km / %d hm" % (lap_km, round(route["climbing_m"]))))
    road(
        seed=11,
        shape_points=points,
        shape_is_out_and_back=False,
        segments=segments,
        spectator_grade_pct=6.0,
        spectator_material=unreal.load_asset("/Game/Materials/M_Spectator"),
        # 75.3: the jackdaws over the rock walls above the tree line instead of three flocks spread over the lap
        bird_fractions=[km / lap_km for km in SELLA_BIRDS_KM],
        # 75.3: no tree or boulder in the herds of the pastures
        clearings=herd_clearings(route),
        branch=False,
        road_width_m=6.5,
        # Narrow verge, wide transition: as at Stelvio, 8 m turned the offset between the smoothed road
        # height and the shelf into a steep wall below the edge
        flat_width_m=1.0,
        blend_width_m=25.0,
        hill_amplitude_m=4.0,
        hill_scale_m=300.0,
        # The ground follows the course itself (TerrainHeight), so no separate mountain massif
        mountain_height_m=0.0,
        # 10 x 8 km of ring: 4 m keeps the vertices down the way it does at Stelvio
        landscape_quad_m=4.0,
        # 71.1: the Dolomite ground, snow above 2 000 m — the Campolongo at 1 850 m stays meadow, the Sella,
        # Gardena and Pordoi tops (2 087, 2 197, 2 204 m) turn white. The rock walls come in 73
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Sella"),
        center_line=True,
        # 71.2: stone walls along the verge — retaining walls in three heights and dry stone borders where the
        # ground rises, a stone parapet where it falls away and no steel rail stands
        roadside_walls=True,
        # 71.3: the roadside of a pass — a numbered sign and two curve arrows at each of the route's switchbacks,
        # delineator posts along the edge and snow poles above 1 900 m
        pass_furniture=True,
        hairpin_signs=[hairpin(h, points) for h in route["hairpins"]],
        # 71.4: pass summits, town entrances, the direction board and the information board at the fork
        road_signs=signs,
        # 74.4: the works of the Pordoi descent - the gallery at km 48.77 (60 m open, then 20 m underpass
        # beneath the pass shoulder, concrete portals at both ends), the bridge above the road at km 49.27
        # and the concrete parapet with the red-white band from the end of the underpass to the finish
        gallery_fraction=48.77 / lap_km,
        gallery_length_m=60.0,
        underpass_length_m=20.0,
        overpass_fraction=49.27 / lap_km,
        parapet_start_fraction=48.87 / lap_km,
        parapet_end_fraction=1.0,
        # Alpine decoration as a placeholder until phases 72 and 73 build the rock and the villages at
        # their kilometre marks; the wood itself is in the zones above (71.5) and is the Poly Haven scan
        # since 73.4
        scatter_layers=[
            alpine_grass(),
            flower_bed("anthurium_botany_01"),
            layer(ph("rock_moss_set_01", "rock_moss_set_02", "boulder_01"), 15, (1, 60), (1.0, 3.0)),
            edge_stones("rock_moss_set_01", "boulder_01"),
        ] + alpine_rock() + alpine_meadow(),
        roadside_zones=zones,
    )
    # 72.5: the villages, farms and details stand at their kilometre marks, after the road baked its
    # landscape — the ground ray needs the terrain that exists by then
    placed = place_details(route)
    # 74.1: the pass squares, after the bake like the houses — their ground ray needs the terrain
    squares = place_pass(route)
    # 75.3: the herds of the pastures, after the bake for the ground ray, in the clearings the road kept free
    animals = place_herds(route)
    # 73.2: the water courses, laid after the terrain exactly like the houses, so they follow the ground
    courses = sum(place_course(route, km, side, offset, sella(model), pieces)
                  for km, side, offset, model, pieces in SELLA_COURSES)
    # 76.4: the real ground around the ring in map coordinates and real heights, so the actors stand at the
    # origin; the landscape hides what lies below it. Two parts: the near one around the ring in 25 m, the far
    # one in 100 m, sunk under the near one
    for name in ("sella_backdrop_near", "sella_backdrop"):
        backdrop = spawn(unreal.StaticMeshActor)
        backdrop.static_mesh_component.set_static_mesh(sella(name))
        # nothing rides or stands on it, and its 600 000 triangles of collision would only catch the ground rays
        backdrop.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        origin, extent = backdrop.get_actor_bounds(False)
        unreal.log("WL Sella backdrop: %s %.0f x %.0f km, %.0f..%.0f m" % (
            name, extent.x / 50000.0, extent.y / 50000.0, (origin.z - extent.z) / 100.0,
            (origin.z + extent.z) / 100.0))
    unreal.log("WL Sella places: %d houses, landmarks, farms and details, %d fence panels" % (
        placed, sum(panels for _, _, _, panels in SELLA_FENCES)))
    unreal.log("WL Sella water: %d pieces in %d courses" % (courses, len(SELLA_COURSES)))
    unreal.log("WL Sella pass squares: %d pieces, %d lifts" % (squares, len(SELLA_LIFTS)))
    unreal.log("WL Sella pastures: %d animals" % animals)
    levels.save_current_level()


def build_coast():
    new_map("Coast")
    # Mediterranean: high, warm sun, clear air
    environment(-50, 200, 10.0, unreal.Color(255, 245, 228, 255), 0.0008, unreal.LinearColor(0.55, 0.68, 0.85, 1))
    grading(1.1, 1.05, (1.0, 1.01, 0.96), 0.0)
    houses = facades("Plaster_White", "Plaster_Yellow")
    # Deciduous trees instead of pines: the conifers show individual PRESERVE_AREA patches against the sky
    olives = ph("tree_small_02")
    villages = ((0.02, 0.14), (0.5, 0.6))
    road(
        seed=21,  # flat coastal road without real climbs: no spectators, only gulls
        # Segments: sprint along the coast, climb in the hinterland, lap from the start arch
        segments=[
            segment("Küsten-Sprint", unreal.WLSegmentKind.SPRINT, 0.15, 0.20),
            segment("Hinterland-KOM", unreal.WLSegmentKind.CLIMB, 0.86, 0.96),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        bird_flocks=5,
        bird_color=unreal.LinearColor(0.85, 0.85, 0.82, 1),  # gulls
        length_km=14.0,  # compressed to 11.3 km
        loop_aspect=0.45,  # long side along the coast
        hill_height_m=25.0,  # more would let the road disappear into deep cuttings without a sea view
        hill_frequency=4.0,
        curviness=0.3,
        # Two side paths through the hinterland (negative bulge = away from the sea), each one its own route;
        # the third is a ring just behind the coast road: the mountains start 250 m inland, so the ring has to
        # stay close to the flat strip, otherwise it becomes a climb of 20 % and more
        branch_start_fractions=[0.22, 0.60, 0.44],
        branch_end_fractions=[0.42, 0.80, 0.56],
        branch_bulges_m=[-450, -550, -70],
        branch_loop_radii_m=[0, 0, 220],
        branch_names=["", "", "Hinterland-Runde"],
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=25.0,
        hill_amplitude_m=6.0,
        hill_scale_m=350.0,
        mountain_height_m=400.0,
        mountain_start_m=250.0,
        # Sea in +X, lowest road point 4 m above the water, waterline at least 40 m beside the road
        sea_clearance_m=4.0,
        coast_offset_m=40.0,
        # 23.8 boats out on the sea, set out by AWLRoad::AddSeaBoats
        sea_boats=ph("dutch_ship_medium"),
        sea_mark=(ph("lateral_sea_marker") or [None])[0],  # 87.4: channel buoys off the shore
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Coast"),
        center_line=True,
        scatter_layers=[
            # Villages: plastered houses with 1 to 3 storeys in two rows, street lamps
            *[layer(houses, 13, (3, 8), (7, 11), True, section=v, stretch=(0.5, 0.9)) for v in villages],
            *[layer(houses, 15, (20, 35), (8, 12), True, section=v, stretch=(0.5, 1.0)) for v in villages],
            *[layer(ph("street_lamp_01"), 30, (0.3, 0.5), (1.0, 1.0), True, section=v) for v in villages],
            # Groves of small deciduous trees (like olives) and jacarandas, sparser behind
            layer(olives, 10, (3, 120), (0.9, 1.4)),
            layer(olives, 9, (120, 400), (1.0, 1.4)),
            layer(ph("jacaranda_tree"), 40, (5, 300), (0.5, 0.8)),
            # Maquis: shrubs, grass, flowers, rocks
            layer(ph("shrub_02"), 3, (1, 40), (1.0, 2.0), ground=True),
            layer(ph("grass_medium_02"), 1.2, (0, 20), (1.0, 2.0), ground=True),
            flower_bed("anthurium_botany_01"),
            layer(ph("boulder_01"), 20, (2, 60), (1.0, 2.5)),
            edge_stones("boulder_01"),
        ],
    )
    levels.save_current_level()


def build_villages():
    new_map("Villages")
    # Rolling farmland in late summer: warm sun, light haze
    environment(-38, 145, 9.5, unreal.Color(255, 246, 230, 255), 0.0013, unreal.LinearColor(0.45, 0.55, 0.62, 1))
    grading(1.1, 1.03, (1.02, 1.02, 0.93), 0.0)
    # 79.4 one style per place: clay huts on the first village, the Bavarian farmhouses on the second, the
    # Chinese courtyard on the third. Each set is built by make_village_models.py at real size, so the scale
    # is a variation of a storey height rather than the 7-to-11 of the cube facades it replaces
    clay = village("clay_hut_round", "clay_courtyard", "clay_storehouse")
    bavarian = village("bauernhaus", "gasthaus", "austragshaus")
    chinese = village("chinese_house", "chinese_compound", "chinese_gate")
    trees = ph("tree_small_02")
    r = road(
        seed=41,
        # Segments: sprint through the first village, climb to the hill village, lap from the start arch
        segments=[
            segment("Dorf-Sprint", unreal.WLSegmentKind.SPRINT, 0.06, 0.11),
            segment("Hügel-KOM", unreal.WLSegmentKind.CLIMB, 0.86, 0.96),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        bird_flocks=4,
        length_km=12.0,
        hill_height_m=55.0,
        hill_frequency=3.0,
        hill_amplitude_m=9.0,
        hill_scale_m=420.0,
        curviness=0.3,
        mountain_height_m=320.0,
        mountain_start_m=450.0,
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=25.0,
        # Three places, each with a ring of its own: ride out, do a lap there, ride back. The route list
        # combines neighbouring places, so a ride goes from village to village instead of around one circle.
        branch_start_fractions=[0.10, 0.46, 0.78],
        branch_end_fractions=[0.24, 0.58, 0.90],
        branch_bulges_m=[260, 320, 280],
        branch_loop_radii_m=[180, 150, 200],
        branch_names=["Dorfrunde", "Mühlenrunde", "Bergrunde"],
        # 91.3 manhole covers through the three villages (the sections of their house rows below)
        drain_mesh=(ph("water_manhole_cover_merged") or [None])[0],
        manhole_sections=[unreal.Vector2D(0.04, 0.14), unreal.Vector2D(0.36, 0.64), unreal.Vector2D(0.78, 0.90)],
        # Trees also along the side paths, the places' houses only on the lap: a section counts along
        # whichever path a layer runs, so a village style would otherwise repeat on every ring
        scatter_branches=True,
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Villages"),
        center_line=True,
        scatter_layers=[
            # Clay huts: a near row of round huts, court houses and storehouses, a looser row behind
            layer(clay, 14, (2, 6), (1.0, 1.2), True, section=(0.04, 0.14), stretch=(0.9, 1.1), branches=False),
            layer(clay, 17, (14, 26), (1.0, 1.2), True, section=(0.04, 0.14), stretch=(0.9, 1.1), branches=False),
            # Bavarian: farmhouse, inn and retirement house in two rows
            layer(bavarian, 17, (2, 6), (0.8, 0.95), True, section=(0.36, 0.64), stretch=(0.9, 1.1),
                  branches=False),
            layer(bavarian, 19, (14, 26), (0.8, 0.95), True, section=(0.36, 0.64), stretch=(0.9, 1.1),
                  branches=False),
            # Chinese: courtyard houses and compounds with the gate house among them
            layer(chinese, 17, (2, 6), (0.9, 1.1), True, section=(0.78, 0.90), stretch=(0.9, 1.1),
                  branches=False),
            layer(chinese, 19, (14, 26), (0.9, 1.1), True, section=(0.78, 0.90), stretch=(0.9, 1.1),
                  branches=False),
            layer(ph("street_lamp_01"), 35, (0.3, 0.5), (1.0, 1.0), True, section=(0.36, 0.64), branches=False),
            # Hedges and fences per style: larch panels along the Bavarian village street, a dry hedge at
            # the clay huts, a green one at the Chinese houses
            layer([sella("fence")], 3.9, (1.0, 1.8), (1.0, 1.0), section=(0.50, 0.57), along=True, run=True,
                  branches=False),
            layer(ph("shrub_04"), 2.0, (1.0, 1.8), (1.0, 1.4), section=(0.04, 0.14), branches=False),
            layer(ph("shrub_02"), 2.0, (1.0, 1.8), (1.0, 1.4), section=(0.78, 0.90), branches=False),
            # Single trees, sparse woods further out
            layer(trees, 12, (4, 140), (0.9, 1.5)),
            layer(trees, 10, (140, 500), (1.1, 1.6)),
            layer(ph("jacaranda_tree"), 60, (8, 300), (0.5, 0.8)),
            layer(ph("shrub_02"), 4, (1, 40), (1.0, 1.8), ground=True),
            layer(ph("grass_medium_02"), 1.5, (0, 25), (1.0, 2.0), ground=True),
            flower_bed("anthurium_botany_01"),
            layer(ph("boulder_01"), 60, (5, 120), (1.0, 2.2)),
            edge_stones("boulder_01"),
            # 87.5 the power line runs between the places, where no house row stands at the kerb
        ] + power_line((0.14, 0.36), (0.64, 0.78)),
    )
    # 87.7 pastures in the fields behind the house rows (which reach about 36 m): cattle and horses, alpacas
    place_pastures(r, (
        (0.050, 1, 48.0, 11.0, ("Cow", "Cow", "Horse", "Cow", "Cow")),
        (0.320, -1, 50.0, 12.0, ("Cow", "Cow", "Donkey", "Cow", "Cow")),
        (0.700, 1, 50.0, 12.0, ("Horse", "Alpaca", "Cow", "Alpaca", "Horse")),
    ))
    levels.save_current_level()


def build_desert():
    new_map("Desert")
    # Desert: high sun, dusty haze that hides the horizon, warm light
    environment(-64, 130, 10.0, unreal.Color(255, 236, 205, 255), 0.0016, unreal.LinearColor(0.8, 0.62, 0.42, 1))
    grading(0.98, 1.05, (1.06, 1.0, 0.92), 0.0)
    # Segments: sprint through the wadi, climb onto the mesa, lap from the start arch
    road(
        seed=33,
        segments=[
            segment("Wüsten-Sprint", unreal.WLSegmentKind.SPRINT, 0.10, 0.16),
            segment("Mesa-KOM", unreal.WLSegmentKind.CLIMB, 0.55, 0.68),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        bird_flocks=2,  # vultures instead of gulls
        bird_color=unreal.LinearColor(0.3, 0.26, 0.22, 1),
        animal_set=2,  # camel caravans and lizards (23.7)
        length_km=12.0,
        loop_aspect=0.8,
        hill_height_m=45.0,
        hill_frequency=3.0,
        # Dune ridges instead of round hills: 14 m high, 140 m apart
        hill_amplitude_m=4.0,
        dune_height_m=14.0,
        dune_scale_m=140.0,
        curviness=0.28,
        # High mountains in the background, but far out: nearby they would be round hills, not mesas
        mountain_height_m=500.0,
        mountain_start_m=350.0,
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=25.0,
        # Three oases with a pond and a ring of trees off the road
        oases=True,
        oasis_count=3,
        # Broad crowned trees: the island trees import without leaves and read as dead wood
        oasis_trees=ph("tree_small_02", "jacaranda_tree"),
        # Two side paths through the hinterland
        branch_start_fractions=[0.18, 0.58],
        branch_end_fractions=[0.34, 0.74],
        branch_bulges_m=[320, 420],
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Desert"),
        center_line=True,
        # 87.3: the Karoo scans of Poly Haven (Namaqualand) instead of jungle boulders, pine stumps and green
        # scrub: sandstone boulders of 1 to 9 m, quiver trees of 2 to 6 m, dry rooibos and succulents as ground
        # cover. The dead quiver trunk and branches stand upright in their scans and read as posts; the scatter
        # only turns about the vertical, so they stay out
        scatter_layers=[
            # Boulders and sandstone slabs at the roadside, larger behind; small stones at the edge (23.8)
            layer(ph("namaqualand_boulder_02", "namaqualand_boulder_05", "namaqualand_boulder_06"), 25, (0.5, 120),
                  (1.5, 3.5)),
            layer(ph("namaqualand_boulder_03"), 35, (0.5, 200), (1.5, 3.0)),
            edge_stones("namaqualand_boulder_02", "namaqualand_boulder_05", "namaqualand_boulder_06"),
            # Quiver trees stand alone in the scrub
            layer(ph("quiver_tree_01", "quiver_tree_02"), 45, (2, 150), (1.5, 2.2)),
            # Boulders strewn between the dunes, and mesas on the horizon as scenery
            layer(ph("namaqualand_boulder_03"), 120, (150, 600), (3.0, 6.0)),
            layer(ph("mountainside"), 600, (600, 1600), (10.0, 20.0)),
            # Dry rooibos scrub and low succulents on the ground
            layer(ph("wild_rooibos_bush"), 8, (0, 50), (1.5, 3.0), ground=True),
            layer(ph("cheiridopsis_succulent"), 5, (0, 30), (1.0, 2.5), ground=True),
        ],
    )
    levels.save_current_level()


def build_ice():
    new_map("Ice")
    # Ice: low, cold sun, blue haze; the frozen lake around the route uses M_Ice
    environment(-36, 210, 6.0, unreal.Color(225, 238, 255, 255), 0.0022, unreal.LinearColor(0.55, 0.68, 0.85, 1))
    grading(0.88, 1.05, (0.9, 0.99, 1.12), 0.12)
    conifers = ph("fir_tree_01", "pine_tree_01", "pine_sapling_medium")
    # 23.4: the road is snow-covered from 1 to 2.5 % and bare ice from 2.5 to 5.5 % of the lap
    # (WLSoftGround.h); plain cubes with the lake's ice material become shore slabs and glacier tongues
    ice = unreal.load_asset("/Game/Materials/M_Ice")
    ice_cube = [unreal.load_asset("/Engine/BasicShapes/Cube")]
    road(
        seed=41,
        # Segments: sprint across the ice, climb to the glacier, lap from the start arch
        segments=[
            segment("Eis-Sprint", unreal.WLSegmentKind.SPRINT, 0.12, 0.18),
            segment("Gletscher-KOM", unreal.WLSegmentKind.CLIMB, 0.55, 0.68),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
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
        mountain_height_m=900.0,
        mountain_start_m=300.0,
        road_width_m=7.0,
        flat_width_m=2.0,
        blend_width_m=25.0,
        # Frozen lake: water surface replaced by ice, kept 60 m beside the road
        water_material=unreal.load_asset("/Game/Materials/M_Ice"),
        sea_clearance_m=3.0,
        coast_offset_m=60.0,
        # Two side paths across the ice
        branch_start_fractions=[0.20, 0.60],
        branch_end_fractions=[0.36, 0.76],
        branch_bulges_m=[320, 460],
        landscape_material=unreal.load_asset("/Game/Materials/MI_Ground_Ice"),
        center_line=True,
        scatter_layers=[
            # Snow-covered conifers, denser near the road
            layer(conifers, 5.0, (4, 80), (0.9, 1.4)),
            layer(conifers, 12, (80, 300), (1.0, 1.5)),
            layer(ph("fir_sapling"), 3.0, (1, 30), (1.0, 1.8), ground=True),
            # Rocks and ice slabs at the roadside
            layer(ph("boulder_01", "rock_moss_set_01"), 30, (2, 100), (1.2, 2.8)),
            layer(ph("dead_tree_trunk", "tree_stump_01"), 60, (2, 60), (1.0, 1.5)),
            # Glacier walls on the horizon
            layer(ph("mountainside"), 500, (500, 1500), (12.0, 22.0)),
            # 23.4 shore: flat ice slabs on the bank of the frozen lake (the sea lies 60 m beside the road).
            # Appended after the walls, because each layer's seed depends on its index
            layer(ice_cube, 22, (35, 52), (2.0, 6.0), stretch=(0.1, 0.3), material=ice, section=(0.0, 0.45)),
            # 23.4 glacier: steep tongues of ice above the ice stretch, taller than wide
            layer(ice_cube, 110, (140, 380), (8.0, 16.0), stretch=(2.0, 5.0), material=ice, section=(0.0, 0.35)),
        ],
    )
    levels.save_current_level()


def build_neon():
    new_map("Neon")
    # Neon: night sky, glowing window fronts and magenta haze; WLDayNight keeps this map at night
    environment(-30, 120, 0.4, unreal.Color(150, 170, 255, 255), 0.02, unreal.LinearColor(0.32, 0.08, 0.5, 1))
    grading(1.35, 1.15, (1.06, 0.9, 1.2), 0.55)
    glass = facades("Facade001", "Facade005", "Facade006")
    neon_blocks = ph("shrub_02")
    road(
        seed=53,
        # Segments: sprint through the light canyon, lap from the start arch
        segments=[
            segment("Neon-Sprint", unreal.WLSegmentKind.SPRINT, 0.12, 0.18),
            segment("Runde", unreal.WLSegmentKind.LAP, 0.0, 1.0),
        ],
        bird_flocks=2,  # pigeons over the light canyon, dark against the night sky (23.8)
        bird_color=unreal.LinearColor(0.12, 0.1, 0.14, 1),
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
        drain_mesh=(ph("water_manhole_cover_merged") or [None])[0],  # 87.4 manhole covers, as in the city
        guard_rails=False,
        cross_streets=8,
        cross_streets_end_fraction=0.55,
        # Glowing arches and signs along the road
        neon_world=True,
        # Two side routes through the back streets
        branch_start_fractions=[0.14, 0.58],
        branch_end_fractions=[0.30, 0.74],
        branch_bulges_m=[420, 520],
        scatter_layers=[
            # Dense high-rises on both sides, taller behind
            layer(glass, 22, (7, 12), (24, 32), True, stretch=(3.0, 7.0)),
            layer(glass, 40, (45, 80), (28, 38), True, stretch=(5.0, 11.0)),
            layer(glass, 70, (120, 300), (32, 45), True, stretch=(6.0, 14.0)),
            # Street lamps and planters at the kerb
            layer(ph("street_lamp_01"), 20, (0.3, 0.5), (1.1, 1.1), True),
            layer(ph("planter_box_01"), 60, (2, 3), (1.4, 1.8)),
            layer(neon_blocks, 15, (1, 20), (0.8, 1.6), ground=True),
        ],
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
    if not ONLY and map_path(name) != "/Game/Maps/" + name:
        # 69.3: a full run (build_all.sh) has its plugin switched off and would stop in new_map at the end
        unreal.log("WL maps: %s skipped, download world (Scripts/package_world.sh)" % name)
        continue
    if not ONLY or name in ONLY:
        build()
unreal.WLPipeline.finish_all_compilation()  # wait for mesh builds, otherwise the game rebuilds them on start
unreal.log("WL maps built")
unreal.SystemLibrary.quit_editor()
