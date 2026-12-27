"""55.1: the photos of the worlds for the route menu, imported from RawAssets/WorldShots.

The pictures themselves come from Scripts/worldshots.sh: one 4K shot per world, taken with -wlpostcard,
so no rider and no HUD is on it. Here they become textures in /Game/WorldShots, named after their level,
which is what the menu loads for the page's right column. The import source is a temporary small copy,
so "Reimport" in the editor cannot find it: run this script again instead.

Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript="$PWD/Scripts/import_worldshots.py" -unattended -nullrhi
"""
import os
import subprocess
import sys
import tempfile

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Scripts"))
from world_path import is_download  # noqa: E402

RAW = os.path.join(ROOT, "RawAssets", "WorldShots")


def shot_asset(name):
    """Folder and name of the texture, as WLWorlds::ShotPath reads them: a download world carries its own (69.6)."""
    return ("/" + name, "WorldShot") if is_download(name) else ("/Game/WorldShots", name)


# The card shows the photo 460 units wide, about 920 pixels on a 4K screen. The UI group has no mips,
# so the photo is cut down to that width before the import: the 4K original stays in RawAssets, the game
# keeps 1024 x 576. max_texture_size does not do it, UE leaves a non-power-of-two texture without mips at
# its full size (checked 5.11.2026: 3840 x 2160 with the setting at 1024)
MAX_SIZE = 1024

# The editor's Python carries no Pillow, so the shrinking has to use what the system has: sips on macOS,
# System.Drawing on Windows (PLAN 12.3). Pillow wins when it is installed, it needs no subprocess.
def small_copy(src, dst):
    try:
        from PIL import Image
    except ImportError:
        Image = None
    if Image is not None:
        image = Image.open(src)
        image.thumbnail((MAX_SIZE, MAX_SIZE), Image.LANCZOS)
        image.save(dst)
    elif os.name == "nt":
        script = ("Add-Type -AssemblyName System.Drawing; $i=[System.Drawing.Image]::FromFile('%s'); "
                  "$s=[Math]::Min(1.0, %d.0/[Math]::Max($i.Width, $i.Height)); "
                  "$w=[int]($i.Width*$s); $h=[int]($i.Height*$s); "
                  "$b=[System.Drawing.Bitmap]::new($w, $h); $g=[System.Drawing.Graphics]::FromImage($b); "
                  "$g.InterpolationMode='HighQualityBicubic'; $g.DrawImage($i, 0, 0, $w, $h); "
                  "$b.Save('%s'); $g.Dispose(); $b.Dispose(); $i.Dispose()"
                  % (src, MAX_SIZE, dst))
        subprocess.run(["powershell", "-NoProfile", "-Command", script], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    else:
        subprocess.run(["sips", "-Z", str(MAX_SIZE), src, "--out", dst], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

if not os.path.isdir(RAW):
    unreal.log_warning("WL no world shots in %s (run Scripts/worldshots.sh)" % RAW)
else:
    names = [n for n in sorted(os.listdir(RAW)) if n.endswith(".png")]
    # The small copies live only for the (synchronous) import
    with tempfile.TemporaryDirectory(prefix="wl_worldshots_") as small:
        tasks = []
        for name in names:
            small_copy(os.path.join(RAW, name), os.path.join(small, name))
            task = unreal.AssetImportTask()
            task.filename = os.path.join(small, name)
            task.destination_path, task.destination_name = shot_asset(name[:-4])
            task.automated = True
            task.replace_existing = True
            task.save = True
            tasks.append(task)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    # Set on the asset, not on the factory: a re-import keeps the asset's own settings, and the PNG
    # loader overwrites the factory's compression with its own
    for name in names:
        path = "/".join(shot_asset(name[:-4]))
        tex = unreal.load_asset(path)
        if not tex:
            unreal.log_error("WL world shot %s did not import" % path)
            continue
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        unreal.EditorAssetLibrary.save_asset(path)
        unreal.log("WL world shot %s: %d x %d" % (path, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
    unreal.log("WL imported %d world shots" % len(names))

# 92.10: build_all.sh checks this marker; no photos at all is a skip, not a crash
unreal.log("WL world shots done")
