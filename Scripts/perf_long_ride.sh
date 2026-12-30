#!/bin/zsh
# Long ride for 54.8: 90 minutes of game time in the city with the endurance workout, one "WL perf" line per
# minute (-wlperf=60), then the lines as a table plus what grows between minute 35 and 50 — the ride the player
# reported as stuttering after about 40 minutes. Run it windowed and off-screen like a real ride (no
# -benchmark: the game advances with the wall clock), at the detail level being judged.
#   ./Scripts/perf_long_ride.sh            -> Saved/Perf/long-<timestamp>.log and the table on stdout
#   ./Scripts/perf_long_ride.sh --analyse Saved/Perf/long-….log     only the table
# MAP=Stelvio MINUTES=15 rides another world for a shorter stretch (60.5: the Stelvio pass, which carries the
# whole Alps decor set over a much longer course than the city); START_KM=9 starts at a kilometre mark
#   MAP=Stelvio START_KM=9 MINUTES=5 ./Scripts/perf_long_ride.sh
setopt pipefail
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MINUTES=${MINUTES:-90}   # the ride; the workout runs 105 min, the run ends -wlshot seconds after the start
MAP=${MAP:-City}
START_KM=${START_KM:-}   # optional: start the ride at a kilometre mark (-wlstartkm), e.g. the hairpins
LOG=${1:-}

if [[ $LOG == --analyse ]]; then
  LOG=$2
elif [[ -z $LOG ]]; then
  mkdir -p "$ROOT/Saved/Perf"
  LOG="$ROOT/Saved/Perf/long-$(date +%Y%m%d-%H%M%S).log"
  { pmset -g | grep -i powermode; pmset -g batt | head -1
    git -C "$ROOT" log -1 --format='commit %h %s'; git -C "$ROOT" status --short } | tee "$LOG"
  "$UE/Engine/Binaries/Mac/UnrealEditor" "$ROOT/Wattlands.uproject" $(python3 -I "$ROOT/Scripts/world_path.py" map "$MAP") -game -DisablePython \
    -RenderOffScreen -windowed -nosound -nosplash -unattended -wlnoble -wldetail=4 -wlwatts=200 \
    -wlworkout=endurance_90.zwo -wlperf=60 -wlshot=$(( MINUTES * 60 + 60 )) -wlview=1 ${START_KM:+-wlstartkm=$START_KM} \
    -abslog="$LOG" > /dev/null 2>&1
fi

[[ -s $LOG ]] || { print -P "%F{red}no log at $LOG%f"; exit 1 }

python3 -I - "$LOG" <<'EOF'
import re, sys
rows, hitches = [], []
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"WL perf ([\d.]+) fps +game ([\d.]+) ms +render ([\d.]+) ms +RHI ([\d.]+) ms +GPU ([\d.]+) ms"
                  r" +pose ([\d.]+) ms(?: +peak ([\d.]+) ms +hitches (\d+))? +memory (\d+) MB +(\d+) objects", line)
    if m:
        g = m.groups()
        rows.append([float(g[i]) for i in range(6)] + [float(g[6]) if g[6] else None,
                     int(g[7]) if g[7] else None, int(g[8]), int(g[9])])
    h = re.search(r"WL hitch ([\d.]+) ms at ([\d.]+) min", line)
    if h:
        hitches.append((float(h.group(2)), float(h.group(1))))
if not rows:
    sys.exit("no WL perf line in the log")
peak = any(r[6] is not None for r in rows) # a log over a build change can hold both formats
head = "min   fps  game   render  RHI   GPU   pose" + ("   peak  hitch" if peak else "") + "   memory  objects"
print(head)
for i, r in enumerate(rows, 1):
    print(f"{i:3d} {r[0]:6.1f} {r[1]:5.1f} {r[2]:7.1f} {r[3]:5.1f} {r[4]:5.1f} {r[5]:5.2f}"
          + (f"{r[6]:7.0f}{r[7]:7d}" if r[6] is not None else " " * 14) + f"{r[8]:9d} {r[9]:8d}")
# What grows: the first five minutes against the stretch the user notices (35-50), and linearly over the ride
a, b = rows[:5], rows[34:50]
def mean(xs, k): return sum(x[k] for x in xs) / len(xs)
print(f"\n{'':6}{'fps':>8}{'game':>8}{'render':>8}{'RHI':>8}{'GPU':>8}{'pose':>8}{'memory':>10}{'objects':>10}")
for name, xs in (("1-5", a), ("35-50", b)):
    if xs:
        print(f"{name:6}" + "".join(f"{mean(xs, k):8.1f}" for k in range(6)) + f"{mean(xs, 8):10.0f}{mean(xs, 9):10.0f}")
# Growth per minute over the ride only: the first line is the world loading, the last is the screenshot, and
# both carry a jump that is not the ride growing (a 5-minute run reported +52.8 MB/min for exactly that)
steady = rows[1:-1] if len(rows) > 3 else rows
while len(steady) > 2 and steady[0][8] > steady[1][8] * 1.01: # minute 2 still loads the world
    steady = steady[1:]
if len(steady) > 1:
    # First to last is not a trend when the footprint swings by more than the ride adds: the Corvara run of
    # 8.11.2026 read +32 MB/min that way while oscillating between 11.37 and 11.85 GB, and its regression over
    # the same 13 minutes was -10. Print both numbers and the swing they sit in, so nobody quotes the endpoint
    # alone. The claim about the loading and photo lines only holds when there were rows to drop.
    def trend(k):
        ys = [x[k] for x in steady]
        xb, yb = (len(ys) - 1) / 2, sum(ys) / len(ys)
        return sum((i - xb) * (y - yb) for i, y in enumerate(ys)) / sum((i - xb) ** 2 for i in range(len(ys)))
    print(f"\ngrowth per minute: memory {(steady[-1][8] - steady[0][8]) / (len(steady) - 1):+.1f} MB"
          f" first to last, {trend(8):+.1f} MB trend while the footprint swings"
          f" {min(x[8] for x in steady)}-{max(x[8] for x in steady)} MB"
          f"   objects {(steady[-1][9] - steady[0][9]) / (len(steady) - 1):+.1f}"
          + ("   (without the loading and photo lines)" if len(steady) < len(rows) else "   (all lines)"))
# Stutter as a number: every frame over 100 ms, with its game time
if peak:
    print(f"\nframes over 100 ms: {len(hitches)}"
          + ("" if not hitches else " — " + ", ".join(f"{m:.0f} min {ms:.0f} ms" for m, ms in hitches[:40])
             + (" …" if len(hitches) > 40 else "")))
EOF
