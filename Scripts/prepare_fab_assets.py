"""Prepares the Megascans/Fab downloads under RawAssets/Fab (decals, 94.2) and RawAssets/FabPlants (plants, 94.5)
for import_assets.py.

What to download (Fab, free for now, Fab Standard License): decals of the categories „Concrete Damage“,
„Asphalt Damage“, „Graffiti“, „Road Lines“, „Manhole Covers“, „Stains“, „Snow“ — 2K or 4K, file type PNG or TGA.
Put the ZIP as Fab downloads it into RawAssets/Fab/, or unpack it there into its own folder. Both work:
an archive is unpacked here into a folder of the same name, an existing folder is only read.

Expected maps per decal, any of the two naming schemes Megascans and Unreal use:
  <name>_BaseColor.png / <name>_Albedo.png   (colour, alpha optional)
  <name>_Normal.png                          (normal map, OpenGL, flips in setup_materials)
  <name>_Roughness.png
  <name>_Opacity.png / <name>_Alpha.png     (optional: without it the base colour's alpha is used)
Ignored on purpose: _AO, _Displacement, _Metalness, _Cavity, _Bump, and the .uasset variant of a download.

94.4: Fab's current download (glTF, "ue_mid") packs the maps instead, under Textures/:
  T_<id>_2K_B-O.png   base colour, opacity in its alpha
  T_<id>_2K_N.png     normal map, OpenGL like every glTF (a curl test over the decal agrees)
  T_<id>_2K_ORM.png   occlusion/roughness/metalness; its green channel is written out as <name>_Roughness.png
The glTF, .bin and .json next to them are not used.

Result: RawAssets/Fab/fab.json — one entry per decal with the file names the importer and the material
setup need. Usage: python3 Scripts/prepare_fab_assets.py
"""
import json
import os
import re
import shutil
import sys
import zipfile
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FAB = os.path.join(ROOT, "RawAssets", "Fab")
MANIFEST = os.path.join(FAB, "fab.json")
PLANTS = os.path.join(ROOT, "RawAssets", "FabPlants")

BASE = ("basecolor", "albedo", "diffuse")
NORMAL = ("normal", "nor")
ROUGH = ("roughness", "rough")
OPACITY = ("opacity", "alpha")
# 94.4: Fab's packed glTF maps; only matched after an underscore, a bare "n" or "b-o" would hit any name
PACKED = {"b-o": "base", "n": "normal", "orm": "orm"}


def kind_of(name):
    """Which map a file is, from its name — Megascans uses `_Albedo`, Unreal `_BaseColor`, both often with a
    resolution suffix (`_2K`); normal maps appear as `_Normal`, `_NormalGL` and `_nor_gl`."""
    stem = os.path.splitext(name)[0].lower()
    stem = re.sub(r"_(1|2|4|8)k$", "", stem)
    stem = stem.replace("nor_gl", "normal").replace("norgl", "normal").replace("normalgl", "normal")
    for keys, kind in ((BASE, "base"), (NORMAL, "normal"), (ROUGH, "rough"), (OPACITY, "opacity")):
        if any(stem.endswith("_" + k) or stem.endswith(k) for k in keys):
            return kind
    suffix = stem.rsplit("_", 1)[-1]
    return PACKED.get(suffix) if "_" in stem else None


def unzip_all():
    os.makedirs(FAB, exist_ok=True)   # build_all.sh calls this in every fresh checkout, with or without Fab
    for name in sorted(os.listdir(FAB)):
        path = os.path.join(FAB, name)
        if not zipfile.is_zipfile(path):
            continue
        target = os.path.join(FAB, os.path.splitext(name)[0])
        if os.path.isdir(target):
            continue           # already unpacked once
        os.makedirs(target, exist_ok=True)
        with zipfile.ZipFile(path) as archive:
            for member in archive.namelist():        # flat: Megascans zips nest by resolution
                if member.endswith("/") or ".." in member:
                    continue
                with archive.open(member) as src:
                    out = os.path.join(target, os.path.basename(member))
                    if os.path.exists(out):
                        # Two decals or two resolutions in one archive would otherwise mix into one entry
                        print("WL fab: %s already exists, second copy ignored (%s)" % (os.path.basename(out), name))
                        continue
                    with open(out, "wb") as dst:
                        dst.write(src.read())
        print("WL fab: unpacked %s -> %s" % (name, os.path.basename(target)))


