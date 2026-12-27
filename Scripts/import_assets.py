"""Imports the models and textures from RawAssets into /Game.

Poly Haven (glTF, jpg) -> /Game/PolyHaven, ambientCG -> /Game/AmbientCG.
Already imported assets are skipped (importing the large trees takes a while).
Usage (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_assets.py -unattended -nullrhi
"""
import json
import os

import unreal

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(PROJECT, "RawAssets")


def import_files(files, destination):
    tasks = []
    for path in files:
        task = unreal.AssetImportTask()
        task.filename = path
        task.destination_path = destination
        task.automated = True
        task.replace_existing = True
        task.save = True
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for task in tasks:  # 106.26: a failed import raises nothing; the logged error fails the stage in build_all.sh
        if not task.imported_object_paths:
            unreal.log_error("WL import failed: %s" % task.filename)
    return len(tasks)


def listdir(*parts):
    folder = os.path.join(RAW, *parts)
    return sorted(os.listdir(folder)) if os.path.isdir(folder) else []


def missing(path):
    return not unreal.EditorAssetLibrary.does_directory_exist(path)


# 106.26: per file, not per folder: after a failed texture the folder exists, and the next run would skip the gap
for source, target in ((("PolyHaven", "Textures"), "/Game/PolyHaven/Textures/"), (("AmbientCG",), "/Game/AmbientCG/")):
    for asset_id in listdir(*source):
        import_files([os.path.join(RAW, *source, asset_id, n) for n in listdir(*source, asset_id)
                      if n.lower().endswith((".jpg", ".png")) and not unreal.EditorAssetLibrary.does_asset_exist(
                          target + asset_id + "/" + os.path.splitext(n)[0])], target + asset_id)

# Self-drawn ad texture (make_ads.py); imported again so a changed logo takes effect
ADS = os.path.join(RAW, "Ads")
if os.path.isdir(ADS):
    import_files([os.path.join(ADS, n) for n in sorted(os.listdir(ADS)) if n.lower().endswith(".png")], "/Game/Ads")
    signs = unreal.load_asset("/Game/Ads/neon_signs") if os.path.isfile(os.path.join(ADS, "neon_signs.png")) else None
    if signs:  # 117.2: a mask (tube, second tube, panel), not a picture; M_NeonSign samples it as linear colour
        signs.set_editor_property("srgb", False)
        unreal.EditorAssetLibrary.save_asset("/Game/Ads/neon_signs")

for asset_id in listdir("PolyHaven", "Models"):
    folder = os.path.join(RAW, "PolyHaven", "Models", asset_id)
    gltf = os.path.join(folder, asset_id + ".gltf")
    if os.path.exists(gltf) and missing("/Game/PolyHaven/Models/" + asset_id):
        unreal.log("WL import %s" % asset_id)
        import_files([gltf], "/Game/PolyHaven/Models")
    # 78.1: kit models (bins, benches, café sets, covered cars) are baked into one mesh by merge_gltf_parts.py.
    # Always reimported: a changed MERGES list writes new geometry under the same name, and importing over a
    # static mesh keeps the old one (same reason as the bikes below).
    for name in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if name.endswith("_merged.gltf"):
            stem = name[:-len(".gltf")]
            if not missing("/Game/PolyHaven/Models/" + stem):
                unreal.EditorAssetLibrary.delete_directory("/Game/PolyHaven/Models/" + stem)
            unreal.log("WL import %s" % stem)
            import_files([os.path.join(folder, name)], "/Game/PolyHaven/Models")

# 87.8: the Sketchfab road props (Scripts/make_sketchfab_models.py) — one glb per sign, no materials, and the
# six atlas textures the sign boards' UVs point into. Always reimported: the extraction may change the
# geometry under the same name (same reason as the merged kits).
SIGNS = os.path.join(RAW, "Models", "Sketchfab", "Signs")
SKETCHFAB_TEX = os.path.join(RAW, "Models", "Sketchfab", "Textures")
if os.path.isdir(SKETCHFAB_TEX):
    import_files([os.path.join(SKETCHFAB_TEX, n) for n in sorted(os.listdir(SKETCHFAB_TEX)) if n.endswith(".png")],
                 "/Game/Sketchfab/Textures")
