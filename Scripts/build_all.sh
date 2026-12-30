#!/bin/zsh
# Builds everything headless: downloads, C++, asset import, materials, maps, the photos of the worlds
# for the route menu. Optional screenshots: ./Scripts/build_all.sh shots
# ./Scripts/build_all.sh --selftest builds nothing, it only tries stage() on fake editors (part of check.sh)
set -e
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
PROJECT="$(cd "$(dirname "$0")/.." && pwd)/Wattlands.uproject"
EDITOR_CMD="$UE/Engine/Binaries/Mac/UnrealEditor-Cmd"

# 92.10: an editor step proves itself by its last log line. Unreal's exit code says nothing when a script
# quits the editor, so "|| true" hid every failure; a hang is killed after the time limit. The scripts log
# these markers right before they quit (see their last lines).
# 106.26: a script that logs an error and carries on to its marker has failed too, and the marker has to come from
# this run: the previous log is moved away, or an editor that never started would pass on it.
LOG_DIR="$(dirname "$PROJECT")/Saved/Build"
stage() {
  local name=$1 marker=$2 secs=$3
  shift 3
  local log
  log="$LOG_DIR/$name.log"
  mkdir -p "$LOG_DIR"
  [[ ! -e $log ]] || mv -f "$log" "$LOG_DIR/$name-previous.log"
  # The editor logs only to -abslog (stdout stays empty without -stdout); the marker is checked there.
  # stderr goes to the same file, so a wrapper that dies before the editor starts still reports why.
  "$@" -abslog="$log" > /dev/null 2>> "$log" &
  local pid=$!
  # The watchdog also kills its sleep, so an orphan does not keep the log open (as in check.sh).
  ( trap 'kill $sleeper 2>/dev/null; exit' TERM; sleep $secs & sleeper=$!; wait $sleeper; kill -9 $pid 2>/dev/null ) > /dev/null 2>&1 &
  local watchdog=$!
  local rc=0
  wait $pid || rc=$?
  kill $watchdog 2>/dev/null || true # already gone after a hang; set -e would end the script without a message
  if (( rc == 137 )); then
    echo "ERROR: $name hung after ${secs}s (see $log)"
    exit 1
  fi
  if grep -q "LogPython: Error" "$log"; then
    echo "ERROR: $name logged errors (see $log):"
    grep "LogPython: Error" "$log" | head -5
    exit 1
  fi
  if ! grep -q "$marker" "$log"; then
    echo "ERROR: $name did not finish, no '$marker' in $log"
    exit 1
  fi
}

if [[ "$1" == "--selftest" ]]; then
  LOG_DIR="$(mktemp -d)"
  trap 'rm -rf "$LOG_DIR"' EXIT
  # The fake editor: writes its first argument to the log given by -abslog (the last one) and exits with 1, as
  # the real one does after a good run too
  editor() { print -r -- "$1" >> "${@[-1]#-abslog=}"; return 1; }
  dead() { return 1; }
  hang() { exec sleep 30; }
  expect() { # <ok or the expected message> <stage arguments>
    local want=$1 out rc
    shift
    set +e # not "|| rc=$?": that would switch set -e off inside stage() too
    out=$( set -e; stage t "WL t done" "$@" 2>&1 )
    rc=$?
    set -e
    if [[ $want == ok ]]; then (( rc == 0 )); else (( rc == 1 )) && [[ $out == *"$want"* ]]; fi \
      || { echo "selftest FAILED: '$want' expected for '$*', got exit $rc: $out"; exit 1; }
  }
  expect ok 20 editor "LogPython: WL t done"
  expect "did not finish" 20 dead # the log of the run before holds the marker
  expect "did not finish" 20 editor "LogPython: WL t: 1 of 2"
  expect "logged errors" 20 editor $'LogPython: Error: WL t broken\nLogPython: WL t done'
  expect "hung after" 1 hang
  echo "selftest ok"
  exit 0
fi

