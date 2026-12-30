# Concept: content packs downloaded from wattlands.fun

Idea of 28.12.2026. Status: approach A is proven by the cooker spike (130.1, section 5, 28.12.2026);
130.2 (store), 130.3 (gate), 130.4 (packaging, 1.5 package), 130.5 (docs and clean-profile proof,
section 5a) and 130.6 (optional world packs on demand, section 5b) are done.

## 1. Problem

The Mac package is 2.6 GB: 2.1 GB `Wattlands-Mac.ucas` (cooked content) and about 520 MB of code and
engine (`Contents/MacOS/Wattlands` 422 MB, engine binaries 80 MB). The content changes slowly, the code
often, yet every release ships a new 2.3 GB DMG.

Decisions (28.12.2026):

| Question | Decision |
|---|---|
| First install | Small DMG (~350 MB, app only); first start downloads the base packs with progress (since 130.6: shared assets + Jungle + City, 6 packs, ~1.7 GB; 130.5 proof had all 14 packs) |
| Pack split | Shared assets in groups + one pack per built-in world |
| When loaded | All required packs on first start, later only packs whose files changed; since 130.6 (user decision 28.12.2026) only Jungle and City are in the base installation, the other eight built-in worlds download on demand in the world page |
| App updates | Unchanged: "new version" row opens the DMG; the smaller app replaces the old one, installed packs stay |
| Platforms | Mac only at first, like `package_world.sh` |

Not part of it: auto-updating the app binary, changing asset paths `/Game/…`, a full installer for
offline first install (possible later add-on).

## 2. What already exists

- `UWLWorldStore` (`Source/Wattlands/WLWorldStore.h/.cpp`): fetches an index over HTTPS (TLS or
  loopback only), downloads each file to `Saved/` with size and sha256 check, mounts the pak set with
  `FCoreDelegates::MountPak`, keeps state per world. Proven with Sella Ronda
  (`Docs/konzept-welt-download.md`).
- Static hosting on `https://wattlands.fun/worlds/` with `index.json`, no server, no account.
- Update check (`WLUpdate.h`, `api/version.json`) and the `-wlupdatesource=<url>` flag for tests.

## 3. Approaches

| Way | What | Trade-off |
|---|---|---|
| **A. Cook chunking (chosen)** | `bGenerateChunks=True` in `ProjectPackagingSettings`; package chunk lists assign packages to chunks (section 5), cooker emits one pak set per chunk, all keeping `/Game/` paths | No asset-path migration. Proven on UE 5.9 (130.1): separate IoStore containers per chunk mount from outside the bundle |
| B. Content plugins like Sella | Move shared assets and worlds into `Plugins/**`, reuse the Sella DLC cook and store | Proven machinery, but every `/Game/…` reference in C++, config and scripts moves, and the Sella store skips the AssetRegistry |
| C. One pack only | App + one 2 GB content pack | Simplest, but every content change re-downloads 2 GB |

## 4. Design (approach A)

### Packs

Chunk 0 (`Core`, stays in the app, not downloaded): everything the Menu map loads before the first
pack is mounted. The App spawns the player's `AWLBike` already on the Menu map; its `BeginPlay` loads the
rider, the bike model and the music track by text path, and the Menu floor material `M_Road` references
the PolyHaven asphalt textures. So Core is: `Maps/Menu`, `Materials`, `Bikes`, `Rider`, `Music`, `UI`,
`WorldShots`, `Trainer`, `Ads`, `PolyHaven/Textures/asphalt_02`, `PolyHaven/Textures/asphalt_track`
and the engine content — about 150 MB of loose content.

Downloaded packs, one package list per pack (`Scripts/content_package.py`, chunk id = position + 1):

- `Nature`: PolyHaven (without the two asphalt texture folders), Palms, Pine_Imposter_Pack,
  German_Forest, Fab
- `Roads`: SM_Roads_05, SM_Concrete_07, AmbientCG
- `Props`: People, Vehicles, Quaternius, Sketchfab
- `Audio`: Ambience
- one per built-in world: the map plus the world's own folders: City, Coast, Desert, Ice, Jungle,
  Station (Space, SpaceKit), Villages (Villages, Sella houses); Alps, Neon and Stelvio are the map only
  (they use the shared groups)

