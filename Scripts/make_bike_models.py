"""Builds the bike models procedurally in Blender and exports them as glTF/GLB, in three detail levels.

The frames follow the published geometry of the real bikes (Canyon Aeroad CF SLX, size M:
reach 393, stack 560, head angle 73.25, seat angle 73.5, chainstay 410, wheelbase 988).
Two values are kept from the game rig so the rider pose and the pedal IK still fit:
bottom bracket 30 cm above the ground (real 27) and stack 58 cm (real 56).

STYLES holds the bike types of the garage. All of them keep those rig dimensions (axles, bottom
bracket, head tube, steering axis); they differ in tube layout, cockpit, rims and the trekking
fittings. Since 38.4 each bike is fitted to the rider like at a bike fit: saddle, seatpost, stem and
bar come from Scripts/bike_contacts.py, which also writes them for the pose (WLBikeContacts.h).

Since 41.1 every bike comes in three detail levels (bike_mesh.DETAILS): low is the model of 38.4, mid and
high add shape and parts. The part modules build them: bike_wheels.py, bike_cockpit.py (saddle, stem,
bar), bike_drive.py (crankset, chain); the frame and fork are built here. Every level keeps the contact
points of the fit, so the LODs swap under the rider without a jump. Unreal gets them as the LODs of one
static mesh per part (import_assets.py): high is the file itself, mid `<part>_lod1`, low `<part>_lod2`.

Coordinates in Blender: meters, X = rider's right, Y = forward, Z = up, origin on the ground
below the bottom bracket. Unreal imports that with X lateral and -Y forward, so the game turns
every part by 90 degrees (see AWLBike::LoadBikeMeshes). Wheels and crankset are separate files with
their origin in the axle, so the game can spin them.

Usage (headless):
  Blender -b --python Scripts/make_bike_models.py -- --out RawAssets/Models/Bikes \
      [--render Saved/BikePreviews] [--type aeroad ...] [--detail high ...] [--view cockpit ...]
"""
import argparse
import math
import os
import sys

import bmesh
import bpy
import numpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # Blender does not add the script's folder
import bike_contacts  # noqa: E402  saddle, stem and bar of each bike come from the rider's fit (38.4)
import bike_cockpit  # noqa: E402
import bike_drive  # noqa: E402
import bike_wheels  # noqa: E402
from bike_contacts import BB, HEAD_TOP  # noqa: E402
from bike_mesh import (BOX_RIM, DEEP_RIM, DETAILS, FRONT_AXLE, HEAD_BOTTOM, REAR_AXLE, SEAT_CLUSTER,  # noqa: E402
                       SEAT_DIR, SEAT_TOP, STEER_PIVOT, TT_RIM, TT_RIM_REAR, WHEEL_R, box, box_uv, cylinder,
                       export_glb, join, material, new_object, planar_uv, render, reset_scene, sweep)

# File suffix per level: high is the asset itself (LOD0), the others are imported into its LOD slots
LOD_SUFFIX = {"high": "", "mid": "_lod1", "low": "_lod2"}
# Preview cameras (position, target, ortho scale): the whole bike, and close-ups for judging the details
VIEWS = {
    "side": ((3.2, 0.10, 0.55), (0, 0.10, 0.55), 2.05),
    "three_quarter": ((2.1, 2.3, 1.25), (0, 0.05, 0.55), 2.25),
    "cockpit": ((0.75, 1.35, 1.25), (0.0, 0.52, 0.86), 0.62),
    "drive": ((1.6, -0.15, 0.50), (0.0, -0.17, 0.36), 0.85),
    "wheel": ((1.1, 1.35, 0.62), (0.0, 0.58, 0.34), 0.80),
    "saddle": ((0.9, -0.85, 1.35), (0.0, -0.25, 0.93), 0.55),
}

# Bike types for the garage. All keep the Aeroad's frame dimensions (bottom bracket, axles, stack, reach); they
# differ in tubes, rims and fittings here, and in saddle, stem and bar type in bike_contacts.py (the rider's fit).
STYLES = {
    "aeroad": dict(frame=(0.90, 0.90, 0.88), dark=(0.015, 0.015, 0.018),
                   rim=(0.02, 0.02, 0.024), saddle=(0.02, 0.02, 0.022), rim_section=DEEP_RIM,
                   top_tube="straight", stays="dropped"),
    "steel": dict(frame=(0.66, 0.58, 0.42), dark=(0.05, 0.05, 0.05),
                  rim=(0.55, 0.55, 0.58), saddle=(0.30, 0.17, 0.08), rim_section=BOX_RIM,
                  top_tube="straight", stays="classic"),
    "alu": dict(frame=(0.45, 0.47, 0.50), dark=(0.06, 0.06, 0.07),
                rim=(0.50, 0.50, 0.52), saddle=(0.02, 0.02, 0.022), rim_section=BOX_RIM,
                top_tube="slope", stays="classic"),
    # 53.1: the time trial bike of the reference — white frame, black fork and cockpit, aero tubes,
    # a deep rim at the front and a deeper one at the rear
    "tt": dict(frame=(0.90, 0.90, 0.88), dark=(0.02, 0.02, 0.02),
               rim=(0.02, 0.02, 0.024), saddle=(0.02, 0.02, 0.022), rim_section=TT_RIM,
               rim_section_rear=TT_RIM_REAR, top_tube="straight", stays="dropped"),
    "bmx": dict(frame=(0.05, 0.25, 0.55), dark=(0.02, 0.02, 0.02),
                rim=(0.55, 0.55, 0.58), saddle=(0.02, 0.02, 0.022), rim_section=BOX_RIM,
                top_tube="slope", stays="classic"),
    "damen": dict(frame=(0.25, 0.55, 0.42), dark=(0.05, 0.05, 0.05),
                  rim=(0.55, 0.55, 0.58), saddle=(0.30, 0.17, 0.08), rim_section=BOX_RIM,
                  top_tube="step_through", stays="classic"),
    "trekking": dict(frame=(0.12, 0.22, 0.12), dark=(0.05, 0.05, 0.05),
                     rim=(0.50, 0.50, 0.52), saddle=(0.02, 0.02, 0.022), rim_section=BOX_RIM,
                     top_tube="straight", stays="classic", rack=True),
}


# --- 41.1: frame, fork and fittings at mid and high detail -------------------------------------------------
# Low keeps the tubes of 38.4 (build_bike). Mid and high sweep profiles along smooth paths: Kammtail aero tubes
# for the race bikes, round tubes for the others. The painted tubes of one part are fused (voxel remesh, a smooth
# only where two tubes meet, decimate to a budget), which gives carbon fillets, smooth welds and lug edges.
# Rear dropouts and fork ends sit outside the disc rotor (x -0.055); calipers, thru-axles, seatpost and clamp,
# bottle, headset and the trekking fittings are separate objects in the frame's (or fork's) materials.
STEER_DIR = Vector((0.0, HEAD_TOP[0] - HEAD_BOTTOM[0], HEAD_TOP[1] - HEAD_BOTTOM[1])).normalized()
DROP_X, FORK_X = 0.074, 0.066  # rear dropouts and fork ends, clear of the rotor and the cassette
# 47.1: these bikes have a bare carbon fork, and the aero ones a carbon seatpost; the texture then shows the
# weave instead of the frame colour. The steel bike keeps its chromed crown and painted blades.
CARBON_FORK = ("aeroad", "tt", "alu")
# Triangle targets of the fused painted tubes (frame, fork) per level; the fittings come on top
FUSE = {"high": dict(voxel=0.0015, frame=26000, fork=9000, crown=8000), "mid": dict(voxel=0.0026, frame=6000, fork=1800, crown=1600)}
HEAD_CUT = -0.004  # aero bikes: the head tube ends and the fork crown starts flush at this point of the steering axis
# fuse() remeshes in a frame turned so the steering axis (and the nearly parallel seat tube) runs along a voxel axis:
# their cut ends come out as clean planes with a crisp rim instead of voxel stair steps
GRID = STEER_DIR.rotation_difference(Vector((0.0, 0.0, 1.0))).to_matrix().to_4x4()


def _ax(s, x=0.0):
    """Point on the steering axis, s metres above the bottom of the head tube."""
    return (x, HEAD_BOTTOM[0] + STEER_DIR.y * s, HEAD_BOTTOM[1] + STEER_DIR.z * s)


def _st(t, x=0.0):
    """Point on the seat tube axis, t metres from the bottom bracket."""
    return (x, BB[0] + SEAT_DIR[0] * t, BB[1] + SEAT_DIR[1] * t)


def _ramp(v, u):
    return v[0] + (v[1] - v[0]) * u if isinstance(v, tuple) else v


def _spline(ctrl, count):
    """Catmull-Rom curve through the control points, about `count` samples spread by length."""
    pts = [Vector(p) for p in ctrl]
    ext = [pts[0] * 2 - pts[1]] + pts + [pts[-1] * 2 - pts[-2]]
    lengths = [(pts[i + 1] - pts[i]).length for i in range(len(pts) - 1)]
    total = sum(lengths)
    out = []
    for i, length in enumerate(lengths):
        k = max(1, round((count - 1) * length / total))
        p0, p1, p2, p3 = ext[i:i + 4]
        for s in range(k):
            t = s / k
            out.append(0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                              + (3 * p1 - p0 - 3 * p2 + p3) * t ** 3))
    out.append(pts[-1])
    return out


