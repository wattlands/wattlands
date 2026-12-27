"""Turns Daniel Zhabotinsky's low-poly cars (Sketchfab, CC BY 4.0, downloaded by hand as zips into
RawAssets/Sketchfab) into one GLB per vehicle for the city traffic (87.9), next to the rgsdev ones.

The cars are already in metres with the front on +X. All of them share one material scheme: the paint
`<car>_Bodymat` (a colour, no texture), atlases for lights, underbody and tyres, the glass and a few decals.
Material slots get the names the game sets by name:
  Paint            the body colour (recoloured per car); a body with its own texture (the taxi) keeps it,
                   repainted from yellow to petrol (113.1)
  Window           body glass, opaque dark M_Color as on the rgsdev cars
  Atlas_<texture>  textured parts; the game puts M_Color with /Game/Vehicles/Textures/<texture> on them
Dropped: the interior (invisible behind the opaque glass), number plates and badges (alpha-cut decals, M_Color
is opaque). Light glass uses the same image as the lights, so it becomes an atlas slot, not a window.
Textures are copied once to <out>/Textures, deduplicated by content; same file name with other content gets a
suffix. The GLB itself carries no images.

Usage (headless):
  blender -b --python Scripts/make_sketchfab_cars.py -- [--src RawAssets/Sketchfab] [--out RawAssets/Models/Vehicles]
A missing zip is skipped (the game then falls back to the rgsdev set); a failed check ends Blender with an error.
"""
import argparse
import hashlib
import json
import os
import shutil
import sys
import tempfile
import zipfile

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Game name -> Sketchfab zip. Order and names must match SketchfabModels in WLRoadLife.cpp.
CARS = {
    "sf_ace": "ace_11_-_low_poly_model.zip",
    "sf_asti": "asti_stradale_89_-_low_poly_model.zip",
    "sf_compact": "compact_07_-_low_poly_model.zip",
    "sf_fairheaven": "fairheaven_sw_84_-_low_poly_model.zip",
    "sf_kiri": "kiri_10_-_low_poly_model.zip",
    "sf_shvan": "shvan_92_-_low_poly_model.zip",
    "sf_urban": "urban_10_-_low_poly_model.zip",
    "sf_taxi": "illinois_90_taxi_1_-_low_poly_model.zip",
    "sf_lct": "lct_3000_07-_low_poly_model.zip",
}
DROP = ("Interior", "Numberplates", "Carbadges")


def material_images(gltf_path):
    """glTF material name -> base colour image path (None for a plain colour)."""
    with open(gltf_path) as f:
        g = json.load(f)
    out = {}
    for m in g["materials"]:
        tex = m.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        uri = g["images"][g["textures"][tex["index"]]["source"]]["uri"] if tex else None
        out[m["name"]] = os.path.join(os.path.dirname(gltf_path), uri) if uri else None
    return out


def repaint_taxi(path):
    """113.1: the taxi's yellow livery becomes petrol (user: no yellow). Brightness and lettering stay: only what is
    clearly yellow (blue far below red) takes the new hue."""
    img = bpy.data.images.load(path)
    px = np.array(img.pixels[:], dtype=np.float32).reshape(-1, 4)
    value = px[:, 0:1]
    mix = np.clip((value - px[:, 2:3]) / np.maximum(value, 1e-3) * 1.4, 0.0, 1.0)   # soft at the JPEG edges
    px[:, :3] = px[:, :3] * (1 - mix) + value / 0.85 * np.array([[0.02, 0.42, 0.47]], dtype=np.float32) * mix
    img.pixels = np.clip(px, 0.0, 1.0).ravel()
    img.filepath_raw = path
    img.file_format = "JPEG"
    img.save()


class Textures:
    """Copies each distinct image once and hands out its asset name."""

    def __init__(self, folder):
        self.folder = folder
        self.by_hash = {}
        self.names = set()

    def name(self, path):
        data = open(path, "rb").read()
        digest = hashlib.sha1(data).hexdigest()
        if digest not in self.by_hash:
            stem, ext = os.path.splitext(os.path.basename(path))
            name = "T_SF_" + stem
            k = 2
            while name.lower() in self.names:   # macOS files and UE asset names ignore case
                name = "T_SF_%s_%d" % (stem, k)
                k += 1
            self.names.add(name.lower())
            with open(os.path.join(self.folder, name + ext.lower()), "wb") as f:
                f.write(data)
            if stem.startswith("Illinois90_Bodymat"):
                repaint_taxi(os.path.join(self.folder, name + ext.lower()))
            self.by_hash[digest] = name
        return self.by_hash[digest]


def slot_for(mat_name, obj_name, images, textures):
    """Slot name for one source material on one object, or None to drop the faces."""
    if any(key in mat_name for key in DROP):
        return None
    image = images.get(mat_name)
    if "Bodymat" in mat_name or "bodymat" in mat_name:
        return "Atlas_" + textures.name(image) if image else "Paint"
    if "Transperent" in mat_name and not any(k in obj_name.lower() for k in ("light", "reverse")):
        return "Window"
    assert image, "untextured material %s on %s" % (mat_name, obj_name)
    return "Atlas_" + textures.name(image)


