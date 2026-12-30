# Scripts

Every script carries its full usage in its header; this page only says which one to reach for. Python that
runs outside Unreal is called as `python3 -I Scripts/<name>.py`; editor-side scripts as
`UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=<absolute path> -unattended -nullrhi` (`setup_materials.py` and `setup_space.py` with `-RenderOffScreen` instead: UE 5.9 compiles no material without a renderer); Blender
scripts as `blender -b --python-exit-code 1 --python Scripts/<name>.py -- --out <dir>`.

## Checks and tests

| Script | Purpose |
|---|---|
| `check.sh` | Pre-commit gate: warning-free build, automation tests, Python syntax + selftests, screenshots and placement per world. `--help` lists the modes. |
| `windows_installer.iss` | Inno Setup script of the Windows installer `Dist\wattlands-<version>-win64-setup.exe` (per user, no administrator prompt); compiled by `windows.ps1 package`. |
| `windows.ps1` | Windows counterpart of `check.sh` and `package_mac.sh`; `package` also chunks the cook and writes the content packs to `Dist\Content\windows` (130.7) and as one file to `Dist\wattlands-<version>-win64-content.zip`. |
| `check_translations.py` | Every German UI string `T(TEXT("…"))` needs an English entry in `WLSettings.cpp`. |
| `check_placement.py` | Per built map: meshes floating above the ground or standing outside the landscape, road vs. terrain fit. |
| `check_routes.sh` | Rides all twelve Coast routes headless in benchmark mode; a route that stalls at a junction never finishes → exit 1. Hours, CPU-bound. |
| `fit_check.py` | Validates the FIT file written by the `Wattlands.Ride.Fit` test (vendored `fitparse`). |
| `rider_lods_check.py`, `bike_lods_check.py`, `people_lods_check.py` | GLB checks of the generated models: LODs share bones/slots/UVs, triangle budgets hold. Stdlib only. |
| `pose_shots.sh` | Close-up screenshot per hand position (`-wlpose`) on every frame, into `Saved/PoseShots/` with a labelled contact sheet; `--view both`, `--bike`, `--pose`, `--body`. |
| `perf_riders.sh` | Rider perf protocol: scenarios A (210 riders), B (race pack), C (normal ride), medians to `Saved/Perf/`. |
| `perf_long_ride.sh` | 90-minute city ride with one `WL perf` line per minute, to find what grows over time. |

## Content pipeline (`build_all.sh`, in this order)

`build_all.sh` runs everything headless; `WL_MAPS=Sella ./Scripts/build_all.sh` limits the map build.

1. **Downloads**: `fetch_assets.py` (CC0 from Poly Haven, ambientCG, OpenGameArt into `RawAssets/`),
   `dem.py --fetch` (real terrain heights from AWS Terrarium tiles for the backdrops of
   the Sella, the Alps and the Stelvio, and for the ground under the Stelvio road).
