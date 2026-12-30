#!/bin/zsh
# Rider performance protocol (PLAN 38, Docs/konzept-fahrer.md section 4): scenario A "Feld" (210 riders spread
# over the lap), B "Pulk" (race with 20 bots plus the pacers, GPU-bound) and C "Standard" (the normal ride with
# its 10 riders), several runs each, medians of the WL fps / WL frames lines. Compare only runs from the same
# day and power state.
#   ./Scripts/perf_riders.sh [runs] [A|B|C|ABC]     e.g. ./Scripts/perf_riders.sh 3
setopt pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RUNS=${1:-3}
WHICH=${2:-ABC}
OUT="$ROOT/Saved/Perf/$(date +%Y%m%d-%H%M%S)"
INI="$ROOT/Saved/Config/MacEditor/GameUserSettings.ini"
mkdir -p "$OUT"
cp "$INI" "$OUT/GameUserSettings.backup.ini"
trap 'cp "$OUT/GameUserSettings.backup.ini" "$INI"' EXIT

# The engine takes the window size from the ini over -ResX/-ResY
resolution() {
  sed -i '' -E -e "s/^(ResolutionSizeX|LastUserConfirmedResolutionSizeX|DesiredScreenWidth|LastUserConfirmedDesiredScreenWidth)=.*/\1=$1/" \
    -e "s/^(ResolutionSizeY|LastUserConfirmedResolutionSizeY|DesiredScreenHeight|LastUserConfirmedDesiredScreenHeight)=.*/\1=$2/" "$INI"
}

{ pmset -g | grep -i powermode; pmset -g batt | head -1
  pgrep -fl UnrealEditor.app > /dev/null && print "note: an UnrealEditor GUI is open (shares the GPU)"
  git -C "$ROOT" log -1 --format='commit %h %s'; git -C "$ROOT" status --short } | tee "$OUT/conditions.txt"

run() { # name, width, height, detail, flags...
  local name=$1 w=$2 h=$3 detail=$4; shift 4
  for i in {1..$RUNS}; do
    cp "$OUT/GameUserSettings.backup.ini" "$INI"
    resolution $w $h
    perl -e 'alarm shift; exec @ARGV' 400 "$UE/Engine/Binaries/Mac/UnrealEditor" "$ROOT/Wattlands.uproject" /Game/Maps/City -game -DisablePython \
      -RenderOffScreen -windowed -nosound -nosplash -unattended -wlnoble -wldetail=$detail -wlwatts=250 -wlshot=20 \
      -wlview=1 "$@" \
      -abslog="$OUT/$name-$i.log" > /dev/null 2>&1
    print "$name run $i: $(grep -h 'WL fps' "$OUT/$name-$i.log" | sed 's/.*WL fps/fps/')"
    print "            $(grep -h 'WL frames' "$OUT/$name-$i.log" | sed 's/.*WL frames: //')"
  done
}

[[ $WHICH == *A* ]] && run A 1280 720 2 -wlriders=200
[[ $WHICH == *B* ]] && run B 1600 900 3 -wlrace -wlracebots=20
[[ $WHICH == *C* ]] && run C 1280 720 2

# Medians per scenario over all runs
python3 -I - "$OUT" <<'EOF' | tee "$OUT/summary.txt"
import pathlib, re, statistics, sys
out = pathlib.Path(sys.argv[1])
keys = ["fps", "game", "render", "RHI", "GPU", "pose", "median", "p99", "max", "hitches"]
for scenario in "ABC":
    rows = []
    for log in sorted(out.glob(f"{scenario}-*.log")):
        text = "\n".join(line for line in log.read_text(errors="replace").splitlines() if "WL fps" in line or "WL frames" in line)
        row = {}
        for key in keys:
            m = re.search(rf"\b{key} (\d+(?:\.\d+)?)", text) if key != "fps" else re.search(r"WL fps (\d+(?:\.\d+)?)", text)
            if m:
                row[key] = float(m.group(1))
        if row:
            rows.append(row)
    if rows:
        print(f"{scenario} ({len(rows)} runs): " + "  ".join(
            f"{k} {statistics.median([r[k] for r in rows if k in r]):.2f}" for k in keys if any(k in r for r in rows)))
EOF
print "logs: $OUT"
