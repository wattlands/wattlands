"""Imports the Quaternius Space Kit (CC0) from RawAssets/Quaternius/SpaceKit into /Game/SpaceKit.

Kept out of import_assets.py on purpose: that file holds parked rider work. One asset per .glb, named after
the file, skipped when it is already there. RawAssets is not in git, so the pack is downloaded here when the
folder is empty.
Usage (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_space_kit.py -unattended -nullrhi
"""
import io
import os
import shutil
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


fetch()

if os.path.isdir(SRC):
    tasks = []
    for name in sorted(os.listdir(SRC)):
        if not name.lower().endswith(".glb"):
            continue
        # A .glb becomes a folder of its own (…/<name>/StaticMeshes/<name>), so test the folder
        if not unreal.EditorAssetLibrary.does_directory_exist(DEST + "/" + name[:-4]):
            task = unreal.AssetImportTask()
            task.filename = os.path.join(SRC, name)
            task.destination_path = DEST
            task.automated = True
            task.replace_existing = True
            task.save = True
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    unreal.log("WL imported %d space kit models" % len(tasks))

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