python3 -I "$(dirname "$PROJECT")/Scripts/fetch_assets.py"
# 76.4: the Terrarium height tiles the far backdrops of the Sella and the Alps (120.1) are cut from (make_sella_models.py),
# 122: and of the Stelvio, where build_maps.py also lays them under the road
python3 -I "$(dirname "$PROJECT")/Scripts/dem.py" --fetch
# Self-drawn Wattlands ad texture (Pillow) into RawAssets/Ads, imported by import_assets.py
python3 -I "$(dirname "$PROJECT")/Scripts/make_ads.py"
# 96.3: the spectators' placard atlas (slogans and symbols, Pillow), next to the ad in RawAssets/Ads
python3 -I "$(dirname "$PROJECT")/Scripts/make_placards.py"
# 113.1: the race boards and barrier cloth of the City (invented sponsors)
python3 -I "$(dirname "$PROJECT")/Scripts/make_race_boards.py"
# 117.2: the neon signs of the Neon world (invented words and symbols)
python3 -I "$(dirname "$PROJECT")/Scripts/make_neon_signs.py"
# 113.3: the City's blocks from the facade kits, with and without shops, and the atlas of the shop fronts
python3 -I "$(dirname "$PROJECT")/Scripts/make_city_buildings.py"
python3 -I "$(dirname "$PROJECT")/Scripts/make_shop_signs.py"
# Rider textures (Pillow, numpy): knit weave, jersey print, skin pores into RawAssets/Rider/Textures
python3 -I "$(dirname "$PROJECT")/Scripts/make_rider_textures.py"
# Bike textures (47.1, Pillow): paint peel, carbon weave, rim and tyre print, saddle seam into
# RawAssets/Bikes/Textures, sampled by M_Bike at detail level 3
python3 -I "$(dirname "$PROJECT")/Scripts/make_bike_textures.py"
# 94.2: unpack the hand-downloaded Fab/Megascans decals and models and write their manifest before anything
# imports them; 105.8: before the Blender block, whose make_fab_models.py converts the models it unpacks
python3 -I "$(dirname "$PROJECT")/Scripts/prepare_fab_assets.py"
# Vehicles (25.5): the CC0 pack from fetch_assets.py as one GLB per vehicle, imported by import_assets.py
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_car_models.py" -- \
    --src "$(dirname "$PROJECT")/RawAssets/Vehicles/Free Low Poly Vehicles Pack by Rgsdev" --out "$(dirname "$PROJECT")/RawAssets/Models/Vehicles"
  # 87.9: the Sketchfab cars, zips downloaded by hand into RawAssets/Sketchfab; missing ones are skipped and the
  # game keeps the rgsdev set
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_sketchfab_cars.py"
  # 104.23: palms from the CC0 Nobiax pack (fetch_assets.py) as GLBs with one shared 1K map
  if [[ -d "$(dirname "$PROJECT")/RawAssets/Palms/pack" ]]; then
    blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_palm_models.py" -- \
      --src "$(dirname "$PROJECT")/RawAssets/Palms/pack" --tex "$(dirname "$PROJECT")/RawAssets/Palms/diffuse.png" \
      --out "$(dirname "$PROJECT")/RawAssets/Models/Palms"
  fi
  # 5b/94.9: the loose Fab scans (Pyrenees cliff, high-poly tree) as GLBs with their 8K maps baked in; the
  # German-Forest kit needs none of this, it comes from Fab as .uasset and is copied to Content/ by hand
  # 94.10: the smart trainer of the devices page (primitives, no download needed)
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_trainer_model.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Trainer"
  if [[ -d "$(dirname "$PROJECT")/RawAssets/FabModels" ]]; then
    blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_fab_models.py" -- \
      --out "$(dirname "$PROJECT")/RawAssets/Models/Fab"
  fi
else
  echo "WARNING: blender not found, no vehicles (Scripts/make_car_models.py, Scripts/make_sketchfab_cars.py)"
fi
# Traffic signs (87.8): cut out of the Sketchfab pack. The pack has to be downloaded by hand (Sketchfab hands
# models out only with a login), so the build carries on without it when the file is missing.
if command -v blender > /dev/null && [[ -f "$(dirname "$PROJECT")/RawAssets/Sketchfab/road_pack_not_including_the_road.glb" ]]; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_sketchfab_models.py"
elif ! command -v blender > /dev/null; then
  echo "WARNING: blender not found, no traffic signs (Scripts/make_sketchfab_models.py)"
else
  echo "WARNING: no Sketchfab pack in RawAssets/Sketchfab (download by hand), no traffic signs"
