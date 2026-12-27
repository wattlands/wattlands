"""Downloads the CC0 textures and models for the realistic routes into RawAssets.

Sources: Poly Haven (polyhaven.com) and ambientCG (ambientcg.com), both CC0.
Existing files are skipped. Usage: python3 Scripts/fetch_assets.py
"""
import io
import json
import os
import shutil
import subprocess
import sys
import urllib.request
import zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "RawAssets")

# Ground, rock, road (2k, PBR: color, normal, AO/roughness/metal)
TEXTURES = [
    "forrest_ground_01", "leafy_grass", "rocky_terrain_02",
    "asphalt_02", "concrete_pavement", "aerial_grass_rock",
    "red_laterite_soil_stones",  # forest path in the jungle
    "snow_02",  # snow on the alpine peaks
    "coast_sand_01", "painted_plaster_wall",  # coast: beach, houses
    "mossy_sandstone",  # temple ruin in the jungle
    # 71.1 Dolomites: porphyry gravel for the verge, larch planks, plastered walls and stone slabs
    "gravel_road", "brown_planks_04", "plastered_wall_03", "cobblestone_pavement",
    "asphalt_track",  # 91.1 darker fresh asphalt, mixed into asphalt_02 in large patches
    # 104 island coast (Docs/assets-quellen.md 5a): beaches (sand, wet fringe, shells, pebble cove), pier decks,
    # quay and mole stone, promenade and village paving, roofs and plaster, palm bark for the self-built palms
    "coast_sand_02", "coast_sand_03", "coast_sand_05", "damp_beach_sand", "damp_sand", "shell_floor_01",
    "clean_pebbles", "large_pebbles", "pebbles", "low_tide_rocks",
    "wood_floor_deck", "weathered_planks", "seaworn_sandstone_brick", "seaworn_stone_tiles", "large_sandstone_blocks",
    "herringbone_pavement", "patterned_terracotta_tiling", "terracotta_floor_tiles", "cobblestone_floor_05",
    "clay_roof_tiles", "roof_tiles", "white_stucco", "white_plaster_rough_01", "palm_tree_bark",
    "farm_soil", "clay_plaster", "thatch_roof_angled",  # 121 Villages: ploughed fields, clay huts and their roofs
]
# 119.1 Jungle: dark leaf litter and wet earth with moss. At 1K to save package size (400 px/m at their 2.5 m tile); the files
# keep the name _2k, because import and ph() expect that suffix
# 123.2 Desert: layered sandstone and the cracked mud of the salt pan
TEXTURES_1K = ["forest_leaves_03", "brown_mud_leaves_01", "cliff_side", "mud_cracked_dry_03"]
# glTF with 1k textures; most are high-res and go through Nanite
MODELS = [
    # Jungle
    "island_tree_01", "island_tree_02", "island_tree_03",
    "calathea_orbifolia_01", "anthurium_botany_01", "fern_02", "shrub_02",
    "grass_medium_02", "rock_moss_set_01", "rock_moss_set_02", "boulder_01",
    "root_cluster_01", "dead_tree_trunk", "tree_stump_01", "mountainside",
    # City
    "jacaranda_tree", "tree_small_02", "street_lamp_01", "fire_hydrant", "planter_box_01",
    "dutch_ship_medium", "painted_wooden_bench",
    # 78.1 City: street furniture and everyday clutter — bins, benches, planters, café tables, a second lamp,
    # a roadworks barrier with a chainlink fence, covered cars, rubbish bags and crates
    "metal_trash_can", "modular_street_seating", "planter_box_02", "planter_box_03",
    "outdoor_table_chair_set_01", "concrete_road_barrier",
    "modular_chainlink_fence", "covered_car", "trashbag", "plastic_crate_01",
    # Alps: coniferous forest
    "fir_tree_01", "pine_tree_01", "fir_sapling", "pine_sapling_medium",
    # 70.7 Alps, Stelvio and Sella: the bare rock of the Dolomites, as walls above the road and as outcrops
    # beside it, plus the meadow of the verge. Poly Haven has no larch, so the conifers stay the tree of the
    # slopes; the plants are photoreal ground cover (Namaqualand and verdant trail, CC0) rather than alpine
    # species — at road distance they read as the flowers and weeds of a mountain verge
    "rock_face_01", "rock_face_02", "namaqualand_cliff_01",
    "namaqualand_boulders_01", "namaqualand_rocks_01", "namaqualand_stones_01", "rock_07", "rock_09",
    "weed_plant_02", "shrub_03", "shrub_04", "dandelion_01", "grass_medium_01",
    "dry_branches_medium_01",
    # 87.1 City: modular facade kits on a 3 m grid; make_city_buildings.py assembles whole blocks from them
    "modular_urban_apartments_facade", "modular_factory_facade",
    # 87.3 Desert: Karoo semi-desert instead of jungle boulders and pine stumps — quiver trees, sandstone
    # boulders, dry rooibos and succulent ground cover
    "quiver_tree_01", "quiver_tree_02",
    "namaqualand_boulder_02", "namaqualand_boulder_03", "namaqualand_boulder_05", "namaqualand_boulder_06",
    "wild_rooibos_bush", "cheiridopsis_succulent",
    # 87.4 small parts: manhole covers (City, Neon), the fountain statue (City), channel buoys (Coast)
    "water_manhole_cover", "gothic_statue", "lateral_sea_marker",
    # 87.5 country decor: power poles and street cabinets (Villages, Alps), regolith rocks (Station outposts)
    "modular_electricity_poles", "utility_box_01", "utility_box_02",
    "moon_rock_01", "moon_rock_02", "moon_rock_03", "moon_rock_04", "moon_rock_05", "moon_rock_06", "moon_rock_07",
    # 104 island coast: cliffs of the capes and islands, surf rocks and shore lines, the wooden pier, ships out at
    # sea, harbour clutter (buoys, crates, barrels), ice plant for the coastal maquis
    "coastal_cliff_01", "coastal_cliff_02", "coastal_cliff_04",
    "coast_rocks_01", "coast_rocks_02", "coast_rocks_03", "coast_rocks_05",
    "coast_land_rocks_02", "coast_land_rocks_03", "coast_land_rocks_04", "coast_line_01", "coast_line_02",
    "sand_rocks_small_01", "modular_wooden_pier", "dutch_ship_large_01", "dutch_ship_large_02", "ship_pinnace",
    "ocean_buoy", "lifebuoy", "wooden_crate_01", "wooden_crate_02", "wooden_barrels_01", "plastic_crate_02",
    "Barrel_01", "wine_barrel_01", "crystalline_iceplant",
]
# Building facades from ambientCG (day view)
# 87.1: no stone houses, make_city_buildings.py has those; 113.4: the three brick ones are back for the stepped towers
FACADES = ["Facade001", "Facade005", "Facade006", "Facade018A", "Facade019A", "Facade020A"]
# 117.2 Neon: two facades with an emission map (the lit rooms), 1K for the size of the package
NIGHT_FACADES = ["Facade017", "Facade025B"]
# 104 island coast: roof tiles and plaster for the villages, fishing nets and ropes (with opacity), vine leaves
# for the self-built vineyard rows
COAST_MATERIALS = ["RoofingTiles013A", "PaintedPlaster015", "Net001A", "Net002A", "Rope001", "Rope003",
                   "LeafSet017", "LeafSet029"]