2. **Textures drawn with Pillow/numpy**: `make_ads.py` (billboard texture), `make_placards.py` (spectator
   placards), `make_race_boards.py` (race boards and barrier cloth of the City, signs and banners of the passes),
   `make_neon_signs.py` (sign atlas of the Neon world),
   `make_shop_signs.py` (signs, shop windows, shutters and awnings of the City's shops), `make_rider_textures.py`, `make_bike_textures.py`.
3. **Models built in Blender** (GLB into `RawAssets/Models/…`; skipped with a warning when `blender` is missing):
   - `make_rider_model.py`: rigged rider in three LODs from the CC0 Human Base Meshes (the rig `WLPose` drives).
   - `make_bike_models.py`: bikes in three LODs, assembled from `bike_mesh.py` (helpers), `bike_wheels.py`,
     `bike_drive.py`, `bike_cockpit.py`, `bike_bars.py` (bar shapes, no Blender) and `bike_contacts.py`
     (bike fit: saddle, grips, the contact points the pose reads, one source for game and models).
   - `people_mocap.py` (first: motion capture clips of the Microsoft Rocketbox library → `RawAssets/Rocketbox/mocap.npz`), then
     `make_people_models.py`, `make_sketchfab_people.py`, `make_rocketbox_people.py`: spectators and passers-by (baked
     poses + animations). In this order; the game takes the last complete set.
   - `make_car_models.py`, `make_sketchfab_cars.py`: city traffic vehicles.
   - `make_sketchfab_models.py`: cuts single props (traffic signs) out of a Sketchfab pack.
   - `make_palm_models.py`, `make_jungle_models.py` (Jungle: pyramid, bridge, falls, cave, giant tree with `jungle_giant.py`, plants, boats, animals), `make_sella_models.py` (South Tyrolean houses,
     pass buildings), `make_village_models.py` (Bavarian, clay, Chinese villages; with
     `village_props.py`: squares, mill, gate, tractor, poultry, maize; `--render` for pictures), `make_coast_models.py` (the
     whitewashed and pink houses, churches of the coast towns), `make_coast_props.py` (its stone pines, cypress, vines, dry stone walls,
     salt, sailing boat, surfboards, gulls, flamingos and paved grounds; `--render` for pictures), `make_street_clutter.py`,
     `make_transit_models.py` (elevated railway with train and station, bus stop of the City; `--render` for pictures),
     `make_landmarks.py` (tower with spire, big wheel, water tower and the stepped tower shapes of the City; `--render` for pictures),
     `make_ice_models.py` (snow banks, frozen waterfall and fishing camp of the Ice world; `--render` for pictures),
     `make_desert_models.py` (table mountains, canyon walls, arch, camels, camp, fort and small life of the Desert; `--render` for pictures),
     `make_station_models.py` (lorry, start portal, rings, glass tube, garden dome, freighter and drones of the space station; `--render` for pictures; imported by `setup_space.py`),
     `make_trainer_model.py` (smart trainer for the devices page), `make_fab_models.py` (Fab scans → GLB),
     `make_robot_model.py` (station droid).
4. **C++ build** of the editor target.
5. **Unreal import** (editor runs): `prepare_fab_assets.py` (unpacks Fab downloads first, plain Python; 105: also the coast models from
   `RawAssets/Fab_incoming` to `RawAssets/FabModels` and Megascans surfaces to Poly Haven-style maps named
   `fab_<id>`, which marks them as Fab Standard, not CC0),
   `import_assets.py` (all of `RawAssets/` → `/Game`), `setup_materials.py` (route materials; separate run
   because the Interchange import is async), `import_music.py` (music and ambient loops), `import_space_kit.py`,
   `make_space_textures.py` + `setup_space.py` (station world: sky with planet, deck, hull, models), `import_animals.py`, `import_scifi_kit.py`; last `share_textures.py` (69.8: identical
   textures of several models become one, Fab models at most 2K; `WL_DRY=1` only reports) and `set_material_usage.py` (116.3: instancing
   and Nanite flags on the imported glTF material instances, without them the game draws them grey).
6. **Maps**: `build_maps.py` builds `Menu` and the eleven world maps (the Sella Ronda into its plugin `Plugins/Worlds/Sella`; `world_path.py` knows where a map lives) and bakes their landscapes.
7. **Menu photos**: `worldshots.sh` (4K shot per world, only for missing ones) → `import_worldshots.py`.

Not called by `build_all.sh`, run by hand:

- `ground_fields.py`: the field pattern of the Villages as HLSL for `setup_materials.py` and as Python; `--selftest` compares it with `WLFields.h`.
- `make_ambience.py`: field recordings in `RawAssets/Ambience` (pages in the script) → seamless loops in
  `Assets/Ambience`, which are in git; only needed to change a loop.
- `merge_gltf_parts.py` (merges multi-part Poly Haven models into one mesh): plain Python, output is picked up by
  `import_assets.py`. Its neighbour `make_city_buildings.py` (city blocks from Poly Haven facade kits, with shops, roofs and
  fire escapes) runs in `build_all.sh` since 113.3.
- Mini maps for single worlds (`WL_MAPS=Alps,Sella`): `dump_world_maps.py` (editor, terrain + roads per map as JSON) → `make_minimaps.py` (paints
  `Saved/MapPreview/<World>.png`) → `import_minimaps.py` (editor, `/Game/UI/Map_<World>`). `build_all.sh`
  runs all three after the map build too; if one of them fails the HUD keeps its plain map, and the build goes on
  but ends with 1.
- `find_assets.py`: searches the free asset sources and says what a hit needs before it can be imported.

## Real routes and world design

| Script / data | Purpose |
|---|---|
| `gpx_route.py` → `stelvio_route.json` | Stelvio GPX track → point list (metres, 1:1) for `AWLRoad`. |
| `gpx_loop.py` → `sella_route.json` | Sella Ronda GPX (a lollipop) → closed lap. |
| `route_plan.py` | SVG plan view of a built route over the raw GPX, to check curves without Unreal (`Saved/RoutePlan/`). |
| `coast_plan.py` → `coast_network.json` | The island coast: road network, land, places, routes for `AWLRoad`'s network mode. |
| `terrace.py` | Surface height of the Sella pass squares, shared by `build_maps.py` and `check_placement.py`. |
| `make_workouts.py` | Generates the deterministic workout library in `Workouts/*.zwo`. |

## Hardware bridges

`trainer_bridge.py` (Bluetooth FTMS) and `ant_bridge.py` (ANT+ USB stick) speak the same UDP protocol with the
game on localhost: power/cadence in on port 47810, grade/ERG out on 47811. `--simulate` fakes a trainer. The game
also connects to trainers natively over BLE (`WLBle*`) and ANT+ (`WLAnt*`).

## Release and media

| Script | Purpose |
|---|---|
| `package_mac.sh` | Build, cook, `Dist/Mac` and the DMG. |
| `package_world.sh`, `world_package.py`, `templates/world_plugin/` | Package a downloadable world as a DLC plugin against a base release in `Releases/`. |
| `content_package.py` | Content packs of the base package (130.4): package lists from `Content/` for the chunked cook, chunk settings for `package_mac.sh` and `windows.ps1 package`, `Dist/Content/<Id>/<version>/` with `index.json` (Mac) or `Dist\Content\windows/` (Windows; the platform token comes from the staging tree's `pakchunk0-<Platform>.pak`). |
| `make_demo_video.sh` | Demo video to `Saved/Demo/wattlands-demo-v<version>-<lang>.mp4` (`DEMO_LANG=de` default, `en` English interface and captions): scripted clips rendered headless, captioned and joined with ffmpeg. |
| `make_route_video.sh` | Film of one whole route, frames per distance. |
