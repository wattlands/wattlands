#!/bin/zsh
# Pre-commit check: build without warnings, automation tests, Python syntax and selftests, screenshot
# smoke test and placement check per world. Exit code 0 only if everything is green.
#   ./Scripts/check.sh                  everything (all worlds, ~20 min)
#   ./Scripts/check.sh Sella Stelvio    screenshots and placement check only for these worlds
#   ./Scripts/check.sh --fast           no game runs: build, automation tests, Python (~1-2 min)
#   ./Scripts/check.sh --py             Python only: syntax of every script plus the selftests (seconds)
#   ./Scripts/check.sh --fast --tests Wattlands.Hud   only that automation test group
#   ./Scripts/check.sh --no-build ...   skip the C++ build (it was just built by hand)
# SKIP_SHOTS=1 is the old spelling of --fast. Reports: Saved/Check/ (deleted at start, so never redirect
# this script's own output into that folder).
setopt pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROJECT="$ROOT/Wattlands.uproject"
OUT="$ROOT/Saved/Check"

FAST=${SKIP_SHOTS:+1}; PY_ONLY=; BUILD=1; TESTS=Wattlands; MAPS=()
while (( $# )); do
  case $1 in
    --fast) FAST=1 ;;
    --py) PY_ONLY=1 ;;
    --no-build) BUILD= ;;
    --tests) TESTS=${2:?--tests needs a filter, e.g. Wattlands.Hud}; shift ;;
    -h|--help) sed -n '2,11p' "$0" | cut -c3-; exit 0 ;;
    -*) print -u2 "unknown option $1 (see --help)"; exit 2 ;;
    *) MAPS+=("$1") ;;
  esac
  shift
