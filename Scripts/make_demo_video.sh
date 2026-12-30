#!/bin/zsh
# Demo video: an intro, the start flow and the settings (with the garage), all eleven worlds, weather and seasons, a circle
# around the rider, a drone flight, a workout and a race, rendered headless with a fixed time step
# (-benchmark -fps=30), captioned and joined with ffmpeg. Clips with HUD dump every frame as a screenshot with
# the UI (-wlframes), the others the bare game image (-dumpmovie). All at the highest detail level; the day,
# season and weather are set per clip, and one clip lets -wlcycle= walk through all of them.
# 90.1: the worlds page is a stage with the world's photo and a film strip, so its clip walks four worlds.
# 85.1: the director camera (-wlview=8) has a clip of its own, 89.1/89.2 a close-up of face and hands.
# 91.4: the chalk on the climbs gets a clip, and 75.2 the vehicles and people on the Sella pass.
#   ./Scripts/make_demo_video.sh             -> Saved/Demo/wattlands-demo-v<version>-de.mp4 (1920x1080, 30 fps, menu music)
#   DEMO_LANG=en ./Scripts/make_demo_video.sh -> Saved/Demo/wattlands-demo-v<version>-en.mp4 (English captions and interface)
#   CLIPS="City Jungle" ./Scripts/make_demo_video.sh   only these clips (names as in the table below)
# The version comes from ProjectVersion in Config/DefaultGame.ini. The language selects the interface (-wllang)
# and the captions; each language has its own clip files (clip-<lang>-<name>.mp4), so a run in one language neither
# reuses nor overwrites the clips of the other. Render the two languages one after the other, never in parallel
# (frames, backup and screenshots folder are shared).
# Needs ffmpeg and a Python with Pillow (Homebrew; captions are PNG overlays, Homebrew's ffmpeg has no drawtext).
# GameUserSettings.ini is backed up and restored, frames are deleted afterwards.
setopt pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/Saved/Demo"
SHOTS="$ROOT/Saved/Screenshots/MacEditor"
INI="$ROOT/Saved/Config/MacEditor/GameUserSettings.ini"
VIDEO_LANG="${DEMO_LANG:-de}"
case "$VIDEO_LANG" in
  de) LANG_NUM=0 ;;
  en) LANG_NUM=1 ;;
  *) print -P "%F{red}DEMO_LANG must be de or en (got '$VIDEO_LANG')%f"; exit 1 ;;
esac
VERSION=$(sed -n 's/^ProjectVersion=//p' "$ROOT/Config/DefaultGame.ini" | head -1)
[[ -n "$VERSION" ]] || { print -P "%F{red}no ProjectVersion in Config/DefaultGame.ini%f"; exit 1; }
FINAL="$OUT/wattlands-demo-v$VERSION-$VIDEO_LANG.mp4"
FPS=30
SECONDS_PER_CLIP=8   # what stays of each clip; the run itself is longer (start, streaming)
INTRO_LEN=6          # 56.2: the intro, title over a ride without HUD
DEVICES_LEN=6        # 56.2: the device page; the demo devices connect 2 s in (game time 10 + 2)
MODE_LEN=6           # 82.1: only free ride and workout are marked, 3 s each
WORLDS_LEN=8         # 90.1: four of the eleven worlds, 2 s each, on the stage with photo and film strip
ROUTES_LEN=8         # 82.1: four routes of the coast, 2 s each (19.12.2026: the coast instead of the city, its map shows more)
SETTINGS_LEN=20      # 80.1: five tabs and, on the garage tab, four frames and a jersey, 2 s each
CYCLE_LEN=33         # 80.2: eleven states of -wlcycle=3 — four times of day, three seasons, four kinds of weather
mkdir -p "$OUT" "$SHOTS"
# Every instance writes its screenshots into the same folder, so a second game run would mix its frames into
# the clips of this one (a settings clip came out with two tabs swapped this way). The editor may be open.
if pgrep -f "UnrealEditor .*Wattlands.uproject.* -game" > /dev/null; then # any argument order; the editor has no -game
  print -P "%F{red}another game instance of this project is running, its frames would be mixed into the clips%f"
  exit 1
fi

