"""Geometry and mesh helpers shared by the bike builders (make_bike_models.py and its part modules).

Coordinates in Blender: meters, X = rider's right, Y = forward, Z = up, origin on the ground below the
bottom bracket. Every helper takes a segment count, so a detail level is a matter of the counts it passes.
"""
import math
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # Blender does not add the script's folder
import bike_contacts  # noqa: E402
from bike_contacts import BB, HEAD_ANGLE, HEAD_TOP, REAR_AXLE, WHEEL_R  # noqa: E402,F401  re-exported for the part modules

DETAILS = ("low", "mid", "high")  # LOD2, LOD1, LOD0 in Unreal; low is the model of 38.4
# Chain and the cassette cog it runs on at bike_contacts.CHAIN_X (bike_drive.py and bike_wheels.py, 41.1)
CHAIN_PITCH = 0.0127  # half inch
CHAIN_COG = 19        # teeth of that cog

# --- geometry of the Aeroad CF SLX, size M (meters) -------------------------------------------
FRONT_AXLE = (0.58, 0.34)  # (Y, Z); 126.1: wheel radius, rear axle and head angle live in bike_contacts.py
SEAT_ANGLE = math.radians(bike_contacts.SEAT_TUBE)
HEAD_TUBE = 0.142
HEAD_BOTTOM = (HEAD_TOP[0] + math.cos(HEAD_ANGLE) * HEAD_TUBE, HEAD_TOP[1] - math.sin(HEAD_ANGLE) * HEAD_TUBE)
SEAT_DIR = (-math.cos(SEAT_ANGLE), math.sin(SEAT_ANGLE))
SEAT_TOP = (BB[0] + SEAT_DIR[0] * 0.48, BB[1] + SEAT_DIR[1] * 0.48)
SEAT_CLUSTER = (BB[0] + SEAT_DIR[0] * 0.31, BB[1] + SEAT_DIR[1] * 0.31)
STEER_PIVOT = (0.417, 0.80)  # steering axis (Y, Z) in cm/100, as in WLBike.cpp
BAR_DROP = 0.130

# Rim cross-sections (radius, half width): the deep aero rim of the Aeroad and a box rim
DEEP_RIM = [(0.324, -0.013), (0.324, 0.013), (0.284, 0.012), (0.271, 0.007), (0.271, -0.007), (0.284, -0.012)]
BOX_RIM = [(0.324, -0.013), (0.324, 0.013), (0.306, 0.010), (0.300, 0.006), (0.300, -0.006), (0.306, -0.010)]
# 53.1: the time trial wheels sit deeper than the Aeroad's aero section, the rear deeper than the front. The
# spoke bed matches the finer levels' section (KINDS["tt"]/["ttrear"]: rim_top - depth), so the depth does not
# jump when the level switches
TT_RIM = [(0.324, -0.013), (0.324, 0.013), (0.276, 0.012), (0.2525, 0.007), (0.2525, -0.007), (0.276, -0.012)]
TT_RIM_REAR = [(0.324, -0.013), (0.324, 0.013), (0.259, 0.012), (0.2325, 0.007), (0.2325, -0.007), (0.259, -0.012)]


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def material(name, color, metallic=0.0, roughness=0.4):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def new_object(name, verts, faces, mat, origin=(0.0, 0.0, 0.0), smooth=True, uvs=None):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.validate()
    mesh.update()
    if smooth:
        for poly in mesh.polygons:
            poly.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = origin
    obj.data.materials.append(mat)
    if uvs is not None:
        set_uvs(obj, uvs)
    return obj


def set_uvs(obj, per_loop):
    """UVs in loop order, which is the order of the faces and their corners given to from_pydata."""
    layer = obj.data.uv_layers.new(name="UVMap")
    assert len(per_loop) == len(obj.data.loops), "%s: %d UVs for %d loops" % (
        obj.name, len(per_loop), len(obj.data.loops))
    for item, uv in zip(layer.data, per_loop):
        item.uv = uv


def section_uv(section):
    """V along a closed (radius, x) section, 0..1 by arc length; the wrap face takes 1.0 on its last corner,
    so a print that spans the section meets itself at the seam."""
    cum = [0.0]
    for (r0, x0), (r1, x1) in zip(section, section[1:] + section[:1]):
        cum.append(cum[-1] + math.hypot(r1 - r0, x1 - x0))
    return [c / cum[-1] for c in cum[:-1]]


