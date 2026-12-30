#!/bin/zsh
# Mac package (12.1): builds the game, cooks the content and puts a runnable package into Dist/Mac and the
# drag-and-drop installer Dist/wattlands-<Version>-mac.dmg (99.4). Prerequisite: Content/ is there
# (Scripts/build_all.sh).
#   ./Scripts/package_mac.sh [--rebuild-base]   full build, cook and DMG
#   ./Scripts/package_mac.sh --dmg-only          DMG from the existing Dist/Mac, no build or cook
# 130.4: the assets leave the app as content packs (Docs/konzept-inhalt-download.md): the base cook is chunked
# (Scripts/content_package.py lists + chunk-mode), the app keeps chunk 0 (Core: Menu, Materials, Bikes, Rider,
# Music, UI, WorldShots, Trainer, Ads, the PolyHaven asphalt textures, engine content) and each other chunk pak
# set goes to Dist/Content/<Id>/<version>/ with index.json;
# the packaged game downloads them on first start. Upload Dist/Content to https://wattlands.fun/content/.
# Every package is the base release ProjectVersion (-createreleaseversion, Releases/<ver>/Mac): world DLCs are
# cooked against it (Docs/konzept-welt-download.md). An existing Releases/<ver> stops the run, because a new
# base under the same version leaves world paks built against the old one inconsistent: bump ProjectVersion,
# or pass --rebuild-base to set the old release data aside (Releases/<ver>.old-<time>) and build it anew.
# Download worlds (Plugins/Worlds/<Id>/) stay out of the base; Scripts/package_world.sh cooks them against it.
set -euo pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROJECT="$ROOT/Wattlands.uproject"
BUILD="$UE/Engine/Build/BatchFiles"
CONFIG=Development
REBUILD_BASE=0
DMG_ONLY=0
for ARG in "$@"; do
  case $ARG in
    --rebuild-base) REBUILD_BASE=1 ;;
    --dmg-only) DMG_ONLY=1 ;;
    *) print -u2 "usage: $0 [--rebuild-base|--dmg-only]"; exit 2 ;;
  esac
done
if (( REBUILD_BASE && DMG_ONLY )); then
  print -u2 "use either --rebuild-base or --dmg-only, not both"; exit 2
fi

# 98.1: the version is read before the cook, it names the base release the cook writes
VERSION="$(awk -F= '/^ProjectVersion=/{v=$2; sub(/[;#].*/,"",v); gsub(/[[:space:]]/,"",v); print v}' \
  "$ROOT/Config/DefaultGame.ini")"
[[ -n $VERSION ]] || { print -P "%F{red}no ProjectVersion in Config/DefaultGame.ini%f"; exit 1; }