if os.path.isdir(SIGNS):
    for name in sorted(os.listdir(SIGNS)):
        if not name.endswith(".glb"):
            continue
        stem = name[:-len(".glb")]
        if not missing("/Game/Sketchfab/Signs/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Sketchfab/Signs/" + stem)
        unreal.log("WL import sketchfab %s" % stem)
        import_files([os.path.join(SIGNS, name)], "/Game/Sketchfab/Signs")

# 94.2: the Fab/Megascans decals, prepared by Scripts/prepare_fab_assets.py (fab.json). One texture folder per
# decal; the material instances are made in setup_materials.py from the same manifest.
FAB = os.path.join(RAW, "Fab")
FAB_MANIFEST = os.path.join(FAB, "fab.json")
if os.path.isfile(FAB_MANIFEST):
    with open(FAB_MANIFEST) as _f:
        for decal, maps in sorted(json.load(_f).items()):
            dest = "/Game/Fab/Decals/" + decal
            folder = os.path.join(FAB, decal)
            if os.path.isdir(folder):
                unreal.log("WL import fab %s" % decal)
                import_files([os.path.join(folder, n) for n in sorted(maps.values())], dest)

# 94.5: the Megascans plants (RawAssets/FabPlants, unpacked by prepare_fab_assets.py). The glTF without Unreal's
# own material setup imports masked, with the base colour's alpha; one folder per plant, LODs as extra meshes
# (build_maps.fab_plant only takes the full ones). Skipped once imported, like the Poly Haven models.
for plant in listdir("FabPlants"):
    standard = os.path.join(RAW, "FabPlants", plant, "standard")
    gltfs = [n for n in sorted(os.listdir(standard)) if n.endswith("_nonUE.gltf")] if os.path.isdir(standard) else []
    if gltfs and missing("/Game/Fab/Plants/" + plant):
        unreal.log("WL import fab plant %s" % plant)
        import_files([os.path.join(standard, gltfs[0])], "/Game/Fab/Plants/" + plant)

# Own bike models (make_bike_models.py): frame, steered cockpit, the two wheels and the crankset, each with its pivot.
# The importer puts one static mesh per file under <file>/StaticMeshes/<object>; a GLB holds one object each.
# One model per catalog frame (WLGear::BikeModel); missing files fall back to the primitive bike in game.
# Since 38.4 saddle and cockpit follow the rider's fit (bike_contacts.py), so every part is deleted and
# imported fresh like the rider; importing over a static mesh kept the old one.
# 41.1: three detail levels. The file is LOD0 (high); <file>_lod1 (mid) and <file>_lod2 (low) go into its LOD
# slots through a temporary import, their slots matched by material name (bike_lods_check.py keeps the names).
# The levels switch at the same camera distance for every part: a screen size is about 2.1 x bounds radius / distance at the game's 80 degree field
# of view (16:9), so each part gets sizes from its own bounds radius. A failed run's leftovers in _Lods go first,
# importing over them would keep their old geometry.
BIKES = os.path.join(RAW, "Models", "Bikes")
BIKE_LODS = "/Game/Bikes/_Lods"
LOD_DISTANCE_CM = (500.0, 1500.0)  # high up to 5 m, mid up to 15 m, low beyond
meshes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
if not missing(BIKE_LODS):
    unreal.EditorAssetLibrary.delete_directory(BIKE_LODS)
