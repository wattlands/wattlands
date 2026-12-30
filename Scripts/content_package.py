"""130.4: content packs (Docs/konzept-inhalt-download.md, sections 4 and 5): the base assets outside the app.

  content_package.py lists [<content dir> <out dir>]
      Writes one package list per pack (Saved/ContentPacks/<Id>.txt): every cooked package under the pack's
      Content folders and its maps, long package names as UE 5.9 PackageChunkListFiles reads them. Packages
      in no list stay in chunk 0 (Core: Menu, Materials, Bikes, Rider, Music, UI, WorldShots, Trainer, Ads,
      engine content, and PolyHaven/Textures/asphalt_02 + asphalt_track, which M_Road references), so the
      app boots to the loading screen before any pack is mounted.
  content_package.py chunk-mode on|off
      Adds or removes the chunk settings in Config/DefaultGame.ini for the base cook: bGenerateChunks=True
      and one +PackageChunkListFiles=(ChunkId=N,File="Saved/ContentPacks/<Id>.txt") per pack. package_mac.sh
      and windows.ps1 package turn it on around their cook and off again (trap / finally). It stays off
      otherwise: a DLC world cook with
      bGenerateChunks names the plugin pak pakchunk0 inside the DLC name and breaks the world download.
  content_package.py dist <release> <staging dir> <out dir>
      Copies each pack's pak set pakchunk<N>-<Platform>.{pak,ucas,utoc} to <out>/<Id>/<version>/ and writes
      pack.json next to it (id, version, baseRelease, optional for on-demand world packs, files with size and
      sha256). The platform token (Mac, Windows) is read from the staging tree's pakchunk0-<Platform>.pak.
      The version counts up only when the bytes change: the same set keeps its version and folder, so
      existing installs do not re-download it. Also writes <out>/index.json ({"packs": [...]}) as the game
      reads it from https://wattlands.fun/content/ (Mac, package_mac.sh) or /content/windows/ (Windows,
      windows.ps1 package).
  content_package.py --selftest
"""
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLATFORM = "Mac"
PAK_SET = (".pak", ".ucas", ".utoc")
LISTS = "Saved/ContentPacks"
PACK_SECTION = "[/Script/UnrealEd.ProjectPackagingSettings]\n"
CHUNK_SETTING = "bGenerateChunks=True\n"
CHUNK_SECTION = "[/Script/Engine.AssetManagerSettings]\n"
CHUNK_MARKER = "; 130.4 content packs: written by Scripts/content_package.py chunk-mode on, removed again by package_mac.sh\n"
ID_PATTERN = re.compile(r"^[A-Za-z][A-Za-z0-9_]{0,63}$")

# Chunk id = position + 1. The order is the download order on first start and is part of a release: do not
# reorder existing packs, only append. The split is by folder; the only exceptions are the two PolyHaven
# asphalt texture folders, because /Game/Materials/M_Road (the Menu map's floor, loaded before any pack is
# mounted) references them and Core has to boot without packs.
# 130.6: "optional" packs (a world's map and its own folders) are not part of the base installation: the gate
# skips them until they are installed, the world page downloads one on demand. The base set is Jungle and City
# plus the shared packs (Nature, Roads, Props, Audio); the other eight worlds are optional.
PACKS = [
    ("Nature", {"dirs": ["PolyHaven", "Palms", "Pine_Imposter_Pack", "German_Forest", "Fab"],
                "exclude": ["PolyHaven/Textures/asphalt_02", "PolyHaven/Textures/asphalt_track"]}),
    ("Roads", {"dirs": ["SM_Roads_05", "SM_Concrete_07", "AmbientCG"]}),
    ("Props", {"dirs": ["People", "Vehicles", "Quaternius", "Sketchfab"]}),
    ("Audio", {"dirs": ["Ambience"]}),
    ("City", {"dirs": ["City"], "maps": ["City"]}),
    ("Coast", {"dirs": ["Coast"], "maps": ["Coast"], "optional": True}),
    ("Desert", {"dirs": ["Desert"], "maps": ["Desert"], "optional": True}),
    ("Ice", {"dirs": ["Ice"], "maps": ["Ice"], "optional": True}),
    ("Jungle", {"dirs": ["Jungle"], "maps": ["Jungle"]}),
    ("Station", {"dirs": ["Space", "SpaceKit"], "maps": ["Station"], "optional": True}),
    ("Villages", {"dirs": ["Villages", "Sella"], "maps": ["Villages"], "optional": True}),
    ("Alps", {"maps": ["Alps"], "optional": True}),
    ("Neon", {"maps": ["Neon"], "optional": True}),
    ("Stelvio", {"maps": ["Stelvio"], "optional": True}),
]
OPTIONAL_PACKS = tuple(pack_id for pack_id, spec in PACKS if spec.get("optional"))
CORE_MAPS = ["Menu"]


