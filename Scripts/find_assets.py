"""Searches the free asset sources and says what stands between a hit and /Game.

Sources with a JSON API: Poly Haven (CC0), ambientCG (CC0), Fab (unofficial search endpoint,
free listings only unless --paid), Sketchfab (v3 search, downloadable only), Quaternius (CC0 pack
index). OpenGameArt has no API; its search page is read as HTML (licence per asset).

The CONVERT column is the point of the tool: glTF goes into import_assets.py as it is, FBX/OBJ
need a Blender step (Scripts/make_fab_models.py, make_palm_models.py), a Fab UE pack comes
through the launcher vault as .uasset and is not converted at all. Docs/assets-quellen.md has the
long version; sources without an API (Kenney, KayKit, Poly Pizza, Freesound, Sonniss) stay manual
and are listed there with their search URLs.

Usage:
  python3 -I Scripts/find_assets.py palm
  python3 -I Scripts/find_assets.py rock --kind material --source ambientcg --limit 5
  python3 -I Scripts/find_assets.py "larch tree" --cc0 --json > hits.json
  python3 -I Scripts/find_assets.py --selftest

Answers are cached under Saved/AssetSearch for 14 days (--refresh fetches again, --offline
refuses the network).
"""
import argparse
import hashlib
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
CACHE = os.path.join(ROOT, "Saved", "AssetSearch")
TTL = 14 * 24 * 3600
HEADERS = {"User-Agent": "Wattlands-asset-search/1.0"}
SOURCES = ("polyhaven", "ambientcg", "fab", "sketchfab", "quaternius", "opengameart")

OFFLINE = False
REFRESH = False


class OfflineError(Exception):
    pass


def fetch(url):
    """The response body, from the cache when it is younger than TTL."""
    path = os.path.join(CACHE, hashlib.sha1(url.encode()).hexdigest()[:16] + ".bin")
    if not REFRESH and os.path.exists(path) and time.time() - os.path.getmtime(path) < TTL:
        with open(path, "rb") as f:
            return f.read()
    if OFFLINE:
        raise OfflineError("not in the cache and --offline: " + url)
    request = urllib.request.Request(url, headers=HEADERS)
    body = urllib.request.urlopen(request, timeout=30).read()
    os.makedirs(CACHE, exist_ok=True)
    # Written aside and renamed: an interrupted write must not leave a truncated file with a fresh mtime
    with open(path + ".tmp", "wb") as f:
        f.write(body)
    os.replace(path + ".tmp", path)
    return body


def hit(name, source, key, url, license, formats, convert):
    return {"name": name, "source": source, "id": key, "url": url, "license": license,
            "formats": formats, "convert": convert}


def words_of(query):
    return [w for w in re.findall(r"[a-z0-9]+", query.lower()) if len(w) > 1]


def matches(words, *fields):
    """Every word of the query starts a word in one of the fields (name, id, tags).

    A plain substring test would put Quaternius' "Modular Character Outfits" under a search for
    larch (modu-larch-aracter); the prefix boundary keeps compounds like palm/palms matching."""
    text = " ".join(str(f).lower().replace("-", " ").replace("_", " ") for f in fields if f)
    return all(re.search(r"(?<![a-z0-9])" + re.escape(w), text) for w in words)


# --- Poly Haven ------------------------------------------------------------------------------
# /assets?t=models returns the whole catalogue (about 550 kB for models), one request per kind
PH_KINDS = {"model": "models", "material": "textures", "hdri": "hdris"}
PH_FORMATS = {"models": "glTF, blend, fbx", "textures": "JPG, EXR", "hdris": "HDR, EXR"}


def parse_polyhaven(index, words, kind):
    """kind is the API's own name: models, textures or hdris."""
    out = []
    for key, asset in index.items():
        if not matches(words, key, asset.get("name"), " ".join(asset.get("tags") or []),
                       " ".join(asset.get("categories") or [])):
            continue
        out.append(hit(asset.get("name") or key, "polyhaven", key,
                       "https://polyhaven.com/a/" + key, "CC0", PH_FORMATS[kind], "-"))
    return out


