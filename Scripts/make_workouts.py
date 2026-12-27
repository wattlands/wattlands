#!/usr/bin/env python3
"""Generate the workout library in Workouts/ (PLAN 19.1).

Twelve workouts per category across ten categories, all deterministic: rerunning the script writes the
same files. The three hand-written workouts (erholung, sweet_spot_3x10, vo2max_kurz) are left alone.
The "Heart Rate" category (115.1) trains by pulse band: its segments carry the band as a share of the
maximum heart rate (HeartLowPct/HeartHighPct, the game turns it into bpm with the profile's value); the
Power attribute stays as the estimate ERG starts from (mirror of WLWorkout::HeartToFtp).

    python3 -I Scripts/make_workouts.py              # write Workouts/*.zwo
    python3 -I Scripts/make_workouts.py --selftest   # validate catalog and files on disk
"""
import sys
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Workouts"
LEGACY = {"erholung.zwo", "sweet_spot_3x10.zwo", "vo2max_kurz.zwo"}
# The catalog leaves its own file names next to the workouts; the game reads it to tell the generated
# workouts (which have to be complete) from own .zwo files a player dropped in
MANIFEST = "catalog.txt"

# Category name in <tags>, goal used in the description
CATEGORIES = [
    ("FTP Build", "die Schwelle über längere Blöcke nach oben ziehen"),
    ("Sweet Spot", "viel Zeit im süßen Punkt bei überschaubarer Ermüdung"),
    ("Threshold", "Schwellenleistung halten und der Ermüdung widerstehen"),
    ("VO2max", "die maximale Sauerstoffaufnahme reizen"),
    ("Sprint", "Antritt und neuromuskuläre Spritzigkeit"),
    ("Endurance", "aerobe Grundlage und Fettstoffwechsel"),
    ("Recovery", "lockere Erholung ohne zusätzliche Ermüdung"),
    ("Climbs", "Kraft am Berg bei niedriger Trittfrequenz"),
    ("Race Prep", "Renntempo mit Antritten und Tempowechseln"),
    ("Heart Rate", "nach Pulsband statt nach Watt trainieren"),
]


def num(value):
    """FTP fraction or minute count as a compact number for names and descriptions (German comma)."""
    text = f"{value:g}"
    return text.replace(".", ",")


def pct(power):
    return f"{power * 100:g}"


def warmup(minutes, high=0.7):
    return ("Warmup", {"Duration": str(minutes * 60), "PowerLow": "0.35", "PowerHigh": f"{high:g}", "Cadence": "85"})


def cooldown(minutes, low=0.65):
    return ("Cooldown", {"Duration": str(minutes * 60), "PowerLow": f"{low:g}", "PowerHigh": "0.3", "Cadence": "80"})


def steady(minutes, power, cadence):
    return ("SteadyState", {"Duration": str(int(minutes * 60)), "Power": f"{power:g}", "Cadence": str(cadence)})


def intervals(reps, on_seconds, off_seconds, power, cadence, off_power=0.5, off_cadence=80):
    return ("IntervalsT", { "Repeat": str(reps), "OnDuration": str(on_seconds), "OffDuration": str(off_seconds),
        "OnPower": f"{power:g}", "OffPower": f"{off_power:g}", "Cadence": str(cadence), "CadenceResting": str(off_cadence) })


def heart_estimate(low, high):
    """FTP fraction ERG starts from for a heart band in % of the maximum (band middle, WLWorkout::HeartToFtp)."""
    fraction = (low + high) / 200.0
    value = min(max(0.55 + (fraction - 0.6) * 1.5, 0.3), 1.2)
    return f"{value:.2f}".rstrip("0").rstrip(".")


def hr_warmup(minutes, low=52, high=62, cadence=85):
    return ("Warmup", {"Duration": str(minutes * 60), "PowerLow": heart_estimate(low, low), "PowerHigh": heart_estimate(high, high),
        "HeartLowPct": str(low), "HeartHighPct": str(high), "Cadence": str(cadence)})


def hr_cooldown(minutes, low=48, high=58, cadence=80):
    return ("Cooldown", {"Duration": str(minutes * 60), "PowerLow": heart_estimate(high, high), "PowerHigh": heart_estimate(low, low),
        "HeartLowPct": str(low), "HeartHighPct": str(high), "Cadence": str(cadence)})


