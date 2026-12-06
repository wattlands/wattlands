#!/bin/zsh
# Mac package (12.1): builds the game, cooks the content and puts a runnable package plus start script
# into Dist/Mac. Prerequisite: Content/ is there (Scripts/build_all.sh).
#   ./Scripts/package_mac.sh [--rebuild-base]
# Every package is the base release ProjectVersion (-createreleaseversion, Releases/<ver>/Mac): world DLCs are
# cooked against it (Docs/konzept-welt-download.md). An existing Releases/<ver> stops the run, because a new
# base under the same version leaves world paks built against the old one inconsistent: bump ProjectVersion,
# or pass --rebuild-base to set the old release data aside (Releases/<ver>.old-<time>) and build it anew.
# Download worlds (Plugins/Worlds/<Id>/) stay out of the base; Scripts/package_world.sh cooks them against it.
set -euo pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROJECT="$ROOT/Wattlands.uproject"
BUILD="$UE/Engine/Build/BatchFiles"
CONFIG=Development
REBUILD_BASE=0
for ARG in "$@"; do
  case $ARG in
    --rebuild-base) REBUILD_BASE=1 ;;
    *) print -u2 "usage: $0 [--rebuild-base]"; exit 2 ;;
  esac
done

# 98.1: the version is read before the cook, it names the base release the cook writes
VERSION="$(awk -F= '/^ProjectVersion=/{v=$2; sub(/[;#].*/,"",v); gsub(/[[:space:]]/,"",v); print v}' \
  "$ROOT/Config/DefaultGame.ini")"
[[ -n $VERSION ]] || { print -P "%F{red}no ProjectVersion in Config/DefaultGame.ini%f"; exit 1; }
RELEASE="$ROOT/Releases/$VERSION"
if [[ -e $RELEASE ]]; then
  if (( ! REBUILD_BASE )); then
    print -P "%F{red}$RELEASE exists: base release $VERSION was already built.%f"
    print -u2 "Bump ProjectVersion in Config/DefaultGame.ini for a new release, or pass --rebuild-base to"
    print -u2 "replace base $VERSION (world paks cooked against it then have to be rebuilt)."
    exit 1
  fi
  OLD="$RELEASE.old-$(date +%Y%m%d-%H%M%S)"
  mv "$RELEASE" "$OLD"
  print "  old release data set aside: $OLD"
fi

print -P "%B== Build game%b"
# UBT resolves the Workouts/*.zwo wildcard (RuntimeDependencies in Wattlands.Build.cs) only when it writes
# its makefile, and new .zwo files do not invalidate it; without a fresh one the package would quietly
# carry the old workout list.
FRESH=-NoUBTMakefiles
# For the .app itself UBT calls xcodebuild; on this Mac that fails because of its environment
# ("Run custom shell script 'Touch UBT generated tiles'"), the same call by hand works. Afterwards
# -SkipBuild writes the target receipt that staging needs.
if ! "$BUILD/Mac/Build.sh" Wattlands Mac $CONFIG -project="$PROJECT" $FRESH -WaitMutex; then
  print "  UBT app build failed, running xcodebuild by hand"
  UBT_NO_POST_DEPLOY=true UE_XCODE_BUILD_MODE=PostBuildSync xcodebuild build \
    -workspace "$ROOT/Intermediate/ProjectFiles/Wattlands_Mac_Wattlands.xcworkspace" -scheme Wattlands \
    -configuration $CONFIG -destination 'generic/platform=macOS' CODE_SIGN_ALLOW_ENTITLEMENTS_MODIFICATION=YES \
    -allowProvisioningUpdates UE_XCODE_BUILD_MODE=PostBuildSync > /dev/null
  "$BUILD/Mac/Build.sh" Wattlands Mac $CONFIG -project="$PROJECT" -SkipBuild $FRESH -WaitMutex
fi

print -P "%B== Cook and assemble%b"
# -archive from RunUAT copies only the bare .app without content; the finished build is in
# Saved/StagedBuilds and is taken from there.
# A staging tree from an earlier run must not pass for this one.
rm -rf "$ROOT/Saved/StagedBuilds/Mac"
"$BUILD/RunUAT.sh" BuildCookRun -project="$PROJECT" -noP4 -platform=Mac -clientconfig=$CONFIG \
  -skipbuild -cook -stage -pak -unattended -utf8output -createreleaseversion="$VERSION"