# name | map | hud (1 = with HUD) | caption | extra flags (camera, start, mode) | start km for a relay
# clip (only "Online": a relay and two fellow riders from Scripts/demo_online.py run next to the game) |
# clip length in seconds (default SECONDS_PER_CLIP) | extra options for Scripts/demo_online.py
# A camera pan (-wlcampan=<from>,<to>,<s>) or orbit (-wlorbit=<s>) lasts SECONDS_PER_CLIP and ends exactly on
# the screenshot, so the kept window is the whole movement: overview to rider (6 -> 1/2), drone to rider
# (7 -> 1), the front view keeps its composition as the target. 54.13: a pan may chain a second leg —
# the coast zooms in behind (7 -> 1 in 5 s) and then turns to the side (1 -> 4 in 3 s), and the workout
# keeps the side view but sits further out (-wlviewarm), because the workout panel covers the rider's head.
# 82.6: -wlviewsteps=1,2,3 cuts from view to view instead of panning — the Stelvio pan drove the camera
# through the riders and left zoom artifacts in the picture.
# The desert clip keeps its wide side camera: that is the only angle that shows the camel caravan
# (review finding, 25.6). The race clip used a 22 m side arm for the same reason (82.5); on the wish of
# 16.12.2026 it rides on the dynamic camera (-wlview=8), which cuts between its own shots.
CLIP_TABLE=(
  # 27.12.2026: the user asked for a beautiful coast spot here. The drone opens over the cliff road of the
  # Scogliere (route Scogliere, km 15.6: sweeping bay, turquoise sea, palm forest) and zooms down behind the
  # rider descending toward Cala Bianca at 17 h. From 20.12 to 27.12.2026 it was the climb to the Pordoi pass
  # gate on the Sella Ronda; before that (until 19.12.2026) the lido beach on the Coast, where from the bird
  # view the flat, hazy sea above the beach read like a wall (106.4: drone instead, sea a strip behind palms)
  # -wlbikelight=0 (126): the rider passes palm shade, and a headlight beam in daylight does not belong in the intro
  "Intro|Coast|0|Wattlands – Indoor-Radfahren in virtuellen Welten|-wlroute=Scogliere -wlstartkm=15.43 -wlwatts=280 -wlhour=17 -wlcampan=7,1,${INTRO_LEN} -wlbikelight=0||${INTRO_LEN}"
  "Devices|Menu|1|Verbinde dich mit deiner Hardware|-wlmainmenu -wlmenusteps=devices -wlmenushow=${DEVICES_LEN} -wlfakedevices -wlfakeconnectat=12||${DEVICES_LEN}"
  "Mode|City|1|Wähle, wie du fahren willst|-wlstartkm=0.62 -wlmainmenu -wlmenusteps=mode:0,mode:1 -wlmenushow=${MODE_LEN} -wlfakedevices -wlfakeconnectat=1||${MODE_LEN}"
  "Worlds|City|1|Wähle eine von 11 Welten|-wlstartkm=0.62 -wlmainmenu -wlmenusteps=worlds:0,worlds:1,worlds:2,worlds:3 -wlmenushow=${WORLDS_LEN} -wlfakedevices -wlfakeconnectat=1||${WORLDS_LEN}"
  # 19.12.2026: the user asked for the coast world here instead of the city — the island map shows more of the routes
  "Routes|Coast|1|Die Strecken der Küste|-wlstartkm=0.62 -wlmainmenu -wlmenusteps=routes:0,routes:1,routes:2,routes:3 -wlmenushow=${ROUTES_LEN} -wlfakedevices -wlfakeconnectat=1||${ROUTES_LEN}"
  "Startpunkte|Stelvio|1|Startpunkte an den Pässen|-wlstartkm=0.62 -wlmainmenu -wlmenusteps=routes:0,routes:1 -wlmenushow=${MODE_LEN} -wlstartpoint=1 -wlfakedevices -wlfakeconnectat=1||${MODE_LEN}"
  # 19.12.2026: the rider turns in the garage clip again at the user's wish (the turntable at 15 deg/s); the
  # gear steps keep the whole-bike view (GarageSteps is not set, so only the look rows would swing)
  "Einstellungen|Menu|1|Einstellungen – Profil, Garage, Trainer, Anzeige, Welt & Grafik|-wlmenusteps=settings0,settings1:5,gear:bike_damen,gear:bike_trekking,gear:bike_tt,gear:bike_aero,gear:kit_schwarz,settings2,settings3,settings4 -wlmenushow=${SETTINGS_LEN} -wlnoaccount -wlbike=bike_standard -wlkit=kit_rot -wlglasses||${SETTINGS_LEN}"
  # 117 to 125: the clips of the rebuilt worlds stand where their new places are
  "Jungle|Jungle|0|Dschungel – unter dem Blätterdach|-wlstartkm=2.65 -wlwatts=180 -wlcampan=1,2,${SECONDS_PER_CLIP}"
  "City|City|1|Großstadt – Autos, Busse, Passanten|-wlstartkm=0.62 -wlwatts=250 -wlcampan=6,1,${SECONDS_PER_CLIP}"
  "Weather|City|1|Regen – nasser Asphalt, dunkler Himmel|-wlstartkm=0.62 -wlwatts=250 -wlweather=2 -wlhour=17 -wlviewphase=43"
  "Workout|Alps|1|Workout – Sweet Spot in den Alpen|-wlworkout=sweet_spot_3x10.zwo -wlworkoutskip=900 -wlwatts=225 -wlview=4 -wlviewarm=480"
  "Race|Villages|1|Rennen gegen 10 Fahrer|-wlrace -wlracebots=10 -wlwatts=200 -wlview=8 -wlracelanes=2.5 -wlviewphase=12.5"
  # (22.12.2026: from second 22.5 of the sequence, the next shot looks at the field through the guard rail)
  # 94.9: the two worlds that took the Fab wood get a clip of their own, so the change is visible in the film
  "Alps|Alps|0|Alpen – Passstraße mit Bergbauernhöfen|-wlstartkm=7.9 -wlwatts=250 -wlcampan=6,2,${SECONDS_PER_CLIP}"
  "Villages|Villages|0|Dörfer – drei Orte, drei Baustile|-wlstartkm=5.3 -wlwatts=250 -wlcampan=6,2,${SECONDS_PER_CLIP}"
  "Orbit|Coast|0|Rundum – Sonnenaufgang auf der Brücke|-wlroute=Drei -wlstartkm=4 -wlwatts=220 -wlhour=6.5 -wlorbit=${SECONDS_PER_CLIP}"
  # 89.1/89.2: the face with its pupils and lips and the hands that follow the bars, from 2 m in front
  "Nahaufnahme|City|0|Der Fahrer – Gesicht und Hände am Lenker|-wlstartkm=0.75 -wlwatts=220 -wlview=5 -wlviewarm=200"
  "Online|City|1|Online – Training mit anderen Fahrern|-wlstartkm=0.62 -wlwatts=250 -wlcampan=6,1,${SECONDS_PER_CLIP} -wlrider=Du -wllane=1.2,-0.6 -wllaneat=14.5|0.62||--pace=1,0.82"
  # 105.12: back in the demo as the holiday island — the drone glides down to the rider on the lido promenade
  # (palms, beach, turquoise sea), then the palm forest of the all-sand Isola dei Pini
  "Coast|Coast|0|Küste – Strandbäder, Palmen und türkises Meer|-wlroute=Promenaden-Sprint -wlstartkm=18.0 -wlwatts=280 -wlcampan=7,1,${SECONDS_PER_CLIP}"
  "Sand|Coast|0|Isola dei Pini – Sandpiste durch den Palmenwald|-wlroute=Inselacht -wlstartkm=6.0 -wlwatts=220 -wlview=8 -wlviewphase=20"
  # 85.1: the dynamic camera (key 8) on the lake road of the Alps; from second 59 of its sequence, so the clip
  # holds a cut from the front tow to the roadside
  "Regie|Alps|0|Regie-Kamera – neun Perspektiven im Wechsel|-wlstartkm=3.3 -wlwatts=260 -wlview=8 -wlviewphase=49"
  # 86.3: free riding with the bar instead of the automatic line — the autopilot of the test run keeps the
  # right lane and turns round at the two seconds, seen from above so the U-turn reads. The turn needs width:
  # its circle is at least 6 m across, so only the three worlds with a 10 m road or more can hold it (Neon
  # 12 m, City 14 m, Station 10 m). City at 17 km: the boulevard through the park, spectators on both kerbs
  # — and with -wlnocars (WLRoad.cpp) the road to the rider's own: in traffic the turn drove through the cars.
  # 92.11: 20 W, not 50: full lock needs at most 3.67 m/s, and the 9 m/s start jump carried the bike past it
  # 94.10: two turns, the second back again, so the rider draws a figure eight on the boulevard — the autopilot
  # turns across the road from where it is since 16.12.2026 and touches neither kerb (WL steer: kerb stays away)
  # -wlbikelight=0 (126): the towers shade the boulevard at 17 h, and the beam looked wrong in the bright picture
  "Wende|City|0|Freies Fahren – selbst lenken und wenden|-wlsteer -wlturn=12,19 -wlstartkm=17.0 -wlwatts=20 -wlspeed=3 -wlhour=17 -wlnocars -wlview=1 -wlviewarm=900 -wlbikelight=0||18"
  "Stelvio|Stelvio|0|Stelvio – Kehren zur Passhöhe|-wlstartkm=2.5 -wlwatts=260 -wlviewsteps=1,2,3 -wlviewshow=${SECONDS_PER_CLIP}"
  "Sella|Sella|0|Sella Ronda – Dolomiten im Abendlicht|-wlstartkm=45.15 -wlwatts=230 -wlhour=17 -wlcampan=6,1,${SECONDS_PER_CLIP}"
  # 91.4: the chalk words on the climb; 1 km before the Sella top at km 5.33 lies the "1 KM". The rider sees
  # the word from his own eyes (-wlview=3, the view that hides his own body) and rides up to it.
  # 92.11: -wlspeed sets the start to ~4 m/s (the flag sets one frame; 320 W then holds the pace). The start
  # jump alone is 9 m/s and passed the word 4 s too early
  # 16.12.2026: out of the demo at the user's wish — without the clip the run skips straight from the Wende to
  # the pass square of Passo Sella
  # "Markierung|Sella|0|Kreide am Anstieg – 1 km bis zur Passhöhe|-wlstartkm=4.26 -wlwatts=320 -wlspeed=4 -wlhour=18 -wlview=3"
  # 75.2: the pass square of Passo Sella — the parking bays with their motor bikes (5.41 km) and the van.
  # The camera climbs from behind the rider up to the drone while he descends over the pass, so the last frame
  # looks over the whole square. 92.11: -wlspeed sets the start to ~4 m/s, so the ~110 m to the square stay
  # beyond the clip; at the 9 m/s start jump it was already behind the rider in the last frame
  # 16.12.2026: the caption names where the road comes from (the user's wish); the clip itself stays
  "Pass|Sella|0|Strecke basierend auf echten GPX-Dateien|-wlstartkm=5.30 -wlwatts=220 -wlspeed=4 -wlhour=17 -wlcampan=1,7,${SECONDS_PER_CLIP}"
  # 94.11: with HUD, so the weather label of the cycle (UWLHudWidget) is in the clip and names each change
  "Wandel|Stelvio|1|Tag, Jahreszeit, Wetter – im Wechsel|-wlstartkm=5 -wlwatts=240 -wlcycle=3 -wlview=1||${CYCLE_LEN}"
  # 16.12.2026: the user wants the dynamic camera and the camels in sight at the start — -wlcamels moves one
  # caravan right beside that kilometre (5 m off the edge, standing), and the ride starts so the clip's first
  # seconds show the rider passing it (22.12.2026: 20 m on, at 10.63 it was gone before the fade-in ended)
  "Ice|Ice|0|Eiswelt – Anstieg zum Gletscher|-wlstartkm=5.9 -wlwatts=280 -wlcampan=7,1,${SECONDS_PER_CLIP}"
  "Polarlicht|Ice|0|Eiswelt – Polarlicht in der Nacht|-wlstartkm=9.7 -wlwatts=230 -wlhour=22 -wlview=1"
  "Canyon|Desert|0|Wüste – durch den Canyon|-wlstartkm=5.4 -wlwatts=280 -wlcampan=7,1,${SECONDS_PER_CLIP}"
  "Desert|Desert|0|Wüste – Kamelkarawane|-wlstartkm=10.55 -wlwatts=150 -wlview=8 -wlviewphase=30 -wlcamels=10.65"
  "Neon|Neon|1|Neon – die Stadt, in der immer Nacht ist|-wlstartkm=4 -wlwatts=300 -wlview=1 -wlhour=22"
  "Station|Station|1|Raumstation – Gartenkuppel und Reaktoren|-wlstartkm=5.1 -wlwatts=280 -wlview=1"
  "Drone|Station|0|Raumstation – über dem Planeten|-wlstartkm=8.2 -wlwatts=280 -wlcampan=7,1,${SECONDS_PER_CLIP}"
)