def chunk_id(pack_id):
    return [p[0] for p in PACKS].index(pack_id) + 1


def pack_names(pack_id, spec, content):
    """Long package names of one pack from the loose Content/ tree; fails on a folder or map that is not there."""
    names = []
    excludes = spec.get("exclude", [])
    for folder in spec.get("dirs", []):
        path = os.path.join(content, folder)
        if not os.path.isdir(path):
            raise SystemExit("pack %s: no folder Content/%s (Content/ not built?)" % (pack_id, folder))
        for current, _, files in os.walk(path):
            rel = os.path.relpath(current, content).replace(os.sep, "/")
            if any(rel == e or rel.startswith(e + "/") for e in excludes):
                continue
            for name in files:
                stem, ext = os.path.splitext(name)
                if ext.lower() in (".uasset", ".umap"):
                    names.append("/Game/%s/%s" % (rel, stem))
    for world in spec.get("maps", []):
        if not os.path.isfile(os.path.join(content, "Maps", world + ".umap")):
            raise SystemExit("pack %s: no map Content/Maps/%s.umap" % (pack_id, world))
        names.append("/Game/Maps/" + world)
        if os.path.isfile(os.path.join(content, "Maps", world + "_BuiltData.uasset")):
            names.append("/Game/Maps/" + world + "_BuiltData")
    if not names:
        raise SystemExit("pack %s has no packages: check its folders in content_package.py" % pack_id)
    unique = sorted(set(names))
    if len(unique) != len(names):
        raise SystemExit("pack %s lists a package twice (symlinked folder?)" % pack_id)
    return unique


def maps_to_cook(ini):
    with open(ini, encoding="utf-8") as f:
        return re.findall(r'^\+MapsToCook=\(FilePath="/Game/Maps/([^"]+)"\)', f.read(), re.M)


def write_lists(content, out, maps):
    """Writes <out>/<Id>.txt for every pack and checks the split: no package twice, every MapsToCook map in a
    pack except Core's Menu, no unknown map in a pack. Returns {pack id: count}."""
    os.makedirs(out, exist_ok=True)
    packed_maps = {}
    seen = {}
    counts = {}
    for pack_id, spec in PACKS:
        if not ID_PATTERN.match(pack_id):
            raise SystemExit("pack id %s is not a letter followed by letters, digits, _" % pack_id)
        names = pack_names(pack_id, spec, content)
        for name in names:
            if name in seen:
                raise SystemExit("%s is in packs %s and %s: a package goes to one chunk only" % (name, seen[name], pack_id))
            seen[name] = pack_id
        for world in spec.get("maps", []):
            packed_maps[world] = pack_id
        counts[pack_id] = len(names)
        target = os.path.join(out, pack_id + ".txt")
        with open(target + ".tmp", "w", encoding="utf-8") as f:
            f.write("# %s, chunk %d: generated by Scripts/content_package.py lists; do not edit\n"
                    % (pack_id, chunk_id(pack_id)))
            for name in names:
                f.write(name + "\n")
        os.replace(target + ".tmp", target)
    for world in maps:
        if world in CORE_MAPS:
            if world in packed_maps:
                raise SystemExit("map %s is Core and must not be in pack %s" % (world, packed_maps[world]))
        elif world not in packed_maps:
            raise SystemExit("map /Game/Maps/%s is in no pack: add it to PACKS in content_package.py" % world)
    for world, pack_id in sorted(packed_maps.items()):
        if world not in maps:
            raise SystemExit("pack %s lists map %s, which is not in MapsToCook (Config/DefaultGame.ini)" % (pack_id, world))
    return counts