# 69.3 (replaces the 1-GB floor of 98.1): the staging manifests must list every map of MapsToCook (a cook
# against leftover release data packs only the difference and the app starts without worlds, 69.1) and no
# download world: those are plugins under Plugins/Worlds/ and ship only through Scripts/package_world.sh.
python3 -I "$ROOT/Scripts/world_package.py" check-base "$ROOT/Saved/StagedBuilds/Mac" || {
  print -u2 "  fix the cause, then rebuild this base with --rebuild-base"; exit 1; }
[[ -f $RELEASE/Mac/AssetRegistry.bin ]] || {
  print -P "%F{red}cook wrote no $RELEASE/Mac/AssetRegistry.bin; rebuild with --rebuild-base%f"; exit 1; }
print "  base release data in Releases/$VERSION/Mac"

rm -rf "$ROOT/Dist/Mac"
mkdir -p "$ROOT/Dist/Mac"
# Only the .app: it carries the content under Contents/UE and also runs without the neighbouring folders of
# the staging directory (verified); those would be a second copy of about 1.4 GB.
cp -R "$ROOT/Saved/StagedBuilds/Mac/Wattlands.app" "$ROOT/Dist/Mac/"
cp "$ROOT/Saved/StagedBuilds/Mac/NOTICES.txt" "$ROOT/Dist/Mac/"
# CC BY 4.0 (Sketchfab signs) requires the credit wherever the build is shared
cp "$ROOT/CREDITS.md" "$ROOT/Dist/Mac/"

print -P "%B== Version%b"
# UnrealBuildTool takes the bundle version from the engine (5.8.3) and ignores ProjectVersion; the app has to
# carry the project's. Changing Info.plist invalidates its signature, so it is signed again – ad hoc with our
# own entitlements and the Bluetooth usage text, without which the sandboxed app cannot reach the trainer.
APP="$ROOT/Dist/Mac/Wattlands.app"
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $VERSION" "$APP/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $VERSION" "$APP/Contents/Info.plist"
# The prompt macOS shows before an app may use Bluetooth. The engine's Info.Template.plist has none, and
# without it CoreBluetooth reports "unsupported" – the same dead end as the missing entitlement. Set rather
# than added so a template that already carries it does not stop the script.
BT_TEXT="Wattlands verbindet sich über Bluetooth mit Trainer, Pulsgurt und Trittfrequenzsensor."
/usr/libexec/PlistBuddy -c "Set :NSBluetoothAlwaysUsageDescription $BT_TEXT" "$APP/Contents/Info.plist" \
  >/dev/null 2>&1 || /usr/libexec/PlistBuddy -c "Add :NSBluetoothAlwaysUsageDescription string $BT_TEXT" \
  "$APP/Contents/Info.plist"
codesign --force --sign - --entitlements "$ROOT/Config/Mac/Wattlands.entitlements" "$APP"
print "  $VERSION"

print -P "%B== Start script%b"
cp "$ROOT/Scripts/trainer_bridge.py" "$ROOT/Dist/Mac/"
cat > "$ROOT/Dist/Mac/Wattlands-start.command" <<'EOF'
#!/bin/zsh
# Starts the smart trainer via the Bluetooth bridge and then the game.
# First system Python, then the repo's venv (README creates it there); if neither finds bleak,
# the game connects to the trainer itself (-wlble).
cd "$(dirname "$0")"
for PY in python3 ../../Scripts/.venv/bin/python; do
  if "$PY" -c "import bleak" 2>/dev/null; then
    "$PY" trainer_bridge.py > /tmp/wattlands-bridge.log 2>&1 &
    open Wattlands.app
    exit 0
  fi
done
print -u2 "Note: no bridge (bleak missing); the game connects over Bluetooth directly."
open Wattlands.app --args -wlble
EOF
chmod +x "$ROOT/Dist/Mac/Wattlands-start.command"
# One file to hand over: the .app with content, the start script and the bridge. An archive of an earlier
# version must not pass for this build, and only a complete one gets the real name.
ZIP="$ROOT/Dist/wattlands-$VERSION-mac.zip"
rm -f "$ROOT"/Dist/wattlands-*-mac.zip(N)
ditto -c -k --keepParent "$ROOT/Dist/Mac" "$ZIP.tmp"
mv -f "$ZIP.tmp" "$ZIP"
print -P "%F{green}Package: $ROOT/Dist/Mac (zip: Dist/wattlands-$VERSION-mac.zip)%f"
