#!/bin/zsh
# 55.1: one 4K photo per world for the route menu, taken without rider and without HUD (-wlpostcard).
# The pictures land in RawAssets/WorldShots/<Level>.png; Scripts/import_worldshots.py turns them into
# textures. Run after a content change that should show up on the pictures, not on every build:
#   ./Scripts/worldshots.sh            all eleven worlds
#   WL_WORLDS="Jungle City" ./Scripts/worldshots.sh   only some
set -e
ROOT=${0:A:h:h}
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}/Engine/Binaries/Mac/UnrealEditor"
PROJECT="$ROOT/Wattlands.uproject"
SHOTS="$ROOT/Saved/Screenshots/MacEditor"
OUT="$ROOT/RawAssets/WorldShots"
LOGS="$ROOT/Saved/Logs"
mkdir -p "$OUT" "$LOGS"

# Where each photo is taken: a stretch that shows what the world is (the sea at the coast, houses in the
# villages, billboards and traffic in Neon), picked from contact sheets of candidates (55.1). 105.9: the
# coast shows a lido of the Lido Lungo beach (parasols, sea, promenade) at noon in summer sun, km 23.6 of the
# Promenaden-Sprint from the drone; EXTRA carries per-world flags such as the route and the light
# Stelvio: the drone view at km 2.5 looks over the edge of the landscape (white void in the corner), so the
# photo is taken on the climb, where the cutting and the ridge fill the frame
# 106.28: Sella from behind the (hidden) rider: only there the peaks are in the frame. 113.3: the City shows the
# shops of the old town from the drone. 120.2: the Alps ride onto the pass square, seen from the rear
# 122: the Stelvio rides up towards the Ortler, from behind the rider (before: the drone at km 9, a green cutting)
# 118.4: Ice on the climb to the glacier
# 119, 117, 124: the Jungle from under its canopy, Neon at the arch, the Station at its garden dome with the planet behind
# 121: the Villages show the square of Oberried with its church, from behind the rider
typeset -A KM=(Jungle 2.65 Station 5.0 Ice 5.9 Coast 23.6 Villages 5.35 Neon 0.9 Stelvio 9.54 City 5.3 Sella 43.4 Alps 12 Desert 10.3)
typeset -A CAM=(Ice 1 Jungle 1 Station 1 Neon 1 Sella 1 Stelvio 1 Villages 1 Alps 1 Desert 1)
typeset -A EXTRA=(Coast "-wlroute=Promenaden -wlhour=12 -wlweather=0 -wlseason=1" Neon "-wlhour=22" Desert "-wlhour=17.4 -wlweather=0 -wlseason=1")
for MAP in ${=WL_WORLDS:-Jungle City Alps Coast Desert Ice Neon Station Villages Stelvio Sella}; do
  [[ -f $(python3 -I "$ROOT/Scripts/world_path.py" file "$MAP") ]] || { print -u2 "  $MAP: map not built (Scripts/build_maps.py)"; exit 1; }
  BEFORE=("$SHOTS"/*.png(N))
  print -P "%B== $MAP%b"
  # Same dev flags as Scripts/check.sh, but scenery only: -wlpostcard hides riders and HUD and renders the
  # picture with HighResShot at 3840x2160, independent of the window. The drone view (7) looks from
  # behind and above along the road out to the horizon (the bird view looks down onto the asphalt);
  # -wlshot=25 leaves time for the shaders to finish before the picture
  # 106.28: noon in a dry summer, not the player's own settings (Stelvio was brown evening light); a flag in
  # EXTRA comes first and wins
  "$UE" "$PROJECT" $(python3 -I "$ROOT/Scripts/world_path.py" map "$MAP") -game -DisablePython -RenderOffScreen -windowed -ResX=1600 -ResY=900 \
    -wlwatts=250 -wlstartkm=${START_KM:-${KM[$MAP]:-2.5}} -wlshot=${SHOT_AFTER:-25} -wldetail=4 \
    -wlview=${VIEW:-${CAM[$MAP]:-7}} ${=EXTRA[$MAP]} -wlhour=12 -wlweather=0 -wlseason=1 -wlxmas=0 \
    -wlpostcard -wlnoble -nosound -nosplash -unattended \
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