def unzip_plants(plants=PLANTS):
    """94.5: the Megascans plants in RawAssets/FabPlants keep their folders when unpacked — the glTF without
    Unreal's own material setup (standard/<id>_tier_2_nonUE.gltf: masked, base colour with alpha) points into
    ../Textures. Unpacked into <name> without the "_ue_mid" suffix; anything else (no such glTF) is reported."""
    found = []
    for name in sorted(os.listdir(plants)) if os.path.isdir(plants) else []:
        path = os.path.join(plants, name)
        if not zipfile.is_zipfile(path):
            continue
        stem = re.sub(r"_ue_(low|mid|high)$", "", os.path.splitext(name)[0])
        with zipfile.ZipFile(path) as archive:
            members = [m for m in archive.namelist() if not m.endswith("/")]
            if not any(re.fullmatch(r"standard/[^/]+_nonUE\.gltf", m) for m in members):
                print("WL fab plants: %s is no Megascans plant (no standard/*_nonUE.gltf), skipped" % name)
                continue
            if not re.fullmatch(r"[A-Za-z0-9_]+", stem):
                print("WL fab plants: %s skipped: only letters, digits and _ allowed in the name" % name)
                continue
            target = os.path.join(plants, stem)
            if not os.path.isdir(target):
                # Into a side folder first: a run broken off halfway must not leave a folder that counts as unpacked
                partial = target + ".part"
                shutil.rmtree(partial, ignore_errors=True)
                for member in members:
                    if member.startswith("/") or ".." in member.split("/"):
                        continue
                    out = os.path.join(partial, *member.split("/"))
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    with archive.open(member) as src, open(out, "wb") as dst:
                        dst.write(src.read())
                os.rename(partial, target)
                print("WL fab plants: unpacked %s -> %s" % (name, stem))
            found.append(stem)
    print("WL fab plants: %d plant(s) in %s" % (len(found), plants))
    return found


def alpha_of(path):
    try:
        with Image.open(path) as image:
            if image.mode in ("RGBA", "LA", "P") or "transparency" in image.info:
                return image.convert("RGBA").getchannel("A").getextrema()[0] < 255
    except Exception:
        return False
    return False


def write_opacity(folder, base, target):
    """Decals need an opacity map; Megascans often keeps it in the base colour's alpha channel."""
    with Image.open(base) as image:
        image.convert("RGBA").getchannel("A").save(target)
    return True


# 105.4: Megascans surfaces for the terrain, from the zips as Fab ships them into RawAssets/Fab_incoming. The ground
# material reads Poly Haven's layout (<id>_diff/_nor_gl/_arm_2k.jpg), so they are written that way under
# RawAssets/PolyHaven/Textures/<id>; the fab_ prefix keeps the licence visible (Fab Standard, not CC0).
# ARM packs AO, roughness and metalness (none) like Poly Haven's; the Megascans normal is OpenGL already.
INCOMING = os.path.join(ROOT, "RawAssets", "Fab_incoming")
SURFACE_TEXTURES = os.path.join(ROOT, "RawAssets", "PolyHaven", "Textures")
SURFACES = {
    "fab_thai_beach_sand": "thai_rippled_beach_sand_vb1kedrg_2k.zip",
}


# 105.5: the model downloads of the holiday coast, unpacked into RawAssets/FabModels/<folder> for
# make_fab_models.py; a zip nested under source/ (Sketchfab ships the FBX that way) goes to source/inner
MODEL_ROOT = os.path.join(ROOT, "RawAssets", "FabModels")
MODELS = {
    "coconut_palm": "coconut-palm.zip",
    "date_palm": "date-palm.zip",
    "tropical_palm_rkqjj_raw": "tropical_palm_rkqjj_raw.zip",
    "marram_grass_ujbifdsja_raw": "marram_grass_ujbifdsja_raw.zip",
    "thai_beach_rocks_ueopcguga_high": "thai_beach_rocks_ueopcguga_high.zip",
    # 105.6/105.8: the Faro lighthouse and the boats (Sketchfab, CC BY)
    "lighthouse": "lighthouse.zip",
    "yacht": "yacht.zip",
    "speedboat": "speedboat.zip",
}


def unpack_models(incoming=INCOMING, out_root=MODEL_ROOT):
    done = []
    for folder, archive in MODELS.items():
        src = os.path.join(incoming, archive)
        out = os.path.join(out_root, folder)
        if not os.path.isfile(src) or os.path.isdir(out):
            continue
        tmp = out + ".tmp"
        shutil.rmtree(tmp, ignore_errors=True)
        with zipfile.ZipFile(src) as z:
            z.extractall(tmp)  # extractall drops absolute paths and ".." parts
        source = os.path.join(tmp, "source")
        for name in sorted(os.listdir(source)) if os.path.isdir(source) else []:
            if name.lower().endswith(".zip"):
                with zipfile.ZipFile(os.path.join(source, name)) as z:
                    z.extractall(os.path.join(source, "inner"))
        os.replace(tmp, out)
        done.append(folder)
        print("WL fab model: %s -> %s" % (archive, os.path.relpath(out, ROOT)))
    return done


