"""116.3: the usage flags of the imported glTF materials (instanced meshes, Nanite), set on our own instances.

The glTF importer makes material instances of /InterchangeAssets/gltf/M_Default. In the game a material without the flag
is replaced by the grey default material. Until UE 5.8 import_space_kit.py had set the flags on M_Default itself, that is
in the engine folder; with the fresh engine 5.9 the palms of the Coast came out grey. The engine stays as installed now.

Runs in build_all.sh after the last import and before the maps; running it again changes nothing.
Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript="$PWD/Scripts/set_material_usage.py" -unattended -nullrhi
"""
import os

import unreal

USAGES = (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES, unreal.MaterialUsage.MATUSAGE_NANITE)
mel = unreal.MaterialEditingLibrary
WORLDS = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Plugins", "Worlds")

registry = unreal.AssetRegistryHelpers.get_asset_registry()
found = changed = 0
for root in ["/Game"] + ["/" + name for name in sorted(os.listdir(WORLDS)) if os.path.isdir(os.path.join(WORLDS, name))]:
    for data in registry.get_assets_by_path(root, recursive=True):
        if str(data.asset_class_path.asset_name) != "MaterialInstanceConstant":
            continue
        mic = data.get_asset()
        base = mic.get_base_material()
        if not base or not base.get_path_name().startswith("/InterchangeAssets/"):
            continue  # our own materials carry their flags themselves (setup_materials.py)
        found += 1
        # the override, not the flag: a flag inherited from a patched engine is missing on the next machine
        missing = [u for u in USAGES if not mel.has_material_usage_override(mic, u)]
        for usage in missing:
            mel.set_material_usage_override(mic, usage)
        if missing:
            changed += 1
            if not unreal.EditorAssetLibrary.save_loaded_asset(mic):
                raise RuntimeError("WL material usage: could not save " + mic.get_path_name())
if not found:
    raise RuntimeError("WL material usage: no glTF material instances found")
unreal.WLPipeline.finish_all_compilation()
unreal.log("WL material usage: %d of %d glTF instances changed" % (changed, found))
unreal.log("WL material usage done")
