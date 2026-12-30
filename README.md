# Wattlands

*Deutsch: [README_de.md](README_de.md)*

An indoor cycling simulator in Unreal Engine 5.9 (C++, no Blueprints), macOS first. You ride eleven generated
worlds — jungle, big city, Alps, Mediterranean coast, desert, ice, neon, space station, villages, Stelvio and
Sella Ronda (a download world) — with a real landscape, Lumen lighting and CC0 models and textures from Poly Haven and ambientCG.
Power comes from the keyboard or a smart trainer (Bluetooth FTMS or ANT+).

- Physics from watts, gradient, weight, air and rolling resistance, drafting and road surface
- Smart trainers with gradient, ERG and virtual shifting; heart-rate strap, cadence sensor, Click remote
- Workouts in `.zwo` format, a training plan, FTP test (ramp or 20 min)
- Races and group rides against bots, segments with best times, levels, badges and a garage
- Ride history with FIT export for Garmin Connect, intervals.icu and others
- Online riding through a dedicated relay server (account required)
- UI in German or English, km or miles, time of day, weather, season, photo mode

The detailed technical description — every world, menu and launch option, measurements and the build
pipeline — is in [Docs/technik.md](Docs/technik.md). Players find the handbook in
[Docs/handbuch/benutzer.html](Docs/handbuch/benutzer.html) (German and English). The website is
[wattlands.fun](https://wattlands.fun).

## Requirements

- Unreal Engine 5.9 from the Epic Games Launcher in `/Users/Shared/Epic Games/UE_5.9`
  (other location: set `UE_ROOT`)
- Xcode with the Metal toolchain: `xcodebuild -downloadComponent MetalToolchain`
- Blender (rider, bikes, figures and vehicles; without it there is no rider and no traffic, bikes stay simple shapes)
- Python 3 (ships with macOS); ffmpeg for the music import and the demo video (`brew install ffmpeg`)

## Build and run

Models, textures, materials and maps are not in git. One script downloads and generates everything, including
the C++ build:

```sh
./Scripts/build_all.sh              # downloads (~600 MB), models, C++, import, materials, all maps
WL_MAPS=City ./Scripts/build_all.sh # rebuild only this map (comma list allowed)
```

The first run takes hours: the trees have millions of polygons and become Nanite meshes.

The base meshes for the rider and the spectators ("Human Base Meshes" by Blender Studio, CC0) are sometimes
refused by the Blender mirror for scripted downloads ("HTTP 403"). `build_all.sh` then continues without the rider
and spectator figures and prints the steps: download
<https://mirror.blender.org/demo/asset-bundles/human-base-meshes/human-base-meshes-bundle-v1.4.1.zip> in a
browser, put `human_base_meshes_bundle.blend` into `RawAssets/HumanBaseMeshes/` and run `build_all.sh` again.

If you only changed C++ code, building is enough (close the editor first):

```sh
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" \
  WattlandsEditor Mac Development -project="$PWD/Wattlands.uproject"
```

To play, open `Wattlands.uproject` and press **Play** in the editor, or run it as a standalone game:

```sh
"/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor" "$PWD/Wattlands.uproject" \
  /Game/Maps/City -game -DisablePython -windowed -ResX=1600 -ResY=900
```

The `Makefile` has short names for these steps (`make` alone lists them; the engine path comes from `UE=…` or
`UE_ROOT`):

```sh
make run MAP=Sella        # build, then the game without the editor (default: the menu)
make editor               # build, then the editor
make test TESTS=Wattlands.Hud
make content MAPS=Sella   # build_all.sh for one map
make release              # package_mac.sh on the Mac, Scripts/windows.ps1 on Windows
```

The game opens on the main menu: pick devices, mode (free ride, workout, FTP test, race, group ride), world and
route. On the first start it measures CPU and GPU and picks the detail level itself.

## Controls

| Key | Action |
|---|---|
| Up / Down | power (watts); in a workout with a trainer: shifts the FTP base by ±1 % (10–200 %) |
| Left / Right | change lane; before a junction pick the way; with “Steering: By hand” (pause menu) they turn the handlebar |
| Page Up / Down | virtual gear 1–12 (with a trainer) |
| Shift (hold) | brake |
| E | in a workout: ERG or SIM |
| N | in a workout: skip the current block |
| Space | use the power-up |
| 1 – 9 | camera views, 8 = dynamic, 9 = cycles automatically |
| M / O | pause menu / settings |
| P | photo mode (mouse looks, WASD flies, Enter saves) |
| R G B V T X L | gestures, drink, shake out the arms, change grip |
| Enter / U | chat (online) / report a chat line |
| H | key overview |

Gamepad: the left stick steers, the d-pad sets the power, L1/R1 shift, L2 brakes, X uses the power-up, Y changes
the camera, Start pauses; in menus A confirms and B goes back. Mouse: click a row, right button goes back, the
wheel changes the value; while riding there is a button bar at the bottom left.

## Riding with a smart trainer

The easiest way is to pick the trainer in the game: main menu → Devices. The choice is saved in the profile and
reconnects at the next start. Alternatively a bridge in the terminal connects the trainer:

```sh
python3 -m venv Scripts/.venv && Scripts/.venv/bin/pip install bleak   # once
Scripts/.venv/bin/python Scripts/trainer_bridge.py                      # Bluetooth FTMS
Scripts/.venv/bin/python Scripts/trainer_bridge.py --simulate           # test without a trainer
Scripts/.venv/bin/pip install openant && Scripts/.venv/bin/python Scripts/ant_bridge.py   # ANT+ stick
```

- Use one connection only: the in-game device choice or one bridge, never `trainer_bridge.py` and
  `ant_bridge.py` side by side (the second one fails with "Address already in use").
- Without a bridge, the ANT+ stick's devices appear in the device list too (Mac; the network key lives in
  `Saved/ant_network_key`).
