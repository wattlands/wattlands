"""69.8: one copy of every texture in the package, and no 4K where 2K does.

Every imported model brings its own textures, also where several models use the same picture: four marram grasses, three
palms, city facades up to 14 times — 282 MB of identical bytes in base 1.3. This script points the material instances at
one of the copies. Nothing is deleted: what no material uses is not cooked. Same picture means the same source
pixels (UWLPipeline.TextureSourceHash) and the same settings. Fab models keep at most MAX_FAB pixels, except the rock
walls of the Sella: 40 m across, and in the download world, not in the base.

Runs in build_all.sh after the last import and before the maps; running it again changes nothing.
  WL_DRY=1   only reports
Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript="$PWD/Scripts/share_textures.py" -unattended -nullrhi
"""
import collections
import os

import unreal

ROOTS = ("/Game/Fab", "/Game/PolyHaven", "/Game/Palms")  # not the folders that are always cooked whole
MAX_FAB = 2048
FULL_SIZE = "/Game/Fab/Models/fab_cliff_rock/"
DRY = os.environ.get("WL_DRY") == "1"
SETTINGS = ("srgb", "compression_settings", "lod_group", "lod_bias", "max_texture_size", "mip_gen_settings",
            "flip_green_channel", "address_x", "address_y", "filter", "compression_no_alpha", "power_of_two_mode",
            "do_scale_mips_for_alpha_coverage", "alpha_coverage_thresholds", "virtual_texture_streaming")


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset):
        raise RuntimeError("WL share textures: could not save " + asset.get_path_name())


assets = unreal.AssetRegistryHelpers.get_asset_registry()
textures, instances = [], []
for root in ROOTS:
    for data in assets.get_assets_by_path(root, recursive=True):
        kind = str(data.asset_class_path.asset_name)
        if kind == "Texture2D":
            textures.append(data.get_asset())
        elif kind == "MaterialInstanceConstant":
            instances.append(data.get_asset())

shrunk = 0
for tex in textures:
    if (tex.get_path_name().startswith("/Game/Fab/Models/") and not tex.get_path_name().startswith(FULL_SIZE)
            and tex.get_editor_property("max_texture_size") == 0
            and max(tex.blueprint_get_size_x(), tex.blueprint_get_size_y()) > MAX_FAB):
        shrunk += 1
        if not DRY:
            tex.set_editor_property("max_texture_size", MAX_FAB)
            save(tex)

# Settings first: reading the pixels is the slow part, and a texture alone in its group needs no hash
groups = collections.defaultdict(list)
for tex in textures:
    values = [tex.get_editor_property(s) for s in SETTINGS]
    # str() of a struct holds its address, so no two would ever be equal
    groups[tuple(str(v.to_tuple() if isinstance(v, unreal.StructBase) else v) for v in values)].append(tex)
keep = {}  # path of a copy -> the texture that stands in for it
for group in groups.values():
    if len(group) < 2:
        continue
    first = {}
    for tex in sorted(group, key=lambda t: t.get_path_name()):
        digest = unreal.WLPipeline.texture_source_hash(tex)
        if digest and first.setdefault(digest, tex) != tex:
            keep[tex.get_path_name()] = first[digest]

if textures and not keep:  # the copies stay on disk, so there are always some
    raise RuntimeError("WL share textures: no copies found, the comparison is broken")

moved = saved = 0
for instance in instances:
    changed = False
    for value in instance.get_editor_property("texture_parameter_values"):
        tex = value.parameter_value
        other = keep.get(tex.get_path_name()) if tex else None
        # the setter below only reaches global parameters, not those of material layers
        if other and value.parameter_info.association == unreal.MaterialParameterAssociation.GLOBAL_PARAMETER:
            moved, changed = moved + 1, True
            if not DRY:
                unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                    instance, value.parameter_info.name, other)
    if changed and not DRY:
        save(instance)
        saved += 1
unreal.WLPipeline.finish_all_compilation()
unreal.log("WL share textures: %d textures, %d are copies of another, %d references moved in %d instances, %d Fab textures "
           "cut to %d px%s" % (len(textures), len(keep), moved, saved, shrunk, MAX_FAB, " (dry run)" if DRY else ""))
unreal.log("WL share textures done")