def box_uv(obj):
    """Metre UVs for the paint and carbon tiles: every face takes the two axes it faces least, so the texture
    keeps its size on tubes of any direction. The material tiles it (DetailTile), so the weave or the orange
    peel lands at a fixed size in the world rather than stretching with the part. Where the dominant axis
    flips (the 45 degree edges of a tube) U and V jump; at the 5 cm weave tile that seam is below what the
    eye resolves, and a per-part projection axis would cost the size on the other faces."""
    mesh = obj.data
    mw = obj.matrix_world
    turn = mw.to_3x3()
    co = [mw @ v.co for v in mesh.vertices]
    layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        n = (turn @ poly.normal).normalized()
        ax = max(range(3), key=lambda k: abs(n[k]))
        a, b = ((1, 2), (0, 2), (0, 1))[ax]
        for li in poly.loop_indices:
            p = co[mesh.loops[li].vertex_index]
            layer.data[li].uv = (p[a], p[b])


def planar_uv(obj, u_axis=0, v_axis=1):
    """U centred on the mesh's span in u_axis, V across v_axis, both 0..1. The saddle takes it: the seam drawn
    at U 0.5 lands on its centre line whatever its width."""
    mesh = obj.data
    lo = [min(v.co[k] for v in mesh.vertices) for k in range(3)]
    hi = [max(v.co[k] for v in mesh.vertices) for k in range(3)]
    mid, half = 0.5 * (hi[u_axis] + lo[u_axis]), max(0.5 * (hi[u_axis] - lo[u_axis]), 1e-6)
    span = max(hi[v_axis] - lo[v_axis], 1e-6)
    layer = mesh.uv_layers.new(name="UVMap")
    for loop in mesh.loops:
        p = mesh.vertices[loop.vertex_index].co
        layer.data[loop.index].uv = (0.5 + (p[u_axis] - mid) / (2.0 * half), (p[v_axis] - lo[v_axis]) / span)


def profile_points(width, depth, segments=16, tail=0.30):
    """Ellipse with a flat, truncated tail: the aerofoil cross-section of the frame tubes."""
    pts = []
    for i in range(segments):
        angle = 2.0 * math.pi * i / segments
        lateral = 0.5 * width * math.cos(angle)
        d = 0.5 * depth * math.sin(angle)
        pts.append((lateral, max(d, -tail * depth)))
    return pts


def sweep(name, path, width, depth, mat, segments=16, tail=0.30, origin=(0.0, 0.0, 0.0)):
    """Sweeps an aerofoil profile along a polyline; the profile lies lateral to the path."""
    verts, faces = [], []
    prof = profile_points(width, depth, segments, tail)
    for i, point in enumerate(path):
        p = Vector(point)
        a = Vector(path[max(i - 1, 0)])
        b = Vector(path[min(i + 1, len(path) - 1)])
        tangent = (b - a).normalized()
        ref = Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.9 else Vector((0.0, 1.0, 0.0))
        lateral = (ref - tangent * ref.dot(tangent)).normalized()
        normal = tangent.cross(lateral).normalized()
        for lat, dep in prof:
            verts.append(tuple(p + lateral * lat + normal * dep))
    n = len(prof)
    for i in range(len(path) - 1):
        for j in range(n):
            j2 = (j + 1) % n
            faces.append((i * n + j, i * n + j2, (i + 1) * n + j2, (i + 1) * n + j))
    # caps
    faces.append(tuple(range(n - 1, -1, -1)))
    last = (len(path) - 1) * n
    faces.append(tuple(last + j for j in range(n)))
    return new_object(name, verts, faces, mat, origin)


def box(name, center, size, mat, rotation=(0.0, 0.0, 0.0), origin=(0.0, 0.0, 0.0), smooth=False):
    hx, hy, hz = (s * 0.5 for s in size)
    verts = [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, hy, -hz), (-hx, hy, -hz),
             (-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]
    faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    obj = new_object(name, verts, faces, mat, origin, smooth=smooth)
    obj.location = (origin[0] + center[0], origin[1] + center[1], origin[2] + center[2])
    obj.rotation_euler = rotation
    return obj


