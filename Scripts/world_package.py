"""69.3: helpers for the download-world packaging (Docs/konzept-welt-download.md, sections 5 and 6a).

  world_package.py cook-mode on|off <Id>
      Enables the world plugin Plugins/Worlds/<Id>/ for the map build and the DLC cook (entry in
      Wattlands.uproject, ExplicitlyLoaded false) and takes both back. Targeted text replacements, no backup
      copy: the checkout is shared, a restored copy would wipe edits made in between.
  world_package.py dist <Id> <release> <staging dir> <out dir>
      Copies the cooked pak set <Id>Wattlands-Mac.{pak,ucas,utoc} to <out>/<Id>/<version>/ and writes world.json
      next to it: the plugin's manifest, baseRelease = the release it was cooked against, size and sha256 per file.
      A version that is already there stays: installed games would never see the difference. --replace overwrites
      it, for a version that nobody has yet.
  world_package.py check-version <Id> <release> <out dir> [--replace]
      The same question before the cook, which takes minutes.
  world_package.py index <out dir>
      69.7: writes <out>/index.json, the list the game reads from https://wattlands.fun/worlds/: every version whose
      files are there with the size its world.json names. The folder goes to the website as it is.
  world_package.py check-base <staging dir> [<DefaultGame.ini>]
      Base package (Scripts/package_mac.sh): every MapsToCook map and runtime file is staged, no world plugin is.
  world_package.py --selftest
"""
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# ponytail: Mac only, like package_mac.sh. A Windows set needs the platform as a parameter, world.json then wants
# size/sha256 per platform (concept section 6), and dist must stop replacing the whole <Id>/<version>/ folder, or
# a Windows run would delete the Mac set next to it.
PLATFORM = "Mac"
PAK_SET = (".pak", ".ucas", ".utoc")
PLUGINS_ANCHOR = '\t"Plugins": [\n'
# 127.3: loose files the game reads at runtime (RuntimeDependencies in Wattlands.Build.cs)
RUNTIME_FILES = ("Wattlands/Scripts/coast_network.json",)
LOADED_ON, LOADED_OFF = '"ExplicitlyLoaded": true', '"ExplicitlyLoaded": false'


def plugin_dir(root, world_id):
    return os.path.join(root, "Plugins", "Worlds", world_id)


def uproject_entry(world_id):
    return '\t\t{\n\t\t\t"Name": "%s",\n\t\t\t"Enabled": true\n\t\t},\n' % world_id