for part in ("frame", "steered", "rear_wheel", "front_wheel", "crank", "lamp_front", "lamp_rear"):  # 126.1: the lamps, one level
    for name in sorted(os.listdir(BIKES)) if os.path.isdir(BIKES) else []:
        stem = os.path.splitext(name)[0]
        if name.lower().endswith("_" + part + ".glb"):
            if not missing("/Game/Bikes/" + stem):
                unreal.EditorAssetLibrary.delete_directory("/Game/Bikes/" + stem)
            unreal.log("WL import %s" % stem)
            import_files([os.path.join(BIKES, name)], "/Game/Bikes")
            mesh = unreal.load_asset("/Game/Bikes/%s/StaticMeshes/%s" % (stem, stem))
            for lod in (1, 2):
                lod_stem = "%s_lod%d" % (stem, lod)
                if mesh and os.path.exists(os.path.join(BIKES, lod_stem + ".glb")):
                    import_files([os.path.join(BIKES, lod_stem + ".glb")], BIKE_LODS)
                    source = unreal.load_asset("%s/%s/StaticMeshes/%s" % (BIKE_LODS, lod_stem, lod_stem))
                    if not source:
                        unreal.log_error("WL bike LOD %s not imported" % lod_stem)
                        continue
                    # the engine matches the slots by material object, so point them at the asset's own first
                    for slot, entry in enumerate(source.static_materials):
                        own = mesh.get_material_index(entry.material_slot_name)
                        if own >= 0:
                            source.set_material(slot, mesh.get_material(own))
                        else:
                            unreal.log_error("WL bike %s: LOD slot %s missing" % (stem, entry.material_slot_name))
                    if meshes.set_lod_from_static_mesh(mesh, lod, source, 0, True) != lod:
                        unreal.log_error("WL bike LOD %d of %s not set" % (lod, stem))
            if mesh and meshes.get_lod_count(mesh) == 3:
                radius = mesh.get_bounds().sphere_radius
                meshes.set_lod_screen_sizes(mesh, [1.0] + [2.1 * radius / d for d in LOD_DISTANCE_CM])
                unreal.EditorAssetLibrary.save_loaded_asset(mesh)
                unreal.log("WL bike LODs %s: radius %.0f cm" % (stem, radius))
if not missing(BIKE_LODS):
    unreal.EditorAssetLibrary.delete_directory(BIKE_LODS)

# Own bike textures (make_bike_textures.py, 47.1): paint peel, carbon weave, rim and tyre print, saddle
# seam. M_Bike samples them at detail level 3, the levels below keep M_Color. Imported again so a changed
# tile takes effect. The normals need the normal compression, roughness is data too; the prints stay sRGB,
# they are colours. A tile that fails to import leaves the default (flat) sampler in the material.
BIKE_TEX = os.path.join(RAW, "Bikes", "Textures")
if os.path.isdir(BIKE_TEX):
    tiles = [os.path.join(BIKE_TEX, n) for n in sorted(os.listdir(BIKE_TEX)) if n.lower().endswith(".png")]
    import_files(tiles, "/Game/Bikes/Textures")
    for tile in tiles:
        path = "/Game/Bikes/Textures/" + os.path.splitext(os.path.basename(tile))[0]
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            continue
        name = path.rsplit("/", 1)[-1]
        if name.endswith("_N"):
            tex = unreal.load_asset(path)
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        elif name.endswith("_R"):
            tex = unreal.load_asset(path)
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        else:
            continue
        unreal.EditorAssetLibrary.save_asset(path)

# Own jungle model (make_jungle_models.py): hanging vines, one static mesh in /Game/Jungle/<stem>.
# Imported again every run so a changed vine takes effect; it is a single 19 kB file.
JUNGLE = os.path.join(RAW, "Models", "Jungle")
for name in sorted(os.listdir(JUNGLE)) if os.path.isdir(JUNGLE) else []:
    if name.lower().endswith(".glb"):
        unreal.log("WL import jungle " + os.path.splitext(name)[0])
        import_files([os.path.join(JUNGLE, name)], "/Game/Jungle")

# 104.23: palms of the island coast (make_palm_models.py from the CC0 Nobiax pack) in /Game/Palms/<stem>,
# imported again every run: the converter rewrites the GLBs and a changed texture must take effect
PALMS = os.path.join(RAW, "Models", "Palms")
for name in sorted(os.listdir(PALMS)) if os.path.isdir(PALMS) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/Palms/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Palms/" + stem)
        unreal.log("WL import palm " + stem)
        import_files([os.path.join(PALMS, name)], "/Game/Palms")