def hr_steady(minutes, low, high, cadence=85):
    return ("SteadyState", {"Duration": str(int(minutes * 60)), "Power": heart_estimate(low, high),
        "HeartLowPct": str(low), "HeartHighPct": str(high), "Cadence": str(cadence)})


def block_seconds(attrs):
    repeat = int(attrs.get("Repeat", 1))
    return repeat * (int(attrs.get("OnDuration", attrs.get("Duration", 0))) + int(attrs.get("OffDuration", 0)))


def workout(category, slug, name, structure, blocks):
    goal = dict(CATEGORIES)[category]
    total = sum(block_seconds(attrs) for _, attrs in blocks) // 60
    description = f"{structure}. Ziel: {goal}. Gesamt rund {total} Minuten."
    return {"category": category, "slug": slug, "name": name, "description": description, "blocks": blocks}


def reps_category(category, slug, cadence, warmup_min, cooldown_min, specs):
    """specs: (reps, on minutes, off minutes, FTP fraction)"""
    out = []
    for reps, on, off, power in specs:
        structure = f"{reps}×{num(on)} min bei {pct(power)} % FTP mit {num(off)} min Pause"
        blocks = [warmup(warmup_min), intervals(reps, int(on * 60), int(off * 60), power, cadence), cooldown(cooldown_min)]
        out.append(workout(category, f"{slug}_{reps}x{num(on).replace(',', 'p')}",
            f"{category} {reps}×{num(on)}", structure, blocks))
    return out


def steady_category(category, slug, cadence, warmup_min, cooldown_min, specs, warmup_high=0.7, cooldown_low=0.65):
    """specs: (minutes, FTP fraction)"""
    out = []
    for length, power in specs:
        structure = f"{length} min am Stück bei {pct(power)} % FTP"
        blocks = [warmup(warmup_min, warmup_high), steady(length, power, cadence), cooldown(cooldown_min, cooldown_low)]
        out.append(workout(category, f"{slug}_{length}", f"{category} {length}", structure, blocks))
    return out


def sprint_category():
    specs = [(6, 30, 270, 1.5), (8, 20, 180, 1.6), (4, 40, 300, 1.4), (10, 15, 120, 1.7), (6, 20, 240, 1.6),
        (5, 30, 300, 1.5), (8, 30, 210, 1.45), (3, 60, 300, 1.35), (12, 15, 90, 1.6), (4, 45, 240, 1.4),
        (6, 25, 180, 1.55), (10, 20, 120, 1.5)]
    out = []
    for reps, seconds, off, power in specs:
        structure = f"{reps}×{seconds} s bei {pct(power)} % FTP mit {off} s Pause"
        blocks = [warmup(15, 0.75), intervals(reps, seconds, off, power, 110, off_power=0.4, off_cadence=70), cooldown(8)]
        out.append(workout("Sprint", f"sprint_{reps}x{seconds}s", f"Sprint {reps}×{seconds} s", structure, blocks))
    return out


def race_prep_category():
    # (attack reps, attack minutes, surge reps, surge seconds, tempo minutes) – power follows the part
    specs = [(3, 3, 5, 30, 10), (4, 2, 6, 30, 8), (2, 5, 8, 20, 12), (5, 2, 4, 40, 10), (3, 2, 10, 20, 6),
        (4, 3, 6, 30, 12), (2, 4, 8, 30, 10), (6, 1, 6, 20, 8), (3, 4, 5, 45, 10), (4, 2, 12, 15, 6),
        (2, 6, 6, 30, 15), (5, 3, 8, 25, 10)]
    out = []
    for attacks, attack_min, surges, surge_s, tempo in specs:
        structure = f"{attacks}×{attack_min} min Renntempo, {surges}×{surge_s} s Antritt, {tempo} min Tempo"
        blocks = [warmup(15, 0.75),
            intervals(attacks, attack_min * 60, 120, 1.15, 95, off_power=0.6, off_cadence=85),
            intervals(surges, surge_s, 90, 1.5, 105, off_power=0.45, off_cadence=75),
            steady(tempo, 0.92, 88),
            cooldown(8)]
        out.append(workout("Race Prep", f"race_prep_{attacks}x{attack_min}_{surges}x{surge_s}",
            f"Race Prep {attacks}×{attack_min} + {surges}×{surge_s} s", structure, blocks))
    return out