def cylinder(name, center, radius, depth, mat, axis="X", segments=24, origin=(0.0, 0.0, 0.0)):
    verts, faces = [], []
    for side in (-0.5, 0.5):
        for i in range(segments):
            a = 2.0 * math.pi * i / segments
            u, v = radius * math.cos(a), radius * math.sin(a)
            x, y, z = (side * depth, u, v) if axis == "X" else (u, side * depth, v) if axis == "Y" else (u, v, side * depth)
            verts.append((x, y, z))
    for i in range(segments):
        j = (i + 1) % segments
        faces.append((i, j, segments + j, segments + i))
    faces.append(tuple(range(segments - 1, -1, -1)))
    faces.append(tuple(segments + i for i in range(segments)))
    obj = new_object(name, verts, faces, mat, origin)
    obj.location = (origin[0] + center[0], origin[1] + center[1], origin[2] + center[2])
    return obj


def revolve(name, section, mat, origin=(0.0, 0.0, 0.0), segments=64):
    """Revolves a closed (radius, x) section around the X axis, e.g. the rim. UV: U one turn, V along the
    section, so the rim print and the tyre lettering follow the wheel and meet themselves at the seam."""
    verts, faces, uvs = [], [], []
    n = len(section)
    v = section_uv(section)
    for i in range(segments):
        a = 2.0 * math.pi * i / segments
        ca, sa = math.cos(a), math.sin(a)
        for radius, x in section:
            verts.append((x, radius * ca, radius * sa))
    for i in range(segments):
        i2 = (i + 1) % segments
        u0, u1 = i / segments, (i + 1) / segments
        for j in range(n):
            j2 = (j + 1) % n
            faces.append((i * n + j, i2 * n + j, i2 * n + j2, i * n + j2))
            v0, v1 = v[j], (1.0 if j2 == 0 else v[j2])
            uvs += [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
    return new_object(name, verts, faces, mat, origin, uvs=uvs)


def torus(name, center, major, minor, mat, origin=(0.0, 0.0, 0.0), segments=64, rings=10):
    """UV like revolve(): U one turn around the wheel, V around the tube."""
    verts, faces, uvs = [], [], []
    for i in range(segments):
        a = 2.0 * math.pi * i / segments
        for j in range(rings):
            b = 2.0 * math.pi * j / rings
            r = major + minor * math.cos(b)
            verts.append((minor * math.sin(b), r * math.cos(a), r * math.sin(a)))
    for i in range(segments):
        i2 = (i + 1) % segments
        u0, u1 = i / segments, (i + 1) / segments
        for j in range(rings):
            j2 = (j + 1) % rings
            faces.append((i * rings + j, i2 * rings + j, i2 * rings + j2, i * rings + j2))
            v0, v1 = j / rings, (j + 1) / rings
            uvs += [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
    obj = new_object(name, verts, faces, mat, origin, uvs=uvs)
    obj.location = (origin[0] + center[0], origin[1] + center[1], origin[2] + center[2])
    return obj


def spoke(name, start, end, mat, origin, radius=0.0012):
    path = [start, end]
    return sweep(name, path, radius * 2.0, radius * 2.0, mat, segments=6, tail=1.0, origin=origin)



def join(name, objs):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    joined = bpy.context.view_layer.objects.active
    joined.name = name
    return [joined]


def export_glb(path, objs):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True,
                              export_apply=True, export_cameras=False, export_lights=False)
    print("WL bike part:", path)


def render(path, camera_at, target, ortho_scale):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 1600
    scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = path
    world = bpy.data.worlds.new("WLWorld")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.8, 0.8, 0.82, 1.0)
    world.node_tree.nodes["Background"].inputs[1].default_value = 0.8
    scene.world = world
    if "WLFloor" not in bpy.data.objects:
        box("WLFloor", (0, 0.1, -0.01), (4.0, 4.0, 0.02), material("WLFloorMat", (0.62, 0.62, 0.64), 0.0, 0.6))
    sun_data = bpy.data.lights.new("WLSun", "SUN")
    sun_data.energy = 3.2
    sun_data.angle = math.radians(15)
    sun = bpy.data.objects.new("WLSun", sun_data)
    bpy.context.collection.objects.link(sun)
    sun.rotation_euler = (math.radians(35), 0, math.radians(35))
    cam = bpy.data.objects.new("WLCamera", bpy.data.cameras.new("WLCamera"))
    bpy.context.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = ortho_scale
    cam.location = camera_at
    direction = Vector(target) - Vector(camera_at)
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam
    bpy.ops.render.render(write_still=True)
    print("WL bike preview:", path)