# 94.10: the smart trainer of the devices page (make_trainer_model.py) in /Game/Trainer
TRAINER = os.path.join(RAW, "Models", "Trainer")
for name in sorted(os.listdir(TRAINER)) if os.path.isdir(TRAINER) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/Trainer/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Trainer/" + stem)
        unreal.log("WL import trainer " + stem)
        import_files([os.path.join(TRAINER, name)], "/Game/Trainer")

# 5b: the loose Fab scans (make_fab_models.py: Pyrenees cliff, high-poly tree) in /Game/Fab/Models/<stem>
FAB_MODELS = os.path.join(RAW, "Models", "Fab")
for name in sorted(os.listdir(FAB_MODELS)) if os.path.isdir(FAB_MODELS) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/Fab/Models/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Fab/Models/" + stem)
        unreal.log("WL import fab model " + stem)
        import_files([os.path.join(FAB_MODELS, name)], "/Game/Fab/Models")

# Sella buildings (72.2 houses, 72.3 pass buildings, 72.4 village buildings from make_sella_models.py) in
# /Game/Sella/Houses/<stem>. Imported again every run, like the jungle: the builder rewrites the GLBs on
# every build_all and the small files cost nothing, so a changed building reaches the editor without
# deleting the old asset by hand.
SELLA = os.path.join(RAW, "Models", "Sella")
for name in sorted(os.listdir(SELLA)) if os.path.isdir(SELLA) else []:
    if name.lower().endswith(".glb"):
        unreal.log("WL import sella " + os.path.splitext(name)[0])
        import_files([os.path.join(SELLA, name)], "/Game/Sella/Houses")

# Village houses (79.1 Bavarian, 79.2 clay, 79.3 Chinese from make_village_models.py) in
# /Game/Villages/Houses/<stem>, imported again every run like the Sella set
VILLAGES = os.path.join(RAW, "Models", "Villages")
for name in sorted(os.listdir(VILLAGES)) if os.path.isdir(VILLAGES) else []:
    if name.lower().endswith(".glb"):
        unreal.log("WL import village " + os.path.splitext(name)[0])
        import_files([os.path.join(VILLAGES, name)], "/Game/Villages/Houses")

# 106.18: coast houses (make_coast_models.py) in /Game/Coast/Houses/<stem>, imported again every run like
# the Sella set
COAST = os.path.join(RAW, "Models", "Coast")
for name in sorted(os.listdir(COAST)) if os.path.isdir(COAST) else []:
    if name.lower().endswith(".glb"):
        unreal.log("WL import coast " + os.path.splitext(name)[0])
        import_files([os.path.join(COAST, name)], "/Game/Coast/Houses")
# 125.3: its plants, walls, boats and birds (make_coast_props.py)
COAST_PROPS = os.path.join(RAW, "Models", "CoastProps")
for name in sorted(os.listdir(COAST_PROPS)) if os.path.isdir(COAST_PROPS) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/Coast/Props/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Coast/Props/" + stem)
        unreal.log("WL import coast prop " + stem)
        import_files([os.path.join(COAST_PROPS, name)], "/Game/Coast/Props")

# 95.4: city street clutter (make_street_clutter.py) — bike rack, refuse container, playground corner
CLUTTER = os.path.join(RAW, "Models", "StreetClutter")
for name in sorted(os.listdir(CLUTTER)) if os.path.isdir(CLUTTER) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/City/Clutter/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/City/Clutter/" + stem)
        unreal.log("WL import clutter " + stem)
        import_files([os.path.join(CLUTTER, name)], "/Game/City/Clutter")

# 113.4: landmarks and stepped towers of the City (make_landmarks.py). setup_materials.py gives them their materials
LANDMARKS = os.path.join(RAW, "Models", "Landmarks")
for name in sorted(os.listdir(LANDMARKS)) if os.path.isdir(LANDMARKS) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/City/Landmarks/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/City/Landmarks/" + stem)
        unreal.log("WL import landmark " + stem)
        import_files([os.path.join(LANDMARKS, name)], "/Game/City/Landmarks")

