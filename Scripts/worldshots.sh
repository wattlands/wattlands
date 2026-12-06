#!/bin/zsh
# 55.1: one 4K photo per world for the route menu, taken without rider and without HUD (-wlpostcard).
# The pictures land in RawAssets/WorldShots/<Level>.png; Scripts/import_worldshots.py turns them into
# textures. Run after a content change that should show up on the pictures, not on every build:
#   ./Scripts/worldshots.sh            all eleven worlds
#   WL_WORLDS="Jungle City" ./Scripts/worldshots.sh   only some
set -e
ROOT=${0:A:h:h}
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}/Engine/Binaries/Mac/UnrealEditor"
PROJECT="$ROOT/Wattlands.uproject"
SHOTS="$ROOT/Saved/Screenshots/MacEditor"
OUT="$ROOT/RawAssets/WorldShots"
LOGS="$ROOT/Saved/Logs"
mkdir -p "$OUT" "$LOGS"

# Where each photo is taken: a stretch that shows what the world is (the sea at the coast, houses in the
# villages, billboards and traffic in Neon), picked from contact sheets of candidates (55.1). The coast
# looks back along the road (front view 5): from behind, the sea lies off the edge of the picture
# Stelvio: the drone view at km 2.5 looks over the edge of the landscape (white void in the corner), so the
# photo is taken on the climb, where the cutting and the ridge fill the frame
typeset -A KM=(Coast 1.8 Villages 0.6 Neon 1.5 Stelvio 9 Sella 2.5)
typeset -A CAM=(Coast 5)
for MAP in ${=WL_WORLDS:-Jungle City Alps Coast Desert Ice Neon Station Villages Stelvio Sella}; do
  [[ -f "$ROOT/Content/Maps/$MAP.umap" ]] || { print -u2 "  $MAP: map not built (Scripts/build_maps.py)"; exit 1; }
  BEFORE=("$SHOTS"/*.png(N))
  print -P "%B== $MAP%b"
  # Same dev flags as Scripts/check.sh, but scenery only: -wlpostcard hides riders and HUD and renders the
  # picture with HighResShot at 3840x2160, independent of the window. The drone view (7) looks from
  # behind and above along the road out to the horizon (the bird view looks down onto the asphalt);
  # -wlshot=25 leaves time for the shaders to finish before the picture
  "$UE" "$PROJECT" /Game/Maps/$MAP -game -DisablePython -RenderOffScreen -windowed -ResX=1600 -ResY=900 \
    -wlwatts=250 -wlstartkm=${START_KM:-${KM[$MAP]:-2.5}} -wlshot=${SHOT_AFTER:-25} -wldetail=4 \
    -wlview=${VIEW:-${CAM[$MAP]:-7}} -wlpostcard -wlnoble -nosound -nosplash -unattended \
    -abslog="$LOGS/worldshot-$MAP.log"
  AFTER=("$SHOTS"/*.png(N))
  if (( ${#AFTER} <= ${#BEFORE} )); then
    print -u2 "  $MAP: no screenshot, see $LOGS/worldshot-$MAP.log"
    exit 1
  fi
  NEWEST=("$SHOTS"/*.png(N.om))  # newest first, by modification time
  cp "${NEWEST[1]}" "$OUT/$MAP.png"
  print "  $OUT/$MAP.png"
done
