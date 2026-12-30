#!/bin/zsh
# 69.3: packages a download world (Docs/konzept-welt-download.md, section 5): plugin from the template, map
# built into the plugin, DLC cook against a base release, pak set plus world.json to Dist/Worlds/<Id>/<version>/.
#   ./Scripts/package_world.sh <Id> [<release>]      release: Releases/<release>, default ProjectVersion
#   --cook-only                                     cook the map that is already in the plugin
#   --replace                                       overwrite this version in Dist/Worlds (nobody has it yet)
# <Id> needs a builder of that name in Scripts/build_maps.py. Prerequisites: Content/ (build_all.sh), an
# up-to-date editor build (check.sh --fast) and the base release data Releases/<release>/Mac/AssetRegistry.bin
# (Scripts/package_mac.sh). For the run the plugin is entered in Wattlands.uproject and loaded; the trap takes
# both back, also after a failure. WL_RELEASES=<dir> takes the base release data from <dir>/<release>/Mac instead
# of Releases/ (a backup, or a test base cooked with -createreleaseversionroot).
set -euo pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROJECT="$ROOT/Wattlands.uproject"
COOK_ONLY=0
REPLACE=()
ARGS=()
for ARG in "$@"; do
  case $ARG in
    --cook-only) COOK_ONLY=1 ;;
    --replace) REPLACE=(--replace) ;;
    -*) print -u2 "usage: $0 [--cook-only] [--replace] <Id> [<release>]"; exit 2 ;;
    *) ARGS+=$ARG ;;
  esac
