"""Cuts the individual props out of the Sketchfab packs in RawAssets/Sketchfab into one glb per prop (87.8).

Each sign in the pack is two objects that share a name prefix (the pole `..._Rambu_0` and the board
`..._RambuProhibitionA_0`). The props stand in a showcase grid at the pack's own coordinates; this recentres
every prop on its footprint, gives the pole a plain material of its own (its UVs are not on the board) and
writes it to RawAssets/Models/Sketchfab/Signs/<name>.glb without textures — the board's UVs point into one of
the pack's atlases, the game gives slot 0 an M_Sign with that atlas and slot 1 a grey metal colour.
The board keeps the pack's own orientation: thin along X, the printed face towards +X (the atlas is stored
mirrored, so +X is the readable side). The game turns the sign with the road's yaw plus a half turn.
The glTF importer leaves the objects in quaternion rotation, so rotating them here would need
`rotation_mode = 'XYZ'` first — this script does not rotate at all, and the game's yaw relies on that.

Yellow diamond warning signs and the plates with Indonesian text are skipped on purpose: the worlds are
European. Usage: blender -b --python Scripts/make_sketchfab_models.py -- [--src <glb>] [--out <dir>]
"""
import bpy
import collections
import json
import os
import re
import sys
from mathutils import Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "RawAssets", "Sketchfab", "road_pack_not_including_the_road.glb")
OUT = os.path.join(ROOT, "RawAssets", "Models", "Sketchfab", "Signs")

# 87.8: the sign groups whose boards fit European roads — blue command signs and red prohibition circles;
# the group name and the material name differ (`Rambu Prohibition_A9` vs `RambuProhibitionA`).
# `RambuWarning*` is a yellow diamond (Indonesia), `FacilitiesAndUtilities*` carries Indonesian text plates.
KEEP_GROUPS = ("CommandSigns", "Rambu Prohibition")
KEEP_MATS = ("CommandSign", "RambuProhibition")

args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
if "--src" in args:
    SRC = args[args.index("--src") + 1]
if "--out" in args:
    OUT = args[args.index("--out") + 1]
os.makedirs(OUT, exist_ok=True)
for old in os.listdir(OUT):   # a changed filter must not leave last run's cuts behind for import_assets.py
    if old.endswith(".glb") or old == "signs.json":
        os.remove(os.path.join(OUT, old))

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=SRC)

meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
for o in meshes:
    o.select_set(True)
bpy.context.view_layer.objects.active = meshes[0]
bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

# The pole and the board of one sign are named "<sign>_<material>_0", so the material name is the suffix
# that has to go: "Rambu Prohibition_C6_RambuProhibitionC_0" -> "Rambu Prohibition_C6"
def prefix_of(o):
    mat = o.material_slots[0].material.name.split(".")[0] if o.material_slots else ""
    tail = "_" + mat + "_0"
    return o.name[:-len(tail)] if mat and o.name.endswith(tail) else o.name

groups = collections.defaultdict(list)
for o in meshes:
    groups[prefix_of(o)].append(o.name)

written = 0
atlas_of = {}
textures = {}
# Two plain materials, so the export keeps the board and the pole as separate primitives without carrying the
# atlas: slot 0 gets M_Sign in the game, slot 1 a grey metal colour (the pole's UVs are not on the board)
pole_material = bpy.data.materials.new("SignPole")
board_material = bpy.data.materials.new("SignBoard")
TEX = os.path.join(os.path.dirname(OUT), "Textures")
os.makedirs(TEX, exist_ok=True)
for key in sorted(groups):
    if not any(k in key for k in KEEP_GROUPS):
        continue
    parts = [bpy.data.objects[n] for n in groups[key] if n in bpy.data.objects]
    if not parts:
        continue
    for o in bpy.context.selected_objects:
        o.select_set(False)
    # The board becomes the active object of the join, so its material is slot 0; the pole gets SignPole
    def material_of(o):
        return o.material_slots[0].material if o.material_slots else None
    board = next((o for o in parts if material_of(o) and any(k in material_of(o).name for k in KEEP_MATS)), None)
    if board is None:
        continue
    atlas_material = material_of(board)   # before the plain materials replace it
    for o in parts:
        o.material_slots[0].material = board_material if o is board else pole_material
        o.select_set(True)
    bpy.context.view_layer.objects.active = board
    bpy.ops.object.join()
    prop = bpy.context.view_layer.objects.active
    prop.name = key

    # Which atlas the board's UVs point into; the game gives slot 0 an M_Sign with that texture
    atlas = atlas_material
    if atlas is not None:
        name = atlas.name.split(".")[0]
        atlas_of[key] = name
        if name not in textures:
            images = [n.image for n in atlas.node_tree.nodes if n.type == "TEX_IMAGE" and n.image]
            if images:
                path = os.path.join(TEX, name + ".png")
                images[0].filepath_raw = path
                images[0].file_format = "PNG"
                images[0].save()
                textures[name] = path

    # Origin on the footprint's centre, at the ground — the game places signs by their foot
    box = [prop.matrix_world @ Vector(c) for c in prop.bound_box]
    prop.location = (-(min(v.x for v in box) + max(v.x for v in box)) / 2,
                     -(min(v.y for v in box) + max(v.y for v in box)) / 2,
                     -min(v.z for v in box))
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, key.replace(" ", "_") + ".glb"),
                              export_format="GLB", use_selection=True, export_materials="EXPORT",
                              export_normals=True, export_texcoords=True, export_yup=True)
    written += 1

with open(os.path.join(OUT, "signs.json"), "w") as f:
    json.dump(atlas_of, f, indent=1, sort_keys=True)

print("WL sketchfab: %d sign(s), %d atlas texture(s) from %s" % (written, len(textures), os.path.basename(SRC)))