fi
# Rider (38.3): the own figure in three detail levels from the CC0 base meshes, imported by import_assets.py.
# make_rider_model.py downloads the base meshes on the first run; the Blender mirror sometimes refuses
# scripted downloads (HTTP 403). Then the script exits with 3, the build goes on without rider and street
# figures (the Sella pass squares stay empty) and says how to fetch the file by hand; any other failure of
# the script still stops the build.
BASE_MESH_URL="https://mirror.blender.org/demo/asset-bundles/human-base-meshes/human-base-meshes-bundle-v1.4.1.zip"
BASE_MESH="$(dirname "$PROJECT")/RawAssets/HumanBaseMeshes/human_base_meshes_bundle.blend"
NO_BASE_MESH=
if command -v blender > /dev/null; then
  RC=0
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_rider_model.py" -- --out "$(dirname "$PROJECT")/RawAssets/Models/Rider" || RC=$?
  if (( RC == 3 )); then # make_rider_model.DOWNLOAD_FAILED: only the download, everything else stops the build
    NO_BASE_MESH=1
    echo "WARNING: no rider and no street figures: the base meshes could not be downloaded."
    echo "  1. Open $BASE_MESH_URL in a browser"
    echo "     (page: https://studio.blender.org/characters/human-base-meshes/, CC0)"
    echo "  2. Unpack human_base_meshes_bundle.blend from the zip to $BASE_MESH"
    echo "  3. Run Scripts/build_all.sh again. This run goes on without them (the game rides without a"
    echo "     rider, and the rider and pose tests in check.sh fail until the figures are built)."
  elif (( RC != 0 )); then
    echo "ERROR: make_rider_model.py failed (exit $RC, see above)"; exit 1
  fi
else
  echo "WARNING: blender not found, no rider (Scripts/make_rider_model.py)"
fi
# Bikes (38.4): fitted to the rider from Scripts/bike_contacts.py, the same numbers the pose reads
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_bike_models.py" -- --out "$(dirname "$PROJECT")/RawAssets/Models/Bikes"
else
  echo "WARNING: blender not found, bikes stay primitive (Scripts/make_bike_models.py)"
fi
# Street figures (42.1): the rider's base meshes in street clothes, six poses, two detail levels; plus the
# skinned near figure with its sixteen loops (46.1, 96.1-96.3, 110.1). Imported by import_assets.py into /Game/People and
# used by WLRoadLife. 110.1: ten of the loops and three of the poses come from the Rocketbox motion capture, so
# people_mocap.py runs first and without its data no figure can be built; exit code 3 = only a download failed
MOCAP="$(dirname "$PROJECT")/RawAssets/Rocketbox/mocap.npz"
if [[ -n $NO_BASE_MESH ]]; then
  echo "WARNING: no base meshes, spectators stay Quaternius figures (Scripts/make_people_models.py)"
elif command -v blender > /dev/null; then
  RC=0
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/people_mocap.py" || RC=$?
  if (( RC != 0 && RC != 3 )); then
    echo "ERROR: people_mocap.py failed (exit $RC, see above)"; exit 1
  elif (( RC == 3 )) && [[ ! -f $MOCAP ]]; then
    echo "WARNING: no street figures: the motion capture could not be downloaded (Scripts/people_mocap.py). Run"
    echo "  Scripts/build_all.sh again later; until then the figures of the last build or Quaternius ones stay."
  else
    (( RC == 0 )) || echo "WARNING: motion capture not renewed, going on with $MOCAP"
    blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_people_models.py" -- --out "$(dirname "$PROJECT")/RawAssets/Models/People"
    blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_people_models.py" -- --out "$(dirname "$PROJECT")/RawAssets/Models/People" --anim
    # 87.10: the hand-downloaded Sketchfab people on the same rig; without the downloads the figures of the other two stay
    blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_sketchfab_people.py"
    # 110.1: the Rocketbox avatars, the crowd's first choice
    RC=0
    blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_rocketbox_people.py" || RC=$?
    if (( RC == 3 )); then
      echo "WARNING: the Rocketbox avatars could not be downloaded, spectators stay Sketchfab or own figures"
    elif (( RC != 0 )); then
      echo "ERROR: make_rocketbox_people.py failed (exit $RC, see above)"; exit 1
    fi
  fi
else
  echo "WARNING: blender not found, spectators stay Quaternius figures (Scripts/make_people_models.py, Scripts/make_sketchfab_people.py)"
fi
# Jungle (43.6, 119): lianas, leaves, pyramid, bridge, waterfall, cave, giant tree, plants, boats and animals; imported by
# import_assets.py into /Game/Jungle.
# A world without trees needs neither model.
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_jungle_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Jungle"
else
  echo "WARNING: blender not found, none of the models of the Jungle (Scripts/make_jungle_models.py)"
