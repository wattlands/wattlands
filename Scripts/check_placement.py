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
    the road). The probe holds only the road actor off, so any other actor counts as ground: a piece
    standing on a roof is not called floating, and a house is ground for whatever stands on it. A piece
    stacked on another instance is not excused: instances of the road actor carry no collision, and the
    pieces are built to stand on the terrain,
  * the road every 5 m against the terrain under it: worst deviation, steepest grade, tightest radius,
  * the side paths' centre line every 5 m: buried under the terrain fails, the gap over it is reported (98.8).

Usage (headless, no GPU):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/check_placement.py -unattended -nullrhi
Choose maps with WL_CHECK_MAPS="Sella Stelvio"; without it every map with a .umap is checked, and the
maps that are no worlds (Menu, Station, no landscape) are skipped.
Exit status is Unreal's own (unreliable); the verdict is the line "WL check: ... FAILED" in the log.
"""
import math
import os
import sys
import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import terrace  # noqa: E402  (shared with build_maps.py)

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
FLOAT_CM = 100.0      # a placed actor more than a metre in the air is a bug, not a slope
FLOAT_INSTANCE_CM = 300.0  # scatter sits on the terrain exactly; more than 3 m means it stood on
                           # something else
SINK_CM = 100.0           # a mesh reaching further than this below its own base plane is built to sink
MIN_PART = 50             # fewer instances are built structures (gates, banners): they hang on purpose
SAMPLE_INSTANCES = 2000  # per HISM part: a scatter layer keeps 10 000s of instances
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


def check_actors(actors, world):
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
        # the sheave trains. 74.2: the snack and the camera of the pass people hang in their hands at 1.26 m
        # — the figures holding them are checked like everything else; so does the motorcyclists' helmet (75.2), whose
        # holder's collision hull does not reach out to the hands (87.10: the ray went straight to the landscape)
        # 76.4: the real ground around the Sella reaches 8 km past the landscape on purpose and lies under it
        # inside; it is the horizon, not a piece standing on the ground
        if comp.static_mesh.get_name() in ("lift_cable", "snack", "camera", "helmet", "sella_backdrop", "sella_backdrop_near"):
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
    for comp in road.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
        mesh = comp.static_mesh
        count = comp.get_instance_count()
        if not mesh or count < MIN_PART:
            continue
        # Every cube part is hand-built road furniture: sign panels hang on their post, billboards on their
        # legs, gate beams span the road. They belong in the air and only the scatter layers must touch it
        if mesh.get_name().startswith("Cube"):
            continue
        if mesh not in mesh_bounds:
            b = mesh.get_bounds()
            mesh_bounds[mesh] = (b.origin, b.box_extent)
        origin, extent = mesh_bounds[mesh]
        mat = comp.get_material(0)
        unreal.log("WL check part: %s, %d instances, %s" % (
            mesh.get_name(), count, mat.get_name() if mat else "no material"))
        step = max(1, count // SAMPLE_INSTANCES)
        for i in range(0, count, step):
            t = comp.get_instance_transform(i, True)
            seen += 1
            bottom = instance_bottom(t, origin, extent)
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
    return floating, void, seen


def check_road(world, road):
    """Worst deviation from the terrain, steepest grade and tightest radius along the road's spline."""
    splines = road.get_components_by_class(unreal.SplineComponent) if road else []
    if not splines:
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


def check_branches(world, road):
    """98.8: the side paths' centre line against the landscape under it, every 5 m: how deep the terrain buries
    the road surface and how high the road hangs over it. Each further spline of the road actor is a side path.
    A Desert side path lay a metre under a dune bank beside the lap and nothing measured it."""
    splines = road.get_components_by_class(unreal.SplineComponent)[1:] if road else []
    worst_bury, at_bury, worst_float, at_float = 0.0, None, 0.0, None
    for number, spline in enumerate(splines, 1):
        d, length = 0.0, spline.get_spline_length()
        while d <= length:
            p = spline.get_location_at_distance_along_spline(d, coordinate_space=unreal.SplineCoordinateSpace.WORLD)
            ground = trace_down(world, p.x, p.y, p.z + 200000.0, p.z - 200000.0, [road])
            if ground is not None:
                if ground - p.z > worst_bury:
                    worst_bury, at_bury = ground - p.z, (number, d)
                if p.z - ground > worst_float:
                    worst_float, at_float = p.z - ground, (number, d)
            d += ROAD_STEP_CM
    return (len(splines), worst_bury, at_bury, worst_float, at_float)


def report(name, actors, instances, road, branches):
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
    count, bury, at_bury, hang, at_hang = branches
    if count:
        where = lambda at: "side path %d at %.0f m" % (at[0], at[1] / 100.0) if at else "-"
        unreal.log("WL check %s: %d side paths, buried %.0f cm at %s, over the ground %.0f cm at %s"
                   % (name, count, bury, where(at_bury), hang, where(at_hang)))
        if bury > BRANCH_BURIED_CM:
            problems.append("side path %.0f cm under the terrain at %s" % (bury, where(at_bury)))
    if problems:
        unreal.log_error("WL check %s: %d scanned, FAILED: %s" % (name, seen, ", ".join(problems)))
    else:
        unreal.log("WL check %s: %d instances scanned, ok" % (name, seen))
    return bool(problems)


maps = os.environ.get("WL_CHECK_MAPS", "").split()
if not maps:
    folder = os.path.join(PROJECT, "Content", "Maps")
    maps = sorted(os.path.splitext(n)[0] for n in os.listdir(folder) if n.endswith(".umap"))
failed, skipped = [], []
for name in maps:
    unreal.EditorLoadingAndSavingUtils.load_map("/Game/Maps/" + name)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    actors = editor_actor.get_all_level_actors()
    # Menu and Station are not worlds: without a landscape there is nothing to measure anything against
    if not any(a.get_class().get_name() == "Landscape" for a in actors):
        skipped.append(name)
        unreal.log("WL check %s: skipped, no landscape" % name)
        continue
    road = next((a for a in actors if a.get_class().get_name() == "WLRoad"), None)
    if report(name, check_actors(actors, world),
              check_instances(name, world, road), check_road(world, road), check_branches(world, road)):
        failed.append(name)
unreal.log("WL check: %s%s" % ("FAILED in " + ", ".join(failed) if failed else "all fine",
                              " (%d of %d maps, %d without a landscape)"
                              % (len(failed), len(maps) - len(skipped), len(skipped)) if failed else ""))