def chunk_block():
    lines = [CHUNK_MARKER.rstrip("\n"), CHUNK_SECTION.rstrip("\n")]
    for pack_id, _ in PACKS:
        lines.append('+PackageChunkListFiles=(ChunkId=%d,File="%s/%s.txt")' % (chunk_id(pack_id), LISTS, pack_id))
    return "\n".join(lines) + "\n"


def chunk_mode(root, on):
    """Targeted text edits of Config/DefaultGame.ini, no backup copy (the checkout is shared). Both directions
    are idempotent, so package_mac.sh may call "off" in its trap after a failure at any point."""
    ini = os.path.join(root, "Config", "DefaultGame.ini")
    with open(ini, encoding="utf-8") as f:
        text = f.read()
    block = chunk_block()
    if on:
        if "bGenerateChunks" in text and CHUNK_SETTING not in text:
            raise SystemExit("%s already sets bGenerateChunks in another form: remove it by hand" % ini)
        if PACK_SECTION not in text:
            raise SystemExit("no %s section in %s" % (PACK_SECTION.strip(), ini))
        if CHUNK_SETTING not in text:
            text = text.replace(PACK_SECTION, PACK_SECTION + CHUNK_SETTING, 1)
        if block not in text:
            if not text.endswith("\n"):
                text += "\n"
            text += "\n" + block
    else:
        text = text.replace(CHUNK_SETTING, "", 1)
        if block in text:
            text = text.replace("\n" + block, "", 1).replace(block, "", 1)
        if re.search(r"^\s*bGenerateChunks\s*=\s*True", text, re.M):
            raise SystemExit("%s still enables bGenerateChunks in another form: remove it by hand" % ini)
        if "PackageChunkListFiles" in text:
            raise SystemExit("%s still has PackageChunkListFiles entries: remove them by hand" % ini)
    with open(ini, "w", encoding="utf-8") as f:
        f.write(text)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def platform_of(staging):
    """The platform token UE put into the chunk pak names (Mac for Mac, Windows for Win64), read from
    pakchunk0-<Platform>.pak so dist works on both without a flag."""
    found = set()
    for _, _, files in os.walk(staging):
        for name in files:
            match = re.match(r"^pakchunk0-([A-Za-z0-9]+)\.pak$", name)
            if match:
                found.add(match.group(1))
    if len(found) != 1:
        raise SystemExit("staging has %s pakchunk0-<Platform>.pak: cannot tell the platform (cook with chunks?)"
                         % ("no" if not found else "several"))
    return found.pop()


def find_chunk_files(staging, count):
    """{pack id: {name: path}} for pakchunk1..count in the staging tree; an extra chunk or a duplicated or
    missing file stops it (the pack lists and the cook do not match)."""
    platform = platform_of(staging)
    wanted = {}
    for pack_id, _ in PACKS:
        wanted[pack_id] = ["pakchunk%d-%s%s" % (chunk_id(pack_id), platform, ext) for ext in PAK_SET]
    # UE stages the Mac paks twice: inside Wattlands.app/Contents/UE and loose under <staging>/Wattlands/
    # Content/Paks. Only the copy in the app is packed and shipped, so search there. Windows has no app
    # bundle and stages once (under <staging>/Wattlands/Content/Paks): the fallback walks the staging tree.
    base = os.path.join(staging, "Wattlands.app", "Contents", "UE")
    if not os.path.isdir(base):
        base = staging
    found = {}
    extra = []
    for folder, _, files in os.walk(base):
        for name in files:
            match = re.match(r"^pakchunk(\d+)-%s\." % platform, name)
            if not match:
                continue
            if int(match.group(1)) < 1:
                continue
            if int(match.group(1)) > count:
                extra.append(name)
                continue
            if name in found:
                raise SystemExit("%s twice in %s" % (name, staging))
            found[name] = os.path.join(folder, name)
    if extra:
        raise SystemExit("staging has %s, which belongs to no pack list (new chunk?)" % ", ".join(sorted(extra)))
    result = {}
    for pack_id, names in wanted.items():
        missing = [n for n in names if n not in found]
        if missing:
            raise SystemExit("staging has no %s: was the cook run with chunk-mode on and the lists written?"
                             % ", ".join(missing))
        result[pack_id] = {n: found[n] for n in names}
    return result