def search_polyhaven(query, kind, limit):
    words = words_of(query)
    kinds = [PH_KINDS[kind]] if kind in PH_KINDS else list(PH_KINDS.values())
    out = []
    for k in kinds:
        out += parse_polyhaven(json.loads(fetch("https://api.polyhaven.com/assets?t=" + k)), words, k)
    return out


# --- ambientCG -------------------------------------------------------------------------------
# ambientCG has no 3D models: the catalogue is materials, HDRIs, atlases and decals
AC_KINDS = {"material": "Material", "hdri": "HDRI"}


AC_FORMATS = {"Material": "JPG, PNG", "HDRI": "EXR, HDR"}


def parse_ambientcg(answer, words):
    out = []
    for asset in answer.get("foundAssets") or []:
        if not matches(words, asset.get("assetId"), asset.get("displayName"),
                       " ".join(asset.get("tags") or [])):
            continue
        datatype = asset.get("dataTypeName") or asset.get("dataType") or "Material"
        formats = [a for a in AC_FORMATS.get(datatype, "").split(", ") if a]
        if not formats:   # terrain, atlas or decal: report the download attributes instead
            for folder in (asset.get("downloadFolders") or {}).values():
                for category in (folder.get("downloadFiletypeCategories") or {}).values():
                    formats += [d.get("attribute", "") for d in category.get("downloads") or []]
            formats = sorted({f for f in formats if f})[:4]
        convert = "FBX/glTF -> GLB (Blender)" if not formats or datatype not in AC_FORMATS else "-"
        out.append(hit(asset.get("displayName") or asset.get("assetId"), "ambientcg",
                       asset.get("assetId"), "https://ambientcg.com/view?id=" + str(asset.get("assetId")),
                       "CC0", ", ".join(formats) or datatype, convert))
    return out


def search_ambientcg(query, kind, limit):
    if kind not in AC_KINDS and kind:
        return []
    datatype = AC_KINDS.get(kind, "Material")
    url = ("https://ambientcg.com/api/v2/full_json?q=" + urllib.parse.quote(query) +
           "&type=" + datatype + "&limit=48&include=downloadData")
    return parse_ambientcg(json.loads(fetch(url)), words_of(query))


# --- Fab (unofficial search endpoint of the website) -----------------------------------------
# Fab lists helper formats next to the real ones ("converted-files", "additional-files")
# Fab calls an Unreal pack "unreal-engine"; "uasset" is the older name of the same thing
FAB_FORMATS = {"fbx", "obj", "blend", "gltf", "glb", "uasset", "unreal-engine", "uefn", "usd", "usdz",
              "ma", "mb", "max", "c4d"}


def fab_convert(formats):
    """The conversion step for a Fab listing's formats (codes like fbx, uasset, obj)."""
    codes = set(formats)
    if codes & {"uasset", "unreal-engine", "uefn"}:
        return "Vault (.uasset, no conversion)"
    if codes & {"fbx", "obj", "blend", "max", "ma", "mb", "c4d"}:
        return "FBX/OBJ -> GLB (Blender)"
    if codes & {"gltf", "glb"}:
        return "-"
    return "-" if not codes else ",".join(sorted(codes))


def parse_fab(answer, words, free_only):
    out = []
    for listing in answer.get("results") or []:
        tags = tag_names(listing.get("tags"))
        if not matches(words, listing.get("title"), tags):
            continue
        if free_only and not listing.get("isFree"):
            continue   # the endpoint's is_free=1 is not reliable
        formats = [f.get("assetFormatType", {}).get("code", "")
                   for f in listing.get("assetFormats") or []]
        formats = sorted({f for f in formats if f in FAB_FORMATS}) or sorted(set(formats))
        # Most free listings are CC BY, not Fab Standard: the listing's own licence names say which
        cc = sorted({l.get("name", "") for l in listing.get("licenses") or [] if l.get("isCc")})
        license = ("Fab " + ", ".join(cc) if cc else "Fab Standard") + \
            (" (free)" if listing.get("isFree") else " (paid)")
        out.append(hit(listing.get("title") or listing.get("uid"), "fab", listing.get("uid"),
                       "https://www.fab.com/listings/" + str(listing.get("uid")),
                       license, ", ".join(formats) or "-", fab_convert(formats)))
    return out


