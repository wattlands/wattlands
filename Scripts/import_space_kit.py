"""Imports the Quaternius Space Kit (CC0) from RawAssets/Quaternius/SpaceKit into /Game/SpaceKit.

Kept out of import_assets.py on purpose: that file holds parked rider work. One asset per .glb, named after
the file, skipped when it is already there. RawAssets is not in git, so the pack is downloaded here when the
folder is empty.
WL_SPACE_REIMPORT=1 imports the astronaut again.
Usage (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_space_kit.py -unattended -nullrhi
"""
import io
import json
import os
import shutil
import struct
import urllib.request
import zipfile

import unreal

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SRC = os.path.join(PROJECT, "RawAssets", "Quaternius", "SpaceKit")
DEST = "/Game/SpaceKit"
PACK = "https://opengameart.org/sites/default/files/ultimate_space_kit-glb.zip"


def fetch():
    """Unpacks the pack flat into SRC; only the .glb files, the zip also carries .blend and .fbx.
    92.10: into SRC.tmp and renamed when complete - a kill while writing left half a kit, and the next run
    took any .glb for "already there"."""
    if os.path.isdir(SRC):
        return
    req = urllib.request.Request(PACK, headers={"User-Agent": "Wattlands-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=180) as response:
        archive = response.read()
    tmp = SRC + ".tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp, exist_ok=True)
    try:
        with zipfile.ZipFile(io.BytesIO(archive)) as pack:
            for name in pack.namelist():
                if name.lower().endswith(".glb"):
                    with pack.open(name) as source:
                        with open(os.path.join(tmp, os.path.basename(name)), "wb") as target:
                            target.write(source.read())
    except BaseException:
        shutil.rmtree(tmp, ignore_errors=True)
        raise
    shutil.rmtree(SRC, ignore_errors=True)
    os.replace(tmp, SRC)
    unreal.log("WL space kit downloaded")


def without_skin_transform(path):
    """124: glTF says the transform of a node with a skin does not count; the importer applies it all the same, on top of
    that of the armature, and the astronaut came out 465 m wide and lying down. A copy without it.
    ponytail: only for the astronaut; the robots have the same fault, but AWLRoad's 0.01 scale and 197 cm lift are set for it."""
    with open(path, "rb") as source:
        data = source.read()
    size = struct.unpack("<I", data[12:16])[0]
    gltf = json.loads(data[20:20 + size])
    for node in gltf["nodes"]:
        if "skin" in node:
            for key in ("translation", "rotation", "scale"):
                node.pop(key, None)
    text = json.dumps(gltf, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    folder = os.path.join(PROJECT, "Saved", "SpaceKit")
    os.makedirs(folder, exist_ok=True)
    copy = os.path.join(folder, os.path.basename(path))  # the file name becomes the name of the asset
    body = data[:12] + struct.pack("<I", len(text)) + data[16:20] + text + data[20 + size:]
    with open(copy, "wb") as target:
        target.write(body[:8] + struct.pack("<I", len(body)) + body[12:])
    return copy


fetch()

if os.path.isdir(SRC):
    tasks = []
    for name in sorted(os.listdir(SRC)):
        if not name.lower().endswith(".glb"):
            continue
        # A .glb becomes a folder of its own (…/<name>/StaticMeshes/<name>), so test the folder
        astronaut = name == "Astronaut.glb"
        again = astronaut and os.environ.get("WL_SPACE_REIMPORT") == "1"
        if again or not unreal.EditorAssetLibrary.does_directory_exist(DEST + "/" + name[:-4]):
            task = unreal.AssetImportTask()
            task.filename = without_skin_transform(os.path.join(SRC, name)) if astronaut else os.path.join(SRC, name)
            task.destination_path = DEST
            task.automated = True
            task.replace_existing = True
            task.save = True
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for task in tasks:  # 106.26: a failed import raises nothing; the logged error fails the stage in build_all.sh
        if not task.imported_object_paths:
            unreal.log_error("WL import failed: %s" % task.filename)
    unreal.log("WL imported %d space kit models" % len(tasks))

# 124: nothing collides with the astronaut, and his physics bodies take the 100x of the bones twice: his bounds were 300 m wide
crew = unreal.load_asset(DEST + "/Astronaut/SkeletalMeshes/FernandoTheFlamingo")
if crew:
    crew.set_editor_property("physics_asset", None)
    unreal.EditorAssetLibrary.save_loaded_asset(crew)

# The kit materials are imported without the usage flags UE needs for a mesh in a HISM: without them the
# engine ignores the texture and draws the default material, so a ship in space reads as a black blob
FIXED = 0
for data in unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_path(DEST, recursive=True):
    kind = str(data.asset_class_path.asset_name)
    if kind not in ("Material", "MaterialInstanceConstant", "MaterialInstance"):
        continue
    asset = unreal.load_asset(str(data.package_name))
    # The kit's Atlas instances chain up to the shared Interchange default, so walk up to the real material
    mat = asset
    while not isinstance(mat, unreal.Material) and hasattr(mat, "get_editor_property"):
        mat = mat.get_editor_property("parent")
    if not isinstance(mat, unreal.Material):
        continue
    for usage in (unreal.MaterialUsage.MATUSAGE_NANITE, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES):
        unreal.MaterialEditingLibrary.set_material_usage(mat, usage)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    FIXED += 1
unreal.log("WL space kit materials fixed: %d" % FIXED)

# Print sizes so the scaling of hangar, ships and robots fits (cm)
for data in unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_path(DEST, recursive=True):
    if str(data.asset_class_path.asset_name) != "StaticMesh":
        continue
    mesh = unreal.load_asset(str(data.package_name))
    ext = mesh.get_bounds().box_extent
    unreal.log("WL spacekit %s size_cm=%.0fx%.0fx%.0f" % (data.asset_name, ext.x * 2, ext.y * 2, ext.z * 2))

unreal.log("WL space kit done")  # 92.10: build_all.sh checks this marker
unreal.SystemLibrary.quit_editor()