# 99.4: the DMG is the installer: app, /Applications link and the credits. The start script and the Python
# bridge stay in Dist/Mac for development and are deliberately not shipped; the app reaches the trainer over
# native BLE. CODESIGN_IDENTITY (Developer ID) and NOTARY_PROFILE (notarytool keychain profile) switch on
# signed, notarized releases; both unset keeps today's ad hoc signature.
verify_dmg() {
  local DMG=$1
  # global, not local: zsh drops function locals before the EXIT trap runs, so a local $MNT would leave the
  # image mounted on the explicit exit paths below
  typeset -g MNT
  MNT="$(mktemp -d)"
  trap 'hdiutil detach "$MNT" -quiet 2>/dev/null || true; rmdir "$MNT" 2>/dev/null || true' EXIT
  hdiutil attach -readonly -nobrowse -mountpoint "$MNT" "$DMG" >/dev/null
  [[ -d "$MNT/Wattlands.app" ]] || { print -u2 "DMG: Wattlands.app missing"; exit 1; }
  [[ -L "$MNT/Applications" ]] || { print -u2 "DMG: Applications link missing"; exit 1; }
  [[ -f "$MNT/CREDITS.md" && -f "$MNT/NOTICES.txt" ]] || {
    print -u2 "DMG: CREDITS.md/NOTICES.txt missing"; exit 1; }
  # 110.1: the MIT notice of the spectators has to travel with them
  grep -q "Copyright (c) 2020 Microsoft" "$MNT/CREDITS.md" || { print -u2 "DMG: MIT notice missing"; exit 1; }
  # CC BY 4.0: the credit has to travel with the build
  [[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' \
    "$MNT/Wattlands.app/Contents/Info.plist")" == "$VERSION" ]] || {
    print -u2 "DMG: version is not $VERSION"; exit 1; }
  # 130.4: the chunk paks of the content packs live in Dist/Content, not in the app; chunk 0 (Core) and the
  # global container must all be there, also for --dmg-only from an existing Dist/Mac
  if find "$MNT/Wattlands.app" -type f -name 'pakchunk[1-9]*-Mac.*' -print -quit | grep -q .; then
    print -u2 "DMG: content pack paks in the app"; exit 1
  fi
  check_app_paks "$MNT/Wattlands.app"
  codesign --verify --deep --strict "$MNT/Wattlands.app"
  hdiutil detach "$MNT" -quiet
  trap - EXIT
  rmdir "$MNT"
}

# 130.4: the app carries chunk 0 (Core) and the global container; a partial copy without them cannot boot
check_app_paks() {
  local APP_DIR=$1 NAME
  for NAME in pakchunk0-Mac.pak pakchunk0-Mac.ucas pakchunk0-Mac.utoc global.ucas global.utoc; do
    if ! find "$APP_DIR" -type f -name "$NAME" -print -quit | grep -q .; then
      print -u2 "app paks: $NAME missing in $APP_DIR"; exit 1
    fi
  done
}

make_dmg() {
  local STAGE="$ROOT/Dist/dmg" DMG="$ROOT/Dist/wattlands-$VERSION-mac.dmg"
  rm -rf "$STAGE"; mkdir -p "$STAGE"
  # copy-on-write clone (falls back to a real copy off APFS): no second 2.4 GB in Dist
  cp -cR "$APP" "$STAGE/"
  cp "$ROOT/CREDITS.md" "$ROOT/Dist/Mac/NOTICES.txt" "$STAGE/"
  ln -s /Applications "$STAGE/Applications"
  rm -f "$ROOT"/Dist/wattlands-*-mac.dmg(N) "$ROOT"/Dist/wattlands-*-mac.zip(N)
  # ULFO (lzfse): faster and smaller than UDZO; HFS+ is enough for macOS 14
  hdiutil create -volname Wattlands -srcfolder "$STAGE" -ov -format ULFO \
    "$ROOT/Dist/.wattlands-$VERSION-mac.tmp.dmg" >/dev/null
  mv -f "$ROOT/Dist/.wattlands-$VERSION-mac.tmp.dmg" "$DMG"
  rm -rf "$STAGE"
  verify_dmg "$DMG"
  if [[ -n ${NOTARY_PROFILE:-} && -n ${CODESIGN_IDENTITY:-} ]]; then
    xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" --wait
    xcrun stapler staple "$DMG"
  fi
  print -P "%F{green}Installer: $DMG ($(du -h "$DMG" | cut -f1))%f"
  # 69.8: a GitHub release file must stay under 2 GiB; share_textures.py is what an import run undoes first
  (( $(stat -f %z "$DMG") < 2147483648 )) || print -P "%F{yellow}The installer is over 2 GiB, too large for a GitHub release (Scripts/share_textures.py run after the last import?)%f"
}

if (( DMG_ONLY )); then
  APP="$ROOT/Dist/Mac/Wattlands.app"
  [[ -d $APP ]] || { print -u2 "no $APP - run the full package first"; exit 1; }
  # fail before compressing 2.4 GB into a wrongly named image
  CUR="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")"
  [[ $CUR == "$VERSION" ]] || {
    print -u2 "$APP is $CUR, ProjectVersion is $VERSION - run the full package first"; exit 1; }
  make_dmg
  exit 0
fi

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

# 130.4: pack lists from the loose Content/ tree, then the chunk settings in Config/DefaultGame.ini for this cook
# only. The trap switches them off again on any exit: a world DLC cook (Scripts/package_world.sh) must not run
# with bGenerateChunks, or the plugin pak gets a pakchunk name inside the DLC name and the world store misses it.
print -P "%B== Content pack lists%b"
python3 -I "$ROOT/Scripts/content_package.py" lists
python3 -I "$ROOT/Scripts/content_package.py" chunk-mode on
trap 'python3 -I "$ROOT/Scripts/content_package.py" chunk-mode off' EXIT
trap 'exit 130' INT TERM HUP

print -P "%B== Cook and assemble%b"
# -archive from RunUAT copies only the bare .app without content; the finished build is in
# Saved/StagedBuilds and is taken from there.
# A staging tree from an earlier run must not pass for this one.
rm -rf "$ROOT/Saved/StagedBuilds/Mac"
# 116.2: UE 5.9 enables AllToolsets by default, about 40 editor plugins the cook does not need. Up to 5.8 a checkout
# that had switched them on also failed here: their game feature plugins missed an asset manager rule (69.6)
"$BUILD/RunUAT.sh" BuildCookRun -project="$PROJECT" -noP4 -platform=Mac -clientconfig=$CONFIG \
  -skipbuild -cook -stage -pak -unattended -utf8output -createreleaseversion="$VERSION" \
  -AdditionalCookerOptions="-DisablePlugins=AllToolsets,MCPClientToolset,AIModuleToolset"
python3 -I "$ROOT/Scripts/content_package.py" chunk-mode off
trap - EXIT
trap - INT TERM HUP
# 69.3 (replaces the 1-GB floor of 98.1): the staging manifests must list every map of MapsToCook (a cook
# against leftover release data packs only the difference and the app starts without worlds, 69.1) and no
# download world: those are plugins under Plugins/Worlds/ and ship only through Scripts/package_world.sh.
python3 -I "$ROOT/Scripts/world_package.py" check-base "$ROOT/Saved/StagedBuilds/Mac" || {
  print -u2 "  fix the cause, then rebuild this base with --rebuild-base"; exit 1; }