def search_fab(query, kind, limit, paid):
    url = "https://www.fab.com/i/listings/search?q=" + urllib.parse.quote(query)
    if not paid:
        url += "&is_free=1"
    return parse_fab(json.loads(fetch(url)), words_of(query), not paid)


# --- Sketchfab -------------------------------------------------------------------------------
def tag_names(tags):
    """Sketchfab and Fab send tags as objects, Poly Haven and ambientCG as strings."""
    return " ".join(t.get("name", "") if isinstance(t, dict) else str(t) for t in tags or [])


def parse_sketchfab(answer, words):
    out = []
    for model in answer.get("results") or []:
        if not matches(words, model.get("name"), tag_names(model.get("tags"))):
            continue
        license = (model.get("license") or {}).get("label") or "?"
        out.append(hit(model.get("name") or model.get("uid"), "sketchfab", model.get("uid"),
                       "https://sketchfab.com/models/" + str(model.get("uid")),
                       license, ", ".join(model.get("archives") or {})[:40] or "glTF",
                       "GLB archive (account/token)"))
    return out


def search_sketchfab(query, kind, limit, cc0):
    if kind in ("material", "hdri"):
        return []   # Sketchfab's search only knows models
    url = ("https://api.sketchfab.com/v3/search?type=models&downloadable=true&count=24&q=" +
           urllib.parse.quote(query))
    if cc0:
        url += "&licenses=cc0"
    return parse_sketchfab(json.loads(fetch(url)), words_of(query))


# --- Quaternius (static pack index, CC0) -----------------------------------------------------
def parse_quaternius(page, words):
    out = []
    seen = set()
    for slug, label in re.findall(r'href="/packs/([a-z0-9]+)\.html"[^>]*>(?:\s*<[^>]+>)*\s*([^<]{1,80})',
                                  page, re.I):
        slug = slug.lower()
        if slug in seen or not matches(words, slug, label):
            continue
        seen.add(slug)
        out.append(hit(label.strip() or slug, "quaternius", slug,
                       "https://quaternius.com/packs/" + slug + ".html", "CC0",
                       "glTF, FBX, OBJ", "FBX/OBJ -> GLB (Blender)"))
    return out


def search_quaternius(query, kind, limit):
    if kind in ("material", "hdri"):
        return []   # pack index of models only
    return parse_quaternius(fetch("https://quaternius.com/").decode("utf-8", "replace"), words_of(query))


# --- OpenGameArt (HTML search; the licence stands on each asset's page) ----------------------
OGA_3D = "10"  # field_art_type_tid of "3D Art"


def parse_opengameart(page, words):
    out = []
    seen = set()
    for slug, label in re.findall(r'class="art-preview-title"><a href="/content/([a-z0-9-]+)">([^<]+)</a>',
                                  page):
        if slug in seen or not matches(words, label, slug.replace("-", " ")):
            continue
        seen.add(slug)
        out.append(hit(label.strip(), "opengameart", slug, "https://opengameart.org/content/" + slug,
                       "per asset (often CC0)", "obj, fbx, zip", "unpack, OBJ/FBX -> GLB (Blender)"))
    return out


def search_opengameart(query, kind, limit):
    if kind in ("material", "hdri"):
        return []  # the search has no such filter; textures rarely beat Poly Haven/ambientCG
    url = ("https://opengameart.org/art-search-advanced?keys=" + urllib.parse.quote(query) +
           "&field_art_type_tid[]=" + OGA_3D)
    return parse_opengameart(fetch(url).decode("utf-8", "replace"), words_of(query))


def search(source, query, kind, limit, paid, cc0):
    if source == "polyhaven":
        return search_polyhaven(query, kind, limit)
    if source == "ambientcg":
        return search_ambientcg(query, kind, limit)
    if source == "fab":
        return search_fab(query, kind, limit, paid)
    if source == "sketchfab":
        return search_sketchfab(query, kind, limit, cc0)
    if source == "quaternius":
        return search_quaternius(query, kind, limit)
    return search_opengameart(query, kind, limit)


