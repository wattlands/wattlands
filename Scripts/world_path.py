"""69.6: where the map of a world lives. A world with a plugin under Plugins/Worlds/<Id>/ is a download world and lives
there (/<Id>/Maps/<Id>), the others are part of the game (/Game/Maps/<Id>). The editor mounts the plugin folders by
itself (Wattlands.cpp), so both kinds open the same way.

  world_path.py map <World>     package path, for the command line of the game
  world_path.py file <World>    the .umap on disk
  world_path.py --selftest
"""
import os
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def is_download(name, root=ROOT):
    return os.path.isfile(os.path.join(root, "Plugins", "Worlds", name, name + ".uplugin"))


def map_path(name, root=ROOT):
    return "/%s/Maps/%s" % (name, name) if is_download(name, root) else "/Game/Maps/" + name


def map_file(name, root=ROOT):
    base = os.path.join(root, "Plugins", "Worlds", name) if is_download(name, root) else root
    return os.path.join(base, "Content", "Maps", name + ".umap")


def all_maps(root=ROOT):
    """Every map that is built, base and download worlds alike."""
    names = set()
    for folder in [root] + [os.path.join(root, "Plugins", "Worlds", n) for n in _entries(root, "Plugins", "Worlds")]:
        names.update(n[:-5] for n in _entries(folder, "Content", "Maps") if n.endswith(".umap"))
    return sorted(n for n in names if os.path.isfile(map_file(n, root)))


def _entries(*parts):
    path = os.path.join(*parts)
    return os.listdir(path) if os.path.isdir(path) else []


def selftest():
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, "Plugins", "Worlds", "Moon"))
        assert map_path("Moon", tmp) == "/Game/Maps/Moon"  # a folder without a descriptor is no world
        open(os.path.join(tmp, "Plugins", "Worlds", "Moon", "Moon.uplugin"), "w").close()
        assert map_path("Moon", tmp) == "/Moon/Maps/Moon"
        assert map_file("Moon", tmp) == os.path.join(tmp, "Plugins/Worlds/Moon/Content/Maps/Moon.umap")
        assert map_path("City", tmp) == "/Game/Maps/City"
        for name in ("City", "Moon"):
            os.makedirs(os.path.dirname(map_file(name, tmp)))
            open(map_file(name, tmp), "w").close()
        assert all_maps(tmp) == ["City", "Moon"]
        assert map_file("City", tmp) == os.path.join(tmp, "Content/Maps/City.umap")
    print("world_path selftest ok")


if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]:
        selftest()
    elif len(sys.argv) == 3 and sys.argv[1] in ("map", "file"):
        print((map_path if sys.argv[1] == "map" else map_file)(sys.argv[2]))
    else:
        raise SystemExit(__doc__)
