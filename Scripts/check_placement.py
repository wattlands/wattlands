"""Measures what the eye spends minutes on per screenshot (73.3): does anything stand in the air, and does
the road run the way the terrain wants it to.

For a built map it reports
  * static mesh actors whose base hangs above the ground, or stands over the void outside the landscape
    (the first version of the far backdrops stood at the map origin, 2.7 km outside the ring): all four
    corners of the footprint are probed, not only the origin, since a backdrop kilometres across can stand
    with its middle and hang its corners over the edge. A mesh built to sink 0.2 h below its base plane is
    measured at its pivot, the plane the builder put on the ground,
  * scattered instances (stones, trees, flowers) sampled out of every HISM of the road actor with the same
    test; cube parts are skipped (sign panels hang on their post, billboards on their legs, gate beams over
    the road), and so are boats and buoys (AFLOAT) that pierce the sea surface at Z 0 (105.8). The probe holds only the road actor off, so any other actor counts as ground: a piece
    standing on a roof is not called floating, and a house is ground for whatever stands on it. A piece
    stacked on another instance is not excused: instances of the road actor carry no collision, and the
    pieces are built to stand on the terrain,
  * the road every 5 m against the terrain under it: worst deviation, steepest grade, tightest radius,
  * the side paths' centre line every 5 m: buried under the terrain fails, the gap over it is reported (98.8),
  * the bridge decks of a network (104.10) every 5 m on the water runs: less than 4 m over the water (104.29),
    or a deck inside the ground, fails.

Usage (headless, no GPU):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/check_placement.py -unattended -nullrhi
Choose maps with WL_CHECK_MAPS="Sella Stelvio"; without it every map with a .umap is checked, and the
maps that are no worlds (Menu, Station, no landscape) are skipped.
Exit status is Unreal's own (unreliable); the verdict is the line "WL check: ... FAILED" in the log.
"""
import json
import math
import os
import sys
import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import terrace  # noqa: E402  (shared with build_maps.py)
from world_path import all_maps, map_path  # noqa: E402

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
FLOAT_CM = 100.0      # a placed actor more than a metre in the air is a bug, not a slope
FLOAT_INSTANCE_CM = float(os.environ.get("WL_CHECK_FLOAT_CM", 300.0))  # scatter sits on the terrain
                           # exactly; more than 3 m means it stood on something else
SINK_CM = 100.0           # a mesh reaching further than this below its own base plane is built to sink
MIN_PART = 50             # fewer instances are built structures (gates, banners): they hang on purpose
LARGE_MESH_CM = 2000.0    # 104.19: a flat scatter mesh wider than 20 m cannot follow the ground — the scatter
                          # probes only its pivot and corners, the stones over a dip hang in the air
                          # (coast_rocks_01 was a 60 x 42 m rock field scattered every 20 m)
# 105.8: the boats and buoys of the sea swim at Z 0; with 40 boat slots the channel buoys passed MIN_PART, and over
# a cliff's deep water they stand 28 m above the bed. One of these that pierces the surface is afloat
AFLOAT = {"lateral_sea_marker", "boat_motor", "boat_sail", "dutch_ship_medium", "ship_pinnace"}
# 119.2: they hang from the crowns of the Jungle and in front of its cave (AWLRoad::HangLianas)
HANGING = {"liana"}
# 119.2: own structures of the road actor that carry plants and rocks: radius in cm round the pivot. The probe holds the
# road actor off, so without this list a fern on the pyramid would float
CARRIERS = {"pyramid": 1800.0, "cave_ring": 700.0, "giant_trunk": 800.0}
SAMPLE_INSTANCES = max(1, int(os.environ.get("WL_CHECK_SAMPLES", 2000)))  # per HISM part: a scatter layer keeps
                           # 10 000s of instances; WL_CHECK_SAMPLES raises it to the whole part
ROAD_STEP_CM = 500.0
ROAD_DEVIATION_CM = 400.0
ROAD_GRADE = 0.16
BRANCH_BURIED_CM = 25.0   # 98.8: 0 = ground at the asphalt top (the design is -15 cm); the landscape grid and the
                          # 10 m side path samples leave up to 10 cm poking through (Coast), the 98.8 bug was 175 cm
