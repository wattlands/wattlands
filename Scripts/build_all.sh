#!/bin/zsh
# Builds everything headless: downloads, C++, asset import, materials, maps, the photos of the worlds
# for the route menu. Optional screenshots: ./Scripts/build_all.sh shots
set -e
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
PROJECT="$(cd "$(dirname "$0")/.." && pwd)/Wattlands.uproject"
EDITOR_CMD="$UE/Engine/Binaries/Mac/UnrealEditor-Cmd"

# 92.10: an editor step proves itself by its last log line. Unreal's exit code says nothing when a script
# quits the editor, so "|| true" hid every failure; a hang is killed after the time limit. The scripts log
# these markers right before they quit (see their last lines).
stage() {
  local name=$1 marker=$2 secs=$3
  shift 3
  local log
  log="$(dirname "$PROJECT")/Saved/Build/$name.log"
  mkdir -p "${log:h}"
  "$@" > "$log" 2>&1 &
  local pid=$!
  # The watchdog also kills its sleep, so an orphan does not keep the log open (as in check.sh).
  ( trap 'kill $sleeper 2>/dev/null; exit' TERM; sleep $secs & sleeper=$!; wait $sleeper; kill -9 $pid 2>/dev/null ) > /dev/null 2>&1 &
  local watchdog=$!
  local rc=0
  wait $pid || rc=$?
  kill $watchdog 2>/dev/null
  if (( rc == 137 )); then
    echo "ERROR: $name hung after ${secs}s (see $log)"
    exit 1
  fi
  if ! grep -q "$marker" "$log"; then
    echo "ERROR: $name did not finish, no '$marker' in $log"
    exit 1
  fi
}

python3 -I "$(dirname "$PROJECT")/Scripts/fetch_assets.py"
# 76.4: the Terrarium height tiles the far backdrops of the Sella are cut from (make_sella_models.py)
python3 -I "$(dirname "$PROJECT")/Scripts/dem.py" --fetch
# Self-drawn Wattlands ad texture (Pillow) into RawAssets/Ads, imported by import_assets.py
python3 -I "$(dirname "$PROJECT")/Scripts/make_ads.py"
# 96.3: the spectators' placard atlas (slogans and symbols, Pillow), next to the ad in RawAssets/Ads
python3 -I "$(dirname "$PROJECT")/Scripts/make_placards.py"
# Rider textures (Pillow, numpy): knit weave, jersey print, skin pores into RawAssets/Rider/Textures
python3 -I "$(dirname "$PROJECT")/Scripts/make_rider_textures.py"
# Bike textures (47.1, Pillow): paint peel, carbon weave, rim and tyre print, saddle seam into
# RawAssets/Bikes/Textures, sampled by M_Bike at detail level 3
python3 -I "$(dirname "$PROJECT")/Scripts/make_bike_textures.py"
# Vehicles (25.5): the CC0 pack from fetch_assets.py as one GLB per vehicle, imported by import_assets.py
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_car_models.py" -- \
    --src "$(dirname "$PROJECT")/RawAssets/Vehicles/Free Low Poly Vehicles Pack by Rgsdev" --out "$(dirname "$PROJECT")/RawAssets/Models/Vehicles"
  # 87.9: the Sketchfab cars, zips downloaded by hand into RawAssets/Sketchfab; missing ones are skipped and the
  # game keeps the rgsdev set
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_sketchfab_cars.py"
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
# skinned near figure with its twelve loops (46.1, 96.1-96.3). Imported by import_assets.py into /Game/People and used by
# WLRoadLife
if [[ -n $NO_BASE_MESH ]]; then
  echo "WARNING: no base meshes, spectators stay Quaternius figures (Scripts/make_people_models.py)"
elif command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_people_models.py" -- --out "$(dirname "$PROJECT")/RawAssets/Models/People"
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_people_models.py" -- --out "$(dirname "$PROJECT")/RawAssets/Models/People" --anim
  # 87.10: the hand-downloaded Sketchfab people on the same rig; without the downloads the two figures above stay
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_sketchfab_people.py"
else
  echo "WARNING: blender not found, spectators stay Quaternius figures (Scripts/make_people_models.py, Scripts/make_sketchfab_people.py)"
fi
# Jungle (43.6): the hanging vines and the leaf model (not dropped since 82.4); imported by
# import_assets.py into /Game/Jungle.
# A world without trees needs neither model.
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_jungle_models.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/Jungle"
else
  echo "WARNING: blender not found, no lianas and no leaf model (Scripts/make_jungle_models.py)"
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
# 95.4: city street clutter (bike rack, refuse container, playground corner); imported into /Game/City/Clutter
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_street_clutter.py" -- \
    --out "$(dirname "$PROJECT")/RawAssets/Models/StreetClutter"
else
  echo "WARNING: blender not found, no street clutter (Scripts/make_street_clutter.py)"