# --- Output ----------------------------------------------------------------------------------
def rank(row):
    """CC0 first, then the free Fab and per-asset licences, then the rest; alphabetical inside."""
    license = row["license"].lower()
    tier = 0 if license.startswith("cc0") else 1 if "(free)" in license else 2
    return (tier, row["source"], row["name"].lower())


def print_table(rows):
    width = min(max(len(r["name"]) for r in rows), 44)
    print("%-11s %-*s %-20s %-22s %s" % ("source", width, "name", "licence", "formats", "convert"))
    for r in rows:
        print("%-11s %-*s %-20s %-22s %s" % (r["source"], width, r["name"][:width],
                                             r["license"][:20], r["formats"][:22], r["convert"]))
        print("%-11s %s" % ("", r["url"]))


def selftest():
    errors = []
    def expect(cond, what):
        if not cond:
            errors.append(what)

    ph = {"fir_tree_01": {"name": "Fir Tree 01", "tags": ["tree", "forest"], "categories": []},
          "street_lamp_01": {"name": "Street Lamp 01", "tags": ["lamp", "street"], "categories": []}}
    rows = parse_polyhaven(ph, words_of("fir"), "models")
    expect(len(rows) == 1 and rows and rows[0]["license"] == "CC0" and rows[0]["convert"] == "-",
           "polyhaven: one fir hit, CC0, no conversion")
    expect(rows and "https://polyhaven.com/a/fir_tree_01" == rows[0]["url"], "polyhaven: url")

    ac = {"foundAssets": [{"assetId": "Rock030", "displayName": "Rock 030", "dataType": "Material",
                           "tags": ["rock"],
                           "downloadFolders": {"default": {"downloadFiletypeCategories": {"zip": {
                               "downloads": [{"attribute": "1K-JPG"}, {"attribute": "2K-PNG"}]}}}}}]}
    rows = parse_ambientcg(ac, words_of("rock"))
    expect(len(rows) == 1 and rows and rows[0]["formats"] == "JPG, PNG" and rows[0]["convert"] == "-",
           "ambientcg: material formats, no conversion")
    hdri = {"foundAssets": [{"assetId": "StudioSmall01", "displayName": "Studio Small 01",
                             "dataTypeName": "HDRI", "tags": ["studio"]}]}
    rows = parse_ambientcg(hdri, words_of("studio"))
    expect(len(rows) == 1 and rows and rows[0]["formats"] == "EXR, HDR" and rows[0]["convert"] == "-",
           "ambientcg: an HDRI is no model, no conversion")

    fab = {"results": [
        {"title": "Beech Tree", "uid": "u1", "isFree": True, "tags": [{"name": "tree"}],
         "licenses": [{"name": "CC-BY", "isCc": True}],
         "assetFormats": [{"assetFormatType": {"code": "fbx"}},
                          {"assetFormatType": {"code": "unreal-engine"}}]},
        {"title": "Beech Tree Pro", "uid": "u2", "isFree": False, "tags": [{"name": "tree"}],
         "assetFormats": [{"assetFormatType": {"code": "gltf"}}]},
        {"title": "Unrelated", "uid": "u3", "isFree": True, "tags": [], "assetFormats": []}]}
    rows = parse_fab(fab, words_of("beech"), False)
    expect(len(rows) == 2, "fab: query filter drops the unrelated listing")
    expect(len(parse_fab(fab, words_of("beech"), True)) == 1, "fab: free only drops the paid listing")
    expect(rows and rows[0]["convert"].startswith("Vault"), "fab: an unreal-engine pack goes through the vault")
    expect(rows and rows[0]["license"] == "Fab CC-BY (free)", "fab: a CC BY listing says so")
    expect(rows and rows[1]["license"] == "Fab Standard (paid)", "fab: paid listings keep their label")

    sf = {"results": [{"name": "Palm", "uid": "s1", "tags": ["palm"],
                       "license": {"label": "CC0 Public Domain"},
                       "viewerUrl": "https://sketchfab.com/3d-models/palm-s1", "archives": {"gltf": "gltf"}}]}
    rows = parse_sketchfab(sf, words_of("palm"))
    expect(rows and rows[0]["license"] == "CC0 Public Domain", "sketchfab: licence label")

    q = '<a href="/packs/farmanimals.html" class="pack"><h3>Farm Animals</h3></a>' \
        '<a href="/packs/spaceships.html"><h3>Spaceships</h3></a>'
    rows = parse_quaternius(q, words_of("farm"))
    expect(len(rows) == 1 and rows and rows[0]["id"] == "farmanimals", "quaternius: pack filter")
    expect(search("sketchfab", "palm", "material", 5, False, False) == [],
           "kind: model-only sources skip a material search")

    oga = ('<span class="art-preview-title"><a href="/content/palm-tree-v2">Palm tree v2</a></span>'
           '<span class="art-preview-title"><a href="/content/other">Other</a></span>')
    rows = parse_opengameart(oga, words_of("palm"))
    expect(len(rows) == 1 and rows[0]["url"].endswith("/content/palm-tree-v2"), "opengameart: html rows")

    rows = [{"source": "fab", "name": "B", "license": "Fab CC-BY (free)"},
            {"source": "polyhaven", "name": "Z", "license": "CC0"},
            {"source": "ambientcg", "name": "A", "license": "CC0"}]
    expect([r["name"] for r in sorted(rows, key=rank)] == ["A", "Z", "B"], "rank: CC0 before Fab")

    expect(not matches(words_of("larch"), "modularcharacter", "Modular Character Outfits"),
           "matches: no larch inside modular char-")
    expect(matches(words_of("palm"), "palm_tree_bark"), "matches: compounds still match")
    expect(matches(words_of("farm animal"), "Farm Animals"), "matches: several words in one label")

    if errors:
        for e in errors:
            print("selftest FAILED:", e)
        return 1
    print("selftest ok")
    return 0