done
(( ${#ARGS} >= 1 && ${#ARGS} <= 2 )) || { print -u2 "usage: $0 [--cook-only] [--replace] <Id> [<release>]"; exit 2; }
ID=${ARGS[1]}
# The id is plugin name, mount point and file name at once. WLWorlds::ParseManifest takes ASCII letters, digits and
# _ up to 64 characters and rejects reserved mount points; the id here also starts with a letter.
[[ $ID =~ '^[A-Za-z][A-Za-z0-9_]{0,63}$' ]] || { print -u2 "world id must be a letter, then letters, digits, _: $ID"; exit 2; }
if [[ ${(L)ID} == (game|engine|script|temp|memory|config|extra|wattlands) ]]; then
  print -u2 "world id $ID is a reserved mount point, the game would reject the world"; exit 2
fi
# WLWorlds::Merge ignores a download named like a built-in world: such a pak only proves the build, it never shows up
if grep -q "^+MapsToCook=(FilePath=\"/Game/Maps/$ID\")" "$ROOT/Config/DefaultGame.ini"; then
  print -u2 "note: $ID is a built-in world; the game will ignore this download (test build only)"
fi
VERSION="$(awk -F= '/^ProjectVersion=/{v=$2; sub(/[;#].*/,"",v); gsub(/[[:space:]]/,"",v); print v}' \
  "$ROOT/Config/DefaultGame.ini")"
RELEASE=${ARGS[2]:-$VERSION}
# Goes into sed and paths below
[[ $RELEASE =~ '^[0-9A-Za-z._-]+$' ]] || { print -u2 "release must be letters, digits, . _ -: $RELEASE"; exit 2; }
RELEASES=${WL_RELEASES:-$ROOT/Releases}
[[ -f $RELEASES/$RELEASE/Mac/AssetRegistry.bin ]] || {
  print -P "%F{red}no base release $RELEASE ($RELEASES/$RELEASE/Mac/AssetRegistry.bin): Scripts/package_mac.sh builds it%f"
  exit 1
}
PLUGIN="$ROOT/Plugins/Worlds/$ID"
LOGS="$ROOT/Saved/Logs"
mkdir -p "$LOGS"

if [[ ! -f $PLUGIN/$ID.uplugin ]]; then
  print -P "%B== New world plugin $PLUGIN%b"
  # The display name starts as the id; world.json is the place to change it, together with accent and unlock level
  # Written next to its place and moved in whole: a half plugin would be taken as finished by the next run
  [[ -e $PLUGIN ]] && { print -u2 "$PLUGIN exists without $ID.uplugin: remove it or add the descriptor"; exit 1; }
  TEMPLATE="$ROOT/Scripts/templates/world_plugin"
  NEW="$(mktemp -d /tmp/wl-world.XXXXXX)/$ID"
  mkdir -p "$NEW/Config" "${PLUGIN:h}"
  for SRC DST in world.uplugin.in $ID.uplugin world.json.in world.json Config/DefaultGame.ini.in Config/DefaultGame.ini; do
    sed -e "s/__ID__/$ID/g" -e "s/__NAME__/$ID/g" -e "s/__RELEASE__/$RELEASE/g" "$TEMPLATE/$SRC" > "$NEW/$DST"
  done
  mv "$NEW" "$PLUGIN" && rmdir "${NEW:h}"
fi

# 69.6: an existing version is refused here, before the cook, not after it
python3 -I "$ROOT/Scripts/world_package.py" check-version "$ID" "$RELEASE" "$ROOT/Dist/Worlds" $REPLACE
# 130.4: a chunked base cook (Scripts/package_mac.sh) leaves bGenerateChunks in Config/DefaultGame.ini while it
# runs; a DLC cook then names the plugin pak pakchunk0 inside the DLC name and the world store would miss it.
if grep -q "^bGenerateChunks=True" "$ROOT/Config/DefaultGame.ini"; then
  print -u2 "Config/DefaultGame.ini has bGenerateChunks=True (base cook running, or content_package.py chunk-mode off was not run)"
  print -u2 "package_world.sh needs the chunk settings off in Config/DefaultGame.ini: wait for package_mac.sh to finish"
  exit 1
fi

trap 'python3 -I "$ROOT/Scripts/world_package.py" cook-mode off "$ID"' EXIT
# zsh runs a plain EXIT trap only on a normal exit: a signal must end the script through exit for it to run
trap 'exit 130' INT TERM HUP
python3 -I "$ROOT/Scripts/world_package.py" cook-mode on "$ID"

if (( ! COOK_ONLY )); then
  print -P "%B== Map /$ID/Maps/$ID%b"
  # new_level does not replace an existing map
  rm -f "$PLUGIN/Content/Maps/$ID.umap"
  MAPLOG="$LOGS/package_world-$ID-map.log"
  # -abslog: the editor's stdout loses the log lines when it aborts on exit (seen on 5.12.2026 after the map was
  # saved), the log file keeps them; the marker and the map decide, not the exit code
  WL_MAPS=$ID "$UE/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PROJECT" \
    -ExecutePythonScript="$ROOT/Scripts/build_maps.py" -unattended -nopause -nullrhi -nosplash \
    -abslog="$MAPLOG" > /dev/null 2>&1 || true
  grep -q "WL maps built" "$MAPLOG" && [[ -f $PLUGIN/Content/Maps/$ID.umap ]] || {
    print -P "%F{red}map build failed, see $MAPLOG%f"; exit 1; }
fi
[[ -f $PLUGIN/Content/Maps/$ID.umap ]] || { print -P "%F{red}no map $PLUGIN/Content/Maps/$ID.umap%f"; exit 1; }

[[ -f $PLUGIN/Content/WorldShot.uasset ]] ||
  print "note: no photo for the menu (Content/WorldShot.uasset): Scripts/worldshots.sh, then import_worldshots.py"

print -P "%B== DLC cook against base $RELEASE%b"
# 69.6: -DLCIncludeEngineContent lets the pak carry shared content the base has not cooked, because only this world
# uses it (/Game/Sella). Without it the cook stops at the first such reference; what the base has stays out either way
# The DLC stages into the plugin's own Saved/StagedBuilds; an old set must not pass for this one
rm -rf "$PLUGIN/Saved/StagedBuilds"
# The toolsets as in package_mac.sh
"$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$PROJECT" -noP4 -platform=Mac \
  -clientconfig=Development -skipbuild -cook -stage -pak -unattended -utf8output \
  -AdditionalCookerOptions="-DisablePlugins=AllToolsets,MCPClientToolset,AIModuleToolset" \
  -DLCIncludeEngineContent -DLCName="$ID" -BasedOnReleaseVersion="$RELEASE" -basedonreleaseversionroot="$RELEASES" || {
  print -P "%F{red}DLC cook failed, see the log above%f"
  exit 1
}
python3 -I "$ROOT/Scripts/world_package.py" cook-mode off "$ID"
trap - EXIT

print -P "%B== Dist/Worlds%b"
DEST="$(python3 -I "$ROOT/Scripts/world_package.py" dist "$ID" "$RELEASE" "$PLUGIN/Saved/StagedBuilds" "$ROOT/Dist/Worlds" $REPLACE)"
ls -l "$DEST"
# 69.7: the game reads https://wattlands.fun/worlds/index.json; Dist/Worlds is that folder, upload the pak set first
# and index.json last, so that it never offers a file that is not there yet
python3 -I "$ROOT/Scripts/world_package.py" index "$ROOT/Dist/Worlds"
print -P "%F{green}World $ID: $DEST (base $RELEASE)%f"