def _resample(poly, n):
    """n points evenly along a closed polyline, starting at its first point."""
    seg = [(poly[i], poly[(i + 1) % len(poly)]) for i in range(len(poly))]
    lens = [math.dist(a, b) for a, b in seg]
    total, out, i, acc = sum(lens), [], 0, 0.0
    for k in range(n):
        target = total * k / n
        while acc + lens[i] < target:
            acc += lens[i]
            i += 1
        f = (target - acc) / lens[i] if lens[i] else 0.0
        a, b = seg[i]
        out.append((a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f))
    return out


_UNIT = {}


def _unit_profile(shape, n):
    """Cross-section of width and depth 1 (lateral, depth); depth points to the leading edge."""
    if (shape, n) in _UNIT:
        return _UNIT[(shape, n)]
    if shape == "kamm":
        # truncated aerofoil: round nose (front 42 %), sides taper to a flat tail 62 % as wide
        poly = [(0.5 * math.cos(a), 0.42 * math.sin(a)) for a in (math.pi * i / 24 for i in range(25))]
        poly += [(-0.5 + 0.19 * (i / 4) ** 1.4, -0.58 * i / 4) for i in range(1, 5)]
        poly += [(0.0, -0.58)]
        poly += [(0.5 - 0.19 * (i / 4) ** 1.4, -0.58 * i / 4) for i in range(4, 0, -1)]
        for _ in range(3):  # Chaikin: round the tail corners
            poly = [q for a, b in zip(poly, poly[1:] + poly[:1])
                    for q in ((0.75 * a[0] + 0.25 * b[0], 0.75 * a[1] + 0.25 * b[1]),
                              (0.25 * a[0] + 0.75 * b[0], 0.25 * a[1] + 0.75 * b[1]))]
        pts = _resample(poly, n)
    elif shape == "box":  # rounded rectangle (superellipse)
        pts = []
        for i in range(n):
            a = 2.0 * math.pi * i / n
            c, s = math.cos(a), math.sin(a)
            pts.append((0.5 * math.copysign(abs(c) ** 0.4, c), 0.5 * math.copysign(abs(s) ** 0.4, s)))
    else:  # round / elliptic
        pts = [(0.5 * math.cos(2.0 * math.pi * i / n), 0.5 * math.sin(2.0 * math.pi * i / n)) for i in range(n)]
    _UNIT[(shape, n)] = pts
    return pts


def _profile(shape, n, w, d):
    if shape == "fender":  # mudguard: a shallow C, 2.5 mm thick, crown outward
        half = n // 2
        top = [(w * (0.5 - i / (half - 1)), d * (1.0 - (1.0 - 2.0 * i / (half - 1)) ** 2)) for i in range(half)]
        return top + [(lat, dep - 0.0025) for lat, dep in reversed(top)]
    return [(lat * w, dep * d) for lat, dep in _unit_profile(shape, n)]


def tube(name, ctrl, w, d, mat, shape="round", n=24, rings=12, lead=(0.0, 1.0, 0.0), caps=True):
    """Sweeps a profile (width w lateral, depth d) along a smooth path through ctrl. w and d may be (start, end).
    The depth axis points to `lead` (e.g. forward: the nose of an aero tube), or follows the path's bend if None."""
    path = _spline(ctrl, rings)
    cum = [0.0]
    for a, b in zip(path, path[1:]):
        cum.append(cum[-1] + (b - a).length)
    verts, faces = [], []
    lead = Vector(lead) if lead else None
    for i, p in enumerate(path):
        t = (path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]).normalized()
        ref = Vector((1.0, 0.0, 0.0)) if abs(t.x) < 0.9 else Vector((0.0, 1.0, 0.0))
        lat = (ref - t * ref.dot(t)).normalized()
        nor = t.cross(lat)
        if lead is not None and nor.dot(lead) < 0.0:
            lat, nor = -lat, -nor
        u = cum[i] / cum[-1]
        width, depth = (w(u) if callable(w) else _ramp(w, u)), (d(u) if callable(d) else _ramp(d, u))
        for a, b in _profile(shape, n, width, depth):
            verts.append(tuple(p + lat * a + nor * b))
    m = len(verts) // len(path)
    for i in range(len(path) - 1):
        for j in range(m):
            j2 = (j + 1) % m
            faces.append((i * m + j, i * m + j2, (i + 1) * m + j2, (i + 1) * m + j))
    if caps:
        faces.append(tuple(range(m - 1, -1, -1)))
        faces.append(tuple((len(path) - 1) * m + j for j in range(m)))
    obj = new_object(name, verts, faces, mat)
    obj["ring"] = m  # weld() walks the rings
    if caps:  # a cut end is flat, not shaded round
        obj.data.polygons[-1].use_smooth = obj.data.polygons[-2].use_smooth = False
    return obj


def lathe(name, base, axis, prof, mat, n=24):
    """Turns a (radius, height) outline around an axis; radius 0 closes it with a point."""
    axis = Vector(axis).normalized()
    u = axis.orthogonal().normalized()
    v = axis.cross(u)
    base = Vector(base)
    verts, rings = [], []
    for r, h in prof:
        c = base + axis * h
        if r < 1e-6:
            rings.append([len(verts)])
            verts.append(tuple(c))
        else:
            rings.append(list(range(len(verts), len(verts) + n)))
            verts += [tuple(c + (u * math.cos(2 * math.pi * j / n) + v * math.sin(2 * math.pi * j / n)) * r) for j in range(n)]
    faces = []
    for a, b in zip(rings, rings[1:]):
        for j in range(n):
            j2 = (j + 1) % n
            if len(a) == 1:
                faces.append((a[0], b[j2], b[j]))
            elif len(b) == 1:
                faces.append((a[j], a[j2], b[0]))
            else:
                faces.append((a[j], a[j2], b[j2], b[j]))
    if len(rings[0]) > 1:
        faces.append(tuple(reversed(rings[0])))
    if len(rings[-1]) > 1:
        faces.append(tuple(rings[-1]))
    return new_object(name, verts, faces, mat)


def plate(name, outline, x0, x1, mat):
    """Flat plate between x0 and x1 with a convex (Y, Z) outline, e.g. a gusset."""
    k = len(outline)
    verts = [(x0, y, z) for y, z in outline] + [(x1, y, z) for y, z in outline]
    faces = [tuple(range(k - 1, -1, -1)), tuple(range(k, 2 * k))]
    faces += [(j, (j + 1) % k, k + (j + 1) % k, k + j) for j in range(k)]
    return new_object(name, verts, faces, mat, smooth=False)


def _evaluated(obj, name):
    """The object with its modifiers applied, as a new plain mesh object."""
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    mesh.name = name
    out = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(out)
    bpy.data.objects.remove(obj)
    return out


def fuse(name, parts, detail, target, fillet, voxel=None):
    """One closed skin over the parts: voxel remesh, a smooth near the junctions (fillet radius in m), decimate."""
    trees, caps = [], []
    for obj in parts:
        mw = obj.matrix_world
        co = [mw @ v.co for v in obj.data.vertices]
        lo = numpy.min(co, axis=0) - fillet
        hi = numpy.max(co, axis=0) + fillet
        trees.append((BVHTree.FromPolygons(co, [tuple(p.vertices) for p in obj.data.polygons]), lo, hi))
        # flat-shaded faces (tube cut ends, plates) of some size: their rim stays a crisp edge on the skin
        for p in obj.data.polygons:
            if not p.use_smooth and p.area > 4e-5:
                c = mw @ p.center
                caps.append((c, (mw.to_3x3() @ p.normal).normalized(), max((co[v] - c).length for v in p.vertices)))
    obj = join(name, parts)[0]
    voxel = voxel or FUSE[detail]["voxel"]
    obj.data.transform(GRID)
    mod = obj.modifiers.new("Remesh", "REMESH")
    mod.mode, mod.voxel_size, mod.adaptivity = "VOXEL", voxel, 0.0
    obj = _evaluated(obj, name)
    obj.data.transform(GRID.inverted())
    if fillet > 0.0:
        # weight = how close a skin point is to a second part: 1 in the crease, 0 one fillet radius away
        co = numpy.empty(len(obj.data.vertices) * 3)
        obj.data.vertices.foreach_get("co", co)
        co = co.reshape(-1, 3)
        inside = numpy.array([numpy.all((co >= lo) & (co <= hi), axis=1) for tree, lo, hi in trees])
        group = obj.vertex_groups.new(name="Fillet")
        for i in numpy.nonzero(inside.sum(axis=0) > 1)[0]:
            v = Vector(co[i])
            near = sorted(trees[k][0].find_nearest(v)[3] for k in numpy.nonzero(inside[:, i])[0])
            if near[1] < fillet:
                group.add([int(i)], 1.0 - near[1] / fillet, "REPLACE")
        mod = obj.modifiers.new("Smooth", "SMOOTH")
        mod.factor, mod.iterations, mod.vertex_group = 1.0, int((fillet / voxel) ** 2), "Fillet"
    mod = obj.modifiers.new("Decimate", "DECIMATE")
    mod.ratio = min(1.0, target / (2.0 * len(obj.data.polygons)))
    obj = _evaluated(obj, name)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.dissolve_degenerate(bm, dist=1e-5, edges=bm.edges)  # slivers the decimation left
    for _ in range(10):
        slivers = [f for f in bm.faces if f.is_valid and f.calc_area() < 1e-9]
        if not slivers:
            break
        bmesh.ops.collapse(bm, edges=list({min(f.edges, key=lambda e: e.calc_length()) for f in slivers}))
    bm.to_mesh(obj.data)
    bm.free()
    mesh = obj.data
    mesh.shade_smooth()
    # sharp only along the rim of the cut ends (shell, dropouts, head tube ends): an angle rule would crease the
    # decimated curved skin
    count = len(mesh.polygons)
    centre, normal = numpy.empty(count * 3), numpy.empty(count * 3)
    mesh.polygons.foreach_get("center", centre)
    mesh.polygons.foreach_get("normal", normal)
    centre, normal = centre.reshape(-1, 3), normal.reshape(-1, 3)
    on_cap = numpy.zeros(count, dtype=bool)
    for c, nrm, r in caps:
        rel = centre - numpy.array(c)
        on_cap |= ((numpy.abs(rel @ numpy.array(nrm)) < 0.75 * voxel) & (normal @ numpy.array(nrm) > 0.9)
                   & (numpy.linalg.norm(rel, axis=1) < r + voxel))
    loop_edge = numpy.empty(len(mesh.loops), dtype=numpy.int64)
    mesh.loops.foreach_get("edge_index", loop_edge)
    total = numpy.empty(count, dtype=numpy.int64)
    mesh.polygons.foreach_get("loop_total", total)
    loop_cap = numpy.repeat(on_cap, total)
    faces = numpy.bincount(loop_edge, minlength=len(mesh.edges))
    capped = numpy.bincount(loop_edge, weights=loop_cap, minlength=len(mesh.edges))
    sharp = (capped > 0) & (capped < faces)
    attr = mesh.attributes.get("sharp_edge") or mesh.attributes.new("sharp_edge", "BOOLEAN", "EDGE")
    attr.data.foreach_set("value", sharp.tolist())
    # normals weighted by face area: the long slivers the decimation leaves no longer streak the shading
    mod = obj.modifiers.new("Normals", "WEIGHTED_NORMAL")
    mod.mode, mod.keep_sharp = "FACE_AREA", True
    return _evaluated(obj, name)