# 118.2: snow banks, frozen fall and fishing camp of the Ice world (make_ice_models.py)
ICE = os.path.join(RAW, "Models", "Ice")
for name in sorted(os.listdir(ICE)) if os.path.isdir(ICE) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/Ice/Models/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Ice/Models/" + stem)
        unreal.log("WL import ice " + stem)
        import_files([os.path.join(ICE, name)], "/Game/Ice/Models")

# 123.2: mountains, canyon, camels, camp and fort of the Desert (make_desert_models.py)
DESERT = os.path.join(RAW, "Models", "Desert")
for name in sorted(os.listdir(DESERT)) if os.path.isdir(DESERT) else []:
    if name.lower().endswith(".glb"):
        stem = os.path.splitext(name)[0]
        if not missing("/Game/Desert/Models/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Desert/Models/" + stem)
        unreal.log("WL import desert " + stem)
        import_files([os.path.join(DESERT, name)], "/Game/Desert/Models")

# Vehicles (25.5, rgsdev CC0 via make_car_models.py): one static mesh each in /Game/Vehicles/<stem>, material
# slots named Paint, Trim, Window, ... so the city traffic can set them by name
VEHICLES = os.path.join(RAW, "Models", "Vehicles")
for name in sorted(os.listdir(VEHICLES)) if os.path.isdir(VEHICLES) else []:
    stem = os.path.splitext(name)[0]
    # 87.9: the Sketchfab cars are imported fresh every run, make_sketchfab_cars.py may change slots and geometry
    fresh = stem.startswith("vehicle_sf_")
    if name.lower().endswith(".glb") and (fresh or missing("/Game/Vehicles/" + stem)):
        if fresh and not missing("/Game/Vehicles/" + stem):
            unreal.EditorAssetLibrary.delete_directory("/Game/Vehicles/" + stem)
        unreal.log("WL import " + stem)
        import_files([os.path.join(VEHICLES, name)], "/Game/Vehicles")
# 87.9: the Sketchfab cars (make_sketchfab_cars.py) carry atlas slots; their textures go to /Game/Vehicles/Textures,
# where AWLRoad looks them up by slot name. Nanite comes from the project's import defaults, as for the rgsdev cars.
# A car whose zip went away must not linger in /Game (ReadyVehicles would keep the Sketchfab set), and the atlas
# names shift with the set (_2 suffixes), so the textures are imported into an empty folder.
for folder in unreal.EditorAssetLibrary.list_assets("/Game/Vehicles", recursive=False, include_folder=True):
    stem = folder.rstrip("/").rsplit("/", 1)[-1]
    if stem.startswith("vehicle_sf_") and not os.path.exists(os.path.join(VEHICLES, stem + ".glb")):
        unreal.log("WL import: removing stale " + stem)
        unreal.EditorAssetLibrary.delete_directory("/Game/Vehicles/" + stem)
if not missing("/Game/Vehicles/Textures"):
    unreal.EditorAssetLibrary.delete_directory("/Game/Vehicles/Textures")
VEHICLE_TEX = os.path.join(VEHICLES, "Textures")
if os.path.isdir(VEHICLE_TEX):
    import_files([os.path.join(VEHICLE_TEX, n) for n in sorted(os.listdir(VEHICLE_TEX))
                  if n.lower().endswith((".png", ".jpeg", ".jpg"))], "/Game/Vehicles/Textures")

# Own rider model (make_rider_model.py): one skinned mesh per figure in three detail levels (21.1, 38.3)
# sharing bones, slots and UVs. Each level lands in its own folder from the file stem:
# rider_male_high.glb becomes /Game/Rider/rider_male_high/SkeletalMeshes/rider_male_high. Always deleted and
# imported fresh: importing over a skeletal mesh keeps its old skeleton when the bones changed. The folders
# from before 38.3 (rider, rider_low/mid/high, Manny under /Game/Characters) go as well.
RIDER_DIR = os.path.join(RAW, "Models", "Rider")
for stale in ("/Game/Rider/rider", "/Game/Rider/rider_low", "/Game/Rider/rider_mid", "/Game/Rider/rider_high",
              "/Game/Characters"):
    if not missing(stale):
        unreal.EditorAssetLibrary.delete_directory(stale)
