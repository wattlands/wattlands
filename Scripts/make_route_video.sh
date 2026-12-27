#!/bin/zsh
# Route video: one whole route of a world as a film — ridden at a fixed power with the HUD, one screenshot every
# few metres of road, joined with ffmpeg. Frames by distance, not by time: a climb and a descent get the same
# number of frames per kilometre, so the film moves along the road at an even pace. The game runs headless in
# benchmark mode with a fixed time step; the run ends by itself when the course is complete.
#   ./Scripts/make_route_video.sh <World> [route] [options]
#     World    map name from Content/Maps (City, Coast, Desert, Alps, Stelvio, Sella, Jungle, Ice, Neon,
#              Station, Villages)
#     route    place of the route in the route menu (1 = the lap) or its first name word; default 1
#   Options:
#     --help, -h      this text
#     --watts=1500    fixed power of the ride
#     --every=5       metres of road between two frames (smaller is smoother, but more frames)
#     --rate=25       frames per second of the video: 25 frames of 5 m show 125 m of road per second, a
#                     50 km lap becomes 400 s of film
#     --res=3840x2160 frame size; the HUD scales with it
#     --step=15       frame rate the game is rendered at; a frame is taken at most once per rendered frame,
#                     so --every must stay above the metres ridden per step (1500 W on the flat: ~1 m at 15).
#                     The log warns when frames are dropped. A lower step is much faster at 4K (15 is still
#                     steady, 10 is the floor for the physics)
#     --detail=4      graphic detail level (1-4)
#     --crf=18        quality of the encode (lower = better and bigger)
#     --out=FILE      output file, default Saved/Video/<World>-<route>.mp4
#     --keep          keep the frames after the encode
#     --max=90        give up after this many minutes of wall time (a slow run still yields its frames)
#     any other flag is passed to the game as it is, e.g. -wlview=7 (drone), -wlhour=18, -wlseason=3
# In the film the ride computer (bottom right) shows the distance in metres instead of the profile's unit (km or
# miles); the ride time is further down. A spot is named by its metre mark — "at 12345 m the wall
# floats" — and the mark leads back to it: -wlstartkm=12.345 with -wlshot=6 gives a still of that place (with
# -wlwatts the bike rides those 6 s first, so start about 50 m earlier). Exact for a route without lead-in
# (route 1, the default); a lead-in is counted from its start.
# Needs ffmpeg and the engine at $UE_ROOT (default /Users/Shared/Epic Games/UE_5.8).
# A running editor is not caught by the guard below: the script rewrites GameUserSettings.ini for the run and
# restores it on exit.
setopt pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
INI="$ROOT/Saved/Config/MacEditor/GameUserSettings.ini"
OUTDIR="$ROOT/Saved/Video"

# --help prints the option list at the top of this file, so the two never drift apart
SELF=$0  # inside a function $0 is the function's name
usage() {
  awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$SELF"
  print ""
  print "examples:"
  print "  $SELF Sella 1 — the lap of the Sella: 1500 W, a frame every 5 m, 25 frames a second, 4K"
  print "  $SELF Stelvio 2 --watts=1800 --every=10 — the climb at twice the pace on screen"
  print "  $SELF Sella --every=2 --rate=50 -wlseason=3 — smoother frames, autumn light"
}
case $1 in
  -h|--help) usage; exit 0;;
esac

WORLD=$1
shift 1 2>/dev/null
ROUTE=1
if [[ -n "$1" && "$1" != --* ]]; then
  ROUTE=$1; shift 1
fi
[[ -n "$WORLD" ]] || { print -P "%F{red}usage: $0 <World> [route] [options]%f — $0 --help for the full list"; exit 1 }
WATTS=1500; EVERY=5; RATE=25; RES=3840x2160; STEP=15; DETAIL=4; CRF=18; OUT=""; KEEP=0; MAX=90
EXTRA=()
for ARG in "$@"; do
  case $ARG in
    --watts=*) WATTS=${ARG#*=};;
    --every=*) EVERY=${ARG#*=};;
    --rate=*) RATE=${ARG#*=};;
    --res=*) RES=${ARG#*=};;
    --interval=*|--speed=*|--fps=*)
      print -P "%F{red}${ARG%%=*} is gone: frames are taken by distance now, use --every=<m> and --rate=<fps>%f"; exit 1;;
    --step=*) STEP=${ARG#*=};;
    --detail=*) DETAIL=${ARG#*=};;
    --crf=*) CRF=${ARG#*=};;
    --out=*) OUT=${ARG#*=};;
    --keep) KEEP=1;;
    --max=*) MAX=${ARG#*=};;
    -h|--help) usage; exit 0;;
    *) EXTRA+=("$ARG");;
  esac
done
[[ -f $(python3 -I "$ROOT/Scripts/world_path.py" file "$WORLD") ]] || { print -P "%F{red}no map for $WORLD%f"; exit 1 }
command -v ffmpeg > /dev/null || { print -P "%F{red}ffmpeg not found (brew install ffmpeg)%f"; exit 1 }
# A typo in these only shows up after the whole ride, so they are checked before it starts
for P in WATTS EVERY RATE STEP DETAIL CRF MAX; do
  [[ ${(P)P} == <-> || ${(P)P} == <->.<-> ]] || { print -P "%F{red}--${(L)P} needs a number (got '${(P)P}')%f"; exit 1 }