ROAD_RADIUS_CM = 400.0    # half the 8 m road width: below that the inner edge of the ribbon turns
                          # backwards. The recorded routes are checked at 5 m when they are made
                          # (gpx_route.MIN_BEND_M); the spline through them may read a little tighter

editor_actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def trace_down(world, x, y, top, bottom, ignore):
    hit = unreal.SystemLibrary.line_trace_single(
        world, unreal.Vector(x, y, top), unreal.Vector(x, y, bottom),
        unreal.TraceTypeQuery.ECC_VISIBILITY, True, list(ignore),
        unreal.DrawDebugTrace.NONE, True)
    d = hit.to_dict() if hit else {}
    return d["location"].z if d.get("blocking_hit") else None


def terrace_top(terraces, x, y):
    """74.2 The paving of a pass square over a point, or None where no square covers it (Scripts/terrace.py,
    the same code build_maps.py stands the figures with)."""
    for actor, origin, extent, scale in terraces:
        top = terrace.top_over(x, y, actor.get_actor_location(), actor.get_actor_rotation().yaw, origin, extent,
                               scale, actor.static_mesh_component.static_mesh.get_name())
        if top is not None:
            return top
    return None


def check_actors(actors, world, frozen=False):
    """frozen (118.2, Ice): the lake at Z 0 carries, the bed below it is no ground."""
    floating, void = [], []
    terraces = []
    for actor in actors:
        if isinstance(actor, unreal.StaticMeshActor) and actor.static_mesh_component:
            mesh = actor.static_mesh_component.static_mesh
            if mesh and mesh.get_name() in ("pass_ground", "parking"):
                b = mesh.get_bounds()
                terraces.append((actor, b.origin, b.box_extent, actor.get_actor_scale3d().x))
    for actor in actors:
        if not isinstance(actor, unreal.StaticMeshActor):
            continue
        comp = actor.static_mesh_component
        if not comp or not comp.static_mesh:
            continue
        # 74.1: a lift cable runs from mast to mast 11 m over the ground and hangs on purpose, like the sign
        # panels of the scatter (the masts themselves are checked); the builder is what keeps the ends on
        # the sheave trains. 74.2: the snack and the camera of the pass people hang in their hands (CardGrips)
        # — the figures holding them are checked like everything else; so does the motorcyclists' helmet (75.2), whose
        # holder's collision hull does not reach out to the hands (87.10: the ray went straight to the landscape)
        # 76.4: the real ground around the Sella reaches 8 km past the landscape on purpose and lies under it
        # inside; it is the horizon, not a piece standing on the ground
        # 120.1: the same for the mountains round the Alps, and the wires of the power line hang between their poles
        # 122: the Stelvio has one too, all are called *_backdrop*; printed plates and falling water hang on something else
        if comp.static_mesh.get_name() in ("lift_cable", "snack", "camera", "helmet", "power_span") or (
                "_backdrop" in comp.static_mesh.get_name() or actor.get_actor_label().startswith("printed_board")):
            continue
        origin, extent = actor.get_actor_bounds(False)
        # A mesh built to sink reaches below its own base plane (the far massifs of 73.3 did, by 0.2 h). Its
        # lowest geometry then lies below the ground even when the base plane is raised by that much, so such
        # an actor is measured at the pivot, the plane the builder stood on the ground; the bound's bottom
        # would report it hanging in the air as fine
        pivot = actor.get_actor_location().z
        bottom = pivot if origin.z - extent.z < pivot - SINK_CM else origin.z - extent.z
        gaps = []
        # The whole footprint is probed, not only the origin: a backdrop kilometres across can stand on
        # the landscape with its middle and hang its corners over the edge, and the ray would miss there
        for px, py in ((origin.x - extent.x, origin.y - extent.y), (origin.x + extent.x, origin.y - extent.y),
                       (origin.x + extent.x, origin.y + extent.y), (origin.x - extent.x, origin.y + extent.y),
                       (origin.x, origin.y)):
            ground = trace_down(world, px, py, bottom + 200000.0, bottom - 200000.0, [actor])
            top = terrace_top(terraces, px, py)
            if top is not None and (ground is None or top > ground):
                ground = top
            if ground is not None and frozen:
                ground = max(ground, 0.0)
            if ground is None:
                void.append("%s at %.0f,%.0f" % (actor.get_actor_label(), px / 100.0, py / 100.0))
            else:
                gaps.append(bottom - ground)
        # One probe on the ground is a piece standing on it: on a slope the hill rises under the uphill
        # corner and falls away under the middle, and every piece of furniture shows a metre or two there
        if gaps and min(gaps) > FLOAT_CM:
            floating.append("%s %.0f cm at %.0f,%.0f" % (
                actor.get_actor_label(), min(gaps), origin.x / 100.0, origin.y / 100.0))
    # 87.7: the pasture animals are skeletal actors. Their bind pose lies kilometres from the animated pose
    # (the GLB's root transform), so the bounds show the hooves only once the editor has evaluated the animation
    # (set_update_animation_in_editor / RefreshBoneTransforms); without this pass a wrong lift or scale in
    # place_pastures would not show in check.sh at all
    skeletal = 0
    for actor in actors:
        comp = actor.skeletal_mesh_component if isinstance(actor, unreal.SkeletalMeshActor) else None
        if not comp or not comp.skeletal_mesh:
            continue
        comp.set_update_animation_in_editor(True)
        origin, extent = actor.get_actor_bounds(False)
        comp.set_update_animation_in_editor(False)
        skeletal += 1
        bottom = origin.z - extent.z
        ground = trace_down(world, origin.x, origin.y, bottom + 200000.0, bottom - 200000.0, [actor])
        if ground is None:
            void.append("%s at %.0f,%.0f" % (actor.get_actor_label(), origin.x / 100.0, origin.y / 100.0))
        elif bottom - ground > FLOAT_CM:
            floating.append("%s %.0f cm at %.0f,%.0f" % (
                actor.get_actor_label(), bottom - ground, origin.x / 100.0, origin.y / 100.0))
    if skeletal:
        unreal.log("WL check: %d skeletal actors" % skeletal)
    return floating, void