# English captions, same clip names as the table (the German ones stand in the table itself)
typeset -A CAPTION_EN
CAPTION_EN=(
  Intro "Wattlands – Indoor cycling in virtual worlds"
  Devices "Connect your hardware"
  Mode "Choose how you want to ride"
  Worlds "Choose one of 11 worlds"
  Routes "The routes of the Coast"
  Startpunkte "Start points at the passes"
  Einstellungen "Settings – Profile, Garage, Trainer, Display, World & graphics"
  Jungle "Jungle – under the canopy"
  City "City – cars, buses, pedestrians"
  Weather "Rain – wet asphalt, dark sky"
  Workout "Workout – Sweet Spot in the Alps"
  Race "Race against 10 riders"
  Alps "Alps – mountain pass with alpine farms"
  Villages "Villages – three towns, three building styles"
  Orbit "Orbit – sunrise on the bridge"
  Nahaufnahme "The rider – face and hands on the bars"
  Online "Online – training with other riders"
  Coast "Coast – lidos, palms and turquoise sea"
  Sand "Isola dei Pini – sandy track through the palm forest"
  Regie "Director camera – nine perspectives in rotation"
  Wende "Free ride – steer and turn yourself"
  Stelvio "Stelvio – hairpins to the summit"
  Sella "Sella Ronda – Dolomites in the evening light"
  Pass "Route based on real GPX files"
  Wandel "Time of day, season, weather – in turn"
  Ice "Ice world – climb to the glacier"
  Polarlicht "Ice world – northern lights at night"
  Canyon "Desert – through the canyon"
  Desert "Desert – camel caravan"
  Neon "Neon – the city where it is always night"
  Station "Space Station – garden dome and reactors"
  Drone "Space Station – above the planet"
)
if [[ $VIDEO_LANG == en ]]; then
  for ROW in $CLIP_TABLE; do
    NAME=${ROW%%|*}
    [[ -n ${CAPTION_EN[$NAME]} ]] || { print -P "%F{red}no English caption for clip $NAME%f"; exit 1; }
  done