def weld(name, a, b, at_start, mat, k, count):
    """TIG bead where tube a meets part b: walks each profile line of a from its end until it leaves b."""
    m = a["ring"]
    co = [v.co.copy() for v in a.data.vertices]
    tree = BVHTree.FromPolygons([v.co for v in b.data.vertices], [tuple(p.vertices) for p in b.data.polygons])
    rings = range(len(co) // m) if at_start else range(len(co) // m - 1, -1, -1)
    loop, axis = [], Vector((0.0, 0.0, 0.0))
    for j in range(m):
        prev = None
        for i in rings:
            q = co[i * m + j]
            loc, nrm, _, _ = tree.find_nearest(q)
            depth = (q - loc).dot(nrm)  # > 0 outside b
            if depth > 0.0:
                if prev is not None:
                    q = prev[0].lerp(q, -prev[1] / (depth - prev[1]))
                    axis += q - prev[0]
                loop.append(q)
                break
            prev = (q, depth)
    axis.normalize()
    loop = [Vector((x, y, z)) for x, y, z in (loop[int(i * len(loop) / count)] for i in range(count))]
    radius, verts, faces = 0.0028, [], []
    for i, p in enumerate(loop):
        t = (loop[(i + 1) % count] - loop[i - 1]).normalized()
        u = (axis - t * axis.dot(t)).normalized()
        v = t.cross(u)
        verts += [tuple(p + (u * math.cos(2 * math.pi * j / k) + v * math.sin(2 * math.pi * j / k)) * radius) for j in range(k)]
    for i in range(count):
        i2 = (i + 1) % count
        for j in range(k):
            j2 = (j + 1) % k
            faces.append((i * k + j, i * k + j2, i2 * k + j2, i2 * k + j))
    vol = sum(Vector(verts[f[0]]).dot(Vector(verts[f[c]]).cross(Vector(verts[f[c + 1]]))) for f in faces for c in (1, 2))
    if vol < 0.0:  # the loop ran the other way round
        faces = [tuple(reversed(f)) for f in faces]
    return new_object(name, verts, faces, mat)


def _axz(z, x=0.0, ahead=0.0):
    """Point at height z on the steering axis, moved `ahead` forward."""
    return (x, HEAD_BOTTOM[0] + (z - HEAD_BOTTOM[1]) * STEER_DIR.y / STEER_DIR.z + ahead, z)


def _seat_y(z):
    return BB[0] + (z - BB[1]) / SEAT_DIR[1] * SEAT_DIR[0]


# Round tube sizes (m): head (bottom, top), top, down (head end, bb end) as (width, depth), seat, chainstay and
# seatstay (width, depth) at (frame end, dropout), bottom bracket shell radius and half width
ROUND = {
    "steel": dict(head=(0.033, 0.033), top=0.0254, down=((0.0286, 0.0286), (0.0286, 0.0286)), seat=0.0286,
                  cs=((0.020, 0.024), (0.012, 0.013)), ss=((0.015, 0.016), (0.012, 0.012)), bb=(0.021, 0.036)),
    "alu": dict(head=(0.056, 0.047), top=0.038, down=((0.044, 0.054), (0.058, 0.046)), seat=0.035,
                cs=((0.020, 0.030), (0.013, 0.016)), ss=((0.016, 0.018), (0.012, 0.013)), bb=(0.024, 0.043)),
    "trekking": dict(head=(0.052, 0.046), top=0.036, down=((0.046, 0.050), (0.050, 0.048)), seat=0.035,
                     cs=((0.020, 0.026), (0.013, 0.015)), ss=((0.016, 0.017), (0.012, 0.013)), bb=(0.024, 0.043)),
    "damen": dict(head=(0.052, 0.046), top=0.036, down=((0.052, 0.056), (0.054, 0.056)), seat=0.035,
                  cs=((0.020, 0.026), (0.013, 0.015)), ss=((0.016, 0.017), (0.012, 0.013)), bb=(0.024, 0.043)),
    "bmx": dict(head=(0.046, 0.046), top=0.035, down=((0.042, 0.042), (0.042, 0.042)), seat=0.033,
                cs=((0.022, 0.026), (0.015, 0.016)), ss=((0.017, 0.017), (0.013, 0.013)), bb=(0.025, 0.043)),
}


def _flare(s):
    """The right stays bow out near the dropout, so the chain (x 0.05) clears their inner face (x >= 0.058)."""
    return 0.005 if s > 0 else 0.0


def _frame_tubes(slug, style):
    """Painted tubes of the main frame as tube() arguments: (name, ctrl, w, d, shape, lead)."""
    specs = []
    aero = slug in ("aeroad", "tt")
    if aero:
        tt = slug == "tt"
        specs += [
            ("HeadTube", [_ax(HEAD_CUT), _ax(0.142)], (0.050, 0.042) if tt else (0.056, 0.046),
             (0.102, 0.092) if tt else (0.078, 0.068), "kamm", (0, 1, 0)),
            # the time trial top tube is a flat, wide blade instead of a round tube
            ("TopTube", [(0, -0.133, 0.752), (0, 0.10, 0.808), (0, _axz(0.858)[1], 0.858)],
             (0.050, 0.040) if tt else (0.034, 0.036),
             (0.024, 0.030) if tt else (0.036, 0.046), "kamm" if tt else "round", (0, 0, 1)),
            ("DownTube", [_ax(0.050), (0, 0.330, 0.672), (0, 0.170, 0.494), (0, 0.020, 0.318)],
             (0.050, 0.064) if tt else (0.048, 0.062), (0.105, 0.078) if tt else (0.076, 0.060), "kamm", (0, 1, 0)),
            ("SeatTube", [_st(0.0), _st(0.25), _st(0.478)], (0.044, 0.038) if tt else 0.036,
             (0.086, 0.060) if tt else (0.060, 0.050), "kamm", (0, 1, 0)),
        ]
        for s, tag in ((-1, "L"), (1, "R")):
            specs.append(("SeatStay" + tag, [(s * 0.010, _seat_y(0.612) - 0.002, 0.612), (s * 0.040, -0.215, 0.515),
                                              (s * 0.066 + _flare(s), -0.362, 0.385), (s * DROP_X, -0.404, 0.350)],
                          (0.016, 0.012) if tt else (0.013, 0.011),
                          (0.032, 0.018) if tt else (0.024, 0.015), "kamm" if tt else "round", (0, 1, 0)))
        cs = ((0.024, 0.040), (0.014, 0.022)) if tt else ((0.020, 0.034), (0.012, 0.018))
        ss, bb = None, (0.031, 0.043)
    else:
        r = ROUND[slug]
        lugs = slug == "steel"
        specs.append(("HeadTube", [_ax(-0.002 if lugs else -0.006), _ax(0.142)], r["head"], r["head"], "round", (0, 1, 0)))
        if style["top_tube"] == "step_through":
            specs.append(("DownTube", [_ax(0.040), (0, 0.360, 0.640), (0, 0.265, 0.470), (0, 0.150, 0.375),
                                       (0, 0.008, 0.304)], r["down"][0][0], r["down"][0][1], "round", (0, 1, 0)))
        else:
            start = (-0.100 if style["top_tube"] == "slope" else _seat_y(0.750),
                     0.637 if style["top_tube"] == "slope" else 0.750)
            specs.append(("TopTube", [(0, start[0], start[1]), (0, _axz(0.860)[1], 0.860)], r["top"], r["top"], "round", (0, 0, 1)))
            specs.append(("DownTube", [_ax(0.048), (0, 0.012, 0.310)], (r["down"][0][0], r["down"][1][0]),
                          (r["down"][0][1], r["down"][1][1]), "round", (0, 1, 0)))
        specs.append(("SeatTube", [_st(0.0), _st(0.478)], r["seat"], r["seat"], "round", (0, 1, 0)))
        ss_w, ss_d = r["ss"]
        for s, tag in ((-1, "L"), (1, "R")):
            specs.append(("SeatStay" + tag, [(s * 0.010, _seat_y(0.738) + 0.004, 0.738), (s * 0.040, -0.270, 0.550),
                                              (s * 0.068 + _flare(s), -0.378, 0.395), (s * DROP_X, -0.404, 0.352)],
                          (ss_w[0], ss_w[1]), (ss_d[0], ss_d[1]), "round", (0, 1, 0)))
        cs = ((r["cs"][0][0], r["cs"][1][0]), (r["cs"][0][1], r["cs"][1][1]))
        bb = r["bb"]
    for s, tag in ((-1, "L"), (1, "R")):
        specs.append(("ChainStay" + tag, [(s * 0.022, -0.012, 0.300), (s * 0.038, -0.130, 0.314),
                                           (s * 0.068 + _flare(s), -0.330, 0.336), (s * DROP_X, -0.404, 0.341)],
                      cs[0], cs[1], "round", (0, 0, 1)))
        specs.append(("Dropout" + tag, [(s * (DROP_X - 0.0035), REAR_AXLE[0], REAR_AXLE[1]),
                                         (s * (DROP_X + 0.0035), REAR_AXLE[0], REAR_AXLE[1])], 0.034, 0.034, "round", (0, 0, 1)))
    specs.append(("BottomBracket", [(-bb[1], BB[0], BB[1]), (bb[1], BB[0], BB[1])], 2 * bb[0], 2 * bb[0], "round", (0, 0, 1)))
    return specs


def _lug(name, ctrl, w, d, mat, n, lead, rings, proud=0.0025):
    """Lug as its own shell over a straight tube end (ctrl: two points), `proud` thick from ctrl[0]. Each profile
    line runs to its own end on the outline, which comes out in two points (in the frame plane), and drops there
    in a 2 mm bevel under the tube surface: a smooth outline that is the lug's own edge, not the wavy cut with the
    fused tube. The bevel faces are flat-shaded, a crisp line around the lug."""
    obj = tube(name, ctrl, w, d, mat, "round", n, rings, lead)
    p0, p1 = Vector(ctrl[0]), Vector(ctrl[-1])
    m, verts = obj["ring"], obj.data.vertices
    k = len(verts) // m
    bevel = 0.002 / (p1 - p0).length
    for i in range(k):
        ring = [verts[i * m + j] for j in range(m)]
        c = sum((v.co for v in ring), Vector()) / m
        for j, v in enumerate(ring):
            tip = 0.45 + 0.55 * abs(math.sin(2.0 * math.pi * j / m)) ** 3
            u, lift = ((tip - bevel) * i / (k - 2), proud) if i < k - 1 else (tip, -0.0010)
            off = v.co - c
            v.co = p0 + (p1 - p0) * u + off.normalized() * (off.length + lift)
    last = (k - 1) * m
    for p in obj.data.polygons[:-2]:  # not the caps
        p.use_smooth = all(v < last for v in p.vertices)
    obj.data.update()
    return obj


def _lugs(white, n, rings):
    """Steel: lugs at head tube, seat cluster and bottom bracket shell, as separate pointed shells."""
    r = ROUND["steel"]
    def along(p, q, length):
        p, q = Vector(p), Vector(q)
        return [tuple(p), tuple(p + (q - p).normalized() * length)]
    top_head, top_seat = (0, _axz(0.860)[1], 0.860), (0, _seat_y(0.750), 0.750)
    down_head, down_bb = _ax(0.048), (0, 0.012, 0.310)
    specs = [("LugHeadTop", [_ax(0.1425), _ax(0.104)], r["head"][0], None),
             ("LugHeadBottom", [_ax(-0.0015), _ax(0.040)], r["head"][0], None),
             ("LugTopFront", along(top_head, top_seat, 0.060), r["top"], None),
             ("LugDownFront", along(down_head, down_bb, 0.075), r["down"][0][0], None),
             ("LugSeat", [_st(0.4785), _st(0.430)], r["seat"], None),
             ("LugTopRear", along(top_seat, top_head, 0.050), r["top"], None),
             ("LugDownBB", along(down_bb, down_head, 0.060), r["down"][0][0], None),
             ("LugSeatBB", [_st(0.0), _st(0.055)], r["seat"], None)]
    for s, tag in ((-1, "L"), (1, "R")):
        specs.append(("LugChainStay" + tag, [(s * 0.022, -0.012, 0.300), (s * 0.030, -0.060, 0.306)], (0.020, 0.024), (0, 0, 1)))
    out = []
    for name, ctrl, size, lead in specs:
        w, d = size if isinstance(size, tuple) else (size, size)
        out.append(_lug(name, ctrl, w, d, white, n, lead or (0, 1, 0), rings))
    return out


def _blade_ctrl(slug, s):
    """Control points of a fork blade (s = -1 left, 1 right), crown to fork end."""
    if slug == "steel":
        return [_ax(-0.024, s * 0.036), _axz(0.55, s * 0.050, 0.004), _axz(0.42, s * 0.058, 0.012),
                (s * FORK_X, FRONT_AXLE[0], FRONT_AXLE[1] + 0.004)]
    return [_ax(-0.030, s * 0.034), _axz(0.53, s * 0.052, 0.0 if slug == "bmx" else 0.006),
            (s * FORK_X, FRONT_AXLE[0], FRONT_AXLE[1] + 0.004)]


def _blade_size(slug):
    """Fork blade (width, depth), each as (crown end, fork end)."""
    if slug == "steel":
        return (0.021, 0.012), (0.029, 0.013)
    if slug in ("aeroad", "tt"):
        return (0.026, 0.016), (0.050, 0.030)
    return ((0.028, 0.022), (0.030, 0.022)) if slug == "bmx" else ((0.025, 0.016), (0.032, 0.018))


def _steel_crown(detail, metal, n):
    """Cast semi-sloping crown, chromed: a solid bridge square to the steerer with a flat top under the race, whose
    rounded shoulders run down into sockets around the blade tops (2 mm proud of the blades), fused into one piece."""
    # the bridge is built upright around its middle, then tilted with the steering axis
    mid = Vector(_ax(-0.0225))
    bridge = tube("ForkCrown", [tuple(mid + Vector(o)) for o in ((-0.036, 0, -0.005), (-0.018, 0, -0.001), (0, 0, 0),
                                                                 (0.018, 0, -0.001), (0.036, 0, -0.005))],
                  0.036, 0.020, metal, "box", n, 16, (0, 0, 1))
    bridge.data.transform(Matrix.Translation(mid) @ GRID.inverted() @ Matrix.Translation(-mid))
    parts = [bridge]
    (w0, w1), (d0, d1) = _blade_size("steel")
    for s in (-1, 1):
        ctrl = _blade_ctrl("steel", s)
        p0 = Vector(ctrl[0])
        a = (Vector(ctrl[1]) - p0).normalized()
        length = 0.040
        # dome over the blade top, then a sleeve that runs out into the blade
        dome = lambda u: math.sqrt(max(0.04, 1.0 - max(0.0, 1.0 - u / 0.22) ** 2))
        grow = lambda base, u: dome(u) * (base + 0.006 * (1.0 - u) + 0.004 * u)
        parts.append(tube("ForkCrownSocket", [tuple(p0 - a * 0.008), tuple(p0 + a * (length - 0.008))],
                          lambda u: grow(w0, u), lambda u: grow(d0, u), metal, "round", n, 16, (0, 1, 0)))
    # a finer grid than the frame's: the 2 mm socket edges stay crisp instead of stair-stepped
    return fuse("ForkCrown", parts, detail, FUSE[detail]["crown"], 0.006, 0.0006 if detail == "high" else 0.0012)


def _fork_parts(slug, detail, mats, n):
    """Fork crown, blades and ends; (painted parts to fuse, separate parts)."""
    white, metal = mats["white"], mats["metal"]
    blade = (mats["carbon_dark"] if slug == "tt" else mats["carbon"]) if slug in CARBON_FORK else white
    if slug == "steel":
        # classic: chromed cast crown, thin round blades with a forward bend at the bottom
        crown = _steel_crown(detail, metal, 32 if detail == "high" else 12)
        # crown race: a thin seal ring between the crown's flat top and the headset cup (HeadsetBottom)
        race = lathe("ForkRace", _ax(-0.0125), STEER_DIR, [(0, 0), (0.0172, 0), (0.0172, 0.0022), (0, 0.0022)], metal, n)
        w, d = _blade_size("steel")
        blades = [tube("ForkBlade" + tag, _blade_ctrl("steel", s), w, d, white, "round", n,
                       30 if detail == "high" else 12, (0, 1, 0))
                  for s, tag in ((-1, "L"), (1, "R"))]
        ends = [tube("ForkEnd" + tag, [(s * (FORK_X - 0.005), FRONT_AXLE[0], FRONT_AXLE[1]), (s * (FORK_X + 0.005), FRONT_AXLE[0], FRONT_AXLE[1])],
                     0.026, 0.026, metal, "round", n, 2, (0, 0, 1)) for s, tag in ((-1, "L"), (1, "R"))]
        return [], [crown, race] + blades + ends
    aero = slug in ("aeroad", "tt")
    shape = "kamm" if aero else "round"
    # an aero crown starts flush under the head tube (HEAD_CUT) with its bottom profile and widens over the blades
    crown_w = ((0.046 if slug == "tt" else 0.056), 0.094) if aero else (0.050, 0.092)
    blade_w, blade_d = _blade_size(slug)
    # an aero crown narrows front to back into the blade tops, so no shelf shows below it
    crown_d = ((0.094 if slug == "tt" else 0.078), blade_d[0] + 0.004) if aero else (0.050, 0.044)
    # the flare starts with zero slope, so the shading runs on from the head tube without a crease
    ease = lambda v: (lambda u: v[0] + (v[1] - v[0]) * u * u)
    parts = [tube("ForkCrown", [_ax(HEAD_CUT if aero else -0.006), _ax(-0.046)], ease(crown_w), ease(crown_d), blade, shape, 32, 14,
                  (0, 1, 0))]
    # the top stays a crisp flat end (flush with the head tube, see GRID); the underside between the blades is rounded
    parts[0].data.polygons[-1].use_smooth = True
    for s, tag in ((-1, "L"), (1, "R")):
        parts.append(tube("ForkBlade" + tag, _blade_ctrl(slug, s), blade_w, blade_d, blade, shape, 32, 24, (0, 1, 0)))
        parts[-1].data.polygons[-2].use_smooth = True  # the top end blends into the crown
        parts.append(tube("ForkEnd" + tag, [(s * (FORK_X - 0.006), FRONT_AXLE[0], FRONT_AXLE[1]),
                                             (s * (FORK_X + 0.006), FRONT_AXLE[0], FRONT_AXLE[1])], 0.026, 0.026, blade, "round", 32, 2, (0, 0, 1)))
    return parts, []


def _rail(ctrl, size, us, side, back, gap=0.003):
    """Points beside a tube (ctrl, depth `size` as for tube()) at the fractions us, `back` x depth + gap out
    along `side`; the last one sits inside the tube (a hose port)."""
    path = _spline(ctrl, 100)
    side = Vector(side).normalized()
    out = []
    for k, u in enumerate(us):
        p = path[round(u * (len(path) - 1))]
        out.append(tuple(p + side * ((back * _ramp(size, u) + gap) if k < len(us) - 1 else 0.0)))
    return out


def caliper(name, axle_y, angle, mats, n, rail):
    """Flat-mount disc brake caliper over the rotor's edge (left, x -0.055), centred at `angle` (deg) around the axle."""
    black, metal = mats["black"], mats["metal"]
    a0 = math.radians(angle)
    def at(a, r, x=-0.057):
        return (x, axle_y + r * math.cos(a), WHEEL_R + r * math.sin(a))
    arc = [at(a0 + k * 0.075, 0.076) for k in range(-4, 5)]
    out = [tube(name, arc, 0.030, 0.027, black, "box", n, 10, None)]
    # piston housings bulge on the outer half, a pad pin and the hose banjo on top
    for k in (-1, 1):
        out.append(lathe(name + "Piston%d" % (k + 1), at(a0 + k * 0.13, 0.072, -0.071), (-1, 0, 0),
                         [(0, 0), (0.0105, 0), (0.0105, 0.003), (0.008, 0.0045), (0, 0.0045)], black, n))
    out.append(lathe(name + "Pin", at(a0, 0.087, -0.070), (-1, 0, 0), [(0, 0), (0.0028, 0), (0.0028, 0.006), (0, 0.006)], metal, max(8, n // 2)))
    # the hose leaves the banjo on the caliper's outer edge, then runs along the stay or blade (rail) into a port
    a1 = a0 - 0.20
    out_dir = Vector((0, math.cos(a1), math.sin(a1)))
    banjo = Vector(at(a1, 0.084, -0.062))
    out.append(lathe(name + "Banjo", tuple(banjo), tuple(out_dir), [(0, 0), (0.0048, 0), (0.0048, 0.009), (0, 0.009)], metal, max(8, n // 2)))
    start = banjo + out_dir * 0.008
    out.append(tube(name + "Hose", [tuple(start), tuple(start + out_dir * 0.010)] + rail[:-1], 0.005, 0.005, black, "round",
                    max(8, n // 2), 40 if n > 12 else 16))
    # the hose ends in a ferrule that dives into the port (rail[-1], inside the tube): no sliced needle tip
    end, inward = Vector(rail[-2]), (Vector(rail[-1]) - Vector(rail[-2])).normalized()
    along = (end - Vector(rail[-3])).normalized()
    axis = (along + inward).normalized()
    out.append(lathe(name + "Port", tuple(end - along * 0.003), tuple(axis), [(0, 0), (0.0040, 0), (0.0044, 0.0015), (0.0044, 0.011),
                                                                           (0, 0.011)], black, max(8, n // 2)))
    return out


def thru_axle(name, axle_y, half, lever, mats, n):
    """Thru-axle across the dropouts, head and quick lever on the left lying along `lever` (Y, Z direction)."""
    black, metal = mats["black"], mats["metal"]
    c = (0.0, axle_y, WHEEL_R)
    out = [lathe(name, (-half, axle_y, WHEEL_R), (1, 0, 0), [(0, 0), (0.0062, 0), (0.0062, 2 * half), (0, 2 * half)], metal, max(8, n // 2))]
    out.append(lathe(name + "Head", (-half, axle_y, WHEEL_R), (-1, 0, 0),
                     [(0, -0.001), (0.0115, -0.001), (0.0115, 0.004), (0.009, 0.007), (0, 0.007)], black, n))
    d = Vector((0.0, lever[0], lever[1])).normalized()
    root = Vector((-half - 0.006, c[1], c[2]))
    out.append(tube(name + "Lever", [tuple(root), tuple(root + d * 0.030 + Vector((-0.002, 0, 0))), tuple(root + d * 0.058)],
                    (0.007, 0.005), (0.014, 0.010), black, "box", max(8, n // 2), 8, (0, 0, 1)))
    out.append(lathe(name + "Nut", (half, axle_y, WHEEL_R), (1, 0, 0), [(0, 0), (0.009, 0), (0.009, 0.004), (0.007, 0.006), (0, 0.006)], metal, n))
    return out


def bottle(slug, mats, cage_mat, n):
    """38.10: the wire cage on the down tube; the bottle itself rides with the rider (acc_bottle in
    make_rider_model.py), so only the empty holder stays on the frame. The numbers come from
    bike_contacts.HOLDERS, which the pose reads too, so bottle and cage meet exactly."""
    base, axis, up = (Vector(v) for v in bike_contacts.holder(slug))
    metal = mats["metal"]
    out = []
    side = Vector((1.0, 0.0, 0.0))

    def ring(h, deg, r=0.0392):
        a = math.radians(deg)
        return tuple(base + axis * h + (-up * math.cos(a) + side * math.sin(a)) * r)

    m = max(6, n // 3)
    for k in (-1, 1):
        out.append(tube("CageArm%d" % (k + 1), [ring(0.015, k * 10), ring(0.045, k * 70), ring(0.110, k * 80), ring(0.150, k * 45),
                                                ring(0.160, k * 8)], 0.005, 0.005, cage_mat, "round", m, 16, None))
    out.append(tube("CageSpine", [ring(0.005, 0, 0.0415), ring(0.165, 0, 0.0415)], 0.012, 0.004, cage_mat, "box", m, 2, -up))
    out.append(tube("CageFoot", [ring(0.005, 0, 0.041), tuple(base + axis * -0.003 - up * 0.025), tuple(base + axis * -0.003)],
                    0.010, 0.004, cage_mat, "box", m, 6, None))
    for h in (0.040, 0.104):  # bolts into the down tube
        out.append(lathe("CageBolt", ring(h, 0, 0.0425), -up, [(0, 0), (0.004, 0), (0.004, 0.003), (0, 0.003)], metal, max(8, n // 2)))
    return out


def _seatpost(slug, fit, mats, n):
    """Seatpost up the seat tube and a two-bolt clamp head holding the saddle rails (x +-0.022, sit_z - 0.030)."""
    black, metal = mats["black"], mats["metal"]
    sit_y, sit_z = fit["sit"]
    clamp_y = sit_y + bike_contacts.CLAMP
    rail_z = sit_z - 0.030
    top_z = rail_z - 0.020
    out = []
    if slug in ("aeroad", "tt"):
        out.append(tube("SeatPost", [_st(0.40), (0, _seat_y(top_z), top_z)], 0.026,
                    0.056 if slug == "tt" else 0.046, mats["carbon_post"], "kamm", n, 6, (0, 1, 0)))
    else:
        post_mat = metal if slug == "steel" else black
        size = 0.0272 if slug == "steel" else 0.0316
        out.append(tube("SeatPost", [_st(0.40), (0, _seat_y(top_z), top_z)], size, size, post_mat, "round", n, 6))
        if slug != "steel":
            out.append(lathe("SeatCollar", _st(0.462), (0.0, SEAT_DIR[0], SEAT_DIR[1]),
                             [(size / 2 + 0.0005, 0), (ROUND[slug]["seat"] / 2 + 0.0035, 0.001), (ROUND[slug]["seat"] / 2 + 0.0035, 0.017),
                              (size / 2 + 0.0005, 0.018)], black, n))
        back = Vector((0.0, -SEAT_DIR[1], SEAT_DIR[0]))  # behind the seat tube
        c = Vector(_st(0.455 if slug == "steel" else 0.471)) + back * (ROUND[slug]["seat"] / 2 + 0.006)
        out.append(lathe("SeatBinder", c - Vector((0.013, 0, 0)), (1, 0, 0),
                         [(0, 0), (0.0045, 0), (0.0045, 0.026), (0, 0.026)], metal, max(8, n // 2)))
        if slug == "steel":  # the lug's binder ears
            out.append(tube("SeatLugEars", [tuple(c - back * 0.007), tuple(c)], 0.018, 0.012, mats["white"], "box", max(8, n // 2), 2, (0, 0, 1)))
    head_y = _seat_y(top_z)
    # the post head runs under the whole cradle (past the clamp centre, away from the post)
    end_y = clamp_y + (0.020 if clamp_y > head_y else -0.020)
    out.append(tube("ClampHead", [(0, head_y, top_z - 0.004), (0, end_y, rail_z - 0.013)], 0.024, 0.016, black, "box", n, 4, (0, 0, 1)))
    # cradle: a base on the head with a block under each rail (x +-0.022, the rail sits 2.5 mm deep in it), a top plate
    # resting on the rails, two bolts between the rails with their heads on the plate
    along = lambda x, z: [(x, clamp_y - 0.024, z), (x, clamp_y + 0.024, z)]
    out.append(tube("ClampCradle", along(0.0, rail_z - 0.010), 0.050, 0.008, black, "box", n, 2, (0, 0, 1)))
    for x in (-0.022, 0.022):
        out.append(tube("ClampCradle", along(x, rail_z - 0.0045), 0.011, 0.007, black, "box", n, 2, (0, 0, 1)))
    out.append(tube("ClampPlate", [(0, clamp_y - 0.021, rail_z + 0.0055), (0, clamp_y + 0.021, rail_z + 0.0055)],
                    0.054, 0.005, black, "box", n, 2, (0, 0, 1)))
    for k in (-1, 1):
        y = clamp_y + k * 0.014
        # shaft down into the cradle base, socket head cap on the plate (plate top at rail_z + 0.008)
        out.append(lathe("ClampBolt", (0, y, rail_z - 0.012), (0, 0, 1),
                         [(0, 0), (0.0025, 0), (0.0025, 0.020), (0.0044, 0.020), (0.0044, 0.0232), (0.0036, 0.0242),
                          (0.0022, 0.0242), (0.0022, 0.0225), (0, 0.0225)], metal, max(8, n // 2)))
    return out


def _trekking(slug, mats, n, frame, steered):
    """Mudguards with stays, rack (trekking) and kickstand of the city bikes. 126.1: their lights are the lamps of
    build_lamps, which the game shows in the dark only."""
    black, metal = mats["black"], mats["metal"]
    m = max(6, n // 2)
    rings = 30 if n > 12 else 24
    for tag, axle, owner in (("Rear", REAR_AXLE, frame), ("Front", FRONT_AXLE, steered)):
        arc = [(0.0, axle[0] + 0.358 * math.cos(math.radians(a)), WHEEL_R + 0.358 * math.sin(math.radians(a)))
               for a in range(25, 171, 10)]  # the arc of the low mudguards, so the levels swap without a jump
        owner.append(tube(tag + "Fender", arc, 0.056, 0.012, black, "fender", 16 if n > 12 else 8, rings, None))
        deg, tip = (150, (REAR_AXLE[0] - 0.012, 0.352)) if tag == "Rear" else (45, (FRONT_AXLE[0] + 0.004, 0.348))
        x_tip = DROP_X + 0.010 if tag == "Rear" else FORK_X + 0.010
        for s in (-1, 1):
            end = (s * 0.026, axle[0] + 0.356 * math.cos(math.radians(deg)), WHEEL_R + 0.356 * math.sin(math.radians(deg)))
            owner.append(tube(tag + "FenderStay", [(s * x_tip, tip[0], tip[1]), end], 0.0036, 0.0036, metal, "round", m, 2))
            owner.append(lathe(tag + "StayBolt", (s * (x_tip - 0.006), tip[0], tip[1]), (s, 0, 0),
                               [(0, 0), (0.0045, 0), (0.0045, 0.009), (0, 0.009)], metal, m))
    if slug == "trekking":
        z = 0.725
        for s in (-1, 1):
            frame.append(tube("RackRail", [(s * 0.068, -0.255, z), (s * 0.068, -0.570, z), (s * 0.069, -0.596, z - 0.016)],
                              0.009, 0.009, black, "round", m, 14))
            for y in (-0.596, -0.440):
                frame.append(tube("RackStrut", [(s * 0.069, y, z - (0.016 if y < -0.5 else 0.0)), (s * (DROP_X + 0.011), -0.418, 0.366)],
                                  0.008, 0.008, black, "round", m, 2))
            frame.append(tube("RackInner", [(s * 0.024, -0.255, z), (s * 0.024, -0.585, z)], 0.007, 0.007, black, "round", m, 2))
            frame.append(tube("RackStay", [(s * 0.050, -0.256, z), (s * 0.026, -0.190, 0.668)], 0.006, 0.006, black, "round", m, 2))
        for y in (-0.255, -0.420, -0.585):
            frame.append(tube("RackCross", [(-0.070, y, z), (0.070, y, z)], 0.007, 0.007, black, "round", m, 2, (0, 0, 1)))
    # kickstand folded along the left chainstay
    frame.append(tube("KickstandMount", [(-0.034, -0.060, 0.286), (0.034, -0.060, 0.286)], 0.030, 0.010, black, "box", m, 2, (0, 0, 1)))
    frame.append(tube("Kickstand", [(-0.036, -0.062, 0.280), (-0.048, -0.170, 0.287), (-0.058, -0.285, 0.298)],
                      (0.016, 0.011), (0.016, 0.011), metal, "round", m, 10))
    frame.append(lathe("KickstandFoot", (-0.058, -0.285, 0.298), (0, -1, 0.1), [(0, 0), (0.0075, 0), (0.0085, 0.008), (0, 0.010)], black, m))


def build_frame_detail(slug, style, detail, fit, mats, frame, steered):
    """Frame, fork and fittings at mid or high detail (see the block comment above)."""
    white, black, metal = mats["white"], mats["black"], mats["metal"]
    n = 24 if detail == "high" else 10
    aero = slug in ("aeroad", "tt")
    specs = _frame_tubes(slug, style)
    # about one ring per centimetre; the remesh evens it out anyway
    parts = [tube(name, ctrl, w, d, white, shape, 32, max(6, int(sum(math.dist(a, b) for a, b in zip(ctrl, ctrl[1:])) / 0.010)), lead)
             for name, ctrl, w, d, shape, lead in specs]
    lugs = _lugs(white, *((32, 8) if detail == "high" else (16, 5))) if slug == "steel" else []
    if slug in ("trekking", "damen"):  # eyelets for rack and mudguard stays
        for s in (-1, 1):
            parts.append(tube("Eyelet", [(s * (DROP_X - 0.0035), -0.418, 0.360), (s * (DROP_X + 0.0035), -0.418, 0.360)],
                              0.016, 0.016, white, "round", 16, 2, (0, 0, 1)))
    if slug == "bmx":  # gusset plates behind and under the head tube
        parts.append(plate("GussetTop", [(0.405, 0.850), (0.395, 0.775), (0.300, 0.808)], -0.004, 0.004, white))
        parts.append(plate("GussetDown", [(0.425, 0.800), (0.452, 0.752), (0.355, 0.690)], -0.004, 0.004, white))
    welds = []
    if not aero and slug != "steel" and detail == "high":  # welded frames: a bead around every tube end on the frame
        by = {p.name: p for p in parts}
        joints = [("TopTube", True, "SeatTube"), ("TopTube", False, "HeadTube"), ("DownTube", True, "HeadTube"),
                  ("DownTube", False, "BottomBracket"), ("SeatTube", True, "BottomBracket"),
                  ("SeatStayL", True, "SeatTube"), ("SeatStayR", True, "SeatTube"),
                  ("ChainStayL", True, "BottomBracket"), ("ChainStayR", True, "BottomBracket")]
        welds = [weld("Weld", by[a], by[b], start, white, 6, 32)
                 for a, start, b in joints if a in by]
    fillet = {"aeroad": 0.012, "tt": 0.012}.get(slug, 0.0)
    # steel: the separate lugs take part of the budget
    target = FUSE[detail]["frame"] - ((2000 if detail == "high" else 500) if slug == "steel" else 0)
    frame.append(fuse("FrameTubes", parts, detail, target, fillet))
    frame += welds + lugs
    fittings = _seatpost(slug, fit, mats, n)
    # headset: cover on top, bearing cup at the bottom (chromed on the steel bike)
    cup = metal if slug == "steel" else black
    head = ROUND.get(slug, dict(head=(0.050, 0.044)))["head"]
    if not aero:  # the aero bikes' one-piece stem brings its own headset cover (bike_cockpit._aero_stem)
        fittings.append(lathe("HeadsetTop", _ax(0.140), STEER_DIR, [(0, 0), (head[1] / 2 + 0.0005, 0), (head[1] / 2 + 0.0005, 0.006),
                                                                    (0.0185, 0.010), (0, 0.010)], cup, n))
    if slug == "steel":  # a plain chromed cup from the race up to the lug, a touch wider than the lug
        fittings.append(lathe("HeadsetBottom", _ax(-0.0105), STEER_DIR, [(0, 0), (0.0182, 0), (0.0192, 0.0012), (0.0192, 0.0075),
                                                                         (0.0185, 0.0086), (0, 0.0086)], cup, n))
    elif not aero:
        fittings.append(lathe("HeadsetBottom", _ax(-0.012), STEER_DIR, [(0, 0), (0.0185, 0), (head[0] / 2 + 0.0005, 0.008),
                                                                        (head[0] / 2 + 0.0005, 0.013), (0, 0.013)], cup, n))
    # the bottom bracket cups come with the drivetrain (bike_drive._drivetrain)
    _, cs_ctrl, _, cs_d, _, _ = next(s for s in specs if s[0] == "ChainStayL")
    fittings += caliper("RearCaliper", REAR_AXLE[0], 16.0, mats, n,
                        _rail(cs_ctrl, cs_d, (0.80, 0.70, 0.60, 0.50, 0.42, 0.40), (0, 0, 1), 0.5, 0.0024))
    fittings += thru_axle("RearAxle", REAR_AXLE[0], DROP_X + 0.006, (1.0, -0.08), mats, n)
    # 38.10: the bottle cage on every frame; the bottle rides with the rider
    fittings += bottle(slug, mats, metal if slug == "steel" else black, n)
    if slug in ("trekking", "damen"):
        _trekking(slug, mats, n, fittings, steered)
    frame += fittings

    fork_paint, fork_other = _fork_parts(slug, detail, mats, n if slug == "steel" else 32)
    if fork_paint:
        steered.append(fuse("ForkTubes", fork_paint, detail, FUSE[detail]["fork"], 0.010))
    steered += fork_other
    blade_dir = Vector((0.0, HEAD_BOTTOM[0] - FRONT_AXLE[0], HEAD_BOTTOM[1] - FRONT_AXLE[1])).normalized()
    steered += caliper("FrontCaliper", FRONT_AXLE[0], 136.0, mats, n,
                       _rail(_blade_ctrl(slug, -1), _blade_size(slug)[1], (0.78, 0.68, 0.58, 0.48, 0.40, 0.38), (0, -1, 0),
                             0.58 if aero else 0.5, 0.0024))
    steered += thru_axle("FrontAxle", FRONT_AXLE[0], FORK_X + 0.006, (blade_dir.y, blade_dir.z), mats, n)


def build_bike(slug, style, out_dir, detail="low", render_dir=None, views=("side", "three_quarter")):
    # material names carry White/Black/Rim/Metal/Rotor/Saddle/Tyre/Carbon[/Dark/Post]: AWLBike::LoadBikeMeshes
    # colors the slots by them (and picks the textures of 47.1 by them)
    prefix = slug.capitalize()
    white = material(prefix + "_White", style["frame"], 0.0, 0.32)
    black = material(prefix + "_Black", style["dark"], 0.0, 0.42)
    rim_mat = material(prefix + "_Rim", style["rim"], 0.25, 0.30)
    metal = material(prefix + "_Metal", (0.62, 0.62, 0.65), 0.9, 0.28)
    rotor = material(prefix + "_Rotor", (0.72, 0.72, 0.74), 1.0, 0.22)
    saddle = material(prefix + "_Saddle", style["saddle"], 0.0, 0.55)
    tyre = material(prefix + "_Tyre", style["dark"], 0.0, 0.55)
    carbon = material(prefix + "_Carbon", (0.03, 0.03, 0.035), 0.0, 0.38)
    # 53.1: the time trial fork stays black at every level; AWLBike maps a plain carbon slot to the frame
    # colour below level 3, which would turn it white, so its name carries Dark
    carbon_dark = material(prefix + "_CarbonDark", (0.03, 0.03, 0.035), 0.0, 0.38)
    # The seatpost is carbon on the aero bikes too, but it was black before 47.1: AWLBike maps the fork's
    # carbon slot to the frame colour below level 3, which would give the post a bright tube
    carbon_post = material(prefix + "_CarbonPost", (0.03, 0.03, 0.035), 0.0, 0.38)
    mats = dict(white=white, black=black, rim=rim_mat, metal=metal, rotor=rotor, saddle=saddle,
                tyre=tyre, carbon=carbon, carbon_dark=carbon_dark, carbon_post=carbon_post)

    frame, steered = [], []
    # 38.4: the bike is fitted to the rider (bike_contacts.py): saddle on the sit point, stem end and bar
    # where the hands reach
    fit = bike_contacts.fit(slug)
    STEM_END = fit["stem"]
    bars = bike_contacts.BIKES[slug]["bars"]
    BAR_WIDTH = bike_contacts.BARS[bars]["width"]
    bar_sweep = bike_contacts.BIKES[slug]["sweep"]
    sit_y, sit_z = fit["sit"]

    if detail == "low":
        # Frame: head tube, top tube, down tube, seat tube, seatstays, chainstays.
        # Tubes lie in the YZ plane (Y forward), so the tuples are (lateral X, Y, Z).
        frame.append(sweep("HeadTube", [(0.0, HEAD_BOTTOM[0], HEAD_BOTTOM[1]), (0.0, HEAD_TOP[0], HEAD_TOP[1])], 0.050, 0.062, white))
        if style["top_tube"] == "step_through":
            # Step-through frame ("Damenrad"): no top tube; one low, curved down tube leaves the frame open above it, which is
            # what a step-through looks like from the side
            frame.append(sweep("DownTube", [(0.0, HEAD_BOTTOM[0] - 0.004, HEAD_BOTTOM[1] - 0.010),
                                            (0.0, 0.360, 0.640), (0.0, 0.265, 0.470), (0.0, 0.150, 0.375),
                                            (0.0, BB[0] + 0.012, BB[1] + 0.020)], 0.058, 0.072, white))
        else:
            # slope: from the seat cluster instead of the seat top, for a lower standover
            start = (SEAT_CLUSTER[0] + 0.020, SEAT_CLUSTER[1] + 0.040) if style["top_tube"] == "slope" \
                else (SEAT_TOP[0] + 0.008, SEAT_TOP[1] - 0.006)
            frame.append(sweep("TopTube", [(0.0, start[0], start[1]), (0.0, HEAD_TOP[0], HEAD_TOP[1] - 0.010)], 0.040, 0.048, white, tail=0.35))
            frame.append(sweep("DownTube", [(0.0, HEAD_BOTTOM[0] - 0.004, HEAD_BOTTOM[1] - 0.010), (0.0, BB[0] + 0.012, BB[1] + 0.020)], 0.052, 0.080, white))
        frame.append(sweep("SeatTube", [(0.0, BB[0], BB[1] + 0.010), (0.0, SEAT_TOP[0], SEAT_TOP[1])], 0.038, 0.052, white, tail=0.38))
        # dropped stays leave the seat tube low (aero), classic stays run from under the saddle
        stay_top = (SEAT_TOP[0] + 0.006, SEAT_TOP[1] - 0.020) if style["stays"] == "classic" else (SEAT_CLUSTER[0], SEAT_CLUSTER[1])
        for side in (-1, 1):
            tag = "L" if side < 0 else "R"
            frame.append(sweep("ChainStay" + tag, [(side * 0.028, BB[0], BB[1]), (side * 0.052, REAR_AXLE[0] + 0.01, REAR_AXLE[1])], 0.020, 0.028, white))
            frame.append(sweep("SeatStay" + tag, [(side * 0.024, stay_top[0], stay_top[1]), (side * 0.052, REAR_AXLE[0] + 0.012, REAR_AXLE[1])], 0.015, 0.022, white))
            frame.append(box("Dropout" + tag, (side * 0.052, REAR_AXLE[0], REAR_AXLE[1]), (0.014, 0.020, 0.045), white))
        frame.append(cylinder("BottomBracket", (0, 0, BB[1]), 0.036, 0.082, white))

        # Fork: crown and two forward-curved blades, painted like the frame (carbon on the aero and alu bikes,
        # as at mid and high); turns with the steering
        blade = (mats["carbon_dark"] if slug == "tt" else mats["carbon"]) if slug in CARBON_FORK else white
        steered.append(sweep("ForkCrown", [(0.0, HEAD_BOTTOM[0] + 0.01, HEAD_BOTTOM[1] - 0.006), (0.0, HEAD_BOTTOM[0] + 0.03, HEAD_BOTTOM[1] - 0.03)], 0.075, 0.055, blade, tail=0.4))
        for side in (-1, 1):
            path = [(side * 0.030, HEAD_BOTTOM[0] + 0.02, HEAD_BOTTOM[1] - 0.02),
                    (side * 0.043, HEAD_BOTTOM[0] + 0.075, HEAD_BOTTOM[1] - 0.18),
                    (side * 0.050, FRONT_AXLE[0] - 0.01, FRONT_AXLE[1] + 0.06),
                    (side * 0.050, FRONT_AXLE[0], FRONT_AXLE[1])]
            steered.append(sweep("ForkBlade" + ("L" if side < 0 else "R"), path, 0.020, 0.030, blade))

        # Seatpost along the seat tube up to the clamp under the middle of the saddle; a short head bridges the rest
        # (the city bikes' layback posts, the time trial saddle pushed forward)
        clamp = (sit_y + bike_contacts.CLAMP, sit_z - 0.035)
        post_end = SEAT_TOP[0] + (clamp[1] - SEAT_TOP[1]) / SEAT_DIR[1] * SEAT_DIR[0]
        post = mats["carbon_post"] if slug in ("aeroad", "tt") else black
        frame.append(sweep("SeatPost", [(0.0, SEAT_TOP[0], SEAT_TOP[1] - 0.02), (0.0, post_end, clamp[1])], 0.028, 0.046, post, tail=0.35))
        if abs(clamp[0] - post_end) > 0.005:
            frame.append(sweep("SeatClamp", [(0.0, post_end, clamp[1]), (0.0, clamp[0], clamp[1] + 0.004)], 0.026, 0.020, black, segments=10))
        # 38.10: the bottle cage, as at mid and high
        frame += bottle(slug, mats, metal if slug == "steel" else black, 10)
    else:
        # 41.1: mid and high build frame, fork and fittings with more shape (build_frame_detail)
        build_frame_detail(slug, style, detail, fit, mats, frame, steered)
    frame += bike_cockpit.build_saddle(fit, mats, detail, slug)
    cockpit = bike_cockpit.build_cockpit(bars, STEM_END, BAR_WIDTH, bar_sweep, mats, detail, slug)

    # Wheels: rim depth by type, separate objects with the origin in the axle
    rear = bike_wheels.build_wheel("RearWheel", REAR_AXLE[0], mats, True,
                                   style.get("rim_section_rear", style["rim_section"]), detail, slug)
    front = bike_wheels.build_wheel("FrontWheel", FRONT_AXLE[0], mats, False, style["rim_section"], detail, slug)

    if slug in ("trekking", "damen") and detail == "low":
        # City bikes: mudguards over both wheels (the front one turns with the fork), as at mid and high
        for tag, axle, owner in (("Rear", REAR_AXLE, frame), ("Front", FRONT_AXLE, steered)):
            arc = [(0.0, axle[0] + 0.358 * math.cos(math.radians(a)), WHEEL_R + 0.358 * math.sin(math.radians(a)))
                   for a in range(25, 171, 10)]
            owner.append(sweep(tag + "Fender", arc, 0.052, 0.008, black))
    if style.get("rack") and detail == "low":
        # Trekking: a carrier over the rear wheel
        frame.append(box("Rack", (0.0, REAR_AXLE[0] - 0.02, WHEEL_R + 0.385), (0.14, 0.34, 0.012), black))
        for side in (-1, 1):
            frame.append(sweep("RackStrut" + ("L" if side < 0 else "R"),
                               [(side * 0.060, REAR_AXLE[0] - 0.16, WHEEL_R + 0.380),
                                (side * 0.052, REAR_AXLE[0] + 0.02, REAR_AXLE[1])], 0.012, 0.012, black, segments=8))

    # Drivetrain (41.1): the chain stays on the frame, the crankset turns as its own part
    frame += bike_drive.build_chain(mats, detail, slug)
    crank = bike_drive.build_crank(mats, detail, slug)

    # 47.1: UVs for the textures. The wheels bring theirs from revolve()/torus() (U one turn, V along the
    # section); everything else is box projected in metres, which the paint and carbon tiles tile their
    # structure on. The saddle gets a planar UV, so the seam drawn at U 0.5 lands on its centre line. Every
    # level gets UVs, because one material serves all LODs of a part.
    for obj in frame + steered + cockpit + rear + front + crank:
        if obj.data.uv_layers:
            continue
        if any("Saddle" in mat.name for mat in obj.data.materials):
            planar_uv(obj)
        else:
            box_uv(obj)

    stem_name = "bike_" + slug
    suffix = LOD_SUFFIX[detail]
    os.makedirs(out_dir, exist_ok=True)
    if detail == "high":
        # the whole bike in one file, for looking at it outside the game
        path = os.path.join(out_dir, stem_name + ".glb")
        bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_apply=True,
                                  export_cameras=False, export_lights=False)
        print("WL bike model:", path)
    if render_dir:
        os.makedirs(render_dir, exist_ok=True)
        for view in views:
            render(os.path.join(render_dir, "%s_%s_%s.png" % (stem_name, detail, view)), *VIEWS[view])

    # Parts for the game: each with its own pivot, so LeanPivot, SteerPivot and the wheel pivots can drive it.
    # One object per part (the importer would make a static mesh and a draw call per tube otherwise).
    # The cockpit and fork turn around the steering axis, the wheels and the crankset around their axles.
    export_glb(os.path.join(out_dir, stem_name + "_frame" + suffix + ".glb"), join("BikeFrame", frame))
    for obj in cockpit + steered:
        obj.data.transform(Matrix.Translation((0.0, -STEER_PIVOT[0], -STEER_PIVOT[1])))
    export_glb(os.path.join(out_dir, stem_name + "_steered" + suffix + ".glb"), join("BikeSteered", cockpit + steered))
    for wheel, axle_y in ((rear, REAR_AXLE[0]), (front, FRONT_AXLE[0])):
        for obj in wheel:  # geometry around the axle; hub, rotor and cogs carry their offset as location (41.1)
            obj.data.transform(Matrix.Translation(obj.location - Vector((0.0, axle_y, WHEEL_R))))
            obj.location = (0.0, 0.0, 0.0)
    export_glb(os.path.join(out_dir, stem_name + "_rear_wheel" + suffix + ".glb"), join("BikeRearWheel", rear))
    export_glb(os.path.join(out_dir, stem_name + "_front_wheel" + suffix + ".glb"), join("BikeFrontWheel", front))
    for obj in crank:  # geometry around the bottom bracket axle; the cylinders carry their place as location
        obj.data.transform(Matrix.Translation(obj.location - Vector((0.0, BB[0], BB[1]))))
        obj.location = (0.0, 0.0, 0.0)
    export_glb(os.path.join(out_dir, stem_name + "_crank" + suffix + ".glb"), join("BikeCrank", crank))


def build_lamps(out_dir, render_dir=None):
    """126.1: the two lamps every bike shares, each with its origin in the middle of the housing (bike_contacts.LAMP_FRONT,
    LAMP_REAR); AWLBike hangs them at WLBikeContacts::FBike and shows them in the dark only, so they stay out of the
    bikes. One level: about a thousand triangles. The Lens slot glows."""
    n = 24
    os.makedirs(out_dir, exist_ok=True)
    for name in ("front", "rear"):
        reset_scene()
        black = material("Lamp_Black", (0.02, 0.02, 0.02), 0.0, 0.42)
        metal = material("Lamp_Metal", (0.62, 0.62, 0.65), 0.9, 0.28)
        lens = material("Lamp_Lens", (0.9, 0.9, 0.9) if name == "front" else (0.6, 0.02, 0.02), 0.0, 0.2)
        spec = bike_contacts.LAMP_FRONT if name == "front" else bike_contacts.LAMP_REAR
        arm_y, arm_z = spec["arm"]
        if name == "front":
            parts = [
                lathe("Housing", (0, -0.014, 0), (0, 1, 0), [(0, 0), (0.008, 0), (0.0125, 0.003), (0.0145, 0.012), (0.0158, 0.046),
                                                             (0.0158, 0.052), (0.0142, 0.0535), (0.0138, 0.050), (0, 0.050)], black, n),
                lathe("Bezel", (0, 0.0330, 0), (0, 1, 0), [(0.0155, 0), (0.0163, 0.0005), (0.0163, 0.0035), (0.0155, 0.004)], metal, n),
                lathe("LampLens", (0, 0.0355, 0), (0, 1, 0), [(0, 0), (0.0138, 0), (0.0120, 0.0022), (0.0070, 0.0036), (0, 0.004)], lens, n),
            ]
        else:
            parts = [
                tube("Housing", [(0, 0.009, 0), (0, 0.006, 0), (0, -0.008, 0)], ((0.030, 0.036)), (0.021, 0.026), black, "box", n, 6, (0, 0, 1)),
                tube("LampLens", [(0, -0.0078, 0), (0, -0.0112, 0)], (0.032, 0.029), (0.022, 0.019), lens, "box", n, 3, (0, 0, 1)),
            ]
        parts.append(tube("Arm", [(0, arm_y * 0.15, arm_z * 0.25), (0, arm_y, arm_z)], 0.010, 0.006, black, "box", 12, 4, (0, 0, 1)))
        parts.append(lathe("ArmBolt", (-0.0065, arm_y * 0.6, arm_z * 0.65), (1, 0, 0), [(0, 0), (0.0028, 0), (0.0028, 0.013), (0, 0.013)], metal, 10))
        for obj in parts:
            box_uv(obj)
        export_glb(os.path.join(out_dir, "bike_lamp_%s.glb" % name), join("BikeLamp" + name.capitalize(), parts))
        if render_dir:
            os.makedirs(render_dir, exist_ok=True)
            side = 1 if name == "front" else -1
            render(os.path.join(render_dir, "bike_lamp_%s.png" % name), (0.25, 0.35 * side, 0.12), (0, 0, 0.005), 0.14)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Bikes")
    parser.add_argument("--render", default=None)
    parser.add_argument("--type", action="append", choices=sorted(STYLES), help="only this type (repeatable)")
    parser.add_argument("--detail", action="append", choices=DETAILS, help="only this level (repeatable)")
    parser.add_argument("--view", action="append", choices=sorted(VIEWS), help="preview cameras (default side, three_quarter)")
    parser.add_argument("--lamps", action="store_true", help="only the two lamps (126.1); without --type they are built anyway")
    args = parser.parse_args(argv)
    if args.lamps or not args.type:
        build_lamps(args.out, args.render)
    if args.lamps:
        return
    for slug in args.type or sorted(STYLES):
        for detail in args.detail or DETAILS:
            reset_scene()  # each bike and level gets a fresh scene, otherwise objects and materials pile up
            build_bike(slug, STYLES[slug], args.out, detail, args.render, args.view or ("side", "three_quarter"))


if __name__ == "__main__":
    main()