fi
"$UE/Engine/Build/BatchFiles/Mac/Build.sh" WattlandsEditor Mac Development -project="$PROJECT" -WaitMutex
# 94.2: unpack the hand-downloaded Fab/Megascans decals and write their manifest before anything imports them
python3 -I "$(dirname "$PROJECT")/Scripts/prepare_fab_assets.py"
stage import-assets "WL assets done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_assets.py" -unattended -nopause -nullrhi -nosplash
stage setup-materials "WL materials done" 3600 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/setup_materials.py" -unattended -nopause -nullrhi -nosplash
# Menu and ride music (56.3): Assets/Music -> WAV (ffmpeg) -> looping SoundWave /Game/Music/wattlands_intro
stage import-music "WL music done" 900 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_music.py" -unattended -nopause -nullrhi -nosplash
# Space station (26.1-26.6): the CC0 kit, then the drawn textures and the materials on top of them
stage import-space-kit "WL space kit done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_space_kit.py" -unattended -nopause -nullrhi -nosplash
python3 -I "$(dirname "$PROJECT")/Scripts/make_space_textures.py"
stage setup-space "WL space done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/setup_space.py" -unattended -nopause -nullrhi -nosplash
# 87.7 the grazing animals of Alps and Villages (Quaternius CC0, one .glb per animal)
stage import-animals "WL animals done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_animals.py" -unattended -nopause -nullrhi -nosplash
# 87.6 station cladding (MegaKit) and the dock droid: the pack's robot is rigid parts on bones, join it first
if command -v blender > /dev/null; then
  blender -b --python-exit-code 1 --python "$(dirname "$PROJECT")/Scripts/make_robot_model.py"
else
  echo "WARNING: blender not found, no station droid (Scripts/make_robot_model.py)"
fi
stage import-scifi-kit "WL scifi kit done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_scifi_kit.py" -unattended -nopause -nullrhi -nosplash
# WL_MAPS=City builds only the city; otherwise all twelve. The editor loads the start map at startup,
# so the .umap of the map to be built must be gone beforehand.
for MAP in $(echo "${WL_MAPS:-Menu,Jungle,City,Alps,Coast,Villages,Desert,Ice,Neon,Station,Stelvio,Sella}" | tr ',' ' '); do
  rm -f "$(dirname "$PROJECT")/Content/Maps/$MAP.umap"
done
WL_MAPS="${WL_MAPS:-}" stage build-maps "WL maps built" 7200 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/build_maps.py" -unattended -nopause -nullrhi -nosplash

# 92.10: the marker is the main proof; the maps themselves are the second one.
# Whether everything worked only shows in the result: without all maps the run failed.
for MAP in $(echo "${WL_MAPS:-Menu,Jungle,City,Alps,Coast,Villages,Desert,Ice,Neon,Station,Stelvio,Sella}" | tr ',' ' '); do
  [[ -f "$(dirname "$PROJECT")/Content/Maps/$MAP.umap" ]] || { echo "ERROR: Content/Maps/$MAP.umap missing, see editor log"; exit 1; }
done

# 55.1: the photos of the worlds for the route menu need the built maps. Taken once in 4K and kept in
# RawAssets/WorldShots (RawAssets/ and Content/ are ignored by git): a world whose map exists and whose
# photo is missing gets one here, the others are reused. Delete a photo, or run Scripts/worldshots.sh,
# to take it anew. This is the one step that starts the game with a GPU instead of -nullrhi
SHOT_DIR="$(dirname "$PROJECT")/RawAssets/WorldShots"
MISSING=()
for W in Jungle City Alps Coast Desert Ice Neon Station Villages Stelvio Sella; do
  [[ -f "$SHOT_DIR/$W.png" || ! -f "$(dirname "$PROJECT")/Content/Maps/$W.umap" ]] || MISSING+=$W
done
if (( ${#MISSING} )); then
  WL_WORLDS="$MISSING" "$(dirname "$PROJECT")/Scripts/worldshots.sh"
fi
stage import-worldshots "WL world shots done" 1800 "$EDITOR_CMD" "$PROJECT" -ExecutePythonScript="$(dirname "$PROJECT")/Scripts/import_worldshots.py" -unattended -nopause -nullrhi -nosplash

if [[ "$1" == "shots" ]]; then
  for MAP in $(echo "${WL_MAPS:-Menu,Jungle,City,Alps,Coast,Villages,Desert,Ice,Neon,Station,Stelvio,Sella}" | tr ',' ' '); do
    "$UE/Engine/Binaries/Mac/UnrealEditor" "$PROJECT" /Game/Maps/$MAP -game -DisablePython -windowed -ResX=1600 -ResY=900 \
      -wlwatts=250 -wlstartkm=${START_KM:-1.5} -wlshot=${SHOT_AFTER:-20} -nosplash -unattended || true
  done
  ls -t "$(dirname "$PROJECT")"/Saved/Screenshots/MacEditor/*.png | head -5
fi