done
(( ${#MAPS} )) || MAPS=(Menu Jungle City Alps Coast Villages Desert Ice Neon Station Stelvio Sella)

mkdir -p "$OUT"
rm -f "$OUT"/*.log(N)  # old reports must not fake success when a run does not start at all
# Each run writes its own log (-abslog) so parallel Unreal processes (other worktrees) don't interfere
FAILED=()
typeset -F SECONDS=0 STEP_START=0

step() {
  (( STEP_START > 0 )) && printf "   %.0f s\n" $(( SECONDS - STEP_START ))
  STEP_START=$SECONDS
  print -P "%B== $1%b"
}
fail() { print -P "%F{red}ERROR: $1%f"; FAILED+=("$1") }
# Unreal process with a time limit: if it hangs (e.g. waiting for mesh builds), it is killed after $1 seconds.
# Return 137 = aborted.
limited() {
  local secs=$1; shift
  "$@" > /dev/null 2>&1 &
  local pid=$!
  # On abort the watchdog also kills its sleep: an orphaned sleep would otherwise keep stdout open
  # (a pipe like "check.sh | tail" would hang) and later hit a reused PID
  ( trap 'kill $sleeper; exit' TERM; sleep $secs & sleeper=$!; wait $sleeper; kill -9 $pid ) > /dev/null 2>&1 &
  local watchdog=$!
  wait $pid; local rc=$?
  kill $watchdog 2>/dev/null
  return $rc
}

# Python selftests: "<script relative to the root> [args]|<label>". A missing script is skipped, so the
# public release (no Server/, no private helpers, Scripts/export_public.sh) runs the same list.
PY_TESTS=(
  "Scripts/rider_lods_check.py|Rider LODs"
  "Scripts/make_ambience.py --selftest|Ambient loops"
  "Scripts/bike_contacts.py --selftest|Bike fit"
  "Scripts/bike_bars.py --selftest|Handlebar shapes"
  "Scripts/bike_lods_check.py|Bike LODs"
  "Scripts/people_lods_check.py|People LODs"
  "Scripts/trainer_bridge.py --selftest|Trainer bridge"
  "Scripts/ant_bridge.py --selftest|ANT+ bridge"
  "Scripts/make_workouts.py --selftest|Workout catalog"
  "Scripts/make_rider_textures.py --selftest|Rider textures"
  "Scripts/make_bike_textures.py --selftest|Bike textures"
  "Scripts/make_space_textures.py --selftest|Space textures"
  "Scripts/make_placards.py --selftest|Placards"
  "Scripts/make_race_boards.py --selftest|Race boards"
  "Scripts/make_neon_signs.py --selftest|Neon signs"
  "Scripts/gpx_route.py --selftest|Stelvio track"
  "Scripts/gpx_loop.py --selftest|Sella Ronda track"
  "Scripts/coast_plan.py --selftest|Island coast network"
  "Scripts/merge_gltf_parts.py --selftest|Merged kit models"
  "Scripts/make_city_buildings.py --selftest|City blocks"
  "Scripts/make_shop_signs.py --selftest|Shop signs"
  "Scripts/make_street_clutter.py --selftest|Street clutter"
  "Scripts/make_transit_models.py --selftest|Elevated railway and bus stop"
  "Scripts/make_landmarks.py --selftest|City landmarks"
  "Scripts/make_ice_models.py --selftest|Ice models"
  "Scripts/make_desert_models.py --selftest|Desert models"
  "Scripts/make_station_models.py --selftest|Station models"
  "Scripts/make_sella_models.py --selftest|Sella houses"
  "Scripts/dem.py --selftest|DEM tiles (Sella backdrop)"
  "Scripts/make_village_models.py --selftest|Village houses"
  "Scripts/ground_fields.py --selftest|Fields of the Villages"
  "Scripts/make_coast_models.py --selftest|Coast houses"
  "Scripts/make_coast_props.py --selftest|Coast props"
  "Scripts/terrace.py --selftest|Sella terraces (build_maps + check_placement)"
  "Scripts/jungle_giant.py --selftest|Giant tree of the Jungle"
  "Scripts/find_assets.py --selftest|Asset search"
  "Scripts/make_minimaps.py --selftest|Mini map painter"
  "Scripts/check_translations.py|UI translations (every T(TEXT) has an English entry)"
  "Scripts/prepare_fab_assets.py --selftest|Fab decal names"
  "Scripts/world_path.py --selftest|World map paths"
  "Scripts/world_package.py --selftest|World packages (package_world.sh, package_mac.sh base check)"
  "Scripts/content_package.py --selftest|Content packs (package_mac.sh lists, chunk mode, Dist/Content)"
)

# Syntax of every Python file (Blender/editor scripts have no selftest; compile() catches typos without
# importing bpy/unreal and without writing __pycache__). With the engine's Python (3.13 since UE 5.9; Blender has
# the same, Homebrew 3.15): newer syntax would pass here and break build_all.sh later.
PY_OLDEST="$UE/Engine/Binaries/ThirdParty/Python3/3.13/Mac/bin/python3"
[[ -x $PY_OLDEST ]] || PY_OLDEST=python3
python_syntax() {
  local files=("$ROOT"/Scripts/*.py(N) "$ROOT"/Server/*.py(N))
  "$PY_OLDEST" -I -c '
import sys
bad = 0
for f in sys.argv[1:]:
    try:
        compile(open(f, "rb").read(), f, "exec")
    except SyntaxError as e:
        print("%s:%s: %s" % (f, e.lineno, e.msg)); bad += 1
sys.exit(bad > 0)' "${files[@]}" > "$OUT/syntax.log" 2>&1 || fail "Python syntax (see $OUT/syntax.log)"
}

# Starts every selftest in the background, one log each; py_wait collects them
typeset -A PY_JOBS
py_start() {
  local entry cmd label script name
  for entry in "${PY_TESTS[@]}"; do
    cmd=${entry%%|*}; label=${entry#*|}; script=${cmd%% *}
    [[ -f "$ROOT/$script" ]] || continue
    name=${${script:t}%.py}
    ( cd "$ROOT" && python3 -I ${=cmd} > "$OUT/py-$name.log" 2>&1 ) &
    PY_JOBS[$!]="$label|$name"
  done
}
py_wait() {
  local pid label name
  for pid in ${(k)PY_JOBS}; do
    label=${PY_JOBS[$pid]%%|*}; name=${PY_JOBS[$pid]#*|}
    wait $pid || fail "$label ($OUT/py-$name.log)"
    cat "$OUT/py-$name.log" >> "$OUT/python.log"
  done
  PY_JOBS=()
  "$ROOT/Scripts/build_all.sh" --selftest > "$OUT/build_all-selftest.log" 2>&1 \
    || fail "build_all.sh stage check (see $OUT/build_all-selftest.log)"
}
fit_check() {
  python3 -I -W error::DeprecationWarning "$ROOT/Scripts/fit_check.py" "$OUT/fit-selftest.fit" >> "$OUT/python.log" 2>&1 \
    || fail "FIT export (fit_check.py, written by Wattlands.Ride.Fit)"
}
finish() {
  (( STEP_START > 0 )) && printf "   %.0f s\n" $(( SECONDS - STEP_START ))
  if (( ${#FAILED} )); then
    print -P "%F{red}%BCheck red: ${#FAILED} errors%b%f"; printf "   total %.0f s\n" $SECONDS
    exit 1
  fi
  print -P "%F{green}%BCheck green%b%f"; printf "   total %.0f s\n" $SECONDS
  exit 0
}

if [[ -n $PY_ONLY ]]; then
  step "Python (syntax and selftests)"
  python_syntax; py_start; py_wait
  [[ -f "$OUT/fit-selftest.fit" ]] && fit_check
  finish
fi

if [[ -n $BUILD ]]; then
  step "C++ build"
  if "$UE/Engine/Build/BatchFiles/Mac/Build.sh" WattlandsEditor Mac Development -project="$PROJECT" -WaitMutex > "$OUT/build.log" 2>&1; then
    grep -E "(warning|error):" "$OUT/build.log" | grep -v "SDK" && fail "build has warnings (see $OUT/build.log)"
  else
    fail "build failed (see $OUT/build.log)"
  fi
fi

# UBT leaves UnrealEditor.modules behind after the first build; then the editor loads an old dylib and
# tests like screenshots run against old code. Point it at the newest before every run.
NEWEST=("$ROOT"/Binaries/Mac/libUnrealEditor-Wattlands-0*.dylib(Nom)) # (om): newest first; array stays empty without a file
[[ -n "$NEWEST" ]] && sed -i '' -E "s#(\"Wattlands\": \")[^\"]*\"#\1$(basename "${NEWEST[1]}")\"#" "$ROOT/Binaries/Mac/UnrealEditor.modules"

rm -f "$OUT/fit-selftest.fit" # the FIT test writes it fresh; otherwise the reference parser would check an old file

# The Python selftests are independent of Unreal: they run alongside the automation tests
step "Automation tests ($TESTS) + Python"
python_syntax; py_start
# -nosound here and in the screenshots: a check run stays silent
limited 900 "$UE/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PROJECT" -ExecCmds="Automation RunTests $TESTS; Quit" \
  -unattended -nopause -nullrhi -nosound -nosplash -abslog="$OUT/tests.log"
(( $? == 137 )) && fail "automation tests hang (aborted after 15 min)"
PASSED=$(grep -c "Result={Success}" "$OUT/tests.log")
FAILS=$(grep -cE "Result={(Fail|Error)" "$OUT/tests.log")
print "  passed: $PASSED, failed: $FAILS"
(( PASSED == 0 )) && fail "no automation tests ran (filter $TESTS?)"
(( FAILS > 0 )) && { grep -E "Result={(Fail|Error)|LogAutomationController: Error: Expected" "$OUT/tests.log" | sed 's/.*Error: /  /' | head -10; fail "$FAILS automation tests failed (see $OUT/tests.log)" }
# If the final line is missing, the editor crashed mid-run (earlier tests can still report success)
grep -q "TEST COMPLETE. EXIT CODE: 0" "$OUT/tests.log" || (( FAILS > 0 )) || fail "automation run did not finish cleanly (crash?)"
py_wait
# Only a run that includes Wattlands.Ride.Fit writes the file
if [[ -f "$OUT/fit-selftest.fit" ]]; then fit_check
elif [[ Wattlands.Ride.Fit == ${TESTS}* ]]; then fail "FIT export: Wattlands.Ride.Fit wrote no file"; fi

typeset -A EXTRA_KM=(Jungle '2.0 3.4') # 119: more pictures of a world, here pyramid and waterfall
if [[ -z $FAST ]]; then
  for MAP in "${MAPS[@]}"; do
    step "Screenshot $MAP"
    # Judged by this run alone: its own log line and a picture newer than its start (other sessions shoot
    # into the same folder, so counting files there could pass a run that took none)
    touch "$OUT/.shot-$MAP"
    # 25 min: the first start after new materials compiles shaders, afterwards it takes under 1 min
    # -RenderOffScreen: also runs with a locked screen (otherwise window startup hangs in FMacWindow)
    limited 1500 "$UE/Engine/Binaries/Mac/UnrealEditor" "$PROJECT" $(python3 -I "$ROOT/Scripts/world_path.py" map "$MAP") -game -DisablePython -RenderOffScreen -windowed -ResX=1600 -ResY=900 \
      -wlwatts=250 -wlstartkm=${START_KM:-2.5} -wlshot=${SHOT_AFTER:-30} -wldetail=${DETAIL:-4} -nosound -nosplash -unattended \
      -wlnoble -abslog="$OUT/game-$MAP.log"
    (( $? == 137 )) && fail "$MAP: game hangs (aborted after 25 min, last log lines in $OUT/game-$MAP.log)"
    SHOT=$(find "$ROOT/Saved/Screenshots/MacEditor" -name '*.png' -newer "$OUT/.shot-$MAP" 2>/dev/null | head -1)
    grep -q "WL Dev: shot at" "$OUT/game-$MAP.log" && [[ -n $SHOT ]] || fail "$MAP: no screenshot produced"
    # Material errors are in the indented following line, hence -A1. Crashes after the screenshot
    # (check(), signal) are only visible in the log: "Assertion failed" or "Critical error" (Mac)
    grep -A1 -E "Failed to compile|Failed to find script package|type mismatch|Ensure condition failed|Fatal error|Assertion failed|Critical error|Unhandled Exception|LogPython: Error|missing usage flag" "$OUT/game-$MAP.log" > "$OUT/game-$MAP-errors.log" \
      && fail "$MAP: errors in log (see $OUT/game-$MAP-errors.log)"
    [[ -n $SHOT ]] && print "  $SHOT"
    for KM in ${=EXTRA_KM[$MAP]}; do
      limited 600 "$UE/Engine/Binaries/Mac/UnrealEditor" "$PROJECT" $(python3 -I "$ROOT/Scripts/world_path.py" map "$MAP") -game -DisablePython -RenderOffScreen -windowed -ResX=1600 -ResY=900 \
        -wlwatts=250 -wlstartkm=$KM -wlshot=${SHOT_AFTER:-30} -wldetail=${DETAIL:-4} -nosound -nosplash -unattended -wlnoble -abslog="$OUT/game-$MAP-$KM.log"
      grep -q "WL Dev: shot at" "$OUT/game-$MAP-$KM.log" || fail "$MAP: no screenshot at km $KM"
    done
  done

  # Placement (81.2): floating actors and instances, objects over the void, the road against the terrain —
  # one headless run for all requested maps, a few minutes. The script path must be absolute:
  # -ExecutePythonScript resolves a relative one against Engine/Binaries/Mac. A failure fails the check
  # unless the map is on the list below; that one stays reported until it is fixed.
  typeset -A OPEN=() # e.g. (Jungle 1)
  step "Placement check"
  WL_CHECK_MAPS="${(j: :)MAPS}" limited 900 "$UE/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PROJECT" \
    -ExecutePythonScript="$ROOT/Scripts/check_placement.py" -unattended -nullrhi -nosound -nopause -nosplash \
    -abslog="$OUT/placement.log"
  (( $? == 137 )) && fail "placement check hangs (aborted after 15 min)"
  grep -q "WL check: " "$OUT/placement.log" || fail "placement check did not report (see $OUT/placement.log)"
  for MAP in "${MAPS[@]}"; do
    grep -q "WL check $MAP: .*FAILED" "$OUT/placement.log" || continue
    DETAIL_LINE=$(grep "WL check $MAP: .*FAILED" "$OUT/placement.log" | head -1 | sed 's/.*FAILED: //')
    if (( ${+OPEN[$MAP]} )); then
      print "  $MAP: known finding, not gating: $DETAIL_LINE (see $OUT/placement.log)"
    else
      fail "$MAP: placement check, $DETAIL_LINE (see $OUT/placement.log)"
    fi
  done
fi

finish
