"""Imports the Quaternius "Modular Sci-Fi MegaKit" pieces (CC0) for the station's hangar and reactor, and the
Quaternius "Animated Robot" (CC0) for the dock droids.

The standard MegaKit zip comes from OpenGameArt (the quaternius.com page only links the paid Source version);
only a handful of pieces are imported, not the 190-model kit. Its glTF files reference the pack's textures by
file name, so the textures are copied next to each model before the import. RawAssets is not in git.
Usage (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_scifi_kit.py -unattended -nullrhi
"""
import os
import shutil
import urllib.request
import zipfile

import unreal

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SRC = os.path.join(PROJECT, "RawAssets", "Quaternius", "SciFiKit")
PACK = os.path.join(SRC, "kit")
DEST = "/Game/Quaternius/SciFi"
KIT_URL = "https://opengameart.org/sites/default/files/modular_scifi_megakitstandard.zip"
# (folder in the glTF tree, asset name); the station clads the hangar with the metal-plate wall and stands the
# reactor pillars as the large column, the crate dresses the freight bay
PIECES = (("Walls", "ShortWall_MetalPlates_Straight"), ("Columns", "Column_Large_Straight"),
          ("Props", "Prop_Crate3"))
ROBOT = "RobotJoined"  # made from the pack by Scripts/make_robot_model.py (joined, one skinned mesh)
ROBOT_DEST = "/Game/Quaternius/Robot"


def fetch(url, path):
    """Download to .tmp and rename when complete (92.10)."""
    if os.path.exists(path):
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    req = urllib.request.Request(url, headers={"User-Agent": "Wattlands-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=300) as response:
        data = response.read()
    with open(path + ".tmp", "wb") as target:
        target.write(data)
    os.replace(path + ".tmp", path)
    unreal.log("WL scifi: downloaded %s (%d bytes)" % (os.path.basename(path), len(data)))


fetch(KIT_URL, os.path.join(SRC, "megakit.zip"))
if not os.path.isdir(PACK):
    # 92.10: into PACK.tmp and renamed when complete — a kill mid-extract left half a kit that every later
    # run took for unpacked
    tmp = PACK + ".tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    try:
        with zipfile.ZipFile(os.path.join(SRC, "megakit.zip")) as archive:
            archive.extractall(tmp)
    except BaseException:
        shutil.rmtree(tmp, ignore_errors=True)
        raise
    os.replace(tmp, PACK)
    unreal.log("WL scifi: unpacked the kit")

textures = os.path.join(PACK, "Modular SciFi MegaKit[Standard]", "Textures")

tasks = []
for folder, name in PIECES:
    dst = os.path.join(SRC, "models", name)
    if not unreal.EditorAssetLibrary.does_directory_exist(DEST + "/" + name):
        os.makedirs(dst, exist_ok=True)
        src = os.path.join(PACK, "Modular SciFi MegaKit[Standard]", "glTF", folder)
        for suffix in (".gltf", ".bin"):
            if os.path.exists(os.path.join(src, name + suffix)):
                shutil.copy2(os.path.join(src, name + suffix), dst)
        for texture in os.listdir(textures):
            shutil.copy2(os.path.join(textures, texture), dst)
        task = unreal.AssetImportTask()
        task.filename = os.path.join(dst, name + ".gltf")
        task.destination_path = DEST
        task.automated = True
        task.replace_existing = True
        task.save = True
        tasks.append(task)

robot_glb = os.path.join(SRC, ROBOT + ".glb")
if os.path.exists(robot_glb) and not unreal.EditorAssetLibrary.does_directory_exist(
        ROBOT_DEST + "/" + ROBOT):
    task = unreal.AssetImportTask()
    task.filename = robot_glb
    task.destination_path = ROBOT_DEST
    task.automated = True
    task.replace_existing = True
    task.save = True
    tasks.append(task)

if tasks:
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
unreal.log("WL scifi: imported %d files" % len(tasks))

# Sizes for the station placement and the robot's clips for the dock droids
for data in unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_path("/Game/Quaternius", recursive=True):
    kind = str(data.asset_class_path.asset_name)
    if kind == "StaticMesh":
        mesh = unreal.load_asset(str(data.package_name))
        b = mesh.get_bounds()
        unreal.log("WL scifi mesh %s extent_cm=%.0f,%.0f,%.0f center_z=%.0f" % (
            data.asset_name, b.box_extent.x, b.box_extent.y, b.box_extent.z, b.origin.z))
    elif kind == "SkeletalMesh" and "Robot" in str(data.package_name):
        mesh = unreal.load_asset(str(data.package_name))
        b = mesh.get_bounds()
        unreal.log("WL scifi robot %s size_cm=%.0fx%.0fx%.0f" % (
            data.asset_name, b.box_extent.x * 2, b.box_extent.y * 2, b.box_extent.z * 2))
    elif kind == "AnimSequence" and "Robot" in str(data.package_name):
        unreal.log("WL scifi robot anim %s (%.2f s)" % (data.asset_name,
                                                        unreal.load_asset(str(data.package_name)).get_play_length()))

missing = [name for folder, name in PIECES if not unreal.EditorAssetLibrary.does_asset_exist(
    DEST + "/" + name + "/StaticMeshes/" + name + "." + name)]
# The robot needs Blender (make_robot_model.py). Without it the station simply has no droids (the C++ keeps
# the deck as it was), so a never-built RobotJoined.glb is a warning; one that was built but did not import
# still fails the marker
if os.path.exists(robot_glb):
    if not unreal.EditorAssetLibrary.does_directory_exist(ROBOT_DEST + "/" + ROBOT):
        missing.append(ROBOT)
else:
    unreal.log_warning("WL scifi: no RobotJoined.glb (no Blender?), no dock droids")
if missing:
    unreal.log_error("WL scifi missing: %s" % ", ".join(missing))
else:
    unreal.log("WL scifi kit done")  # build_all.sh checks this marker
unreal.SystemLibrary.quit_editor()