def replace_file(path, old, new):
    """Replaces old by new once; False if old is not there (already switched)."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    if old not in text:
        return False
    with open(path, "w", encoding="utf-8") as f:
        f.write(text.replace(old, new, 1))
    return True


def cook_mode(root, world_id, on):
    """Switches the plugin between its repo state (inactive) and the state the editor and cooker need. Both
    directions are idempotent, so the trap of package_world.sh may call "off" after a failure at any point."""
    uplugin = os.path.join(plugin_dir(root, world_id), world_id + ".uplugin")
    uproject = os.path.join(root, "Wattlands.uproject")
    entry = uproject_entry(world_id)
    with open(uproject, encoding="utf-8") as f:
        listed = entry in f.read()
    if on:
        if not listed and not replace_file(uproject, PLUGINS_ANCHOR, PLUGINS_ANCHOR + entry):
            raise SystemExit("no plugin list in %s" % uproject)
        replace_file(uplugin, LOADED_ON, LOADED_OFF)
    else:
        if listed:
            replace_file(uproject, entry, "")
        replace_file(uplugin, LOADED_OFF, LOADED_ON)
        # Someone may have reformatted the file in between: then the entry is not found as text but still there
        with open(uproject, encoding="utf-8") as f:
            if any(p.get("Name") == world_id for p in json.load(f).get("Plugins", [])):
                raise SystemExit("%s still lists plugin %s: remove the entry by hand" % (uproject, world_id))


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def check_version(world_id, version, release, out, replace=False):
    """69.6: a published version must not change its content, an installed game only looks at the number."""
    dest = os.path.join(out, world_id, str(version))
    old = os.path.join(dest, "world.json")
    if not os.path.isfile(old):
        return
    with open(old, encoding="utf-8") as f:
        old_release = json.load(f).get("baseRelease")
    if old_release != release or not replace:
        raise SystemExit("%s holds version %s built against base %s already; bump version in world.json%s"
                         % (dest, version, old_release,
                            "" if old_release != release else " (or --replace, if nobody has it yet)"))


def dist(root, world_id, release, staging, out, replace=False):
    """Returns the folder it wrote. The staging tree of a DLC cook holds the set under
    .../Plugins/Worlds/<Id>/Content/Paks/<Platform>/; it is searched so the layout may move."""
    with open(os.path.join(plugin_dir(root, world_id), "world.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    if manifest.get("id") != world_id or manifest.get("map") != "/%s/Maps/%s" % (world_id, world_id):
        raise SystemExit("world.json of %s: id must be %s and map /%s/Maps/%s" % (world_id, world_id, world_id, world_id))
    if not isinstance(manifest.get("version"), int) or manifest["version"] < 1:
        raise SystemExit("world.json of %s: version must be a whole number from 1" % world_id)
    names = ["%sWattlands-%s%s" % (world_id, PLATFORM, ext) for ext in PAK_SET]
    found = {}
    for folder, _, files in os.walk(staging):
        for name in files:
            if name in names:
                if name in found:
                    raise SystemExit("%s twice in %s" % (name, staging))
                found[name] = os.path.join(folder, name)
    missing = [n for n in names if n not in found]
    if missing:
        raise SystemExit("cook left no %s in %s" % (", ".join(missing), staging))
    dest = os.path.join(out, world_id, str(manifest["version"]))
    check_version(world_id, manifest["version"], release, out, replace)
    shutil.rmtree(dest, ignore_errors=True)
    os.makedirs(dest)
    entries = []
    for name in names:
        target = os.path.join(dest, name)
        shutil.copyfile(found[name], target)
        entries.append({"name": name, "size": os.path.getsize(target), "sha256": sha256(target)})
    manifest["baseRelease"] = release
    manifest["files"] = entries
    with open(os.path.join(dest, "world.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent="\t", ensure_ascii=False)
        f.write("\n")
    return dest


def write_index(out):
    """The same answer as the relay's GET /worlds, as a file for a plain web server."""
    worlds = []
    for world_id in sorted(os.listdir(out)):
        folder = os.path.join(out, world_id)
        versions = [v for v in os.listdir(folder) if v.isdigit()] if os.path.isdir(folder) else []
        for version in sorted(versions, key=int):
            source = os.path.join(folder, version, "world.json")
            if not os.path.isfile(source):
                raise SystemExit("no %s: an interrupted packaging run, remove the folder or pack again" % source)
            with open(source, encoding="utf-8") as f:
                manifest = json.load(f)
            if manifest.get("id") != world_id or str(manifest.get("version")) != version or not manifest.get("files"):
                raise SystemExit("%s/%s: world.json does not fit its folder" % (world_id, version))
            for entry in manifest["files"]:
                path = os.path.join(folder, version, entry["name"])
                if not os.path.isfile(path) or os.path.getsize(path) != entry["size"]:
                    raise SystemExit("%s is missing or does not have the size in world.json" % path)
            worlds.append(manifest)
    path = os.path.join(out, "index.json")
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        json.dump({"worlds": worlds}, f, indent="\t", ensure_ascii=False)
        f.write("\n")
    os.replace(path + ".tmp", path)
    return worlds