for figure in ("male", "female"):
    for lod in ("low", "mid", "high"):
        name = "rider_%s_%s" % (figure, lod)
        path = os.path.join(RIDER_DIR, name + ".glb")
        if os.path.exists(path):
            if not missing("/Game/Rider/" + name):
                unreal.EditorAssetLibrary.delete_directory("/Game/Rider/" + name)
            unreal.log("WL import " + name)
            import_files([path], "/Game/Rider")

# Own rider textures (make_rider_textures.py): cloth weave, jersey print, skin pores. Imported again so
# a changed tile takes effect; M_Jersey and M_RiderSkin sample them. The settings are set here because
# every import resets them to sRGB and default compression, and a normal map without the normal
# compression makes the material fall back to the grey default.
RIDER_TEX = os.path.join(RAW, "Rider", "Textures")
if os.path.isdir(RIDER_TEX):
    tiles = [os.path.join(RIDER_TEX, n) for n in sorted(os.listdir(RIDER_TEX)) if n.lower().endswith(".png")]
    import_files(tiles, "/Game/Rider/Textures")
    for tile in tiles:
        path = "/Game/Rider/Textures/" + os.path.splitext(os.path.basename(tile))[0]
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            tex = unreal.load_asset(path)
            normal = path.endswith("_N")
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings",
                                    unreal.TextureCompressionSettings.TC_NORMALMAP if normal
                                    else unreal.TextureCompressionSettings.TC_DEFAULT)
            unreal.EditorAssetLibrary.save_asset(path)

# Figures (Quaternius, CC0): only the poses spectators and passers-by need
PEOPLE = ["Male_Standing", "Female_Standing", "Male_Standing_Waving", "Male_Standing_Hips", "Female_Standing_Hips",
          "Female_LookingUp", "Male_LookingUp", "Male_Walking", "Female_Walking", "Male_Running", "Female_Running"]
PEOPLE_SRC = os.path.join(RAW, "Quaternius", "BackgroundPosedHumans", "Posed Background Characters by @Quaternius")
for pose in PEOPLE:
    sex = "Male" if pose.startswith("Male") else "Female"
    fbx = os.path.join(PEOPLE_SRC, sex, sex + " Poses", "FBX", pose + ".fbx")
    if os.path.exists(fbx) and not unreal.EditorAssetLibrary.does_asset_exist("/Game/Quaternius/People/" + pose):
        unreal.log("WL import %s" % pose)
        import_files([fbx], "/Game/Quaternius/People")