130.6: only Jungle and City belong to the base installation. The other eight world packs (Coast, Desert,
Ice, Station, Villages, Alps, Neon, Stelvio) are marked `"optional": true` in the index and the pack
lists (`PACKS` in `Scripts/content_package.py`); the gate does not download them on first start. The
world page lists those worlds with their pack size and installs a pack on demand (section "Optional
world packs" below). The base installation is then the four shared packs plus City and Jungle: 1690 MB
decimal [1611 MiB], the optional worlds 311 MB [296 MiB].

The split is by folder, the package lists are the only place that defines it (section 5); a group can be
split further at the cost of one line. Sella Ronda stays a world download (`Plugins/Worlds/Sella`).
Packages that are in no list stay in chunk 0. A listed package goes to its chunk only; its
dependencies keep the chunk they are listed in or default to chunk 0. All packs needed to open a world
are mounted before the Menu is usable (130.3), so a world map may reference assets of a shared pack or of
another world pack; an optional world pack is mounted the moment its download finishes.

Why not `Bikes`/`Rider`/`Music` as a downloaded pack as first planned: they are loaded while the Menu
map is already running and before the gate, and `WLGear`/`WLDownload` caching would remember the failed
text-path loads for the whole session. Deferring those loads until after the gate would touch the bike
startup code for little gain; the three folders are smaller than one world.

### Website

`https://wattlands.fun/content/index.json` on the Mac, `https://wattlands.fun/content/windows/index.json`
on Windows (130.7; same shape as `/worlds/index.json`):

```json
{"packs": [
  {"id": "Nature", "version": 4, "baseRelease": "1.5", "files": [
    {"name": "pakchunk1-Mac.pak", "size": 5678, "sha256": "…"},
    {"name": "pakchunk1-Mac.ucas", "size": 123456789, "sha256": "…"},
    {"name": "pakchunk1-Mac.utoc", "size": 1234, "sha256": "…"}]},
  {"id": "Coast", "version": 2, "optional": true, "baseRelease": "1.5", "files": [
    {"name": "pakchunk6-Mac.pak", "size": 5678, "sha256": "…"},
    {"name": "pakchunk6-Mac.ucas", "size": 89556448, "sha256": "…"},
    {"name": "pakchunk6-Mac.utoc", "size": 1234, "sha256": "…"}]}
]}
```

Files under `https://wattlands.fun/content/<Id>/<version>/` (`Dist/Content` is that folder, uploaded
like `Dist/Worlds`: pak sets first, `index.json` last), written by `Scripts/content_package.py dist`.
Windows packs (130.7) lie under `https://wattlands.fun/content/windows/<Id>/<version>/` with their own
`index.json`; `Scripts/windows.ps1 package` writes that folder as `Dist\Content\windows`, uploaded the
same way. Cooked pak sets differ per platform (`pakchunk<N>-Mac.*` / `pakchunk<N>-Windows.*`), so the
two sets never share a folder or a version counter.
`index.json` offers the newest version of each pack, in pack order (the download order). Next to the
pak set each version folder carries a `pack.json` (the same entry: id, version, baseRelease, files, and
`"optional": true` for the eight optional world packs; a missing field means required, a non-boolean
value drops the entry).
The version is a counter: the script bumps it only when a file's bytes change, so re-packaging
unchanged content keeps the version and installed apps download nothing. The relay does not serve
`/content`; tests use a plain local HTTP server or the website folder (`-wlcontentsource=`).

### Client

`UWLContentStore` (`Source/Wattlands/WLContentStore.h/.cpp`) and the gate in `AWLHud`:

1. The app starts on the `Menu` map, which is chunk 0. In `UWLContentStore::Initialize`, before the
   first level loads, the store reads the cached index (`Saved/Content/index-<app release>.json`) and
   mounts the newest installed version of every installed pack (`FCoreDelegates::MountPak`), whether or
   not the index knows it; installed older versions are pruned after an update. Mounted packs keep the
   `/Game/` paths.
2. The gate (`AWLHud::TickContentGate`) runs only in a packaged Mac or Windows app with
   `[Wattlands.Content] bContentPacks=True` (in `Config/DefaultGame.ini`; Windows since 130.7) or with
   `-wlcontentgate` for a test (`-wlnocontentgate` forces it off; an editor build never gates without
   the flag). While it is active the HUD draws its loading panel over the
   already loaded Menu map and swallows input. It fetches `<source>/content/index.json`
   (`<source>/content/windows/index.json` on Windows, `WLContentStore::ContentPath()`)
   (`https://wattlands.fun`, `-wlcontentsource=<url>` for a test); a failed fetch falls back to the
   cached index.
3. The comparison is by version: a pack counts as installed when its newest `Saved/Content/<Id>/<version>/pack.json`
   has the offered version or a newer one (or the pack is not offered at all); missing or older is a
   download, a newer offer an update (only for the packs the gate loads, see "Optional world packs"
   below). Size and sha256 are checked per file after the download, not by
   re-hashing installed packs on every start; a changed file therefore has to get a new version, which
   `Scripts/content_package.py dist` ensures.
4. Packs to download run one after the other in index (= pack list) order with "x / y MB" on the
   loading panel: download to `*.tmp`, check size and sha256, rename, `pack.json` last, then mount. A
   failed pack does not block the others; Enter retries (and refetches the index when it came from the
   cache), Esc/M quits the app from the error screen. No resume inside a pack.
5. When every pack the gate loads (the required packs and every installed optional pack) is installed
   and mounted the gate closes and the menu is usable. A start with complete packs and a cached index
   skips the gate at once and works offline. A failed optional world pack (an update that cannot
   download, a mount that fails) does not hold the gate: it is logged and retried at the next start or
   in the world page; only a failed required pack shows the error screen.
6. No AssetRegistry merge: the runtime `AssetRegistry.bin` in chunk 0 lists the packages of all chunks
   (the cooker puts chunks without a unique registry into the master registry). The clean-profile run
   (section 5a) loaded City from its pack without a merge and without missing-asset warnings; text-path
   loads from packs logged their success there (`WL spectators: Rocketbox figures`, `WL vehicles:
   Sketchfab set`, `WL traffic signs: 77` from the Props pack).

Content lives in `Saved/Content` in Application Support (the sandbox container), outside the signed
bundle, so it survives an app update.

**Optional world packs (130.6).** Only required packs (and installed optional packs, whose newer offer
is an update) count for the gate: `WLContentStore::AutoDownload(Offer, Installed)` is true for a required
pack and for an optional pack that is already installed; `MissingBytes` uses the same rule. An optional
world pack that is not installed is never downloaded by the gate, and its world is not drivable yet:

- The world page lists all ten built-in worlds. An optional world without its pack shows its pack size
  (or "nicht erreichbar" when the index does not list it) in the row; the stage pill below the picture
  says "Enter: laden" (Coral "nicht erreichbar" without offer). Enter on the row starts
  `UWLContentStore::Download(Map)`; the pill shows "Lädt … x %" while it runs, "Enter: erneut laden"
  after a failure, "Enter: Welt laden" once the pack is mounted (the store mounts a finished pack at
  once, so the world is usable in the same session). A locked optional world names its level first.
- `WLWorlds::NeedsPackDownload(World, bPackMounted)` (`WLWorlds.h`) is the one place that decides it:
  packaged Mac and Windows builds only (`!WITH_EDITOR`, `PLATFORM_MAC || PLATFORM_WINDOWS`), `bOptionalPack
  && !bPackMounted`; an editor build has all worlds in its package and always returns false. `AWLHud::OpenWorld` (the
  world menu and F1–F9) refuses such a world with "{0}: im Weltmenü laden".
- The optional packs are mounted at GameInstance start when installed, like every installed pack;
  updates of an installed optional pack run in the gate on the next start (same rule as required packs).

### Packaging

- `Scripts/content_package.py` (selftested in `check.sh --py`): `lists` writes the package lists from
  the loose `Content/` tree to `Saved/ContentPacks/<Id>.txt`; `chunk-mode on|off` adds or removes
  `bGenerateChunks=True` and the `+PackageChunkListFiles=(ChunkId=N,File=…)` lines in
  `Config/DefaultGame.ini`; `dist <release> <staging> <out dir>` copies `pakchunk<N>-<Platform>.{pak,ucas,utoc}`
  (the platform token is read from the staging tree's `pakchunk0-<Platform>.pak`: `Mac` or `Windows`) to
  `<out dir>/<Id>/<version>/` with `pack.json` and writes `index.json`, including `"optional":
  true` for the packs marked optional in `PACKS` (130.6). When a pack's files are unchanged but its
  metadata changed (the optional flag), `dist` rewrites `pack.json` in place at the same version.
- `Scripts/package_mac.sh` writes the lists and switches chunking on only around its own cook (trap
  removes it again): a world DLC cook (`Scripts/package_world.sh`) must not run with `bGenerateChunks`,
  because staging then names the plugin pak `pakchunk0` inside the DLC name and the world store misses
  it. Chunk 0 (`pakchunk0-Mac.*`, `global.ucas/.utoc`) stays in the app; `package_mac.sh` deletes the
  other chunk paks from `Dist/Mac/Wattlands.app` and the DMG check fails if one is left. The DMG
  contains the app only. `Scripts/windows.ps1 package` does the same on Windows (130.7: `finally` removes
  the chunk settings again), runs `dist` into `Dist\Content\windows`, deletes the other chunk paks from
  `Dist\Windows\Wattlands\Content\Paks` and fails if one is left; the installer contains Core only.
- `[Wattlands.Content] bContentPacks=True` sits in `Config/DefaultGame.ini`; only the packaged Mac and
  Windows game read it (`WLContentStore::GateEnabled`: `WITH_EDITOR` and other platforms return before;
  Windows since 130.7), the gate also needs `-wlcontentgate` in an editor run.
- A running base cook has `bGenerateChunks=True` in `Config/DefaultGame.ini`; `Scripts/package_world.sh`
  refuses to start while it is there (a chunked DLC cook would misname the plugin pak).
- UE 5.9 prerequisite: `AllToolsets` must be in `Wattlands.uproject` with `TargetAllowList: ["Editor"]`.
  In 5.9 it is enabled by default and pulls MovieRenderPipeline → OpenColorIO into the game binary,
  but the cook disables it; the app then dies at start with "Missing global shader
  FOpenColorIOInvalidPixelShader" (5.8 has no such chain). With the Editor-only entry the binary has
  no OpenColorIO and starts (proof 130.1). The entry belongs in the 5.9 branch; the main checkout's
  uncommitted editor entry (`AllToolsets` without `TargetAllowList`) must not go into a release.
- `world_package.py check-base` stays for download worlds.

## 5. Cooker spike (130.1, 28.12.2026, UE 5.9) — result

Tested in a throwaway worktree (`content130`, UE 5.9, throwaway release `130spike`): City map + 131
packages under `/Game/City/` assigned to chunk 1. Evidence: `Saved/PacksSpike/` in the main checkout
(cook log, package list, chunk manifest, game logs, screenshot, the spike's uproject and config;
the OpenColorIO crash text is only in the `stdout-crash-*.txt` files — the in-app logs end before it).

- **Chunk assignment works with `PackageChunkListFiles`** (5.9, `Engine/AssetManagerSettings.h`):
  `[/Script/Engine.AssetManagerSettings]` + `+PackageChunkListFiles=(ChunkId=1,File="<list>")`, one long
  package name per line; needs `bGenerateChunks=True` in `[/Script/UnrealEd.ProjectPackagingSettings]`.
  The older route via a `PrimaryAssetTypesToScan` rule (`SpecificAssets`, `Rules.ChunkId`) was dropped:
  the 5.9 editor diagnostics showed the type ignored (`editor-diag-*.log`: "Conflicts with Map -
  Asset: City"), and no chunk-1 manifest resulted.
- **One pak set per chunk, `/Game/` paths unchanged:** staging wrote `pakchunk0-Mac.pak/.ucas/.utoc`
  (10,913,688 / 2,205,438,976 / 1,511,185 bytes) and `pakchunk1-Mac.pak/.ucas/.utoc` (1,501 /
  24,149,808 / 31,004 bytes). `global.ucas/.utoc` stay in the app.
  Chunk manifests: `Saved/Cooked/Mac/Wattlands/Metadata/ChunkManifest/pakchunk<N>.txt`.
- **Mount from outside the bundle works:** the app is sandboxed, so the chunk set lay in
  `.../Containers/de.wattlands.Wattlands/Data/Library/Application Support/Epic/Wattlands/Saved/ContentSpike/WorldCity/`;
  a copy of the staged app with `pakchunk1*` removed (re-signed ad hoc) mounted the set in module
  `StartupModule` with `FCoreDelegates::MountPak` before the map loaded. City loaded (routes logged),
  the City buildings, cars and materials rendered (the chunk also carried its shader library
  `Wattlands_Chunk1`), screenshot taken; without mounting, `LoadMap /Game/Maps/City` fails.
- **AssetRegistry:** not merged in the spike; map load and hard references worked (the game booted
  directly into the map; `OpenLevel` was not exercised). The engine writes the runtime registry of all
  chunks into the chunk-0 `AssetRegistry.bin` unless a chunk has a unique registry name (none here), so
  it should list the pack packages too; text-path loads from a pack are checked end to end in 130.5.
- **Cook time:** about 5 min in the full project, with all maps.

Still open:

- Startup order: nothing under `/Game/` may load before the mount; that is what Core in section 4
  covers.
- First start needs internet (accepted). Disk use: 2 GB in the app container in addition to the app.
- World-only assets inside shared folders (e.g. the Station's moon rocks in PolyHaven) stay in the
  shared pack; a world update that touches them also bumps the shared pack. Acceptable for now; a
  per-world list of such packages would split them out.

## 5a. Clean-profile proof (130.5, 28.12.2026) — result

Packaged 1.5 app from `Dist/Mac`, sandbox container `Saved` moved aside for a fresh profile, local HTTP
server serving a copy of `Dist/Content` (`-wlcontentsource=http://127.0.0.1:8124`, the stand-in for
`https://wattlands.fun/content/` which is not uploaded yet). Evidence: `Saved/PacksProof/`.

- **First start** (`first-start.log`, `http-first.log`, `first-start.png`): `gate on, 0 packs installed`,
  14 packs / 1908 MB (the gate prints MB for MiB), each pack downloaded, size and sha256 checked,
  mounted; `gate done, 1908 MB loaded, 14 packs`; 43 HTTP requests (index + 14 × 3 files); Menu map
  with rider and bike rendered (Core only).
- **Second start offline** (`offline-menu.log`, `offline-city.log`, `offline-menu.png`,
  `offline-city.png`): server stopped; `cached index: 14 packs`, all 14 packs mounted, fetch failed →
  cached index, no gate; Menu map fine, and `/Game/Maps/City` rides from its pack (road, rider, cars,
  signs, HUD, screenshot) with no missing-asset warnings. Text-path loads from packs work without a
  registry merge: the log lines `WL spectators: Rocketbox figures (14)`, `WL vehicles: Sketchfab set,
  9 atlas textures` and `WL traffic signs: 77` (People, Sketchfab signs and atlas, Vehicles — all in
  the Props pack; `WL signs` is only the procedural km stones and place boards) appear and no
  model-missing warning does.
- **One-world change** (`update-*.log`, `http-update.log`, `update-index-city2.json`,
  `update-city2-pack.json`): the server's City pack bumped to version 2 (same valid pak bytes, new
  version in `pack.json` and `index.json`). First start after the change: background fetch caches the
  new index, no gate. Next start: `gate on, 14 packs installed`, `gate, 23 MB to load`, only
  `City v2` downloaded (3 files, 24,182,313 bytes; the server log shows no other pack request), `City is
  mounted, v2 mounts at the next start`, `gate done, 23 MB loaded, 14 packs`. Next start: `City v2
  mounted`, and `prune-listing.txt` (the container's `Saved/Content` after that start) shows `City/2`
  only — the older `City/1` is gone — and every other pack on version 1.

## 5b. On-demand proof (130.6, 28.12.2026) — result

Packaged 1.5 app from `Dist/Mac` (final binary incl. the review fixes; DMG verified by `package_mac.sh
--rebuild-base`), fresh container profile (`Saved` moved aside, restored afterwards), local HTTP server
serving a copy of `Dist/Content` at `http://127.0.0.1:8124` (`-wlcontentsource`). Evidence:
`Saved/PacksProof/*-130.6.*`.

- **First start** (`first-start-130.6.log`, `http-130.6-first.log`, `first-start-130.6.png`):
  `gate on, 0 packs installed`, `gate, 1611 MB to load`, only the six required packs downloaded
  (Nature, Roads, Props, Audio, City, Jungle: 18 content file requests + index; no optional pack
  requested), `gate done, 1611 MB loaded, 6 packs`. The container's `Saved/Content` lists exactly those
  six packs; Menu map fine.
- **On demand in the world page, same session** (`ondemand-progress-130.6.log`,
  `ondemand-progress-130.6.png`, `ondemand-coast-same-session-130.6.log`,
  `ondemand-coast-same-session-130.6.png`, `http-130.6-ondemand.log`): app started with `-wlworlds
  -wlworldpack=Coast` (selects the world and presses Enter). With a throttled server the stage shows
  `85 MB` and the pill `Lädt … 62 %`. With the normal server Enter downloads only Coast's three files
  (`downloading Coast v1`, `Coast v1 installed, sha256 of every file checked`, `Coast v1 mounted
  (1 pak)`); a second Enter (`-wlworldpack=Coast:2`, waits until the pack is mounted) loads the world in
  the same process: `LoadMap: /Game/Maps/Coast`, `WL road network: … coast_network.json: 21 edges,
  12 routes …`, 13 routes, Routes page screenshot for Coast. Server log: only `/content/Coast/1/*`.
- **Offline menu** (`offline-menu-130.6.log`, `offline-menu-130.6.png`): server stopped; menu start
  mounts 7 packs (base + Coast v1), fetch of `https://wattlands.fun` fails → cached index, no gate.
  An earlier pass also rode `/Game/Maps/Coast` directly offline from its pack (`offline-coast-130.6.log`,
  `offline-coast-130.6.png`, `21 edge splines over 205.1 km`), no missing-asset warnings.
- **Failed optional update does not hold the base** (`offline-update-fail-130.6.log`,
  `offline-update-fail-130.6.png`): cached index after the refresh below has Coast v2, server stopped:
  `gate on, 7 packs installed`, `gate, 85 MB to load`, `download of Coast failed`, `optional Coast
  failed, the next start or the world page tries again`, `gate done, 85 MB loaded, 7 packs`; the
  screenshot shows the Menu (rider, HUD) usable offline instead of the error screen.
- **Update of an installed optional pack** (`update-refresh-130.6.log`, `update-coast-130.6.log`,
  `update-next-130.6.log`, `http-130.6-update.log`, `http-130.6-update2.log`,
  `update-130.6-index-coast2.json`, `update-130.6-coast2-pack.json`, `prune-listing-130.6.txt`):
  server copy bumps Coast to v2 (same valid bytes, version 2 in `pack.json` and `index.json`). First
  start: background fetch caches v2, no gate. Next start: `gate on, 7 packs installed`,
  `gate, 85 MB to load`, only `Coast v2` requested and downloaded (`Coast is mounted, v2 mounts at the
  next start`, `gate done, 85 MB loaded, 7 packs`); none of the other optional packs is fetched. Next
  start offline: `Coast v2 mounted` and `prune-listing-130.6.txt` shows `Coast/2` only, every other
  pack at version 1.

## 6. Cards

- 130.1 Cooker spike — done (section 5)
- 130.2 `UWLContentStore` + tests `Wattlands.ContentStore.*`, helper shared with `WLWorldStore` — done
- 130.3 Loading screen and startup gate in `AWLHud` — done
- 130.4 Pack lists and `Scripts/content_package.py`, `package_mac.sh` split, index on the website — done
- 130.5 Docs (`Docs/technik.md`, README install section) and end-to-end proof on a clean profile — done (section 5a)
- 130.6 Optional world packs: only Jungle and City in the base installation, all other built-in worlds download on demand in the world page — done (section 5b)