fi
# Sella houses (72.2): farmhouse and barn variants; imported by import_assets.py into /Game/Sella/Houses
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_sella_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Sella"
else
  echo "WARNING: blender not found, the Sella villages stay empty (Scripts/make_sella_models.py)"
fi
# Village houses (79.1 Bavarian, 79.2 clay, 79.3 Chinese); imported by import_assets.py into /Game/Villages/Houses
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_village_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Villages"
else
  echo "WARNING: blender not found, the village styles stay empty (Scripts/make_village_models.py)"
fi
# 106.18: coast houses (Mediterranean whitewashed houses of the island towns); imported into /Game/Coast/Houses
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_coast_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Coast"
  # 125.3: pines, vines, dry stone walls, sailing boat, gulls and flamingos; imported into /Game/Coast/Props
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_coast_props.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/CoastProps"
else
  echo "WARNING: blender not found, the coast towns stay empty (Scripts/make_coast_models.py)"
fi
# 95.4: city street clutter (bike rack, refuse container, playground corner; 120.1: the guard rail of all worlds); imported into /Game/City/Clutter
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_street_clutter.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/StreetClutter"
else
  echo "WARNING: blender not found, no street clutter (Scripts/make_street_clutter.py)"
fi
# 113.4 / 113.3: elevated railway with train and station, bus stop; imported with the clutter
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_transit_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/StreetClutter"
else
  echo "WARNING: blender not found, no elevated railway and no bus stops (Scripts/make_transit_models.py)"
fi
# 113.4: landmarks and stepped towers of the City; imported into /Game/City/Landmarks
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_landmarks.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Landmarks"
else
  echo "WARNING: blender not found, no landmarks in the City (Scripts/make_landmarks.py)"
fi
# 118.2: snow banks, frozen fall and fishing camp of the Ice world; imported into /Game/Ice/Models
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_ice_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Ice"
else
  echo "WARNING: blender not found, the map Ice cannot be built (Scripts/make_ice_models.py)"
fi
# 123.2: mountains, canyon, camels, camp and fort of the Desert; imported into /Game/Desert/Models
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_desert_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Desert"
else
  echo "WARNING: blender not found, the map Desert cannot be built (Scripts/make_desert_models.py)"
fi
"$UE/Engine/Build/BatchFiles/Mac/Build.sh" WattlandsEditor Mac Development -project="$PROJECT" -WaitMutex
stage import-assets "WL assets done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_assets.py" -unattended -nopause -nullrhi -nosplash
# 116.4: UE 5.9 refuses to compile materials without a renderer, so the two setup scripts run offscreen instead of with -nullrhi
stage setup-materials "WL materials done" 7200 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/setup_materials.py" -unattended -nopause -RenderOffScreen -nosplash
# Menu and ride music (56.3) and ambient loops (108.1): Assets/Music, Assets/Ambience -> WAV (ffmpeg) -> looping
# SoundWaves in /Game/Music and /Game/Ambience
stage import-music "WL music done" 900 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_music.py" -unattended -nopause -nullrhi -nosplash
# Space station (26.1-26.6): the CC0 kit, then the drawn textures and the materials on top of them
stage import-space-kit "WL space kit done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_space_kit.py" -unattended -nopause -nullrhi -nosplash
python3 -I "$(dirname "$PROJECT")/Scripts/make_space_textures.py"
# 124: lorry, portal, rings, tube, dome, freighter and drones of the station; setup_space.py imports them into /Game/Space/Models
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_station_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Station"
else
  echo "WARNING: blender not found, the dives of the station stay empty (Scripts/make_station_models.py)"
fi
stage setup-space "WL space done" 3600 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/setup_space.py" -unattended -nopause -RenderOffScreen -nosplash
# 87.7 the grazing animals of Alps and Villages (Quaternius CC0, one .glb per animal)
stage import-animals "WL animals done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_animals.py" -unattended -nopause -nullrhi -nosplash
# 87.6 station cladding (MegaKit) and the dock droid: the pack's robot is rigid parts on bones, join it first
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_robot_model.py"
else
  echo "WARNING: blender not found, no station droid (Scripts/make_robot_model.py)"