def heart_rate_category():
    """Bands in % of the maximum heart rate; the midpoint of every band sits in one heart-rate zone
    (60/70/80/90 %), the zone the picker shows. Names use the short "HR" so they fit the picker row beside the
    profile bars; the category is "Heart Rate". Like the power categories, the number in the name and in the
    description is the length of the steady main part; the description's last sentence gives the total."""
    out = []

    def add(slug, name, structure, blocks):
        out.append(workout("Heart Rate", slug, name, structure, blocks))

    # Recovery: zone 1, easy spinning
    add("heart_rate_recovery_20", "HR Recovery 20", "20 min locker bei 50–58 % der maximalen Herzfrequenz",
        [hr_warmup(5, 48, 56), hr_steady(20, 50, 58), hr_cooldown(5, 48, 56)])
    add("heart_rate_recovery_35", "HR Recovery 35", "35 min locker bei 50–58 % der maximalen Herzfrequenz",
        [hr_warmup(6, 48, 56), hr_steady(35, 50, 58), hr_cooldown(5, 48, 56)])
    # Base: zone 2 from 30 to 120 minutes
    for length, band, cadence in [(30, (62, 70), 85), (45, (62, 70), 85), (60, (62, 70), 88), (90, (62, 70), 88), (120, (61, 69), 88)]:
        warm, cool = (8, 5) if length <= 45 else (10, 5) if length == 60 else (10, 6)
        add(f"heart_rate_base_{length}", f"HR Base {length}",
            f"{length} min am Stück bei {band[0]}–{band[1]} % der maximalen Herzfrequenz",
            [hr_warmup(warm), hr_steady(length, band[0], band[1], cadence), hr_cooldown(cool)])
    # Tempo: zone 3 intervals with easy recovery
    add("heart_rate_tempo_3x10", "HR Tempo 3×10",
        "3× 10 min bei 74–80 % der maximalen Herzfrequenz mit 4 min Pause bei 62–68 %",
        [hr_warmup(10)] + [block for _ in range(3) for block in (hr_steady(10, 74, 80, 90), hr_steady(4, 62, 68, 80))] + [hr_cooldown(6)])
    # Threshold: zone 4
    add("heart_rate_threshold_2x15", "HR Threshold 2×15",
        "2× 15 min bei 84–88 % der maximalen Herzfrequenz mit 5 min Pause bei 62–68 %",
        [hr_warmup(12)] + [block for _ in range(2) for block in (hr_steady(15, 84, 88, 92), hr_steady(5, 62, 68, 80))] + [hr_cooldown(6)])
    # Short intervals near the top: zone 5
    add("heart_rate_intervals_5x4", "HR Intervals 5×4",
        "5× 4 min bei 90–94 % der maximalen Herzfrequenz mit 4 min Pause bei 62–68 %",
        [hr_warmup(15)] + [block for _ in range(5) for block in (hr_steady(4, 90, 94, 100), hr_steady(4, 62, 68, 80))] + [hr_cooldown(6)])
    # Ladder up through the zones and back down
    add("heart_rate_ladder_60", "HR Ladder 60",
        "Leiter: je 7 min bei 62–68, 72–78, 80–84, 72–78, 62–68 und 50–58 % der maximalen Herzfrequenz",
        [hr_warmup(8), hr_steady(7, 62, 68, 85), hr_steady(7, 72, 78, 88), hr_steady(7, 80, 84, 90),
         hr_steady(7, 72, 78, 88), hr_steady(7, 62, 68, 85), hr_steady(7, 50, 58, 85), hr_cooldown(10, 48, 56)])
    # Progression over 90 minutes
    add("heart_rate_progression_90", "HR Progression 90",
        "Steigerung: 25 min 62–70 %, 20 min 72–78 %, 15 min 80–84 %, 10 min 62–68 % der maximalen Herzfrequenz",
        [hr_warmup(10), hr_steady(25, 62, 70, 85), hr_steady(20, 72, 78, 90), hr_steady(15, 80, 84, 90),
         hr_steady(10, 62, 68, 85), hr_cooldown(10, 48, 56)])
    return out