def surfaces(incoming=INCOMING, out_root=SURFACE_TEXTURES):
    done = []
    for asset_id, archive in SURFACES.items():
        src = os.path.join(incoming, archive)
        out = os.path.join(out_root, asset_id)
        if not os.path.isfile(src) or os.path.isdir(out):
            continue
        maps = {}
        with zipfile.ZipFile(src) as z:
            for member in z.namelist():
                stem = os.path.splitext(os.path.basename(member))[0].lower()
                for key in ("basecolor", "normal", "roughness", "ao"):
                    if stem.endswith("_" + key):
                        maps[key] = member
            if not all(k in maps for k in ("basecolor", "normal", "roughness")):
                print("WL fab surface: %s lacks base colour, normal or roughness, skipped" % archive)
                continue
            # 105.4: a crashed run leaves its half-written folder; start it afresh (import_assets.py would
            # take a leftover "<id>.tmp" for a texture of its own)
            tmp = out + ".tmp"
            shutil.rmtree(tmp, ignore_errors=True)
            os.makedirs(tmp)

            def load(key):
                with z.open(maps[key]) as f:
                    return Image.open(f).convert("RGB").resize((2048, 2048))
            load("basecolor").save(os.path.join(tmp, asset_id + "_diff_2k.jpg"), quality=92)
            load("normal").save(os.path.join(tmp, asset_id + "_nor_gl_2k.jpg"), quality=95)
            rough = load("roughness").getchannel("R")
            ao = load("ao").getchannel("R") if "ao" in maps else Image.new("L", rough.size, 255)
            Image.merge("RGB", (ao, rough, Image.new("L", rough.size, 0))).save(
                os.path.join(tmp, asset_id + "_arm_2k.jpg"), quality=95)
        os.replace(tmp, out)
        done.append(asset_id)
        print("WL fab surface: %s -> %s" % (archive, os.path.relpath(out, ROOT)))
    return done


def main():
    unzip_plants()
    unzip_all()
    surfaces()
    unpack_models()
    entries = {}
    for name in sorted(os.listdir(FAB)) if os.path.isdir(FAB) else []:
        folder = os.path.join(FAB, name)
        if not os.path.isdir(folder):
            continue
        if not re.fullmatch(r"[A-Za-z0-9_]+", name):
            print("WL fab: %s skipped: the folder name becomes an Unreal path, only letters, digits and _ allowed" % name)
            continue
        files = []
        for root, _dirs, names in os.walk(folder):     # a manually unpacked folder nests by resolution
            for f in sorted(names):
                if os.path.splitext(f)[1].lower() in (".png", ".jpg", ".jpeg", ".tga"):
                    files.append(os.path.join(root, f))
        maps = {}
        for path in files:
            kind = kind_of(os.path.basename(path))
            if kind and kind not in maps:
                maps[kind] = path
        if "base" not in maps:
            print("WL fab: %s has no base colour, skipped" % name)
            continue
        if "opacity" not in maps:
            target = os.path.join(folder, name + "_opacity.png")
            if alpha_of(maps["base"]) and write_opacity(folder, maps["base"], target):
                maps["opacity"] = target
                print("WL fab: %s opacity written from the base colour's alpha" % name)
            else:
                print("WL fab: %s has no opacity map, skipped (a decal needs one)" % name)
                continue
        orm = maps.pop("orm", None)
        if orm and "rough" not in maps:
            target = os.path.join(folder, name + "_Roughness.png")   # "Roughness" makes fix_textures keep it linear
            with Image.open(orm) as image:
                image.convert("RGB").getchannel("G").save(target)
            maps["rough"] = target
            print("WL fab: %s roughness written from the ORM green channel" % name)
        # Relative, so a hand-unpacked folder that nests by resolution (Foo/2K/…) imports from the right place
        entries[name] = {k: os.path.relpath(v, folder) for k, v in maps.items()}

    with open(MANIFEST, "w") as f:
        json.dump(entries, f, indent=1, sort_keys=True)
    print("WL fab: %d decal(s) in %s" % (len(entries), MANIFEST))