# Own street figures (make_people_models.py, 42.1): spectators and passers-by from the rider's base meshes,
# one static mesh per figure, pose and level in /Game/People. The near file is the asset, the far one its
# LOD1, switched by screen size: threshold 1.8 * radius at 20 m against the engine's 2.1 projection factor
# (the bikes' value), so the far level takes over at about 23 m. That only counts where Nanite does not render: the
# importer builds these meshes as Nanite, which picks its own detail and ignores LOD1. Every file
# is deleted and imported fresh so a changed slot order takes effect. Slots are Person_Skin, Person_Shirt,
# Person_Trousers, Person_Shoes, Person_Hair, Person_Eye, Person_Iris and Person_Cap; WLRoadLife dresses them
# by slot order, the iris keeps its base colour and the cap slot carries the three head shapes of 46.4.
PEOPLE_DIR = os.path.join(RAW, "Models", "People")
PEOPLE_LODS = "/Game/People/_Lods"
people_meshes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
for name in sorted(os.listdir(PEOPLE_DIR)) if os.path.isdir(PEOPLE_DIR) else []:
    stem = os.path.splitext(name)[0]
    if not name.lower().endswith("_near.glb"):
        continue
    if not missing("/Game/People/" + stem):
        unreal.EditorAssetLibrary.delete_directory("/Game/People/" + stem)
    unreal.log("WL import " + stem)
    import_files([os.path.join(PEOPLE_DIR, name)], "/Game/People")
    mesh = unreal.load_asset("/Game/People/%s/StaticMeshes/%s" % (stem, stem))
    far = stem[:-len("_near")] + "_far"
    if mesh and os.path.exists(os.path.join(PEOPLE_DIR, far + ".glb")):
        import_files([os.path.join(PEOPLE_DIR, far + ".glb")], PEOPLE_LODS)
        source = unreal.load_asset("%s/%s/StaticMeshes/%s" % (PEOPLE_LODS, far, far))
        for slot, entry in enumerate(source.static_materials):
            own = mesh.get_material_index(entry.material_slot_name)
            if own >= 0:
                source.set_material(slot, mesh.get_material(own))
            else:
                # otherwise the temporary material stays on the LOD and dangles once _Lods is deleted
                unreal.log_error("WL people %s: LOD slot %s missing on the near mesh"
                                 % (stem, entry.material_slot_name))
        if people_meshes.set_lod_from_static_mesh(mesh, 1, source, 0, True) != 1:
            unreal.log_error("WL people LOD of %s not set" % stem)
        radius = mesh.get_bounds().sphere_radius
        people_meshes.set_lod_screen_sizes(mesh, [1.0, 1.8 * radius / 2000.0])
        unreal.EditorAssetLibrary.save_loaded_asset(mesh)
        unreal.log("WL people LODs %s: radius %.0f cm" % (stem, radius))
if not missing(PEOPLE_LODS):
    unreal.EditorAssetLibrary.delete_directory(PEOPLE_LODS)

# Skinned street figures (make_people_models.py --anim, 46.1): the near figure kept with its rig and sixteen
# 4 s loops (46.1, 96.1, 96.2, 96.3, 110.1), which the importer turns into one AnimSequence each. Only the figures around the rider
# play them (46.2); the crowd elsewhere stays the baked poses above. Deleted and imported fresh, as for the rider.
# The loop names are the Blender actions' (make_people_models.py ANIMS).
PEOPLE_ANIMS = ("wave", "cheer", "clap", "talk", "walk", "hold", "point", "fistpump", "bounce", "idle", "peer",
                "signup", "cheer2", "photo", "dance", "laugh")  # 96.3, 110.1
for name in sorted(os.listdir(PEOPLE_DIR)) if os.path.isdir(PEOPLE_DIR) else []:
    stem = os.path.splitext(name)[0]
    if not name.lower().endswith("_anim.glb"):
        continue
    if not missing("/Game/People/" + stem):
        unreal.EditorAssetLibrary.delete_directory("/Game/People/" + stem)
    unreal.log("WL import " + stem)
    import_files([os.path.join(PEOPLE_DIR, name)], "/Game/People")
    # The importer glues mesh and animation names together (people_male_animcheer), so each loop gets its
    # underscore back before the count is checked.
    loops = []
    for path in unreal.EditorAssetLibrary.list_assets("/Game/People/" + stem, recursive=True):
        package = path.split(".", 1)[0]  # list_assets yields object paths, the renamer wants the package
        # Longest first: with a shorter name that is a suffix of a longer one, the shorter would claim the
        # longer's package and the rename would corrupt the name
        for loop in sorted(PEOPLE_ANIMS, key=len, reverse=True):
            if package.endswith(loop) and not package.endswith("_" + loop):
                target = package[:-len(loop)] + "_" + loop
                if not unreal.EditorAssetLibrary.rename_asset(package, target):
                    unreal.log_error("WL people %s: renaming %s failed" % (stem, package))
                    continue
                package = target
        if package.endswith(tuple("_" + loop for loop in PEOPLE_ANIMS)):
            loops.append(package.rsplit("/", 1)[-1])
    loops.sort()
    if len(loops) != len(PEOPLE_ANIMS):
        unreal.log_error("WL people %s: %d animations instead of %d: %s"
                         % (stem, len(loops), len(PEOPLE_ANIMS), loops))
    else:
        unreal.log("WL people anim %s: %s" % (stem, loops))