fi
stage import-scifi-kit "WL scifi kit done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_scifi_kit.py" -unattended -nopause -nullrhi -nosplash
# 69.8: identical textures of several models become one, after the last import and before the maps
stage share-textures "WL share textures done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/share_textures.py" -unattended -nopause -nullrhi -nosplash
# 116.3: instancing and Nanite flags on the glTF material instances, after everything that imports or reparents them
stage material-usage "WL material usage done" 3600 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/set_material_usage.py" -unattended -nopause -nullrhi -nosplash
# WL_MAPS=City builds only the city; otherwise all twelve. The editor loads the start map at startup,
# so the .umap of the map to be built must be gone beforehand.
for MAP in $(echo "${WL_MAPS:-Menu,Jungle,City,Alps,Coast,Villages,Desert,Ice,Neon,Station,Stelvio,Sella}" | tr ',' ' '); do
  rm -f "$(python3 -I "$(dirname "$PROJECT")/Scripts/world_path.py" file "$MAP")"
done
WL_MAPS="${WL_MAPS:-}" stage build-maps "WL maps built" 7200 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/build_maps.py" -unattended -nopause -nullrhi -nosplash

# 92.10: the marker is the main proof; the maps themselves are the second one.
# Whether everything worked only shows in the result: without all maps the run failed.
for MAP in $(echo "${WL_MAPS:-Menu,Jungle,City,Alps,Coast,Villages,Desert,Ice,Neon,Station,Stelvio,Sella}" | tr ',' ' '); do
  [[ -f "$(python3 -I "$(dirname "$PROJECT")/Scripts/world_path.py" file "$MAP")" ]] || { echo "ERROR: map of $MAP missing, see editor log"; exit 1; }
done

# 104.31: the mini maps are painted from the built maps — dump the ground and roads per map, paint them with
# Pillow (plain Python, no editor), then import the PNGs as /Game/UI/Map_<World>. A world without a dump keeps
# its plain HUD map, so a failure here does not stop the rest (hence the subshells: stage() exits). 106.26: it is
# listed at the end though, and the build then ends with 1
FAILED=()
( stage minimap-dump "WL world maps: .* written to" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/dump_world_maps.py" -unattended -nopause -nullrhi -nosplash ) || FAILED+=minimap-dump
python3 -I "$(dirname "$PROJECT")/Scripts/make_minimaps.py" --size 512 \
  --gallery "$(dirname "$PROJECT")/Saved/MapPreview/alle-welten.html" || FAILED+=make_minimaps.py
( stage minimap-import "WL minimap import: .* map(s) in" 600 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_minimaps.py" -unattended -nopause -nullrhi -nosplash ) || FAILED+=minimap-import

# 55.1: the photos of the worlds for the route menu need the built maps. Taken once in 4K and kept in
# RawAssets/WorldShots (RawAssets/ and Content/ are ignored by git): a world whose map exists and whose
# photo is missing gets one here, the others are reused. Delete a photo, or run Scripts/worldshots.sh,
# to take it anew. This is the one step that starts the game with a GPU instead of -nullrhi
SHOT_DIR="$(dirname "$PROJECT")/RawAssets/WorldShots"
MISSING=()
for W in Jungle City Alps Coast Desert Ice Neon Station Villages Stelvio Sella; do
  [[ -f "$SHOT_DIR/$W.png" || ! -f "$(python3 -I "$(dirname "$PROJECT")/Scripts/world_path.py" file "$W")" ]] || MISSING+=$W
done
if (( ${#MISSING} )); then
  WL_WORLDS="$MISSING" "$(dirname "$PROJECT")/Scripts/worldshots.sh"
fi
stage import-worldshots "WL world shots done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_worldshots.py" -unattended -nopause -nullrhi -nosplash

if [[ "$1" == "shots" ]]; then
  for MAP in $(echo "${WL_MAPS:-Menu,Jungle,City,Alps,Coast,Villages,Desert,Ice,Neon,Station,Stelvio,Sella}" | tr ',' ' '); do
    "$UE/Engine/Binaries/Mac/UnrealEditor" "$PROJECT" "$(python3 -I "$(dirname "$PROJECT")/Scripts/world_path.py" map "$MAP")" -game -DisablePython -windowed -ResX=1600 -ResY=900 \
      -wlwatts=250 -wlstartkm=${START_KM:-1.5} -wlshot=${SHOT_AFTER:-20} -wlnoble -nosound -nosplash -unattended || FAILED+="screenshot $MAP"
  done
  ls -t "$(dirname "$PROJECT")"/Saved/Screenshots/MacEditor/*.png | head -5
fi

if (( ${#FAILED} )); then
  echo "ERROR: built, but these steps failed (messages above): ${(j:, :)FAILED}"
  exit 1
fi
echo "WL build_all: everything built"