def selftest():
    """The name mapping is the fragile part — every convention Fab/Megascans ship has to land."""
    cases = {
        "T_AsphaltDamage01_BaseColor.png": "base",
        "asphalt_damage_Albedo.jpg": "base",
        "T_Foo_BaseColor_2K.png": "base",
        "T_Foo_Normal.png": "normal",
        "T_Foo_NormalGL.png": "normal",
        "T_Foo_nor_gl.tga": "normal",
        "T_Foo_Normal_4K.png": "normal",
        "T_Foo_Roughness.png": "rough",
        "T_Foo_Opacity.png": "opacity",
        "T_sfkmasg_2K_B-O.png": "base",
        "T_sfkmasg_2K_N.png": "normal",
        "T_sfkmasg_2K_ORM.png": "orm",
        "road_damage_sfkmasg_2k_ue_mid_Roughness.png": "rough",
        "sfkmasg_tier_2.bin": None,
        "N.png": None,
        "T_Foo_Alpha.png": "opacity",
        "AsphaltDamage01_opacity.png": "opacity",
        "readme.txt": None,
        "preview.png": None,
    }
    for name, want in cases.items():
        got = kind_of(name)
        assert got == want, "%s -> %s, expected %s" % (name, got, want)
    print("WL fab selftest: %d names ok" % len(cases))
    # 94.5: plant archives keep their folders, nothing escapes the target, non-Megascans packs are left alone
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        with zipfile.ZipFile(os.path.join(tmp, "poppy_abc_ue_mid.zip"), "w") as z:
            z.writestr("standard/abc_tier_2_nonUE.gltf", "{}")
            z.writestr("Textures/T_abc_2K_B-O.png", "x")
            z.writestr("../escape.txt", "x")
        with zipfile.ZipFile(os.path.join(tmp, "lowpoly_pack.zip"), "w") as z:
            z.writestr("scene.gltf", "{}")
        assert unzip_plants(tmp) == ["poppy_abc"]
        assert os.path.isfile(os.path.join(tmp, "poppy_abc", "standard", "abc_tier_2_nonUE.gltf"))
        assert os.path.isfile(os.path.join(tmp, "poppy_abc", "Textures", "T_abc_2K_B-O.png"))
        assert not os.path.exists(os.path.join(tmp, "escape.txt"))
        assert not os.path.exists(os.path.join(tmp, "lowpoly_pack"))
    print("WL fab selftest: plant unpacking ok")
    # 105.4: a surface zip becomes the three Poly Haven maps, ARM = AO, roughness, no metal
    with tempfile.TemporaryDirectory() as tmp:
        global SURFACES
        saved, SURFACES = SURFACES, {"fab_test_sand": "sand_2k.zip"}
        try:
            with zipfile.ZipFile(os.path.join(tmp, "sand_2k.zip"), "w") as z:
                for key, colour in (("BaseColor", (200, 190, 170)), ("Normal", (128, 128, 255)),
                                    ("Roughness", (180, 180, 180)), ("AO", (90, 90, 90))):
                    path = os.path.join(tmp, "x_2K_%s.jpg" % key)
                    Image.new("RGB", (8, 8), colour).save(path)
                    z.write(path, "Sand_2K_%s.jpg" % key)
            assert surfaces(tmp, tmp) == ["fab_test_sand"]
            out = os.path.join(tmp, "fab_test_sand")
            assert sorted(os.listdir(out)) == ["fab_test_sand_arm_2k.jpg", "fab_test_sand_diff_2k.jpg",
                                               "fab_test_sand_nor_gl_2k.jpg"], os.listdir(out)
            r, g, b = Image.open(os.path.join(out, "fab_test_sand_arm_2k.jpg")).getpixel((5, 5))
            assert abs(r - 90) < 6 and abs(g - 180) < 6 and b < 6, (r, g, b)
            assert surfaces(tmp, tmp) == []  # done once, not again
        finally:
            SURFACES = saved
    print("WL fab selftest: surfaces ok")
    # 105.5: a model zip with its FBX nested in source/<name>.zip lands as source/inner/<name>/...
    with tempfile.TemporaryDirectory() as tmp:
        global MODELS
        saved, MODELS = MODELS, {"test_palm": "test-palm.zip"}
        try:
            inner = os.path.join(tmp, "inner.zip")
            with zipfile.ZipFile(inner, "w") as z:
                z.writestr("test palm/test palm.fbx", "fbx")
            with zipfile.ZipFile(os.path.join(tmp, "test-palm.zip"), "w") as z:
                z.write(inner, "source/test palm.zip")
                z.writestr("textures/leaf.png", "png")
            assert unpack_models(tmp, tmp) == ["test_palm"]
            assert os.path.isfile(os.path.join(tmp, "test_palm", "source", "inner", "test palm", "test palm.fbx"))
            assert os.path.isfile(os.path.join(tmp, "test_palm", "textures", "leaf.png"))
            assert unpack_models(tmp, tmp) == []  # done once, not again
        finally:
            MODELS = saved
    print("WL fab selftest: models ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        main()