# 87.10, 110.1: the Sketchfab and Rocketbox street figures (make_sketchfab_people.py, make_rocketbox_people.py) come
# through the two loops above like the own ones. A figure whose file went away must not linger in /Game (AddSpectators
# would keep its set),
# and their slots name textures in /Game/People/Textures, imported into an empty folder as for the cars.
for folder in unreal.EditorAssetLibrary.list_assets("/Game/People", recursive=False, include_folder=True):
    stem = folder.rstrip("/").rsplit("/", 1)[-1]
    if stem.startswith(("people_sf_", "people_rb_")) and not os.path.exists(os.path.join(PEOPLE_DIR, stem + ".glb")):
        unreal.log("WL import: removing stale " + stem)
        unreal.EditorAssetLibrary.delete_directory("/Game/People/" + stem)
if not missing("/Game/People/Textures"):
    unreal.EditorAssetLibrary.delete_directory("/Game/People/Textures")
PEOPLE_TEX = os.path.join(PEOPLE_DIR, "Textures")
if os.path.isdir(PEOPLE_TEX):
    import_files([os.path.join(PEOPLE_TEX, n) for n in sorted(os.listdir(PEOPLE_TEX))
                  if n.lower().endswith((".png", ".jpeg", ".jpg"))], "/Game/People/Textures")
    # Most packs colour by a palette of a few pixels: mip maps and filtering would blend the swatches of shirt,
    # skin and trousers into each other, so a small texture is kept exact (unfiltered, no mips, uncompressed)
    for path in unreal.EditorAssetLibrary.list_assets("/Game/People/Textures", recursive=False):
        tex = unreal.load_asset(path.split(".", 1)[0])
        if isinstance(tex, unreal.Texture2D) and max(tex.blueprint_get_size_x(), tex.blueprint_get_size_y()) <= 64:
            tex.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
            tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
            unreal.EditorAssetLibrary.save_loaded_asset(tex)
            unreal.log("WL people texture %s: palette, kept exact" % tex.get_name())
        elif isinstance(tex, unreal.Texture2D) and tex.get_name().startswith("T_RB_"):
            # 110.1: the Rocketbox normal maps are OpenGL style (green up), Unreal wants green down
            if tex.get_name().endswith("_N"):
                tex.set_editor_property("srgb", False)
                tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
                tex.set_editor_property("flip_green_channel", True)
                unreal.EditorAssetLibrary.save_loaded_asset(tex)
            elif tex.get_name().endswith("_opacity"):
                # Averaged alpha falls under M_PersonHair's clip value in the small mips: distant hair would go bald
                tex.set_editor_property("do_scale_mips_for_alpha_coverage", True)
                tex.set_editor_property("alpha_coverage_thresholds", unreal.Vector4(0.0, 0.0, 0.0, 0.4))
                unreal.EditorAssetLibrary.save_loaded_asset(tex)

registry = unreal.AssetRegistryHelpers.get_asset_registry()

for data in registry.get_assets_by_path("/Game/Rider", recursive=True):
    unreal.log("WL rider asset %s (%s)" % (data.package_name, data.asset_class_path.asset_name))

# Print sizes so the scaling in build_maps.py fits
for data in registry.get_assets_by_path("/Game/PolyHaven/Models", recursive=True):
    if str(data.asset_class_path.asset_name) != "StaticMesh":
        continue
    mesh = unreal.load_asset(str(data.package_name))
    ext = mesh.get_bounds().box_extent
    unreal.log("WL mesh %s size_cm=%.0fx%.0fx%.0f" % (data.package_name, ext.x * 2, ext.y * 2, ext.z * 2))

unreal.WLPipeline.finish_all_compilation()  # wait for mesh builds, otherwise the game builds them at startup
unreal.log("WL assets done")  # 92.10: build_all.sh checks this marker instead of trusting the exit code
unreal.SystemLibrary.quit_editor()