def catalog():
    workouts = []
    workouts += reps_category("FTP Build", "ftp_build", 88, 12, 6, [(2, 20, 5, 0.95), (3, 12, 4, 0.95), (4, 10, 4, 0.95),
        (2, 25, 6, 0.92), (3, 15, 5, 0.9), (4, 8, 3, 0.97), (5, 6, 3, 1.0), (2, 30, 8, 0.88), (6, 5, 2.5, 1.0),
        (3, 20, 6, 0.9), (4, 12, 5, 0.92), (2, 15, 5, 1.0)])
    workouts += reps_category("Sweet Spot", "sweet_spot", 90, 10, 5, [(3, 12, 4, 0.88), (2, 20, 5, 0.9), (3, 15, 5, 0.88),
        (4, 10, 4, 0.9), (2, 25, 6, 0.86), (3, 20, 5, 0.87), (4, 12, 4, 0.89), (5, 8, 3, 0.9), (2, 30, 8, 0.88),
        (6, 8, 3, 0.88), (3, 18, 5, 0.9), (4, 15, 4, 0.87)])
    workouts += reps_category("Threshold", "threshold", 92, 12, 6, [(4, 8, 4, 1.0), (3, 10, 5, 1.0), (5, 6, 3, 1.02),
        (2, 20, 6, 1.0), (4, 10, 4, 0.98), (3, 12, 4, 1.0), (6, 5, 2.5, 1.05), (2, 15, 5, 1.02), (5, 8, 3, 0.98),
        (3, 15, 5, 1.0), (4, 6, 3, 1.03), (2, 25, 8, 0.99)])
    workouts += reps_category("VO2max", "vo2max", 100, 15, 6, [(5, 3, 3, 1.15), (6, 2, 2, 1.2), (4, 4, 4, 1.13),
        (8, 2, 2, 1.18), (5, 4, 4, 1.12), (10, 1, 1.5, 1.25), (6, 3, 3, 1.15), (4, 5, 5, 1.1), (12, 1, 1, 1.2),
        (3, 6, 4, 1.12), (5, 5, 5, 1.1), (7, 3, 3, 1.16)])
    workouts += sprint_category()
    workouts += steady_category("Endurance", "endurance", 85, 10, 5, [(45, 0.68), (60, 0.66), (75, 0.68), (90, 0.67),
        (105, 0.65), (120, 0.66), (150, 0.64), (180, 0.62), (70, 0.7), (100, 0.68), (80, 0.7), (240, 0.6)])
    workouts += steady_category("Recovery", "recovery", 85, 10, 5, [(20, 0.45), (30, 0.48), (40, 0.5), (45, 0.5),
        (50, 0.52), (60, 0.5), (75, 0.48), (90, 0.45), (25, 0.55), (35, 0.42), (55, 0.53), (70, 0.46)],
        warmup_high=0.55, cooldown_low=0.5) # warmup and cooldown stay easy, or they would defeat the purpose
    workouts += reps_category("Climbs", "climbs", 60, 12, 6, [(3, 10, 5, 0.9), (4, 8, 4, 0.92), (2, 20, 8, 0.85),
        (5, 6, 3, 0.95), (3, 12, 5, 0.88), (4, 10, 4, 0.87), (6, 5, 2.5, 0.93), (2, 25, 10, 0.82), (3, 15, 6, 0.86),
        (5, 8, 3, 0.9), (4, 12, 5, 0.88), (2, 30, 10, 0.8)])
    workouts += race_prep_category()
    workouts += heart_rate_category()
    if LEGACY & {w["slug"] + ".zwo" for w in workouts}:
        raise SystemExit("a generated slug collides with a hand-written workout")
    return workouts


def to_xml(w):
    root = ET.Element("workout_file")
    ET.SubElement(root, "name").text = w["name"]
    ET.SubElement(root, "description").text = w["description"]
    ET.SubElement(root, "sportType").text = "bike"
    ET.SubElement(ET.SubElement(root, "tags"), "tag", {"name": w["category"]})
    body = ET.SubElement(root, "workout")
    for tag, attrs in w["blocks"]:
        ET.SubElement(body, tag, attrs)
    ET.indent(root, space="    ")
    return ET.tostring(root, encoding="unicode") + "\n"


def slugs(workouts):
    return sorted(w["slug"] + ".zwo" for w in workouts)


def manifest(workouts):
    # Generated workouts plus the three hand-written ones: these are the files whose structure is checked
    return sorted(set(slugs(workouts)) | LEGACY)


def write():
    OUT.mkdir(exist_ok=True)
    workouts = catalog()
    for w in workouts:
        (OUT / f"{w['slug']}.zwo").write_text(to_xml(w), encoding="utf-8", newline="\n")
    (OUT / MANIFEST).write_text("\n".join(manifest(workouts)) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(workouts)} workouts in {OUT}")