def check_base(staging, ini):
    """Problems of a staged base: a map from MapsToCook or a folder from DirectoriesToAlwaysCook without a staged
    file (a cook against leftover release data packs only the difference and the app starts without worlds or
    shared assets, 69.1/98.1), a missing file of RUNTIME_FILES, or a world plugin that went into the base (69.1:
    staging took Plugins/Worlds/**)."""
    with open(ini, encoding="utf-8") as f:
        text = f.read()
    maps = re.findall(r'^\+MapsToCook=\(FilePath="/Game/(.+?)"\)', text, re.M)
    folders = re.findall(r'^\+DirectoriesToAlwaysCook=\(Path="/Game/(.+?)"\)', text, re.M)
    if not maps:
        return ["no MapsToCook in %s" % ini]
    staged = set()
    worlds = []
    for name in sorted(os.listdir(staging)):
        if name.startswith("Manifest_") and name.endswith(".txt"):
            with open(os.path.join(staging, name), encoding="utf-8") as f:
                for line in f:
                    path = line.split("\t")[0].strip()
                    staged.add(path)
                    if "/Plugins/Worlds/" in "/" + path:
                        worlds.append(path)
    problems = ["map not staged: Wattlands/Content/%s.umap" % m for m in maps
                if "Wattlands/Content/%s.umap" % m not in staged]
    problems += ["nothing staged from always-cooked folder Wattlands/Content/%s/" % d for d in folders
                 if not any(p.startswith("Wattlands/Content/%s/" % d) for p in staged)]
    problems += ["runtime file not staged: " + p for p in RUNTIME_FILES if p not in staged]
    problems += ["world plugin in the base: " + p for p in worlds]
    return problems