def installed_versions(out, pack_id):
    folder = os.path.join(out, pack_id)
    if not os.path.isdir(folder):
        return []
    versions = []
    for name in os.listdir(folder):
        if not name.isdigit():
            continue
        manifest = os.path.join(folder, name, "pack.json")
        if not os.path.isfile(manifest):
            raise SystemExit("no %s: an interrupted packaging run, remove the folder or pack again" % manifest)
        with open(manifest, encoding="utf-8") as f:
            data = json.load(f)
        if data.get("id") != pack_id or str(data.get("version")) != name or not data.get("files"):
            raise SystemExit("%s/%s: pack.json does not fit its folder" % (pack_id, name))
        versions.append((int(name), data))
    return sorted(versions, key=lambda v: v[0])


def check_installed_files(out, pack_id, version, manifest):
    """The newest version's pack.json is only trusted if its files are still there at the listed size."""
    folder = os.path.join(out, pack_id, str(version))
    for entry in manifest["files"]:
        path = os.path.join(folder, entry["name"])
        if not os.path.isfile(path) or os.path.getsize(path) != entry["size"]:
            raise SystemExit("%s is missing or has another size than its pack.json: remove the version folder or pack again"
                             % path)


def files_match(entries, new_entries):
    return [(e["name"], e["size"], e["sha256"]) for e in entries] == \
           [(e["name"], e["size"], e["sha256"]) for e in new_entries]


def dist(release, staging, out):
    """Returns [(pack id, version, changed)] and writes <out>/index.json with the newest manifest per pack."""
    chunks = find_chunk_files(staging, len(PACKS))
    os.makedirs(out, exist_ok=True)
    result = []
    manifests = []
    for pack_id, spec in PACKS:
        optional = bool(spec.get("optional", False))
        entries = []
        for name, path in sorted(chunks[pack_id].items()):
            entries.append({"name": name, "size": os.path.getsize(path), "sha256": sha256(path)})
        existing = installed_versions(out, pack_id)
        if existing:
            check_installed_files(out, pack_id, existing[-1][0], existing[-1][1])
        if existing and files_match(existing[-1][1]["files"], entries):
            version = existing[-1][0]
            old = existing[-1][1]
            manifest = {"id": pack_id, "version": version, "baseRelease": old.get("baseRelease", release),
                        "files": entries}
            if optional:
                manifest["optional"] = True
            changed = False
            if manifest != old:
                # 130.6: metadata only (a pack that became optional, or lost a stale flag); same version, same files
                with open(os.path.join(out, pack_id, str(version), "pack.json"), "w", encoding="utf-8") as f:
                    json.dump(manifest, f, indent="\t", ensure_ascii=False)
                    f.write("\n")
        else:
            version = existing[-1][0] + 1 if existing else 1
            dest = os.path.join(out, pack_id, str(version))
            shutil.rmtree(dest, ignore_errors=True)
            os.makedirs(dest)
            for name, path in sorted(chunks[pack_id].items()):
                shutil.copyfile(path, os.path.join(dest, name))
            manifest = {"id": pack_id, "version": version, "baseRelease": release, "files": entries}
            if optional:
                manifest["optional"] = True
            with open(os.path.join(dest, "pack.json"), "w", encoding="utf-8") as f:
                json.dump(manifest, f, indent="\t", ensure_ascii=False)
                f.write("\n")
            changed = True
        result.append((pack_id, version, changed))
        manifests.append(manifest)
    path = os.path.join(out, "index.json")
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        json.dump({"packs": manifests}, f, indent="\t", ensure_ascii=False)
        f.write("\n")
    os.replace(path + ".tmp", path)
    return result


