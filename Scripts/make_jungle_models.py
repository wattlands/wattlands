"""Builds the hanging vines (lianas) of the rainforest in Blender and exports them as glTF/GLB.

One mesh, one material, one draw call: four vine strands of 3.2-4.8 m (3.3-4.2 m after the random
draw) with leaf blades along the upper part, rooted in a ~1 m footprint. The jungle scatters it as a
3-6 m curtain between the trees, where Poly Haven has no vine model. Kept low-poly (about 800
triangles) because hundreds of them stand along the lap.

Coordinates in Blender: meters, X = rider's right, Y = forward, Z = up, origin on the ground at the
root. Unreal imports that with X lateral and -Y forward, the mesh keeps its size.

Usage (headless):
  blender -b --python Scripts/make_jungle_models.py -- --out RawAssets/Models/Jungle [--selftest]
"""
import argparse
import math
import os
import random
import sys

import bpy
from mathutils import Vector

STRANDS = 4
SEGMENTS = 6  # around one vine: a hexagon is enough at a 3 cm radius
STEPS = 14  # along one vine


def material(name, color, roughness=0.65):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def new_object(name, verts, faces, mat, smooth=True):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.validate()
    mesh.update()
    if smooth:
        for poly in mesh.polygons:
            poly.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return obj


def add_tube(verts, faces, path, radii, segments=SEGMENTS):
    """Closed ring per path point, joined into a tube without caps: the root end sits in the ground,
    the tip is a 7 mm opening in the canopy that no one ever sees."""
    base = len(verts)
    for i, point in enumerate(path):
        a = Vector(path[max(i - 1, 0)])
        b = Vector(path[min(i + 1, len(path) - 1)])
        tangent = (b - a).normalized()
        ref = Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.9 else Vector((0.0, 1.0, 0.0))
        u = tangent.cross(ref).normalized()
        v = tangent.cross(u).normalized()
        for k in range(segments):
            angle = 2.0 * math.pi * k / segments
            verts.append(tuple(Vector(point) + u * (math.cos(angle) * radii[i]) + v * (math.sin(angle) * radii[i])))
    for i in range(len(path) - 1):
        for k in range(segments):
            a0 = base + i * segments + k
            a1 = base + i * segments + (k + 1) % segments
            faces.append((a0, a1, a1 + segments, a0 + segments))


def add_leaf(verts, faces, root, angle, length, width, droop=0.55):
    """One tapered blade hanging away from the vine: a quad, so two triangles."""
    direction = Vector((math.cos(angle), math.sin(angle), -droop)).normalized()
    side = direction.cross(Vector((0.0, 0.0, 1.0))).normalized() * (0.5 * width)
    base = Vector(root)
    tip = base + direction * length
    i = len(verts)
    verts += [tuple(base + side), tuple(base - side), tuple(tip - side * 0.35), tuple(tip + side * 0.35)]
    faces.append((i, i + 1, i + 2, i + 3))


def build_geometry(seed=7):
    """Verts and faces of all strands; deterministic per seed so the map build repeats."""
    rng = random.Random(seed)
    verts, faces = [], []
    for _ in range(STRANDS):
        turn = rng.uniform(0.0, 2.0 * math.pi)
        radius = rng.uniform(0.0, 0.5)
        x0, y0 = math.cos(turn) * radius, math.sin(turn) * radius
        height = rng.uniform(3.2, 4.8)
        sway = rng.uniform(0.15, 0.35)
        phase = rng.uniform(0.0, 2.0 * math.pi)
        path, radii = [], []
        for i in range(STEPS + 1):
            f = i / STEPS
            # Fixed at the root, the strand leans further out the higher it gets
            wave = sway * math.sin(phase + f * 2.2 * math.pi) * f
            path.append((x0 + wave, y0 + wave * 0.6, height * f))
            radii.append(0.026 * (1.0 - f) + 0.007)
        add_tube(verts, faces, path, radii)
        for _ in range(rng.randint(10, 14)):
            f = rng.uniform(0.25, 0.95)
            add_leaf(verts, faces, path[min(int(f * STEPS), STEPS)], rng.uniform(0.0, 2.0 * math.pi),
                     rng.uniform(0.20, 0.30), rng.uniform(0.06, 0.09))
    return verts, faces