def selftest():
    with tempfile.TemporaryDirectory() as tmp:
        # cook-mode: on and off again give the files byte for byte back, both directions idempotent
        project = '{\n\t"Modules": [],\n\t"Plugins": [\n\t\t{\n\t\t\t"Name": "Other",\n\t\t\t"Enabled": true\n\t\t}\n\t]\n}\n'
        descriptor = '{\n\t"CanContainContent": true,\n\t"ExplicitlyLoaded": true,\n\t"EnabledByDefault": false\n}\n'
        os.makedirs(plugin_dir(tmp, "Moon"))
        uproject = os.path.join(tmp, "Wattlands.uproject")
        uplugin = os.path.join(plugin_dir(tmp, "Moon"), "Moon.uplugin")
        for path, text in ((uproject, project), (uplugin, descriptor)):
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
        cook_mode(tmp, "Moon", True)
        cook_mode(tmp, "Moon", True)
        on_project = open(uproject, encoding="utf-8").read()
        assert on_project.count('"Name": "Moon"') == 1, on_project
        assert json.loads(on_project)["Plugins"][0] == {"Name": "Moon", "Enabled": True}
        assert json.load(open(uplugin, encoding="utf-8"))["ExplicitlyLoaded"] is False
        cook_mode(tmp, "Moon", False)
        cook_mode(tmp, "Moon", False)
        assert open(uproject, encoding="utf-8").read() == project
        assert open(uplugin, encoding="utf-8").read() == descriptor
        # off finds the entry wherever it moved; a reformatted entry it cannot remove stops it loudly
        cook_mode(tmp, "Moon", True)
        moved = open(uproject, encoding="utf-8").read().replace("\t\"Plugins\": [\n", "\t\"Plugins\": [\n\t\t{\"Name\": \"X\"},\n")
        open(uproject, "w", encoding="utf-8").write(moved)
        cook_mode(tmp, "Moon", False)
        assert '"Moon"' not in open(uproject, encoding="utf-8").read()
        open(uproject, "w", encoding="utf-8").write(project.replace("\t\"Plugins\": [\n", "\t\"Plugins\": [{\"Name\": \"Moon\"},\n"))
        try:
            cook_mode(tmp, "Moon", False)
            raise AssertionError("off left a reformatted entry without a word")
        except SystemExit as e:
            assert "still lists plugin Moon" in str(e), e
        open(uproject, "w", encoding="utf-8").write(project)

        # dist: the three files with size and sha256, baseRelease from the cook, the rest of the manifest kept
        with open(os.path.join(plugin_dir(tmp, "Moon"), "world.json"), "w", encoding="utf-8") as f:
            json.dump({"id": "Moon", "name": "Mond", "version": 2, "baseRelease": "0.9", "unlockLevel": 3,
                       "accent": [0.1, 0.2, 0.3], "map": "/Moon/Maps/Moon"}, f)
        paks = os.path.join(tmp, "stage", "Mac", "Wattlands", "Plugins", "Worlds", "Moon", "Content", "Paks", "Mac")
        os.makedirs(paks)
        for ext, data in ((".pak", b"pak"), (".ucas", b"u" * 3000000), (".utoc", b"")):
            with open(os.path.join(paks, "MoonWattlands-Mac" + ext), "wb") as f:
                f.write(data)
        out = os.path.join(tmp, "Dist", "Worlds")
        stale = os.path.join(out, "Moon", "2", "old.pak")
        os.makedirs(os.path.dirname(stale))
        open(stale, "w").close()
        dest = dist(tmp, "Moon", "1.2", os.path.join(tmp, "stage"), out)
        assert dest == os.path.join(out, "Moon", "2") and not os.path.exists(stale)
        assert dist(tmp, "Moon", "1.2", os.path.join(tmp, "stage"), out, True) == dest
        for release, replace in (("1.2", False), ("1.3", False), ("1.3", True)):  # never over another base
            try:
                dist(tmp, "Moon", release, os.path.join(tmp, "stage"), out, replace)
                raise AssertionError("dist replaced version 2 (base %s, replace %s)" % (release, replace))
            except SystemExit as e:
                assert "bump version" in str(e), e
        manifest = json.load(open(os.path.join(dest, "world.json"), encoding="utf-8"))
        assert manifest["baseRelease"] == "1.2" and manifest["name"] == "Mond" and manifest["unlockLevel"] == 3
        files = {e["name"]: e for e in manifest["files"]}
        assert sorted(files) == ["MoonWattlands-Mac.pak", "MoonWattlands-Mac.ucas", "MoonWattlands-Mac.utoc"]
        assert files["MoonWattlands-Mac.ucas"]["size"] == 3000000
        assert files["MoonWattlands-Mac.ucas"]["sha256"] == hashlib.sha256(b"u" * 3000000).hexdigest()
        assert files["MoonWattlands-Mac.utoc"]["sha256"] == hashlib.sha256(b"").hexdigest()
        # index: the version on disk is listed whole, stray files are not, a wrong size stops it
        open(os.path.join(out, ".DS_Store"), "w").close()
        assert [w["version"] for w in write_index(out)] == [2]
        with open(os.path.join(out, "index.json"), encoding="utf-8") as f:
            assert json.load(f) == {"worlds": [manifest]}
        with open(os.path.join(dest, "MoonWattlands-Mac.pak"), "ab") as f:
            f.write(b"x")
        try:
            write_index(out)
            raise AssertionError("index offers a file with another size")
        except SystemExit as e:
            assert "MoonWattlands-Mac.pak" in str(e), e
        os.remove(os.path.join(paks, "MoonWattlands-Mac.ucas"))
        try:
            dist(tmp, "Moon", "1.2", os.path.join(tmp, "stage"), out, True)
            raise AssertionError("dist without .ucas passed")
        except SystemExit as e:
            assert "MoonWattlands-Mac.ucas" in str(e), e
        try:
            dist(tmp, "Sun", "1.2", os.path.join(tmp, "stage"), out)
            raise AssertionError("dist without a plugin passed")
        except FileNotFoundError:
            pass

        # check-base: complete base passes; a missing map and a staged world plugin are reported
        ini = os.path.join(tmp, "DefaultGame.ini")
        with open(ini, "w", encoding="utf-8") as f:
            f.write('[/Script/UnrealEd.ProjectPackagingSettings]\n+MapsToCook=(FilePath="/Game/Maps/Menu")\n'
                    '+MapsToCook=(FilePath="/Game/Maps/Ice")\n+DirectoriesToAlwaysCook=(Path="/Game/Music")\n')
        staging = os.path.join(tmp, "base")
        os.makedirs(staging)
        ufs = os.path.join(staging, "Manifest_UFSFiles_Mac.txt")
        good = ("Engine/Content/Maps/Entry.umap\t1601-01-01T00:00:00.000Z\n"
                "Wattlands/Content/Maps/Menu.umap\t1601-01-01T00:00:00.000Z\n"
                "Wattlands/Content/Maps/Ice.umap\t1601-01-01T00:00:00.000Z\n"
                "Wattlands/Content/Music/Intro.uasset\t1601-01-01T00:00:00.000Z\n"
                "Wattlands/Scripts/coast_network.json\t1601-01-01T00:00:00.000Z\n")
        with open(ufs, "w", encoding="utf-8") as f:
            f.write(good)
        assert check_base(staging, ini) == []
        # 127.3: the Coast's road network is missing
        with open(ufs, "w", encoding="utf-8") as f:
            f.write(good.replace("coast_network", "other"))
        assert check_base(staging, ini) == ["runtime file not staged: Wattlands/Scripts/coast_network.json"]
        # a difference-only cook: every map, but the shared always-cooked folder is missing
        with open(ufs, "w", encoding="utf-8") as f:
            f.write(good.replace("Music/Intro", "MusicBox/Intro"))
        assert check_base(staging, ini) == ["nothing staged from always-cooked folder Wattlands/Content/Music/"]
        with open(ufs, "w", encoding="utf-8") as f:
            f.write(good.replace("Ice.umap", "Ice_BuiltData.uasset")
                    + "Wattlands/Plugins/Worlds/Moon/Moon.uplugin\t2026-12-05T00:00:00.000Z\n")
        problems = check_base(staging, ini)
        assert problems == ["map not staged: Wattlands/Content/Maps/Ice.umap",
                            "world plugin in the base: Wattlands/Plugins/Worlds/Moon/Moon.uplugin"], problems
        with open(os.path.join(staging, "Manifest_NonUFSFiles_Mac.txt"), "w", encoding="utf-8") as f:
            f.write("Wattlands/Plugins/Worlds/Moon/Content/Paks/Mac/MoonWattlands-Mac.pak\n")
        assert len(check_base(staging, ini)) == 3
    print("world_package selftest ok")


