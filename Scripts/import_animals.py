"""Imports the Quaternius "Ultimate Animated Animal Pack" (CC0) from RawAssets/Quaternius/Animals into
/Game/Quaternius/Animals.

Kept out of import_assets.py like import_space_kit.py: one asset per .glb, named after the file, skipped when
its folder is already there. The pack is downloaded from poly.pizza (CC0 mirror of the Quaternius pack; the
official page hands a Google Drive folder) when the file is missing. RawAssets is not in git.
Usage (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_animals.py -unattended -nullrhi
"""
import os
import urllib.request

import unreal

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SRC = os.path.join(PROJECT, "RawAssets", "Quaternius", "Animals")
DEST = "/Game/Quaternius/Animals"

# 87.7: the grazing animals of the pack; the predators and dogs stay out (Alps and Villages get pastures)
ANIMALS = {
    "Cow": "382b3d4a-a7c9-4c03-9858-3df630d90047",
    "Bull": "5704ef69-2c27-4de8-a942-70a29458af21",
    "Horse": "d37dbc87-ca61-4b2c-a2da-d2f0c4240bef",
    "Donkey": "ca29f94e-0874-41b6-8334-66642af56a61",
    "Alpaca": "444228bb-745d-49b2-89ef-cc12805deaa8",
    "Stag": "a9c69fbc-bf7c-4585-9a49-a82e0be1ac6b",
}


def fetch(name, file_id):
    """The GLB from poly.pizza, written as .tmp and renamed when complete (92.10)."""
    path = os.path.join(SRC, name + ".glb")
    if os.path.exists(path):
        return
    os.makedirs(SRC, exist_ok=True)
    url = "https://static.poly.pizza/%s.glb" % file_id
    req = urllib.request.Request(url, headers={"User-Agent": "Wattlands-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=180) as response:
        data = response.read()
    tmp = path + ".tmp"
    with open(tmp, "wb") as target:
        target.write(data)
    os.replace(tmp, path)
    unreal.log("WL animal downloaded: %s (%d bytes)" % (name, len(data)))


for name, file_id in ANIMALS.items():
    fetch(name, file_id)

tasks = []
for name in sorted(ANIMALS):
    # A .glb becomes a folder of its own (…/<name>/SkeletalMeshes/<name>), so test the folder
    if not unreal.EditorAssetLibrary.does_directory_exist(DEST + "/" + name):
        task = unreal.AssetImportTask()
        task.filename = os.path.join(SRC, name + ".glb")
        task.destination_path = DEST
        task.automated = True
        task.replace_existing = True
        task.save = True
        tasks.append(task)
if tasks:
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
unreal.log("WL animals imported: %d" % len(tasks))

# Sizes and animation names for the herd placement: the low-poly models are not metres like the Sella set
for data in unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_path(DEST, recursive=True):
    kind = str(data.asset_class_path.asset_name)
    if kind == "SkeletalMesh":
        mesh = unreal.load_asset(str(data.package_name))
        ext = mesh.get_bounds().box_extent
        unreal.log("WL animal %s size_cm=%.0fx%.0fx%.0f" % (data.asset_name, ext.x * 2, ext.y * 2, ext.z * 2))
    elif kind == "AnimSequence":
        unreal.log("WL animal anim %s" % data.asset_name)

# A map build that finds no animal only warns and leaves the pastures empty, so the stage must fail here:
# every kind needs its mesh and both loops before build_all.sh may go on
missing = [DEST + "/%s/SkeletalMeshes/%s" % (name, asset)
           for name in ANIMALS for asset in (name, name + "Eating", name + "Idle")
           if not unreal.EditorAssetLibrary.does_asset_exist(DEST + "/%s/SkeletalMeshes/%s" % (name, asset))]
if missing:
    unreal.log_error("WL animals missing: %s" % ", ".join(missing))
else:
    unreal.log("WL animals done")  # build_all.sh checks this marker
unreal.SystemLibrary.quit_editor()