def build_leaf_geometry(length=0.12, width=0.06):
    """One leaf blade, 12 cm long and 6 cm wide, lying in the XY plane with a slight cup. 43.6 built it as
    the falling set of the jungle; the game no longer drops it (82.4), the model stays in the content. The
    silhouette is what makes it read as a leaf instead of the square plate it was before. Two rows of quads
    along the midrib plus a stem."""
    verts, faces = [], []
    stations = (0.04, 0.22, 0.45, 0.68, 0.9, 1.0)
    for t in stations:
        w = width * math.sin(math.pi * t) ** 0.6 if t < 1.0 else 0.0
        cup = 0.18 * w
        y = length * t
        i = len(verts)
        verts += [(-0.5 * w, y, cup), (0.5 * w, y, cup)]
        if i:
            faces.append((i - 2, i - 1, i + 1, i))
    # stem: a thin quad from the base backwards
    i = len(verts)
    s = 0.012
    verts += [(-0.003, 0.0, 0.0), (0.003, 0.0, 0.0), (-0.003, -s, 0.0), (0.003, -s, 0.0)]
    faces.append((i, i + 1, i + 3, i + 2))
    return verts, faces


def selftest():
    verts, faces = build_geometry()
    tris = sum(len(face) - 2 for face in faces)
    # Tubes alone are 672 triangles, the leaves add 104: a bound of 740 also fails if the blades vanish
    assert 740 <= tris <= 900, "liana triangle count: %d" % tris
    height = max(v[2] for v in verts)
    assert 3.0 <= height <= 5.0, "liana height: %.2f m" % height
    # The root ring must sit on the ground, not half a metre above or below it
    assert -0.01 <= min(v[2] for v in verts) <= 0.01, "the strands must stand on the ground"
    # Same seed, same mesh: the map build and the screenshots must not drift
    assert build_geometry() == (verts, faces), "geometry must be deterministic"

    # 43.6: the falling leaf is 12 cm long, 6 cm wide at most and stays a closed silhouette
    leaf_verts, leaf_faces = build_leaf_geometry()
    leaf_tris = sum(len(face) - 2 for face in leaf_faces)
    leaf_length = max(v[1] for v in leaf_verts) - min(v[1] for v in leaf_verts)
    leaf_width = max(v[0] for v in leaf_verts) - min(v[0] for v in leaf_verts)
    assert leaf_tris == 12, "leaf triangle count: %d" % leaf_tris
    assert 0.12 <= leaf_length <= 0.14, "leaf length: %.3f m" % leaf_length
    assert 0.05 <= leaf_width <= 0.07, "leaf width: %.3f m" % leaf_width
    assert build_leaf_geometry() == (leaf_verts, leaf_faces), "leaf geometry must be deterministic"
    print("WL liana selftest: %d tris, %.1f m tall; leaf %d tris, %.0f mm" %
          (tris, height, leaf_tris, leaf_length * 1000.0))


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Jungle")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    selftest()
    if args.selftest:
        return
    bpy.ops.wm.read_factory_settings(use_empty=True)
    verts, faces = build_geometry()
    obj = new_object("liana", verts, faces, material("Liana", (0.06, 0.16, 0.03)))
    path = os.path.join(args.out, "liana.glb")
    os.makedirs(args.out, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True,
                              export_apply=True, export_cameras=False, export_lights=False)
    print("WL jungle model:", path)

    # 43.6: the leaf as its own model, imported to /Game/Jungle/leaf; since 82.4 the game no longer drops it
    bpy.ops.wm.read_factory_settings(use_empty=True)
    leaf_verts, leaf_faces = build_leaf_geometry()
    leaf = new_object("leaf", leaf_verts, leaf_faces, material("Leaf", (0.3, 0.55, 0.18)), smooth=False)
    leaf_path = os.path.join(args.out, "leaf.glb")
    bpy.ops.object.select_all(action="DESELECT")
    leaf.select_set(True)
    bpy.context.view_layer.objects.active = leaf
    bpy.ops.export_scene.gltf(filepath=leaf_path, export_format="GLB", use_selection=True,
                              export_apply=True, export_cameras=False, export_lights=False)
    print("WL leaf model:", leaf_path)


if __name__ == "__main__":
    main()