def main(args):
    if args == ["--selftest"]:
        selftest()
    elif len(args) == 3 and args[0] == "cook-mode" and args[1] in ("on", "off"):
        cook_mode(ROOT, args[2], args[1] == "on")
    elif args[:1] == ["dist"] and (len(args) == 5 or len(args) == 6 and args[5] == "--replace"):
        print(dist(ROOT, *args[1:5], replace=len(args) == 6))
    elif args[:1] == ["check-version"] and (len(args) == 4 or len(args) == 5 and args[4] == "--replace"):
        with open(os.path.join(plugin_dir(ROOT, args[1]), "world.json"), encoding="utf-8") as f:
            check_version(args[1], json.load(f)["version"], args[2], args[3], len(args) == 5)
    elif len(args) == 2 and args[0] == "index":
        for w in write_index(args[1]):
            print("  %s %d for base %s" % (w["id"], w["version"], w["baseRelease"]))
    elif len(args) in (2, 3) and args[0] == "check-base":
        problems = check_base(args[1], args[2] if len(args) == 3 else os.path.join(ROOT, "Config", "DefaultGame.ini"))
        for p in problems:
            print("  " + p, file=sys.stderr)
        if problems:
            raise SystemExit("base staging in %s is not a complete base (%d problems)" % (args[1], len(problems)))
        print("  base staging complete, no world plugin in it")
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
