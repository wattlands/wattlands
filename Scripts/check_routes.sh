#!/bin/zsh
# 104.16: rides every route of a network world from start to finish, headless. A ride in benchmark mode
# (-benchmark -fps=15) runs several times faster than real time; the run ends itself at the course end
# ("WL Dev: route video complete") for laps and point-to-point routes alike, so a route that stalls at a
# junction or a bridge never finishes and the watchdog catches it. The route video mode needs a frame
# interval; one 640x360 frame every 5 km costs nothing and is thrown away.
#   ./Scripts/check_routes.sh [World] [--max=180] [--watts=1500] [--batch=3]
#   [World] must be Coast: only the island coast has the twelve routes; the other worlds ride their laps.
# Prints one line per route and writes the same report to Saved/Check/routes.log; exit 1 when a route did
# not finish. Batches run in parallel: the ride is CPU-bound and three instances fit the Mac, but no perf
# numbers may be taken while they run.
set -o pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORLD=Coast
[[ $# -gt 0 && $1 != --* ]] && { WORLD=$1; shift; }
MAX=180 # wall-clock minutes per ride; the Gran Fondo (133.8 km) needs about two hours with three in parallel
WATTS=1500
BATCH=3
for arg in "$@"; do
  case $arg in
    --max=*) MAX=${arg#*=} ;;
    --watts=*) WATTS=${arg#*=} ;;
    --batch=*) BATCH=${arg#*=} ;;
  esac
done
# A typo in these only shows up after the whole ride, so they are checked before it starts
for P in MAX WATTS BATCH; do
  [[ ${(P)P} == <-> ]] || { print "ERROR: --${(L)P} needs a whole number (got '${(P)P}')"; exit 1; }
done
(( MAX > 0 && WATTS > 0 && BATCH > 0 )) || { print "ERROR: --max, --watts and --batch must be above zero"; exit 1; }
[[ $WORLD == Coast ]] || { print -P "%F{red}only Coast has a route list; the other worlds ride their laps%f"; exit 1 }
[[ -f "$ROOT/Content/Maps/$WORLD.umap" ]] || { print -P "%F{red}no map Content/Maps/$WORLD.umap%f"; exit 1; }
# The route menu order of the island coast; first name words only (-wlroute cannot take spaces)
ROUTES=(Gran Drei Vier Promenaden-Sprint Passo Monte Hügelacht Scogliere Salz Inselhüpfen Inselacht Lagunen-Lasso)
OUT="$ROOT/Saved/Check"
REPORT="$OUT/routes.log"
mkdir -p "$OUT"
# -wldetail=1 writes the detail level into GameUserSettings.ini; three instances share the file and would
# leave the user's own setting at 1, so the ini is restored when the script ends (like make_route_video.sh)
INI="$ROOT/Saved/Config/MacEditor/GameUserSettings.ini"
if [[ -f "$INI" ]]; then
  cp "$INI" "$OUT/GameUserSettings.backup.ini"
  trap 'cp "$OUT/GameUserSettings.backup.ini" "$INI"' EXIT
fi

run_one() {
  local R=$1
  local LOG="$OUT/route-${R:l}.log"
  local DIR="$OUT/frames-${R:l}"
  rm -rf "$DIR" "$LOG"; mkdir -p "$DIR"
  "$UE/Engine/Binaries/Mac/UnrealEditor" "$ROOT/Wattlands.uproject" "/Game/Maps/$WORLD" -game -DisablePython \
    -RenderOffScreen -windowed -ResX=640 -ResY=360 -ForceRes -benchmark -fps=15 \
    -wlroute="$R" -wlwatts=$WATTS -wlshotsm=5000 -wlmoviedir="$DIR" -wldetail=1 \
    -wlnoble -nosound -nosplash -unattended -abslog="$LOG" > /dev/null 2>&1 &
  local GAME=$!
  # Short sleeps, so killing the watchdog leaves no multi-hour sleep behind (it would keep stdout open and
  # later hit a reused PID); -9 because SIGTERM alone can leave the engine hanging
  ( trap 'kill $sleeper; exit' TERM; for (( i = 0; i < MAX * 12; i++ )); do sleep 5 & sleeper=$!; wait $sleeper; done; kill -9 $GAME 2>/dev/null ) > /dev/null 2>&1 &
  local WATCH=$!
  wait $GAME
  kill $WATCH 2>/dev/null
  rm -rf "$DIR"
}

HEADER="Wattlands · $WORLD · ${#ROUTES} routes, $WATTS W, $BATCH at a time"
print -r -- "$HEADER" | tee "$REPORT"
i=0
for R in $ROUTES; do
  run_one $R &
  (( ++i % BATCH == 0 )) && wait
done
wait

FAILED=()
for R in $ROUTES; do
  LOG="$OUT/route-${R:l}.log"
  DONE=$(grep -m1 "route video complete at" "$LOG" 2>/dev/null | sed -E 's/.*complete at ([0-9.]+) s.*/\1/')
  if [[ -z $DONE ]]; then
    printf -v MSG '%-16s did not finish (see %s)' "$R" "$LOG"
    print -r -- "$MSG" >> "$REPORT"
    printf '\e[31m%s\e[0m\n' "$MSG"
    FAILED+=("$R")
  else
    LINE=$(grep "WL routes: " "$LOG" | grep -i -- "^.*$R" | head -1 | sed -E 's/.*WL routes: //')
    printf -v MSG '%-16s finished, ride time %6.0f s  %s' "$R" "$DONE" "$LINE"
    print -r -- "$MSG" >> "$REPORT"
    printf '\e[32m%s\e[0m\n' "$MSG"
  fi
done
if (( ${#FAILED} )); then
  printf -v MSG 'WL routes check: FAILED in %s: %s' "$WORLD" "${(j:, :)FAILED}"
  print -r -- "$MSG" >> "$REPORT"
  printf '\e[31m%s\e[0m\n' "$MSG"
  exit 1
fi
printf -v MSG 'WL routes check: all %d routes of %s reached their finish' ${#ROUTES} "$WORLD"
print -r -- "$MSG" >> "$REPORT"
printf '\e[32m%s\e[0m\n' "$MSG"
