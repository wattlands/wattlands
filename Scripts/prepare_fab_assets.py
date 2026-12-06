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


def main():
    unzip_plants()
    unzip_all()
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


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        main()