def convert(gltf_path, name, textures):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=gltf_path)
    images = material_images(gltf_path)
    slots = {}
    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    for o in meshes:
        owner = o.parent.name if o.parent else o.name   # "Ace11_Headlights" holds the mesh "Object_31"
        wanted = [slot_for(s.material.name.split(".")[0], owner, images, textures) for s in o.material_slots]
        mesh = o.data
        bm = bmesh.new()
        bm.from_mesh(mesh)       # read the source indices first: clear() resets every face to slot 0
        mesh.materials.clear()   # and before to_mesh, or it would reset the new indices too
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if wanted[f.material_index] is None], context="FACES")
        for f in bm.faces:
            f.material_index = slots.setdefault(wanted[f.material_index], len(slots))
        bm.to_mesh(mesh)
        bm.free()
    # Every object gets the same slot list in the same order, then they join into one mesh
    mats = [bpy.data.materials.new(s) for s in slots]   # no pack material is called Paint, Window or Atlas_*
    for o in meshes:
        for mat in mats:
            o.data.materials.append(mat)
    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    # Off the pack's Y-up root first: with a parent left, removing the empties below moved the joined car
    bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
    bpy.ops.object.join()
    car = bpy.context.view_layer.objects.active
    car.name = "vehicle_" + name
    car.data.transform(car.matrix_world)
    car.matrix_world = Matrix.Identity(4)
    bm = bmesh.new()
    bm.from_mesh(car.data)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context="VERTS")   # left by the drops
    bm.to_mesh(car.data)
    bm.free()
    corners = [v.co for v in car.data.vertices]
    lo = Vector(tuple(min(c[i] for c in corners) for i in range(3)))
    hi = Vector(tuple(max(c[i] for c in corners) for i in range(3)))
    car.data.transform(Matrix.Translation(Vector(((lo.x + hi.x) * -0.5, (lo.y + hi.y) * -0.5, -lo.z))))
    if name == "sf_taxi":
        white_roof_sign(car.data, hi.z - lo.z)
    for o in [o for o in bpy.data.objects if o != car]:
        bpy.data.objects.remove(o)
    return car, hi - lo


def white_roof_sign(mesh, height):
    """113.1: the roof sign takes its orange from a swatch of the shared parts atlas (u 0.018 to 0.035); the white swatch
    lies 0.103 further right. In the sun the orange read as yellow (user: no yellow)."""
    uvs = mesh.uv_layers.active.data
    moved = 0
    for poly in mesh.polygons:
        if min(mesh.vertices[i].co.z for i in poly.vertices) > 0.9 * height:
            loops = [uvs[i] for i in poly.loop_indices]
            if all(0.018 < l.uv.x < 0.035 and l.uv.y > 0.955 for l in loops):
                for l in loops:
                    l.uv.x += 0.103
                moved += 1
    assert moved > 10, "the taxi's roof sign was not found"


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--src", default=os.path.join(ROOT, "RawAssets", "Sketchfab"))
    parser.add_argument("--out", default=os.path.join(ROOT, "RawAssets", "Models", "Vehicles"))
    args = parser.parse_args(argv)
    tex_dir = os.path.join(args.out, "Textures")
    shutil.rmtree(tex_dir, ignore_errors=True)   # a changed set must not leave last run's atlases behind
    os.makedirs(tex_dir)
    textures = Textures(tex_dir)
    written = 0
    for name, archive in CARS.items():
        out = os.path.join(args.out, "vehicle_" + name + ".glb")
        if os.path.exists(out):
            os.remove(out)
        path = os.path.join(args.src, archive)
        if not os.path.exists(path):
            print("WL vehicle %s: %s missing, skipped" % (name, archive))
            continue
        with tempfile.TemporaryDirectory() as tmp:
            with zipfile.ZipFile(path) as z:
                z.extractall(tmp)
            car, size = convert(os.path.join(tmp, "scene.gltf"), name, textures)
            slots = [s.material.name for s in car.material_slots]
            print("WL vehicle %-14s %.2f x %.2f x %.2f m, %d tris, slots %s"
                  % (name, size.x, size.y, size.z, sum(len(p.vertices) - 2 for p in car.data.polygons), slots))
            # Front on X (longer than wide), a car or van's height, every slot one the game knows
            assert size.x > size.y > 1.5 and 1.3 < size.z < 3.0, size
            assert all(s in ("Paint", "Window") or s.startswith("Atlas_T_SF_") for s in slots), slots
            assert "Window" in slots and ("Paint" in slots) == (name != "sf_taxi"), slots
            # The GLB node must carry no transform: the game places the car by the mesh origin
            assert car.parent is None and car.matrix_world == Matrix.Identity(4), car.matrix_world
            used = {p.material_index for p in car.data.polygons}
            assert used == set(range(len(slots))), "slots without faces: %s" % [s for i, s in enumerate(slots) if i not in used]
            bpy.ops.export_scene.gltf(filepath=out, export_format="GLB", use_selection=False, export_apply=True)
            written += 1
    print("WL sketchfab cars: %d vehicle(s), %d texture(s)" % (written, len(textures.names)))


main()