# 118.1 Ice: bright soft snow without scratches, and dark lake ice with white cracks (1K, to save package size)
PACKED = [("Snow010A", "snow_010a", "2K"), ("Ice003", "ice_003", "1K")]


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": "Wattlands-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


def save(url, path):
    if os.path.exists(path):
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    data = get(url)
    with open(path + ".part", "wb") as f:
        f.write(data)
    os.replace(path + ".part", path)
    print("  ", os.path.relpath(path, ROOT), len(data) // 1000, "kB")


def populate(folder, fill):
    """92.10: build the folder under .tmp and rename it when complete. An interrupted download used to leave
    a half-full folder behind, and every later run took that for done and imported the truncated file."""
    if os.path.isdir(folder):
        return
    if os.path.exists(folder):
        os.remove(folder)  # a stray file where the folder belongs would make the rename fail
    tmp = folder + ".tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp, exist_ok=True)
    try:
        fill(tmp)
    except BaseException:
        shutil.rmtree(tmp, ignore_errors=True)
        raise
    shutil.rmtree(folder, ignore_errors=True)
    os.replace(tmp, folder)


def files(asset_id):
    return json.loads(get("https://api.polyhaven.com/files/" + asset_id))


def fetch_texture(asset_id, res="2k"):
    info = files(asset_id)
    for key in ("Diffuse", "nor_gl", "arm"):
        url = info[key][res]["jpg"]["url"]
        name = os.path.basename(url).replace("_%s." % res, "_2k.")
        save(url, os.path.join(ROOT, "PolyHaven", "Textures", asset_id, name))


def fetch_model(asset_id):
    gltf = files(asset_id)["gltf"]["1k"]["gltf"]
    folder = os.path.join(ROOT, "PolyHaven", "Models", asset_id)
    for rel, entry in gltf["include"].items():
        path = os.path.normpath(os.path.join(folder, rel))
        # Paths come from the API response: never write outside the model folder
        if not path.startswith(os.path.normpath(folder) + os.sep):
            raise SystemExit("unexpected path in %s: %s" % (asset_id, rel))
        save(entry["url"], path)
    save(gltf["url"], os.path.join(folder, asset_id + ".gltf"))


def fetch_facade(asset_id, size="2K"):
    folder = os.path.join(ROOT, "AmbientCG", asset_id)
    if os.path.isdir(folder):
        return

    def fill(tmp):
        data = get("https://ambientcg.com/get?file=%s_%s-JPG.zip" % (asset_id, size))
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for name in z.namelist():
                # only the maps the material needs
                if name.endswith(("_Color.jpg", "_NormalGL.jpg", "_Roughness.jpg", "_Metalness.jpg", "_Opacity.jpg", "_Emission.jpg")) \
                        and "/" not in name:
                    with open(os.path.join(tmp, name), "wb") as f:
                        f.write(z.read(name))

    populate(folder, fill)
    print("  ", asset_id)


def fetch_packed(asset_id, target, res):
    """118.1: an ambientCG surface laid out like a Poly Haven texture (colour, OpenGL normal, packed AO/roughness),
    so import_assets.py, ph() and fix_textures() take it as one. The names always end in _2k, because ph() expects
    that suffix; the files hold the resolution res."""
    folder = os.path.join(ROOT, "PolyHaven", "Textures", target)
    if os.path.isdir(folder):
        return

    def fill(tmp):
        from PIL import Image
        with zipfile.ZipFile(io.BytesIO(get("https://ambientcg.com/get?file=%s_%s-JPG.zip" % (asset_id, res)))) as z:
            def load(kind):
                return z.read("%s_%s-JPG_%s.jpg" % (asset_id, res, kind))
            for kind, suffix in (("Color", "diff"), ("NormalGL", "nor_gl")):
                with open(os.path.join(tmp, "%s_%s_2k.jpg" % (target, suffix)), "wb") as f:
                    f.write(load(kind))
            rough = Image.open(io.BytesIO(load("Roughness"))).convert("L")
            # not every surface ships an occlusion map; white = nothing occluded
            has_ao = "%s_%s-JPG_AmbientOcclusion.jpg" % (asset_id, res) in z.namelist()
            occlusion = (Image.open(io.BytesIO(load("AmbientOcclusion"))).convert("L") if has_ao
                         else Image.new("L", rough.size, 255))
            Image.merge("RGB", (occlusion, rough, Image.new("L", rough.size, 0))).save(
                os.path.join(tmp, target + "_arm_2k.jpg"), quality=92)

    populate(folder, fill)
    print("  ", target)


def unzip(data, folder, extensions):
    """Unpacks the files with these extensions; no absolute paths or paths leading out of the folder."""
    os.makedirs(folder, exist_ok=True)
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for name in z.namelist():
            path = os.path.normpath(os.path.join(folder, name))
            if not path.startswith(os.path.normpath(folder) + os.sep):
                raise SystemExit("unexpected path in archive: %s" % name)
            if name.endswith(extensions):
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as f:
                    f.write(z.read(name))


def fetch_people():
    """Quaternius "Posed Background Characters" (CC0, OpenGameArt): 20 figures in frozen poses and 8 hairstyles,
    as OBJ and FBX."""
    folder = os.path.join(ROOT, "Quaternius", "BackgroundPosedHumans")
    if os.path.isdir(folder):
        return

    def fill(tmp):
        unzip(get("https://opengameart.org/sites/default/files/Posed%20Background%20Characters%20by%20%40Quaternius.zip"),
              tmp, (".fbx", ".obj", ".mtl", ".blend", ".png", ".txt"))

    populate(folder, fill)
    print("   BackgroundPosedHumans")


def fetch_vehicles():
    """rgsdev "Free Low Poly Vehicles Pack" (CC0, OpenGameArt): cars, van and bus as FBX with one material per
    color; make_car_models.py turns them into the GLBs the city traffic uses."""
    folder = os.path.join(ROOT, "Vehicles")
    if os.path.isdir(folder):
        return

    def fill(tmp):
        unzip(get("https://opengameart.org/sites/default/files/free_low_poly_vehicles_pack_by_rgsdev.zip"),
              tmp, (".fbx", ".txt"))

    populate(folder, fill)
    print("   Free Low Poly Vehicles Pack")


def fetch_palms():
    """Nobiax "Free Palm Treez" (CC0, OpenGameArt): five palms as OBJ with a 2 048 diffuse map. The pack is a
    7z archive, so it is unpacked with bsdtar; make_palm_models.py turns the OBJs into GLBs and the map into one
    shared 1K PNG."""
    folder = os.path.join(ROOT, "Palms")
    # The map is regenerated whenever it is missing: a run that died before Pillow, or a changed brightening,
    # must not leave a "finished" pack behind (92.10)
    if os.path.isdir(os.path.join(folder, "pack")) and os.path.exists(os.path.join(folder, "diffuse.png")):
        return
    tmp = folder + ".tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    archive = os.path.join(tmp, "palms.7z")
    with open(archive, "wb") as f:
        f.write(get("https://opengameart.org/sites/default/files/PACK%20V3_0.7z"))
    try:
        subprocess.run(["bsdtar", "-xf", archive, "-C", tmp], check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        print("   palms: cannot unpack %s (%s)" % (archive, error))
        shutil.rmtree(tmp, ignore_errors=True)
        return
    for name in os.listdir(tmp):
        if name.endswith((".obj", ".FBX", ".tga", ".txt", ".jpg")):
            os.makedirs(os.path.join(folder, "pack"), exist_ok=True)
            shutil.move(os.path.join(tmp, name), os.path.join(folder, "pack", name))
    shutil.rmtree(tmp, ignore_errors=True)
    # One 1K map for all five palms: the 2 048 TGA is 16 MB, the GLBs would carry it five times
    try:
        from PIL import Image
        from PIL import ImageEnhance
        with Image.open(os.path.join(folder, "pack", "diffuse.tga")) as img:
            # RGBA: the map's alpha is the frond mask, a drop makes every leaf an opaque dark blade. 1.35x:
            # the 2012 map is much darker than the scanned plants around it
            rgba = img.convert("RGBA")
            bright = ImageEnhance.Brightness(rgba).enhance(1.35)
            bright.resize((1024, 1024), Image.LANCZOS).save(os.path.join(folder, "diffuse.png"))
    except Exception as error:  # PIL missing or a broken map: the Blender step reports the missing file
        print("   palms: cannot write the 1K map (%s)" % error)
    print("   Free Palm Treez")


def fetch_camel():
    """123.2: dromedary "Camel" by Google (Poly), CC BY 3.0, https://poly.pizza/m/1IBKBalN1yt; make_desert_models.py
    paints and saddles it."""
    save("https://static.poly.pizza/c1691792-49e5-40e9-ab20-adb19d875401.glb", os.path.join(ROOT, "PolyPizza", "camel", "camel.glb"))


def fetch_planet():
    """124: the planet below the space station, NASA Blue Marble Next Generation, December (NASA Earth Observatory,
    public domain; https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/). Without it
    make_space_textures.py draws a planet of its own."""
    name = "world.topo.bathy.200412.3x5400x2700.jpg"
    try:
        save("https://assets.science.nasa.gov/content/dam/science/esd/eo/images/bmng/bmng-topography-bathymetry/december/" + name,
             os.path.join(ROOT, "Space", "src", name))
    except OSError as error:
        print("   WARNING: no NASA picture of the planet, a drawn one takes its place:", error)


def main():
    fetch_palms()
    fetch_camel()
    print("Planet")
    fetch_planet()
    for kind, ids, fn in (("Textures", TEXTURES, fetch_texture), ("Textures 1K", TEXTURES_1K, lambda asset_id: fetch_texture(asset_id, "1k")),
                          ("Models", MODELS, fetch_model),
                          ("Facades", FACADES, fetch_facade), ("Night facades", NIGHT_FACADES, lambda n: fetch_facade(n, "1K")), ("Coast materials", COAST_MATERIALS, fetch_facade)):
        print(kind)
        for asset_id in ids:
            fn(asset_id)
    print("Packed surfaces")
    for entry in PACKED:
        fetch_packed(*entry)
    print("Figures")
    fetch_people()
    print("Vehicles")
    fetch_vehicles()
    # 78.1: kits (bins, benches, café sets, covered cars) are many parts the scatter cannot assemble on its own;
    # merge_gltf_parts.py bakes the wanted ones into one file per model for import_assets.py
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import merge_gltf_parts

    print("Merged parts")
    merge_gltf_parts.main([])
    # 87.1: whole city blocks assembled from the two facade kits, imported the same way as the merged parts
    import make_city_buildings

    print("City buildings")
    make_city_buildings.main([])


if __name__ == "__main__":
    main()