def selftest():
    errors = []
    workouts = catalog()
    expected_categories = {name for name, _ in CATEGORIES}
    categories = {w["category"] for w in workouts}
    if len(workouts) < 100:
        errors.append(f"catalog has {len(workouts)} workouts, expected at least 100")
    if categories != expected_categories:
        errors.append(f"categories {sorted(categories)} differ from {sorted(expected_categories)}")
    per_category = Counter(w["category"] for w in workouts)
    if any(per_category[name] != 12 for name, _ in CATEGORIES):
        errors.append(f"expected 12 workouts per category, got {dict(per_category)}")
    prefixes = [w["slug"] for w in workouts]
    if len(set(prefixes)) != len(prefixes):
        errors.append("duplicate filenames in the catalog")
    if len({w["name"] for w in workouts}) != len(workouts):
        errors.append("duplicate workout names")

    on_disk = sorted(p.name for p in OUT.glob("*.zwo"))
    if len(on_disk) < 100:
        errors.append(f"Workouts/ holds {len(on_disk)} files, expected at least 100")
    missing = [name for name in slugs(workouts) if name not in on_disk]
    if missing:
        errors.append(f"missing files: {', '.join(missing[:5])}")
    # Extra .zwo files are own files of the player; only the manifest has to match the generator
    path = OUT / MANIFEST
    listed = path.read_text(encoding="utf-8").split() if path.exists() else []
    if listed != manifest(workouts):
        errors.append(f"{MANIFEST} does not match the generator")
    if not LEGACY <= set(on_disk):
        errors.append("the three hand-written workouts are missing")

    expected_xml = {w["slug"] + ".zwo": to_xml(w) for w in workouts}
    for w in workouts:
        file = OUT / f"{w['slug']}.zwo"
        if not file.exists():
            continue  # already reported as missing
        if file.read_text(encoding="utf-8") != expected_xml[file.name]:
            errors.append(f"{file.name} differs from the generator output")
        try:
            root = ET.fromstring(file.read_text(encoding="utf-8"))
        except ET.ParseError as error:
            errors.append(f"{file.name}: invalid XML ({error})")
            continue
        tags = [tag.get("name") for tag in root.findall("tags/tag")]
        if tags != [w["category"]]:
            errors.append(f"{file.name}: tags {tags} instead of [{w['category']}]")
        blocks = list(root.find("workout"))
        if len(blocks) < 3:
            errors.append(f"{file.name}: only {len(blocks)} blocks")
        elif blocks[0].tag != "Warmup" or blocks[-1].tag != "Cooldown":
            errors.append(f"{file.name}: starts with {blocks[0].tag} and ends with {blocks[-1].tag}")
        if any("Cadence" not in block.attrib for block in blocks):
            errors.append(f"{file.name}: block without cadence")
        if min([block_seconds(block.attrib) for block in blocks] or [0]) <= 0:
            errors.append(f"{file.name}: block without duration")
        # 115.1: the Heart Rate category trains by pulse band on every block; the other categories never do
        heart_blocks = [block for block in blocks if "HeartLowPct" in block.attrib or "HeartHighPct" in block.attrib]
        if w["category"] == "Heart Rate":
            if len(heart_blocks) != len(blocks):
                errors.append(f"{file.name}: block without heart band")
            for block in heart_blocks:
                low = float(block.get("HeartLowPct", "0"))
                high = float(block.get("HeartHighPct", "0"))
                if not 40 <= low < high <= 110:
                    errors.append(f"{file.name}: heart band {low:g}-{high:g} % is out of range")
                if "Power" not in block.attrib and "PowerLow" not in block.attrib:
                    errors.append(f"{file.name}: heart block without ERG estimate")
                if ("PowerLow" in block.attrib) != ("PowerHigh" in block.attrib):
                    errors.append(f"{file.name}: ramp with one power bound only")
        elif heart_blocks:
            errors.append(f"{file.name}: heart band outside the Heart Rate category")

    if errors:
        print("\n".join(errors))
        return 1
    print(f"selftest ok: {len(workouts)} generated workouts in {len(categories)} categories, {len(on_disk)} files on disk")
    return 0


if __name__ == "__main__":
    args = sys.argv[1:]
    if args == ["--selftest"]:
        sys.exit(selftest())
    if args:
        sys.exit(f"unknown arguments: {' '.join(args)}")
    write()
