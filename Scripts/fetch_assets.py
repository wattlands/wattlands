"""Downloads the CC0 textures and models for the realistic routes into RawAssets.

Sources: Poly Haven (polyhaven.com) and ambientCG (ambientcg.com), both CC0.
Existing files are skipped. Usage: python3 Scripts/fetch_assets.py
"""
import io
import json
import os
import shutil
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
]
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
    "outdoor_table_chair_set_01", "street_lamp_02", "concrete_road_barrier",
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
]
# Building facades from ambientCG (day view)
FACADES = ["Facade001", "Facade005", "Facade006"]  # 87.1: the stone ones gave way to make_city_buildings.py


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


def fetch_texture(asset_id):
    info = files(asset_id)
    for key in ("Diffuse", "nor_gl", "arm"):
        url = info[key]["2k"]["jpg"]["url"]
        save(url, os.path.join(ROOT, "PolyHaven", "Textures", asset_id, os.path.basename(url)))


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


def fetch_facade(asset_id):
    folder = os.path.join(ROOT, "AmbientCG", asset_id)
    if os.path.isdir(folder):
        return

    def fill(tmp):
        data = get("https://ambientcg.com/get?file=%s_2K-JPG.zip" % asset_id)
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for name in z.namelist():
                # only the maps the material needs
                if name.endswith(("_Color.jpg", "_NormalGL.jpg", "_Roughness.jpg", "_Metalness.jpg")) and "/" not in name:
                    with open(os.path.join(tmp, name), "wb") as f:
                        f.write(z.read(name))

    populate(folder, fill)
    print("  ", asset_id)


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


def main():
    for kind, ids, fn in (("Textures", TEXTURES, fetch_texture), ("Models", MODELS, fetch_model),
                          ("Facades", FACADES, fetch_facade)):
        print(kind)
        for asset_id in ids:
            fn(asset_id)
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