fi

cp "$INI" "$OUT/GameUserSettings.backup.ini"
# Ctrl-C during a clip would otherwise leave gigabytes of PNGs behind
trap 'cp "$OUT/GameUserSettings.backup.ini" "$INI"; rm -rf "$OUT"/frames-*(N)
  rm -f "$OUT/wattlands-demo-v$VERSION-$VIDEO_LANG-silent.mp4"
  [[ -n ${ONLINE:-} ]] && { kill $ONLINE 2>/dev/null; wait $ONLINE 2>/dev/null }' EXIT
# The engine takes the window size from the ini over -ResX/-ResY
sed -i '' -E -e 's/^(ResolutionSizeX|LastUserConfirmedResolutionSizeX|DesiredScreenWidth|LastUserConfirmedDesiredScreenWidth)=.*/\1=1920/' \
  -e 's/^(ResolutionSizeY|LastUserConfirmedResolutionSizeY|DesiredScreenHeight|LastUserConfirmedDesiredScreenHeight)=.*/\1=1080/' "$INI"

PY=""
for P in python3 python3.13 python3.12 python3.10; do
  command -v $P > /dev/null && $P -I -c "import PIL" 2> /dev/null && { PY=$P; break }
done
[[ -n "$PY" ]] || { print -P "%F{red}no Python with Pillow found%f"; exit 1 }
# Caption as a transparent 1920x1080 PNG: white bold text on a dark box, bottom left
# caption TEXT OUT [title]: the bar at the bottom left; "title" (56.2, the intro) sets "Name – subtitle" large in the
# middle instead, with a soft shadow so it reads over any sky
caption() {
  $PY -I - "$1" "$2" "${3:-bar}" <<'PYEOF'
import sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont
text, out, style = sys.argv[1], sys.argv[2], sys.argv[3]
bold = "/System/Library/Fonts/Supplemental/Arial Bold.ttf"
img = Image.new("RGBA", (1920, 1080), (0, 0, 0, 0))
draw = ImageDraw.Draw(img)
if style == "title":
    name, _, sub = text.partition(" – ")
    lines = [(name, ImageFont.truetype(bold, 150), 290), (sub, ImageFont.truetype(bold, 52), 420)]  # above the rider
    shadow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    shade = ImageDraw.Draw(shadow)
    for line, font, y in lines:
        shade.text((960 + 4, y + 5), line, font=font, fill=(0, 0, 0, 170), anchor="mm")
    img = Image.alpha_composite(img, shadow.filter(ImageFilter.GaussianBlur(8)))
    draw = ImageDraw.Draw(img)
    for line, font, y in lines:
        draw.text((960, y), line, font=font, fill=(255, 255, 255, 255), anchor="mm")
else:
    font = ImageFont.truetype(bold, 44)
    left, top, right, bottom = draw.textbbox((48, 940), text, font=font)
    draw.rectangle((left - 18, top - 18, right + 18, bottom + 18), fill=(0, 0, 0, 115))
    draw.text((48, 940), text, font=font, fill=(255, 255, 255, 255))
img.save(out)
PYEOF
}
LIST="$OUT/clips.txt"; : > "$LIST"
MATCHED=0; FAILED=()
for ROW in $CLIP_TABLE; do
  IFS='|' read -r NAME MAP HUD CAPTION FLAGS RELAY_KM LEN RELAY_OPTS <<< "$ROW"
  LEN=${LEN:-$SECONDS_PER_CLIP}
  [[ -n "$CLIPS" && " $CLIPS " != *" $NAME "* ]] && continue
  MATCHED=$(( MATCHED + 1 ))
  print -P "%B== $NAME%b"
  # The interface and the captions follow DEMO_LANG; the rider name is data, not a translation
  if [[ $VIDEO_LANG == en ]]; then
    CAPTION=${CAPTION_EN[$NAME]}
    FLAGS=${FLAGS//-wlrider=Du/-wlrider=You}
  fi
  DIR="$OUT/frames-$NAME"; rm -rf "$DIR"; mkdir -p "$DIR"
  # A clip that fails below must not leave the previous run's file in the joined video
  rm -f "$OUT/clip-$VIDEO_LANG-$NAME.mp4"
  if [[ $HUD == 1 ]]; then
    CAPTURE=(-wlframes); PATTERN='ScreenShot*.png'   # UI included, written by WLHud
  else
    CAPTURE=(-dumpmovie); PATTERN='MovieFrame*.png'  # game image only, written by the benchmark
  fi
  # Only the relay clip: a relay of its own plus two riders that hold the player's position, started before
  # the game so they are in sight when it spawns. The game gets their token on the command line.
  ONLINE=""
  if [[ -n $RELAY_KM ]]; then
    # 98.1: the public export has no relay (export_public.sh drops demo_online.py); skip, not fail
    if [[ ! -f "$ROOT/Scripts/demo_online.py" ]]; then
      print "  $NAME: skipped, no Scripts/demo_online.py (no relay in this repository)"; rm -rf "$DIR"; continue
    fi
    TOKEN="$OUT/.online-token"; rm -f "$TOKEN"
    "$PY" -I "$ROOT/Scripts/demo_online.py" --world=$MAP --start-km=$RELAY_KM --token-file="$TOKEN" \
      ${=RELAY_OPTS} > "$OUT/online-$NAME.log" 2>&1 &
    ONLINE=$!
    for i in {1..60}; do [[ -s "$TOKEN" ]] && break; sleep 0.2; done
    if [[ ! -s "$TOKEN" ]]; then
      print -P "%F{red}$NAME: the demo relay did not start (see $OUT/online-$NAME.log)%f"
      kill $ONLINE 2>/dev/null; FAILED+=($NAME); continue
    fi
    FLAGS="$FLAGS -wlserver=127.0.0.1:47920 -wlhttp=http://127.0.0.1:47921 -wltoken=$(<$TOKEN)"
  fi
  MARK="$OUT/.mark"; touch "$MARK"; sleep 1
  # Game time: 10 s to settle (streaming, the bike gets going), the last LEN seconds stay.
  SHOT=$(( 10 + LEN ))
  # -wlxmas=0: the video is shown all year, the Santa hat of 22 to 31 December stays out.
  # The clip flags come first: FParse::Value takes the first occurrence, so a later -wlseason=1 would win
  # -wltoken=demo: headless runs never ask the keychain for the account token (on a locked keychain or a freshly
  # built editor macOS shows an access prompt and the run waits forever). The Online clip brings its own token
  # in FLAGS, which comes first on the command line.
  CRASHED=0
  if ! "$UE/Engine/Binaries/Mac/UnrealEditor" "$ROOT/Wattlands.uproject" $(python3 -I "$ROOT/Scripts/world_path.py" map "$MAP") -game -DisablePython -RenderOffScreen \
    -windowed -ResX=1920 -ResY=1080 -ForceRes -benchmark -fps=$FPS $CAPTURE ${=FLAGS} \
    -wldetail=4 -wlseason=1 -wlhour=12 -wlxmas=0 -wllang=$LANG_NUM -wlshot=$SHOT -wlnoble -wlhr=132 -wltoken=demo \
    -nosound -nosplash -unattended -abslog="$OUT/game-$NAME.log" > /dev/null 2>&1; then
    # A crash that still wrote frames would pass the frame count below but stop the clip early
    print -P "%F{red}$NAME: UnrealEditor failed, skipped (see $OUT/game-$NAME.log)%f"
    CRASHED=1
  fi
  # The riders must not outlive their clip, whether it worked or crashed (the trap must not kill the
  # dead pid afterwards)
  if [[ -n $ONLINE ]]; then kill $ONLINE 2>/dev/null; wait $ONLINE 2>/dev/null; ONLINE=""; fi
  # A clip with a scripted camera move must log it: a typo in the flag would otherwise leave a plain clip.
  # The gear and menu steps also count: a run that puts on fewer pieces or opens fewer pages than the list
  # names is a broken clip. Same for the demo's own devices, the race lane swings and the rider's lane change.
  for MOVE in "wlviewphase:camera phase" "wlcampan:camera pan" "wlorbit:camera orbit" "wlarm:camera arm length" "wlarmyaw:camera arm yaw" "wlarmpitch:camera arm pitch" "wlglasses:glasses on" "wlgaragesteps:garage step" "wlmenusteps:menu step" "wlfakeconnectat:fake devices connected" "wlracelanes:race lanes swing" "wllane:lane target" "wlviewarm:view arm" "wlviewsteps:view step" "wlspeed:start speed" "wlturn:turn"; do
    # A flag with a value or a bare switch like -wlglasses, which only counts as a whole word
    FLAG=${MOVE%%:*}
    [[ " $FLAGS " == *" -$FLAG="* || " $FLAGS " == *" -$FLAG "* ]] || continue
    if ! grep -q "WL Dev: ${MOVE#*:}" "$OUT/game-$NAME.log"; then
      print -P "%F{red}$NAME: ${MOVE#*:} did not run, skipped (see $OUT/game-$NAME.log)%f"
      FAILED+=($NAME); rm -rf "$DIR"; continue 2
    fi
    if [[ ${MOVE%%:*} == wlgaragesteps || ${MOVE%%:*} == wlmenusteps || ${MOVE%%:*} == wlviewsteps || ${MOVE%%:*} == wlturn ]]; then
      # These read a comma list up to the first space, so a space inside it cuts the list short and leaves a
      # final comma; that clip would silently show fewer steps than it names
      STEPS=${${FLAGS#*-${FLAG}=}%% *}
      if [[ $STEPS == *, ]]; then
        print -P "%F{red}$NAME: -$FLAG is cut short by a space, skipped (see $OUT/game-$NAME.log)%f"
        FAILED+=($NAME); rm -rf "$DIR"; continue 2
      fi
      # As an array: a list of one would otherwise count the letters of the step name
      STEPLIST=(${(s:,:)STEPS}); WANT=${#STEPLIST}
      HAVE=$(grep -c "WL Dev: ${MOVE#*:}" "$OUT/game-$NAME.log")
      if [[ $HAVE != $WANT ]] || grep -q "WL Dev: -$FLAG:" "$OUT/game-$NAME.log"; then
        print -P "%F{red}$NAME: $HAVE of $WANT ${MOVE#*:}s ran, skipped (see $OUT/game-$NAME.log)%f"
        FAILED+=($NAME); rm -rf "$DIR"; continue 2
      fi
    fi
    if [[ ${MOVE%%:*} == wllane ]]; then
      # The lane named last is the one the change is about, and -wllaneat names the time it comes at: the
      # log carries both, so a typo in the time (which falls back to one second before the shot) fails too.
      # Both times are compared rounded to a tenth, so a time has to sit on the 1/30 s grid (14.5 = frame
      # 435): an off-grid time could round to another tenth than the frame that switches
      LANES=${${FLAGS#*-wllane=}%% *}
      [[ $LANES == *,* ]] && LANES=${LANES#*,}
      WANT=$(LC_ALL=C printf 'lane target %.2f m' $LANES)
      if [[ $FLAGS == *-wllaneat=* ]]; then
        WANT="$WANT at $(LC_ALL=C printf '%.1f' ${${FLAGS#*-wllaneat=}%% *}) s"
      fi
      if ! grep -q "WL Dev: $WANT" "$OUT/game-$NAME.log"; then
        print -P "%F{red}$NAME: '$WANT' did not run, skipped (see $OUT/game-$NAME.log)%f"
        FAILED+=($NAME); rm -rf "$DIR"; continue 2
      fi
    fi
  done
  # 80.2 A cycle clip has to walk every state: fewer lines mean the ride stopped before time of day, the
  # seasons or the weather had their turn
  if [[ $FLAGS == *-wlcycle=* ]]; then
    HAVE=$(grep -c "WL Dev: cycle" "$OUT/game-$NAME.log")
    if (( HAVE < 11 )); then
      print -P "%F{red}$NAME: the cycle ran $HAVE of 11 states, skipped (see $OUT/game-$NAME.log)%f"
      FAILED+=($NAME); rm -rf "$DIR"; continue
    fi
  fi
  # The scene needs the fellow riders: without them this is a plain City clip. The game logs "rider … appears".
  if [[ -n $RELAY_KM ]] && ! grep -q "rider .* appears" "$OUT/game-$NAME.log"; then
    print -P "%F{red}$NAME: no fellow rider appeared, skipped (see $OUT/game-$NAME.log)%f"
    FAILED+=($NAME); rm -rf "$DIR"; continue
  fi
  # No frames from before this clip: a leftover of an earlier run stays out. A second instance started
  # during the render (a check run, say) is not caught; that is what the guard at the top is for. Runs on
  # both paths, or a crash would leave its own frames in $SHOTS where no later clip sweeps them up.
  find "$SHOTS" -name "$PATTERN" -newer "$MARK" -exec mv {} "$DIR/" \;
  if (( CRASHED )); then
    FAILED+=($NAME); rm -rf "$DIR"; continue
  fi
  FRAMES=("$DIR"/*.png(Non))
  # -wlshot quits 2 s after the shot; keep the LEN seconds before it
  TAIL=$(( 2 * FPS )); KEEP=$(( LEN * FPS ))
  if (( ${#FRAMES} < TAIL + KEEP )); then
    print -P "%F{red}$NAME: only ${#FRAMES} frames, skipped (see $OUT/game-$NAME.log)%f"
    FAILED+=($NAME); rm -rf "$DIR"; continue
  fi
  FIRST=$(( ${#FRAMES} - TAIL - KEEP + 1 ))
  i=0; for F in ${FRAMES[$FIRST,$(( FIRST + KEEP - 1 ))]}; do ln -sf "$F" "$DIR/f$(printf %04d $i).png"; (( i++ )); done
  caption "$CAPTION" "$DIR/caption.png" $([[ $NAME == Intro ]] && print title) \
    || { print -P "%F{red}$NAME: caption failed%f"; FAILED+=($NAME); rm -rf "$DIR"; continue; }
  # zsh arithmetic gives 5.5999999999999996 for 6 - 0.4, and printf would write a comma in a German locale
  FADE_OUT=$(LC_ALL=C printf '%.1f' $(( LEN - 0.4 )))
  ffmpeg -hide_banner -loglevel error -y -framerate $FPS -i "$DIR/f%04d.png" -i "$DIR/caption.png" \
    -filter_complex "[0][1]overlay,fade=t=in:st=0:d=0.4,fade=t=out:st=$FADE_OUT:d=0.4" \
    -c:v libx264 -pix_fmt yuv420p -crf 20 "$OUT/clip-$VIDEO_LANG-$NAME.mp4" \
    || { print -P "%F{red}$NAME: ffmpeg failed%f"; FAILED+=($NAME); rm -f "$OUT/clip-$VIDEO_LANG-$NAME.mp4" }
  rm -rf "$DIR"
done
if (( MATCHED == 0 )); then
  print -P "%F{red}no clip of '$CLIPS' is in the table%f"; exit 1
fi
# The joined video always takes every clip present, in table order, so a CLIPS= run re-renders only its clips
for ROW in $CLIP_TABLE; do
  NAME=${ROW%%|*}
  [[ -f "$OUT/clip-$VIDEO_LANG-$NAME.mp4" ]] && print "file 'clip-$VIDEO_LANG-$NAME.mp4'" >> "$LIST"
done
SILENT="$OUT/wattlands-demo-v$VERSION-$VIDEO_LANG-silent.mp4"
ffmpeg -hide_banner -loglevel error -y -f concat -safe 0 -i "$LIST" -c copy "$SILENT" || exit 1
# 56.3: the game's menu music under the whole video, looped to its length, faded in over 1 s and out over 3 s
MUSIC="$ROOT/Assets/Music/Wattlands_intro.m4a"
DURATION=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$SILENT")
[[ -n $DURATION ]] || { print -P "%F{red}ffprobe could not read the joined video%f"; exit 1 }
MUSIC_OUT=$(LC_ALL=C printf '%.2f' $(( DURATION - 3 )))
ffmpeg -hide_banner -loglevel error -y -i "$SILENT" -stream_loop -1 -i "$MUSIC" \
  -map 0:v -map 1:a -c:v copy -c:a aac -b:a 192k -af "afade=t=in:d=1,afade=t=out:st=$MUSIC_OUT:d=3" \
  -t "$DURATION" "$FINAL" && print "  $FINAL" || exit 1
rm -f "$SILENT"
if (( ${#FAILED} )); then
  print -P "%F{red}missing from the video: $FAILED%f"; exit 1
fi