[[ -f $RELEASE/Mac/AssetRegistry.bin ]] || {
  print -P "%F{red}cook wrote no $RELEASE/Mac/AssetRegistry.bin; rebuild with --rebuild-base%f"; exit 1; }
print "  base release data in Releases/$VERSION/Mac"

# 130.4: Dist/Content is the folder of https://wattlands.fun/content/ (upload the pak sets first, index.json
# last, like Dist/Worlds): <Id>/<version>/pakchunk<N>-Mac.* and pack.json, index.json with the newest of each.
print -P "%B== Content packs%b"
python3 -I "$ROOT/Scripts/content_package.py" dist "$VERSION" "$ROOT/Saved/StagedBuilds/Mac" "$ROOT/Dist/Content"

# A Finder window on Dist/ drops a new .DS_Store while rm is at work ("Directory not empty"): once more then
rm -rf "$ROOT/Dist/Mac" 2>/dev/null || { sleep 1; rm -rf "$ROOT/Dist/Mac"; }
mkdir -p "$ROOT/Dist/Mac"
# Only the .app: it carries the content under Contents/UE and also runs without the neighbouring folders of
# the staging directory (verified); those would be a second copy of about 1.4 GB.
# Copy-on-write clone like in make_dmg: no second 2.4 GB on the disk
cp -cR "$ROOT/Saved/StagedBuilds/Mac/Wattlands.app" "$ROOT/Dist/Mac/"
# 130.4: chunk 0 (Core) stays in the app; the other chunk pak sets were just copied to Dist/Content. The app
# must boot to the loading screen without them: it carries only pakchunk0, global.* and the engine content.
APP="$ROOT/Dist/Mac/Wattlands.app"
find "$APP" -type f \( -name 'pakchunk*-Mac.pak' -o -name 'pakchunk*-Mac.ucas' -o -name 'pakchunk*-Mac.utoc' \) \
  ! -name 'pakchunk0-*' -print -delete | sed 's|^|  out of the app: |'
check_app_paks "$APP"
cp "$ROOT/Saved/StagedBuilds/Mac/NOTICES.txt" "$ROOT/Dist/Mac/"
# CC BY 4.0 (Sketchfab signs) requires the credit wherever the build is shared
cp "$ROOT/CREDITS.md" "$ROOT/Dist/Mac/"

print -P "%B== Version%b"
# UnrealBuildTool takes the bundle version from the engine (5.9.0) and ignores ProjectVersion; the app has to
# carry the project's. Changing Info.plist invalidates its signature, so it is signed again – ad hoc with our
# own entitlements and the Bluetooth usage text, without which the sandboxed app cannot reach the trainer.
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $VERSION" "$APP/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $VERSION" "$APP/Contents/Info.plist"
# The prompt macOS shows before an app may use Bluetooth. The engine's Info.Template.plist has none, and
# without it CoreBluetooth reports "unsupported" – the same dead end as the missing entitlement. Set rather
# than added so a template that already carries it does not stop the script.
BT_TEXT="Wattlands verbindet sich über Bluetooth mit Trainer, Pulsgurt und Trittfrequenzsensor."
/usr/libexec/PlistBuddy -c "Set :NSBluetoothAlwaysUsageDescription $BT_TEXT" "$APP/Contents/Info.plist" \
  >/dev/null 2>&1 || /usr/libexec/PlistBuddy -c "Add :NSBluetoothAlwaysUsageDescription string $BT_TEXT" \
  "$APP/Contents/Info.plist"
ENT="$ROOT/Config/Mac/Wattlands.entitlements"
SIGN_ID="${CODESIGN_IDENTITY:--}"
if [[ $SIGN_ID == - ]]; then
  codesign --force --sign - --entitlements "$ENT" "$APP"
else
  # Notarization rejects get-task-allow: sign a copy of the entitlements without the debug key. Nested
  # Mach-O files (TBB, MoltenVK, ...) still carry the ad-hoc signature UBT gave them and notarytool rejects
  # those, so sign them inside-out with the same identity before the bundle.
  NOT_ENT="$ROOT/Dist/Wattlands.notarize.entitlements"
  cp "$ENT" "$NOT_ENT"
  /usr/libexec/PlistBuddy -c "Delete :com.apple.security.get-task-allow" "$NOT_ENT"
  find "$APP/Contents" -type f -name '*.dylib' -exec \
    codesign --force --sign "$SIGN_ID" --options runtime --timestamp {} \;
  codesign --force --sign "$SIGN_ID" --options runtime --timestamp --entitlements "$NOT_ENT" "$APP"
fi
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
print -P "%B== Installer%b"
make_dmg
print -P "%F{green}Package: $ROOT/Dist/Mac%f"