- Wake the trainer (pedal briefly) and disconnect other apps; macOS asks for Bluetooth access the first time.
- Trainer difficulty (default 50 %) scales only the gradient sent to the trainer, not the game's physics.
- In a workout ERG holds the target watts; E switches to SIM (gradient and gear).
- The HUD shows the active source at the top left; after 3 s without data the keyboard takes over.

## Packaging for macOS

```sh
./Scripts/package_mac.sh              # full build, cook and installer
./Scripts/package_mac.sh --dmg-only   # rebuild the installer from an existing Dist/Mac
```

`<version>` is `ProjectVersion` in `Config/DefaultGame.ini`. The installer is
`Dist/wattlands-<version>-mac.dmg`: drag `Wattlands.app` onto `Applications`. It contains the app, the
`/Applications` link, `CREDITS.md` and `NOTICES.txt`; the start script and the Python bridge stay in
`Dist/Mac` for development. Every run mounts the image and checks app, link, version and signature.

Since 1.5 the installer is small (~350 MB instead of 2.3 GB; the installed app takes ~760 MB because the
engine and the compiled game are inside) and brings only the menu; the built-in worlds and the shared
assets travel as 14 content packs in `Dist/Content` (~2 GB). The first start downloads the base
installation from `https://wattlands.fun/content/` with a progress display on the loading screen (shared
assets plus Jungle and City, 6 packs, ~1.7 GB) and needs internet once; later starts work offline, and a
smaller app update only downloads packs whose content changed. The other eight worlds (Alps, Coast,
Desert, Ice, Neon, Station, Villages, Stelvio, ~310 MB in total) download on demand in the world page:
pick the world, press Enter, and the game installs its pack and mounts it. The packs
stay in the sandbox container (`Saved/Content` under `~/Library/Containers/de.wattlands.Wattlands/Data/Library/Application Support/Epic/Wattlands/`).
To publish, upload `Dist/Content/` as `content/` next to `worlds/` on the website: pak sets first,
`index.json` last.

The app is signed ad hoc and not notarized: on the first start close the warning, then System Settings → "Privacy & Security" → "Open Anyway". It runs in the sandbox;
profile, rides and logs live in `~/Library/Containers/de.wattlands.Wattlands/Data/Library/`. The installer
ships no bridge, so pick the trainer under Devices: the game then talks to it over Bluetooth directly.
`CODESIGN_IDENTITY` and `NOTARY_PROFILE` switch on Developer ID signing and notarization.

## Troubleshooting

| Symptom | Fix |
|---|---|
| HUD says "Keyboard" while pedalling | start the bridge or pick the trainer under Devices; wake the trainer, disconnect other apps |
| Bridge: `No module named 'bleak'` | use `Scripts/.venv/bin/python` (see above) |
| Bridge: Bluetooth error | System Settings → Privacy & Security → Bluetooth → allow Terminal |
| Game does not start, log mentions Metal | `xcodebuild -downloadComponent MetalToolchain` |
| `Build.sh` writes `libUnrealEditor-Wattlands-0001.dylib` | close the editor and build again |
| First start takes minutes | shaders compile once |

More cases are in [Docs/technik.md](Docs/technik.md), section "Troubleshooting".

## Development

```sh
./Scripts/check.sh --py                          # seconds: Python syntax, selftests, translations
./Scripts/check.sh --fast                        # 1-2 min: build without warnings, automation tests, Python
./Scripts/check.sh --fast --tests Wattlands.Hud  # one test group only
./Scripts/check.sh Sella                         # plus screenshot and placement check of one world
./Scripts/check.sh                               # everything: the eleven worlds and the menu map (before a commit)
```

Reports go to `Saved/Check/`, automation tests live in `Source/Wattlands/Tests/`. Code, comments and logs are
in English; UI texts are written in German in the code and translated through the table in
`Source/Wattlands/WLSettings.cpp`. Architecture, commands and working rules for AI assistants are in
`CLAUDE.md` (development checkout only); the launch options (`-wl…`) and the build pipeline are in [Docs/technik.md](Docs/technik.md).

| Area | Files |
|---|---|
| Game flow, menus, HUD | `WLGameMode`, `WLHud`, `WLHudWidget` |
| Worlds | `WLRoad` (with `WLRoadLife`, `WLRoadStation`), `Scripts/build_maps.py` |
| Rider and physics | `WLBike`, `WLPhysics.h`, `WLPose`, `WLPowerSource`, `WLBle` |
| Workouts, rides, profile | `WLWorkout`, `WLRide.h`, `WLFit.h`, `WLHistory.h`, `WLProfile` |
| Online | `WLNet` (the relay server is not part of the public project) |

## Strava

Strava upload is switched off in the release. It works through the official API with your own API application (Strava
asks for a subscription of its owner) and only runs when `Saved/private_services` exists. You can always upload a
ride's FIT file by hand.

## License and trademarks

The code is MIT licensed ([LICENSE](LICENSE)). Third-party content keeps its own license, see
[CREDITS.md](CREDITS.md) (CC0, CC BY 4.0, MIT, Fab Standard License, Unreal Engine EULA).

Zwift and Zwift Click are trademarks of Zwift, Inc.; Strava is a trademark of Strava, Inc.; Garmin, Wahoo, Tacx
and Elite are trademarks of their owners. Wattlands is not affiliated with any of these companies.