def selftest():
    for pack_id, _ in PACKS:
        assert ID_PATTERN.match(pack_id), pack_id
    with tempfile.TemporaryDirectory() as tmp:
        content = os.path.join(tmp, "Content")
        out = os.path.join(tmp, "Lists")
        for pack_id, spec in PACKS:
            for folder in spec.get("dirs", []):
                os.makedirs(os.path.join(content, folder, "Sub"), exist_ok=True)
                open(os.path.join(content, folder, "Sub", pack_id + "_a.uasset"), "wb").close()
                open(os.path.join(content, folder, "Sub", pack_id + "_a.uasset.orig"), "wb").close()
            for world in spec.get("maps", []):
                os.makedirs(os.path.join(content, "Maps"), exist_ok=True)
                open(os.path.join(content, "Maps", world + ".umap"), "wb").close()
        os.makedirs(os.path.join(content, "Materials"))
        open(os.path.join(content, "Materials", "M_Road.uasset"), "wb").close()
        # the Core exception: M_Road's asphalt textures stay in chunk 0
        os.makedirs(os.path.join(content, "PolyHaven", "Textures", "asphalt_02"))
        open(os.path.join(content, "PolyHaven", "Textures", "asphalt_02", "asphalt_02_diff_2k.uasset"), "wb").close()
        os.makedirs(os.path.join(content, "Maps"), exist_ok=True)
        open(os.path.join(content, "Maps", "Menu.umap"), "wb").close()
        maps = list(CORE_MAPS) + [w for _, s in PACKS for w in s.get("maps", [])]

        counts = write_lists(content, out, maps)
        nature_spec = dict(PACKS)["Nature"]
        assert counts["Nature"] == len(nature_spec["dirs"]) + len(nature_spec.get("maps", [])), counts
        assert counts["Alps"] == 1, counts
        nature = open(os.path.join(out, "Nature.txt"), encoding="utf-8").read()
        assert nature.startswith("# Nature, chunk 1:"), nature
        assert "/Game/PolyHaven/Sub/Nature_a\n" in nature and ".orig" not in nature, nature
        assert "asphalt_02" not in nature, nature
        assert "/Game/Materials/M_Road" not in nature
        all_text = "".join(open(os.path.join(out, p + ".txt"), encoding="utf-8").read() for p, _ in PACKS)
        assert "/Game/Materials/" not in all_text and "/Game/Maps/Menu" not in all_text
        assert "/Game/Maps/Station" in open(os.path.join(out, "Station.txt"), encoding="utf-8").read()
        assert "/Game/Sella/Sub/Villages_a" in open(os.path.join(out, "Villages.txt"), encoding="utf-8").read()
        ids = [p for p, _ in PACKS]
        assert chunk_id("Nature") == ids.index("Nature") + 1 and chunk_id(ids[-1]) == len(PACKS)
        # a package in two packs, and a folder that Content/ does not have, stop it
        PACKS.append(("Dup", {"dirs": ["PolyHaven"]}))
        try:
            write_lists(content, out, maps)
            raise AssertionError("a package in two packs passed")
        except SystemExit as e:
            assert "is in packs Nature and Dup" in str(e), e
        finally:
            PACKS.pop()
        PACKS.append(("NoDir", {"dirs": ["NoSuchFolder"]}))
        try:
            write_lists(content, out, maps)
            raise AssertionError("a missing pack folder passed")
        except SystemExit as e:
            assert "no folder Content/NoSuchFolder" in str(e), e
        finally:
            PACKS.pop()
        # the failed runs above wrote some lists again; start the map checks from a clean state
        write_lists(content, out, maps)
        # every MapsToCook map has a pack, an unknown map stops it
        try:
            write_lists(content, out, maps + ["Moon"])
            raise AssertionError("a MapsToCook map without a pack passed")
        except SystemExit as e:
            assert "/Game/Maps/Moon" in str(e), e
        # a pack map that MapsToCook does not list stops it, a missing folder too
        try:
            write_lists(content, out, [m for m in maps if m != "Alps"])
            raise AssertionError("a pack map outside MapsToCook passed")
        except SystemExit as e:
            assert "Alps" in str(e), e
        shutil.rmtree(os.path.join(content, "Maps"))
        try:
            write_lists(content, out, maps)
            raise AssertionError("missing maps folder passed")
        except SystemExit as e:
            assert "no map Content/Maps/" in str(e), e
        os.makedirs(os.path.join(content, "Maps"))
        open(os.path.join(content, "Maps", "City.umap"), "wb").close()
        try:
            write_lists(content, out, maps)
            raise AssertionError("missing maps folder passed")
        except SystemExit as e:
            assert "Maps/Coast.umap" in str(e), e
        # chunk-mode: on and off again give DefaultGame.ini byte for byte back, both directions idempotent
        ini_dir = os.path.join(tmp, "Config")
        os.makedirs(ini_dir)
        ini = os.path.join(ini_dir, "DefaultGame.ini")
        original = PACK_SECTION + "+MapsToCook=(FilePath=\"/Game/Maps/Menu\")\n\n[Wattlands.Content]\nbContentPacks=True\n"
        open(ini, "w", encoding="utf-8").write(original)
        chunk_mode(tmp, True)
        chunk_mode(tmp, True)
        text = open(ini, encoding="utf-8").read()
        assert text.count(CHUNK_SETTING) == 1 and text.count("+PackageChunkListFiles=") == len(PACKS), text
        last_id = PACKS[-1][0]
        assert ('+PackageChunkListFiles=(ChunkId=%d,File="Saved/ContentPacks/%s.txt")'
                % (len(PACKS), last_id)) in text, text
        assert "bContentPacks=True" in text
        chunk_mode(tmp, False)
        chunk_mode(tmp, False)
        assert open(ini, encoding="utf-8").read() == original
        chunk_mode(tmp, True)
        text = open(ini, encoding="utf-8").read().replace(CHUNK_SETTING, "bGenerateChunks = True\n")
        open(ini, "w", encoding="utf-8").write(text)
        try:
            chunk_mode(tmp, False)
            raise AssertionError("off left bGenerateChunks=True in another form")
        except SystemExit as e:
            assert "bGenerateChunks" in str(e), e
        open(ini, "w", encoding="utf-8").write(original + "\n[/Script/Engine.AssetManagerSettings]\n"
                                                 "+PackageChunkListFiles=(ChunkId=1,File=\"x.txt\")\n")
        try:
            chunk_mode(tmp, False)
            raise AssertionError("off left a PackageChunkListFiles entry")
        except SystemExit as e:
            assert "PackageChunkListFiles" in str(e), e
        open(ini, "w", encoding="utf-8").write(original)

        # dist: one pak set per pack, sizes and sha256, index in pack order; same bytes keep the version
        staging = os.path.join(tmp, "stage")
        paks = os.path.join(staging, "Wattlands.app", "Contents", "UE", "Wattlands", "Content", "Paks")
        os.makedirs(paks)
        for pack_id, _ in PACKS:
            for ext, data in ((".pak", b"pak" + pack_id.encode()), (".ucas", b"u" * (1000 + chunk_id(pack_id))),
                              (".utoc", b"t" + pack_id.encode())):
                with open(os.path.join(paks, "pakchunk%d-%s%s" % (chunk_id(pack_id), PLATFORM, ext)), "wb") as f:
                    f.write(data)
        # chunk 0 is the app's and stays out of the packs
        open(os.path.join(paks, "pakchunk0-Mac.pak"), "wb").write(b"core")
        open(os.path.join(paks, "global.ucas"), "wb").write(b"global")
        # UE staging keeps a second loose copy of the paks under <staging>/Wattlands; it is not packed
        loose = os.path.join(staging, "Wattlands", "Content", "Paks")
        os.makedirs(loose)
        open(os.path.join(loose, "pakchunk1-Mac.pak"), "wb").write(b"other copy")
        dist_out = os.path.join(tmp, "Dist", "Content")
        first = dist("1.5", staging, dist_out)
        assert [r[0] for r in first] == [p for p, _ in PACKS] and all(r[1] == 1 and r[2] for r in first), first
        index = json.load(open(os.path.join(dist_out, "index.json"), encoding="utf-8"))
        assert [p["id"] for p in index["packs"]] == [p for p, _ in PACKS], index
        # 130.6: optional world packs carry "optional": true; the base packs do not
        optional = {p["id"] for p in index["packs"] if p.get("optional")}
        assert optional == set(OPTIONAL_PACKS), optional
        assert len(OPTIONAL_PACKS) == 8 and "City" not in OPTIONAL_PACKS and "Jungle" not in OPTIONAL_PACKS, OPTIONAL_PACKS
        assert "optional" not in json.load(open(os.path.join(dist_out, "City", "1", "pack.json"), encoding="utf-8"))
        coast_manifest = json.load(open(os.path.join(dist_out, "Coast", "1", "pack.json"), encoding="utf-8"))
        assert coast_manifest.get("optional") is True
        city_id = chunk_id("City")
        city = os.path.join(dist_out, "City", "1")
        city_pak = "pakchunk%d-Mac.pak" % city_id
        city_ucas = "pakchunk%d-Mac.ucas" % city_id
        city_utoc = "pakchunk%d-Mac.utoc" % city_id
        assert sorted(os.listdir(city)) == ["pack.json", city_pak, city_ucas, city_utoc], os.listdir(city)
        manifest = json.load(open(os.path.join(city, "pack.json"), encoding="utf-8"))
        assert manifest["id"] == "City" and manifest["version"] == 1 and manifest["baseRelease"] == "1.5"
        files = {e["name"]: e for e in manifest["files"]}
        assert sorted(files) == [city_pak, city_ucas, city_utoc]
        city_size = 1000 + city_id
        assert files[city_ucas]["size"] == city_size
        assert files[city_ucas]["sha256"] == hashlib.sha256(b"u" * city_size).hexdigest()
        assert not os.path.exists(os.path.join(dist_out, "Core")) and not os.path.exists(os.path.join(dist_out, "pakchunk0"))
        second = dist("1.5", staging, dist_out)
        assert all(r[1] == 1 and not r[2] for r in second), second
        assert json.load(open(os.path.join(dist_out, "index.json"), encoding="utf-8")) == index
        # a metadata-only change (a pack that became optional) rewrites pack.json without a version bump
        coast_json = os.path.join(dist_out, "Coast", "1", "pack.json")
        without = json.load(open(coast_json, encoding="utf-8"))
        without.pop("optional")
        with open(coast_json, "w", encoding="utf-8") as f:
            json.dump(without, f, indent="\t", ensure_ascii=False)
            f.write("\n")
        meta = dist("1.5", staging, dist_out)
        assert all(r[1] == 1 and not r[2] for r in meta), meta
        assert json.load(open(coast_json, encoding="utf-8")).get("optional") is True
        assert json.load(open(os.path.join(dist_out, "index.json"), encoding="utf-8")) == index
        # a changed file bumps only its own pack; the old version stays on disk
        with open(os.path.join(paks, "pakchunk1-Mac.ucas"), "ab") as f:
            f.write(b"x")
        third = dist("1.5", staging, dist_out)
        changed = {r[0]: r[1] for r in third if r[2]}
        assert changed == {"Nature": 2}, third
        assert os.path.isdir(os.path.join(dist_out, "Nature", "1"))
        index = json.load(open(os.path.join(dist_out, "index.json"), encoding="utf-8"))
        versions = {p["id"]: p["version"] for p in index["packs"]}
        assert versions["Nature"] == 2 and versions["Roads"] == 1, versions
        # a duplicate chunk file in the staging tree stops it
        duplicate = os.path.join(paks, "second")
        os.makedirs(duplicate)
        shutil.copyfile(os.path.join(paks, "pakchunk2-Mac.pak"), os.path.join(duplicate, "pakchunk2-Mac.pak"))
        try:
            dist("1.5", staging, dist_out)
            raise AssertionError("a duplicated chunk file passed")
        except SystemExit as e:
            assert "pakchunk2-Mac.pak twice" in str(e), e
        shutil.rmtree(duplicate)
        # an existing newest version with a file missing is refused, not reported as unchanged
        roads_ucas = os.path.join(dist_out, "Roads", "1", "pakchunk2-Mac.ucas")
        roads_bytes = open(roads_ucas, "rb").read()
        os.remove(roads_ucas)
        try:
            dist("1.5", staging, dist_out)
            raise AssertionError("an incomplete version folder passed")
        except SystemExit as e:
            assert roads_ucas in str(e) and "pack.json" in str(e), e
        open(roads_ucas, "wb").write(roads_bytes)
        # a missing or an unexpected chunk file stops it
        os.remove(os.path.join(paks, "pakchunk2-Mac.pak"))
        try:
            dist("1.5", staging, dist_out)
            raise AssertionError("dist without a .pak passed")
        except SystemExit as e:
            assert "pakchunk2-Mac.pak" in str(e), e
        open(os.path.join(paks, "pakchunk2-Mac.pak"), "wb").write(b"pakRoads")
        open(os.path.join(paks, "pakchunk99-Mac.pak"), "wb").write(b"extra")
        try:
            dist("1.5", staging, dist_out)
            raise AssertionError("an unknown chunk passed")
        except SystemExit as e:
            assert "pakchunk99-Mac.pak" in str(e), e
        os.remove(os.path.join(paks, "pakchunk99-Mac.pak"))
        # a version folder without pack.json is an interrupted run, not silently ignored
        os.makedirs(os.path.join(dist_out, "Roads", "7"))
        try:
            dist("1.5", staging, dist_out)
            raise AssertionError("a version folder without pack.json passed")
        except SystemExit as e:
            assert "pack.json" in str(e), e
        # Windows staging has no .app bundle and Win64 pak names; the platform token comes from pakchunk0
        win_staging = os.path.join(tmp, "win-stage")
        win_paks = os.path.join(win_staging, "Wattlands", "Content", "Paks")
        os.makedirs(win_paks)
        open(os.path.join(win_paks, "pakchunk0-Windows.pak"), "wb").close()
        for pack_id, _ in PACKS:
            for ext in (".pak", ".ucas", ".utoc"):
                with open(os.path.join(win_paks, "pakchunk%d-Windows%s" % (chunk_id(pack_id), ext)), "wb") as f:
                    f.write(("win" + pack_id + ext).encode())
        win_out = os.path.join(tmp, "Dist", "Content", "windows")
        win = dist("1.5", win_staging, win_out)
        assert all(r[1] == 1 and r[2] for r in win), win
        win_city = os.path.join(win_out, "City", "1")
        assert sorted(os.listdir(win_city)) == ["pack.json", "pakchunk%d-Windows.pak" % chunk_id("City"),
                                                "pakchunk%d-Windows.ucas" % chunk_id("City"),
                                                "pakchunk%d-Windows.utoc" % chunk_id("City")], os.listdir(win_city)
        assert os.path.isfile(os.path.join(win_out, "index.json"))
        # without a chunk 0 pak the platform cannot be told
        os.remove(os.path.join(win_paks, "pakchunk0-Windows.pak"))
        try:
            dist("1.5", win_staging, win_out)
            raise AssertionError("dist without pakchunk0 passed")
        except SystemExit as e:
            assert "cannot tell the platform" in str(e), e
    print("content_package selftest ok")


def main(args):
    if args == ["--selftest"]:
        selftest()
    elif args[:1] == ["lists"] and (len(args) == 1 or len(args) == 3):
        content = os.path.abspath(args[1]) if len(args) == 3 else os.path.join(ROOT, "Content")
        out = os.path.abspath(args[2]) if len(args) == 3 else os.path.join(ROOT, LISTS)
        os.makedirs(out, exist_ok=True)
        counts = write_lists(content, out, maps_to_cook(os.path.join(ROOT, "Config", "DefaultGame.ini")))
        for pack_id, count in counts.items():
            print("  %-8s chunk %2d  %5d packages" % (pack_id, chunk_id(pack_id), count))
    elif len(args) == 2 and args[0] == "chunk-mode" and args[1] in ("on", "off"):
        chunk_mode(ROOT, args[1] == "on")
    elif len(args) == 4 and args[0] == "dist":
        for pack_id, version, changed in dist(*args[1:4]):
            print("  %-8s version %d%s" % (pack_id, version, " (new)" if changed else ""))
        print("  index: %s" % os.path.join(args[3], "index.json"))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
