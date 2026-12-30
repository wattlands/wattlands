#!/bin/zsh
# Pose screenshots: one close-up per hand position (-wlpose 1..3) on every frame of the garage, to see the
# rider's posture, hands and feet across bikes side by side. One game run per combination on the Menu map.
#   ./Scripts/pose_shots.sh                          all 8 frames x poses 1-3, front close-up
#   ./Scripts/pose_shots.sh --view both              also the side close-up
#   ./Scripts/pose_shots.sh --bike bike_tt --pose 1  only that one (comma lists work)
#   ./Scripts/pose_shots.sh --body female            the female figure
#   ./Scripts/pose_shots.sh --out <dir>              other output folder (default Saved/PoseShots)
# Writes to Saved/PoseShots/ (images, logs/ with -wlposedump numbers, contact_<view>.png) and restores
# GameUserSettings.ini afterwards. Takes about 20 s per run; do not run beside a check.sh or demo run.
setopt pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
EDITOR="$UE/Engine/Binaries/Mac/UnrealEditor"
[[ -x "$EDITOR" ]] || EDITOR="$UE/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROJECT="$ROOT/Wattlands.uproject"
SHOTDIR="$ROOT/Saved/Screenshots/MacEditor"
# Frames of WLGear::Catalog() (WLBikeContacts.h holds the models; carbon and aero share one)
BIKES=(bike_standard bike_alu bike_carbon bike_aero bike_tt bike_damen bike_trekking bike_bmx)
POSES=(1 2 3)
VIEWS=(front)
BODY=
OUT="$ROOT/Saved/PoseShots"

while (( $# )); do
  case $1 in
    --view) VIEWS=(front side); [[ $2 == front || $2 == side ]] && VIEWS=($2); shift ;;
    --bike) BIKES=(${(s:,:)2}); shift ;;
    --pose) POSES=(${(s:,:)2}); shift ;;
    --body) BODY=$2; shift ;;
    --out) OUT=$2; shift ;;
    -h|--help) sed -n '2,10p' "$0" | cut -c3-; exit 0 ;;
    *) print -u2 "unknown option $1 (see --help)"; exit 2 ;;
  esac
  shift
done

[[ -n $BODY && $BODY != male && $BODY != female ]] && { print -u2 "unknown body $BODY (male or female)"; exit 2; }
[[ -x $EDITOR ]] || { print -u2 "no UnrealEditor under $UE"; exit 2; }
mkdir -p "$OUT/logs"
INI="$ROOT/Saved/Config/MacEditor/GameUserSettings.ini"
BACKUP="$(mktemp)"
cp "$INI" "$BACKUP" 2>/dev/null
trap 'cp "$BACKUP" "$INI" 2>/dev/null; rm -f "$BACKUP"' EXIT

# A close-up of the cockpit (front-left three-quarter) and one from the side; -wlarm/-wlaim are in cm from
# the bottom bracket, see Docs/technik.md
typeset -a CAM
camera() {
  case $1 in
    front) CAM=(-wlarm=130 -wlarmyaw=140 -wlarmpitch=-8 -wlaim=55 -wlaimz=105) ;;
    side)  CAM=(-wlarm=160 -wlarmyaw=90 -wlarmpitch=-6 -wlaim=45 -wlaimz=100) ;;
  esac
}

FAILED=()
for V in "${VIEWS[@]}"; do
  camera $V
  for B in "${BIKES[@]}"; do
    for P in "${POSES[@]}"; do
      NAME="${B}_pose${P}"
      (( ${#VIEWS} > 1 )) && NAME="${NAME}_${V}"
      LOG="$OUT/logs/$NAME.log"
      SHOT=
      # Another session may be building in the shared checkout; the module is missing for a moment then
      for attempt in 1 2 3; do
        touch "$OUT/.marker"
        perl -e 'alarm shift; exec @ARGV' 300 "$EDITOR" "$PROJECT" /Game/Maps/Menu -game -DisablePython \
          -RenderOffScreen -windowed -ResX=1600 -ResY=900 -wlwatts=250 -wlstartkm=2.5 -wlshot=12 -wldetail=4 \
          -nosound -nosplash -unattended -wlnoble -wlnohud -wlbike=$B -wlpose=$P -wlcrank=45 -wlposedump \
          ${BODY:+-wlbody=$BODY} "${CAM[@]}" -abslog="$LOG" > /dev/null 2>&1
        for f in "$SHOTDIR"/*.png(Nom); do
          [[ $f -nt "$OUT/.marker" ]] && [[ -z $SHOT || $f -nt "$SHOT" ]] && SHOT=$f
        done
        # -wlnohud makes the shot 4K, so another session's 1600x900 check shot in the shared folder is not ours
        WIDTH=$(sips -g pixelWidth "$SHOT" 2>/dev/null | awk '/pixelWidth/{print $2}')
        grep -q "WL Dev: shot at" "$LOG" && [[ -n $SHOT ]] && (( WIDTH >= 3840 )) && break
        print "  $NAME: attempt $attempt without screenshot, retrying"
        SHOT=
        sleep 5
      done
      if [[ -z $SHOT ]]; then
        print "  $NAME: no screenshot (see $LOG)"
        FAILED+=("$NAME")
        continue
      fi
      cp "$SHOT" "$OUT/$NAME.png"
      print "  $NAME: $(grep -h 'WL stop:' "$LOG" | sed 's/.*WL stop: //')"
    done
  done
done
rm -f "$OUT/.marker"

# Contact sheet: bikes as rows, poses as columns, labelled
python3 -I - "$OUT" "${VIEWS[@]}" <<'EOF'
import pathlib, sys
out = pathlib.Path(sys.argv[1])
bikes = ["bike_standard", "bike_alu", "bike_carbon", "bike_aero", "bike_tt", "bike_damen", "bike_trekking", "bike_bmx"]
poses = [1, 2, 3]
try:
    from PIL import Image, ImageDraw
except ImportError:
    print("  Pillow missing, no contact sheet")
    sys.exit(0)
views = sys.argv[2:]
for view in views:
    suffix = "_" + view if len(views) > 1 else ""
    cells = [[out / f"{b}_pose{p}{suffix}.png" for p in poses] for b in bikes]
    if not any(c.exists() for row in cells for c in row):
        continue
    w, h = 520, 300
    sheet = Image.new("RGB", (w * len(poses), h * len(bikes)), (30, 30, 34))
    draw = ImageDraw.Draw(sheet)
    for r, row in enumerate(cells):
        for c, path in enumerate(row):
            if not path.exists():
                continue
            im = Image.open(path).convert("RGB")
            im.thumbnail((w, h))
            sheet.paste(im, (c * w + (w - im.width) // 2, r * h + (h - im.height) // 2))
            label = f"{bikes[r]}  pose {poses[c]}"
            draw.rectangle([c * w, r * h, c * w + len(label) * 7 + 8, r * h + 16], fill=(0, 0, 0))
            draw.text((c * w + 4, r * h + 2), label, fill=(255, 255, 255))
    name = f"contact{suffix}.png"
    sheet.save(out / name)
    print(f"  {out / name}")
EOF

if (( ${#FAILED} )); then
  print -u2 "ERROR: ${#FAILED} run(s) without screenshot: ${FAILED[*]}"
  exit 1
fi
print "images in $OUT"