def instance_bottom(transform, origin, extent):
    """The lowest point of an instance above the ground under its pivot: the mesh's own bottom scaled. The
    scatter turns a piece about the up axis only, which leaves the height of that point unchanged, and the
    merged kits are centred over their pivot — the corners of the bound instead probe under a canopy or a
    rock's overhang, where no geometry stands."""
    return transform.translation.z + (origin.z - extent.z) * transform.scale3d.z


def footprint(transform, origin, extent):
    """The five points under a piece where the ground can hold it, in cm: the pivot and the four corners of
    its turned footprint. The corners are the ones the builder probes on a slope, taken around the bounding
    box's middle like the builder does — a mesh whose geometry stands off its pivot rests on the ground under
    the geometry, not under the pivot. One ray at the pivot is not enough: on a crest the piece stands with
    one corner on the plateau while the ray drops off the edge it sits on."""
    s = transform.scale3d
    yaw = math.radians(transform.rotation.rotator().yaw)
    cos_yaw, sin_yaw = math.cos(yaw), math.sin(yaw)
    pivot_x, pivot_y = origin.x * s.x, origin.y * s.y
    half_x, half_y = extent.x * s.x, extent.y * s.y
    points = [(transform.translation.x, transform.translation.y)]  # the pivot, as the builder probes it
    for cx, cy in ((half_x, half_y), (-half_x, half_y), (half_x, -half_y), (-half_x, -half_y)):
        ox, oy = pivot_x + cx, pivot_y + cy
        points.append((transform.translation.x + ox * cos_yaw - oy * sin_yaw,
                       transform.translation.y + ox * sin_yaw + oy * cos_yaw))
    return points