def main(argv):
    global OFFLINE, REFRESH
    ap = argparse.ArgumentParser(description="Search free asset sources (Wattlands).")
    ap.add_argument("query", nargs="*", help="words, all of them must match name/id/tags")
    ap.add_argument("--kind", default="", choices=["", "model", "material", "hdri"])
    ap.add_argument("--source", default="", help="comma list of: " + ", ".join(SOURCES))
    ap.add_argument("--limit", type=int, default=10, help="hits per source (default 10)")
    ap.add_argument("--cc0", action="store_true", help="only CC0 (public release rule)")
    ap.add_argument("--paid", action="store_true", help="Fab: paid listings too (default free only)")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--refresh", action="store_true", help="ignore the cache")
    ap.add_argument("--offline", action="store_true", help="cache only, no network")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv)
    if args.selftest:
        return selftest()
    OFFLINE, REFRESH = args.offline, args.refresh
    query = " ".join(args.query).strip()
    if not words_of(query):
        ap.error("the query needs a word of at least two letters")   # an empty word list matches all
    wanted = [s.strip() for s in args.source.split(",") if s.strip()] or list(SOURCES)
    unknown = [s for s in wanted if s not in SOURCES]
    if unknown:
        ap.error("unknown source(s): " + ", ".join(unknown) + " — one of " + ", ".join(SOURCES))

    rows, failed = [], []
    for source in wanted:
        try:
            rows += search(source, query, args.kind, args.limit, args.paid, args.cc0)[:args.limit]
        except Exception as error:   # one empty or changed source must not kill the other hits
            failed.append("%s (%s)" % (source, error))
    if args.cc0:
        rows = [r for r in rows if r["license"].lower().startswith("cc0")]
    rows.sort(key=rank)

    if args.json:
        print(json.dumps(rows, indent=2, ensure_ascii=False))
    elif rows:
        print_table(rows)
        print("\n%d hits — convert: \"-\" = import directly, \"Blender\" = FBX/OBJ -> GLB"
              " (make_fab_models.py), \"Vault\" = launcher (.uasset)" % len(rows))
    if failed:
        print("failed: " + "; ".join(failed), file=sys.stderr)
    return 0 if rows else 1


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")   # asset names carry umlauts and CJK
    sys.exit(main(sys.argv[1:]))