done
(( EVERY > 0 && RATE > 0 && STEP > 0 && WATTS > 0 )) || { print -P "%F{red}--watts, --every, --rate and --step must be above zero%f"; exit 1 }
(( EVERY >= 0.1 )) || { print -P "%F{red}--every must be at least 0.1 m (the game would round it up)%f"; exit 1 }
[[ $RES == <->x<-> ]] || { print -P "%F{red}--res needs <width>x<height>, got '$RES'%f"; exit 1 }
mkdir -p "$OUTDIR"
[[ -n "$OUT" ]] || OUT="$OUTDIR/$WORLD-$ROUTE.mp4"
mkdir -p "$(dirname "$OUT")"
DIR="$OUTDIR/frames-$WORLD"
# Every instance writes its screenshots into the same folder, so a running game would mix its frames in
if pgrep -f "UnrealEditor .*Wattlands.uproject.* -game" > /dev/null; then
  print -P "%F{red}another game instance of this project is running, its frames would be mixed into the video%f"
  exit 1
fi
rm -rf "$DIR"; mkdir -p "$DIR"
# The engine takes the frame size from the ini over -ResX/-ResY; -ForceRes then makes it stick
cp "$INI" "$OUTDIR/GameUserSettings.backup.ini"
trap 'cp "$OUTDIR/GameUserSettings.backup.ini" "$INI"; (( KEEP )) || rm -rf "$DIR"' EXIT
sed -i '' -E -e "s/^(ResolutionSizeX|LastUserConfirmedResolutionSizeX|DesiredScreenWidth|LastUserConfirmedDesiredScreenWidth)=.*/\1=${RES%x*}/" \
  -e "s/^(ResolutionSizeY|LastUserConfirmedResolutionSizeY|DesiredScreenHeight|LastUserConfirmedDesiredScreenHeight)=.*/\1=${RES#*x}/" "$INI"
# A 4K frame is around 1.5 MB as JPEG and a lap is thousands of them; a full disk would cost the ride
FREE=$(df -g "$OUTDIR" | awk 'NR == 2 { print $4 }')
(( FREE < 20 )) && print -P "%F{yellow}only ${FREE} GB free — a long ride at high resolution needs more; --every=10 or --res=2560x1440 halves it%f"
print "Wattlands · $WORLD · route $ROUTE · ${WATTS} W · a frame every ${EVERY} m · ${RATE} frames/s · $RES"
print "  the ride computer shows the distance in metres: a spot is named by its metre mark"
# No -wlshot: the run ends itself when the course is complete (WLBikeDev); the watchdog only catches a run
# that never gets there. Short sleeps, so killing it does not leave the sleep behind.
"$UE/Engine/Binaries/Mac/UnrealEditor" "$ROOT/Wattlands.uproject" "$(python3 -I "$ROOT/Scripts/world_path.py" map "$WORLD")" -game -DisablePython \
  -RenderOffScreen -windowed -ResX=${RES%x*} -ResY=${RES#*x} -ForceRes -benchmark -fps=$STEP \
  -wlroute="$ROUTE" -wlwatts=$WATTS -wlshotsm=$EVERY -wlmoviedir="$DIR" -wldetail=$DETAIL \
  -wlseason=1 -wlhour=12 -wllang=0 -wlnoble -wlhr=140 \
  -nosound -nosplash -unattended -abslog="$OUTDIR/game-$WORLD.log" ${EXTRA[@]} > /dev/null 2>&1 &
GAME=$!
( for (( i = 0; i < MAX * 12; i++ )); do sleep 5; done; kill $GAME 2>/dev/null ) & WATCH=$!
wait $GAME; CODE=$?
kill $WATCH 2>/dev/null
if ! grep -q "WL Dev: route video complete" "$OUTDIR/game-$WORLD.log"; then
  print -P "%F{yellow}the run did not reach the end of the course (exit $CODE), the video stops where the frames stop%f"
  print -P "%F{yellow}see $OUTDIR/game-$WORLD.log%f"
fi
# The game numbers the frames itself (frame-%05d.jpg), so the folder is the ride in order. ffmpeg stops at the
# first missing number, so a gap has to be caught here rather than showing up as a short video.
FILES=("$DIR"/frame-*.jpg(Non))
(( ${#FILES} )) || { print -P "%F{red}no frames were written%f"; exit 1 }
LAST=${${FILES[-1]:t}##*-}; LAST=${LAST%.jpg}
if (( 10#$LAST + 1 != ${#FILES} )); then
  print -P "%F{red}the frames have gaps: $(( 10#$LAST + 1 )) numbers but ${#FILES} files, kept in $DIR%f"
  KEEP=1; exit 1
fi
V=$(grep -m1 "WL Dev: route video complete" "$OUTDIR/game-$WORLD.log" | sed -E 's/.*complete at ([0-9.]+) s.*/\1/')
grep -q "WL Dev: route video rides" "$OUTDIR/game-$WORLD.log" \
  && print -P "%F{yellow}some frames were dropped: a rendered step rode further than --every; raise --step or --every%f"
print "encoding ${#FILES} frames${V:+ of a ${V} s ride} -> $OUT"
ffmpeg -hide_banner -loglevel error -y -framerate $RATE -i "$DIR/frame-%05d.jpg" \
  -c:v libx264 -preset slow -crf $CRF -pix_fmt yuv420p -movflags +faststart "$OUT" \
  || { print -P "%F{red}ffmpeg failed, the frames stay in $DIR%f"; KEEP=1; exit 1; }
print "  $OUT  ($(du -h "$OUT" | cut -f1), $(ffprobe -v error -show_entries format=duration -of csv=p=0 "$OUT" | cut -d. -f1) s)"