def check_instances(name, world, road):
    floating, void, seen = [], [], 0
    if not road:
        return floating, void, seen
    mesh_bounds = {}
    carried = []
    for comp in road.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
        radius = CARRIERS.get(comp.static_mesh.get_name()) if comp.static_mesh else None
        if radius:
            carried += [(comp.get_instance_transform(i, True).translation, radius) for i in range(comp.get_instance_count())]
    for comp in road.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
        mesh = comp.static_mesh
        count = comp.get_instance_count()
        if not mesh or count < MIN_PART:
            continue
        # Every cube part is hand-built road furniture: sign panels hang on their post, billboards on their
        # legs, gate beams span the road. They belong in the air and only the scatter layers must touch it
        if mesh.get_name().startswith("Cube") or mesh.get_name() in HANGING:
            continue
        if mesh not in mesh_bounds:
            b = mesh.get_bounds()
            mesh_bounds[mesh] = (b.origin, b.box_extent)
        origin, extent = mesh_bounds[mesh]
        mat = comp.get_material(0)
        step = max(1, count // SAMPLE_INSTANCES)
        for i in range(0, count, step):
            t = comp.get_instance_transform(i, True)
            seen += 1
            bottom = instance_bottom(t, origin, extent)
            if mesh.get_name() in AFLOAT and bottom < 0.0 < t.translation.z + (origin.z + extent.z) * t.scale3d.z:
                continue
            if any(math.hypot(t.translation.x - p.x, t.translation.y - p.y) < radius for p, radius in carried):
                continue
            points = footprint(t, origin, extent)
            ground = trace_down(world, points[0][0], points[0][1],
                                bottom + 200000.0, bottom - 200000.0, [road])
            # One ray under the pivot first: only a piece that looks like it floats, or misses the ground,
            # is probed all over its footprint, which keeps the run at one trace per standing instance
            if ground is None or bottom - ground > FLOAT_INSTANCE_CM:
                hits = [g for g in
                        (trace_down(world, x, y, bottom + 200000.0, bottom - 200000.0, [road]) for x, y in points[1:])
                        if g is not None]
                if ground is not None:
                    hits.append(ground)
                # Held by the highest ground its footprint covers: a piece on a crest rests on the plateau
                # under one corner while the ray at its pivot drops off the edge it stands on
                ground = max(hits) if hits else None
            if ground is None:
                void.append("%s #%d at %.0f,%.0f"
                            % (mesh.get_name(), i, t.translation.x / 100.0, t.translation.y / 100.0))
            elif bottom - ground > FLOAT_INSTANCE_CM:
                floating.append("%s #%d %.0f cm at %.0f,%.0f" % (
                    mesh.get_name(), i, bottom - ground,
                    t.translation.x / 100.0, t.translation.y / 100.0))
        unreal.log("WL check part: %s, %d instances, %s" % (
            mesh.get_name(), count, mat.get_name() if mat else "no material"))
        # 104.19: wide and flat — a tree canopy 24 m over its trunk is harmless, a flat rock field is not
        width, height = max(extent.x, extent.y) * 2.0, extent.z * 2.0
        if width > LARGE_MESH_CM and width > 4.0 * height:
            unreal.log_warning("WL check part: %s is %.0f m wide and %.0f m tall, a flat piece that large hangs "
                               "over every dip" % (mesh.get_name(), width / 100.0, height / 100.0))
    return floating, void, seen


_NETWORK_CACHE = {}


def network_land(road):
    """(bridge kind per edge, land outlines in metres) from the network file, read once per run."""
    prop = road.get_editor_property("network_json") if road else ""
    if not prop:
        return [], []
    if prop not in _NETWORK_CACHE:
        try:
            with open(os.path.join(PROJECT, prop)) as f:
                data = json.load(f)
        except (OSError, ValueError) as error:
            unreal.log_warning("WL check: network file %s unreadable (%s), bridges not checked" % (prop, error))
            data = {}
        land = [l.get("points", []) for l in data.get("land", [])]
        islets = [(i["x"], i["y"], i["rx"], i["ry"]) for i in data.get("islets", [])]
        # 104.29: the water runs of each bridge edge, in metres along it. Only there is the deck a deck —
        # the rest of an edge marked as a bridge is a road on the islands and meets its own ground
        water = [[tuple(run) for run in e.get("water", [])] for e in data.get("edges", [])]
        _NETWORK_CACHE[prop] = ([e.get("bridge", "") for e in data.get("edges", [])],
                                (land, islets, water))
    return _NETWORK_CACHE[prop]


def on_land(shore, x_m, y_m):
    """Point-in-land test against the data's outlines and islets, in metres (the file's unit)."""
    land, islets = shore[0], shore[1]
    for points in land:
        inside = False
        j = len(points) - 1
        for i in range(len(points)):
            xi, yi = points[i]
            xj, yj = points[j]
            if (yi > y_m) != (yj > y_m) and x_m < (xj - xi) * (y_m - yi) / (yj - yi) + xi:
                inside = not inside
            j = i
        if inside:
            return True
    return any(((x_m - cx) / max(rx, 1e-6)) ** 2 + ((y_m - cy) / max(ry, 1e-6)) ** 2 <= 1.0
               for cx, cy, rx, ry in islets)


def check_road(world, road, bridges=()):
    """Worst deviation from the terrain, steepest grade and tightest radius along the road's spline."""
    splines = road.get_components_by_class(unreal.SplineComponent) if road else []
    if not splines or (bridges and bridges[0]):
        if splines and bridges and bridges[0]:
            unreal.log_warning("WL check: edge 0 of this network is a %s, the road check is skipped" % bridges[0])
        return None
    spline = splines[0]
    length = spline.get_spline_length()
    # An out and back course turns on the spot at the summit and rides the same road back down: only
    # the way up has a ribbon, and only that is measured (the turn at the top would read as 2 m)
    built = length
    if road.get_editor_property("shape_is_out_and_back"):
        built = length * road.get_editor_property("shape_road_half")
    worst_deviation = worst_grade = worst_radius = 0.0
    at_dev = at_grade = at_radius = 0.0
    d = 0.0
    previous = None
    missed = 0
    while d <= length:
        p = spline.get_location_at_distance_along_spline(d, coordinate_space=unreal.SplineCoordinateSpace.WORLD)
        ground = trace_down(world, p.x, p.y, p.z + 200000.0, p.z - 200000.0, [road])
        if ground is None:
            # A sample over the void would otherwise vanish from the report and read as a clean deviation
            missed += 1
        elif abs(p.z - ground) > abs(worst_deviation):
            worst_deviation, at_dev = p.z - ground, d
        if previous is not None:
            run = ROAD_STEP_CM
            grade = abs(p.z - previous.z) / run
            if grade > worst_grade:
                worst_grade, at_grade = grade, d
            if 2 * run <= d <= built - run:
                a = spline.get_location_at_distance_along_spline(d - 2 * run, coordinate_space=unreal.SplineCoordinateSpace.WORLD)
                b = previous
                turn = abs(math.degrees(math.atan2(b.y - a.y, b.x - a.x)
                                        - math.atan2(p.y - b.y, p.x - b.x))) % 360.0
                turn = min(turn, 360.0 - turn)
                if turn > 0.4:  # a straight sample pair gives no radius; 0.4 deg over 5 m is a 700 m radius
                    radius = run / math.radians(turn)
                    if radius < worst_radius or worst_radius == 0.0:
                        worst_radius, at_radius = radius, d
        previous = p
        d += ROAD_STEP_CM
    return (worst_deviation, at_dev, worst_grade, at_grade, worst_radius, at_radius, length, missed)


def check_branches(world, road, bridges=()):
    """98.8: the side paths' centre line against the landscape under it, every 5 m: how deep the terrain buries
    the road surface and how high the road hangs over it. Each further spline of the road actor is a side path.
    A Desert side path lay a metre under a dune bank beside the lap and nothing measured it. 104.10: a bridge
    edge carries its deck over water by design, so it is measured by check_bridges instead."""
    splines = road.get_components_by_class(unreal.SplineComponent)[1:] if road else []
    worst_bury, at_bury, worst_float, at_float = 0.0, None, 0.0, None
    worst_grade, at_grade = 0.0, None
    count = 0
    for number, spline in enumerate(splines, 1):
        if number < len(bridges) and bridges[number]:
            continue
        count += 1
        d, length, previous = 0.0, spline.get_spline_length(), None
        while d <= length:
            p = spline.get_location_at_distance_along_spline(d, coordinate_space=unreal.SplineCoordinateSpace.WORLD)
            # 103.1: the steepest 5 m, like the lap's; a 150 W rider stalls on a 20 % side path
            if previous is not None and abs(p.z - previous.z) / ROAD_STEP_CM > worst_grade:
                worst_grade, at_grade = abs(p.z - previous.z) / ROAD_STEP_CM, (number, d)
            previous = p
            ground = trace_down(world, p.x, p.y, p.z + 200000.0, p.z - 200000.0, [road])
            if ground is not None:
                if ground - p.z > worst_bury:
                    worst_bury, at_bury = ground - p.z, (number, d)
                if p.z - ground > worst_float:
                    worst_float, at_float = p.z - ground, (number, d)
            d += ROAD_STEP_CM
    return (count, worst_bury, at_bury, worst_float, at_float, worst_grade, at_grade)


def check_bridges(world, road, bridges, shore):
    """104.10: every bridge deck of a network: how low the asphalt comes to the water away from the abutments,
    and whether the deck ever lies in the ground. Only the wet stretch counts — a bridge edge also runs over
    the island it connects to, where deck height and land meet by design. A deck under the waterline, a deck a
    metre above the sea bed (an earthen dam) or a buried deck is the bug this exists for."""
    if not bridges:
        return None
    splines = road.get_components_by_class(unreal.SplineComponent) if road else []
    least, at_least, worst_bury, at_bury, lowest, at_low, built = 1e9, None, 0.0, None, 1e9, None, 0
    for number, kinds in enumerate(bridges):
        if not kinds or number >= len(splines):
            continue
        runs = shore[2][number] if len(shore) > 2 and number < len(shore[2]) else []
        spline = splines[number]
        length = spline.get_spline_length()
        # Shorter than both abutment zones: nothing left to sample, and it would report a fake 1e9
        if length < 12000.0:
            continue
        built += 1
        # The abutments sit on the land road's height: within 60 m of either end the deck may meet the shore
        d = 6000.0
        while d < length - 6000.0:
            p = spline.get_location_at_distance_along_spline(d, coordinate_space=unreal.SplineCoordinateSpace.WORLD)
            here, d = d, d + ROAD_STEP_CM
            # The abutments sit on the land road's height: within 60 m of a water run's ends the deck may
            # meet the embankment the corridor builds there, so only the open water counts (104.29)
            if not any(a * 100.0 + 6000.0 <= here <= b * 100.0 - 6000.0 for a, b in runs):
                continue
            clearance = p.z  # water surface at Z = 0
            if clearance < least:
                least, at_least = clearance, (number, here, kinds)
            ground = trace_down(world, p.x, p.y, p.z + 200000.0, p.z - 200000.0, [road])
            if ground is not None:
                if p.z - ground < lowest:
                    lowest, at_low = p.z - ground, (number, here, kinds)
                if ground - p.z > worst_bury:
                    worst_bury, at_bury = ground - p.z, (number, here, kinds)
    if built == 0:
        return None
    return (built, least, at_least, worst_bury, at_bury, lowest, at_low)


def report(name, actors, instances, road, branches, bridges):
    floating, void = actors
    ifloating, ivoid, seen = instances
    problems = []
    if floating:
        problems.append("%d floating actors" % len(floating))
        for line in floating[:10]:
            unreal.log_warning("WL check %s: floats %s" % (name, line))
    if void:
        problems.append("%d actors over the void" % len(void))
        for line in void[:10]:
            unreal.log_warning("WL check %s: void %s" % (name, line))
    if ifloating:
        problems.append("%d floating instances" % len(ifloating))
        for line in ifloating[:10]:
            unreal.log_warning("WL check %s: float%s" % (name, line))
    if ivoid:
        problems.append("%d instances over the void" % len(ivoid))
        for line in ivoid[:10]:
            unreal.log_warning("WL check %s: void %s" % (name, line))
    if road:
        dev, at_dev, grade, at_grade, radius, at_radius, length, missed = road
        unreal.log("WL check %s: road %.0f m, deviation %.0f cm at km %.2f, grade %.1f %% at km %.2f, "
                   "radius %.0f m at km %.2f, %d samples off the terrain"
                   % (name, length / 100.0, dev, at_dev / 100000.0, grade * 100.0, at_grade / 100000.0,
                      radius / 100.0, at_radius / 100000.0, missed))
        if abs(dev) > ROAD_DEVIATION_CM:
            problems.append("road %.0f cm off the terrain at km %.2f" % (dev, at_dev / 100000.0))
        if missed:
            problems.append("%d road samples over the void" % missed)
        # The grade stays a number for whoever works on the road (card 71.x): the recorded passes are
        # steeper than ROAD_GRADE in places. A bend tighter than half the road folds the ribbon and fails
        if grade > ROAD_GRADE:
            unreal.log_warning("WL check %s: steep %.1f %% at km %.2f" % (name, grade * 100.0, at_grade / 100000.0))
        if radius and radius < ROAD_RADIUS_CM:
            problems.append("bend of %.1f m at km %.2f" % (radius / 100.0, at_radius / 100000.0))
    count, bury, at_bury, hang, at_hang, branch_grade, at_branch_grade = branches
    if count:
        where = lambda at: "side path %d at %.0f m" % (at[0], at[1] / 100.0) if at else "-"
        unreal.log("WL check %s: %d side paths, buried %.0f cm at %s, over the ground %.0f cm at %s, "
                   "grade %.1f %% at %s" % (name, count, bury, where(at_bury), hang, where(at_hang),
                                            branch_grade * 100.0, where(at_branch_grade)))
        if branch_grade > ROAD_GRADE:
            unreal.log_warning("WL check %s: steep %.1f %% at %s" % (name, branch_grade * 100.0, where(at_branch_grade)))
        if bury > BRANCH_BURIED_CM:
            problems.append("side path %.0f cm under the terrain at %s" % (bury, where(at_bury)))
    if bridges:
        built, least, at_least, worst_bury, at_bury, lowest, at_low = bridges
        def where_bridge(at):
            return "%s at %.0f m of spline %d" % (at[2], at[1] / 100.0, at[0]) if at else "-"
        unreal.log("WL check %s: %d bridges, deck at least %.0f cm over the water at %s, %.0f cm over the ground "
                   "at %s, buried %.0f cm at %s"
                   % (name, built, least, where_bridge(at_least), lowest, where_bridge(at_low),
                      worst_bury, where_bridge(at_bury)))
        if least < 390.0:  # 104.29: 4 m clearance, 10 cm for the bake
            problems.append("bridge %.0f cm over the water at %s" % (least, where_bridge(at_least)))
        # A deck a metre or less above the ground under it is an earthen dam, not a bridge
        if lowest < 100.0:
            problems.append("bridge deck %.0f cm over the ground at %s" % (lowest, where_bridge(at_low)))
        if worst_bury > 0.0:
            problems.append("bridge deck %.0f cm in the ground at %s" % (worst_bury, where_bridge(at_bury)))
    if problems:
        unreal.log_error("WL check %s: %d scanned, FAILED: %s" % (name, seen, ", ".join(problems)))
    else:
        unreal.log("WL check %s: %d instances scanned, ok" % (name, seen))
    return bool(problems)


maps = os.environ.get("WL_CHECK_MAPS", "").split()
if not maps:
    maps = all_maps()
failed, skipped = [], []
for name in maps:
    unreal.EditorLoadingAndSavingUtils.load_map(map_path(name))
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    actors = editor_actor.get_all_level_actors()
    # Menu and Station are not worlds: without a landscape there is nothing to measure anything against
    if not any(a.get_class().get_name() == "Landscape" for a in actors):
        skipped.append(name)
        unreal.log("WL check %s: skipped, no landscape" % name)
        continue
    road = next((a for a in actors if a.get_class().get_name() == "WLRoad"), None)
    bridges, shore = network_land(road)
    if report(name, check_actors(actors, world, frozen=name == "Ice"),
              check_instances(name, world, road), check_road(world, road, bridges),
              check_branches(world, road, bridges), check_bridges(world, road, bridges, shore)):
        failed.append(name)
unreal.log("WL check: %s%s" % ("FAILED in " + ", ".join(failed) if failed else "all fine",
                              " (%d of %d maps, %d without a landscape)"
                              % (len(failed), len(maps) - len(skipped), len(skipped)) if failed else ""))
