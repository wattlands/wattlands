"""Import the painted mini maps into the game (104.31).

Reads Saved/MapPreview/<World>.png (Scripts/make_minimaps.py) and imports each as /Game/UI/Map_<World>, the
texture UWLHudWidget::EnsureMapTexture looks for. Run in the editor, headless is enough.

  ./Scripts/build_all.sh already calls it after the map build; alone:
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_minimaps.py -unattended -nullrhi
"""
import os

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "Saved", "MapPreview")
DEST = "/Game/UI"
# The worlds as the level is named; Menu and Station are no worlds with ground (Station has a road, no landscape)
WORLDS = ("Alps", "City", "Coast", "Desert", "Ice", "Jungle", "Neon", "Sella", "Station", "Stelvio", "Villages")

tasks = []
for world in WORLDS:
    png = os.path.join(SRC, world + ".png")
    if not os.path.exists(png):
        unreal.log_warning("WL minimap import: %s missing, run dump_world_maps.py and make_minimaps.py" % png)
        continue
    task = unreal.AssetImportTask()
    task.filename = png
    task.destination_path = DEST
    task.destination_name = "Map_" + world
    task.automated = True
    task.replace_existing = True
    task.save = True
    tasks.append(task)

if tasks:
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for task in tasks:  # 106.26: a failed import raises nothing; the logged error fails the stage in build_all.sh
        if not task.imported_object_paths:
            unreal.log_error("WL import failed: %s" % task.filename)

imported = 0
for world in WORLDS:
    path = "%s/Map_%s" % (DEST, world)
    if not unreal.EditorAssetLibrary.does_asset_exist(path):
        continue
    tex = unreal.load_asset(path)
    # UI textures: the HUD draws them at 230 to 460 px and needs the 1:1 image, no mip chain and no
    # block compression — 4x4 blocks smear the 1 px road lines at these sizes
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    tex.set_editor_property("srgb", True)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    imported += 1
    unreal.log("WL minimap import: %s %dx%d" % (path, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
unreal.log("WL minimap import: %d map(s) in %s" % (imported, DEST))
