"""Mini map of a world from its design data: water, beach, grass, rock, snow, then the roads.

104.31 prototype (concept in Docs/konzept-minikarte.md): the map is painted from the same data the world is
built from — the land outlines, the hill field and the shore sections — instead of a top-down render, so it is
deterministic, needs no GPU and can be regenerated with every map build.

Usage:
  python3 -I Scripts/make_minimaps.py --out Saved/MapPreview/coast.png --size 640
  python3 -I Scripts/make_minimaps.py --hud Saved/MapPreview/coast-hud.png   # the HUD card as one picture
  python3 -I Scripts/make_minimaps.py --selftest
"""
import argparse
import importlib.util
import json
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SEA = (36, 80, 92)
SHALLOW = (58, 116, 128)
SAND = (217, 201, 163)
SHINGLE = (185, 178, 164)
LAVA = (74, 68, 64)
GRASS_LOW = (111, 143, 74)
GRASS_HIGH = (125, 134, 86)
BROWN = (122, 106, 87)
ROCK = (138, 127, 106)
ROCK_HIGH = (109, 97, 82)
ROAD = (242, 233, 216)
ROAD_EDGE = (52, 46, 40)
ROUTE = (124, 92, 255)
START = (255, 255, 255)


def load_plan():
    spec = importlib.util.spec_from_file_location("coast_plan", os.path.join(ROOT, "Scripts", "coast_plan.py"))
    plan = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(plan)
    return plan


def lerp(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def shade(color, k):
    return tuple(max(0, min(255, int(c * k))) for c in color)


def shore_distance(plan, x, y):
    """Metres from a world point to the nearest land outline (negative outside), like coast_plan's."""
    best, inside = float("inf"), False
    px, py = x / plan.SCALE + 15.0, y / plan.SCALE + 15.0  # sketch coords
    for poly in plan.LAND.values():
        hit = False
        for i in range(len(poly)):
            x1, y1 = poly[i]
            x2, y2 = poly[(i + 1) % len(poly)]
            if (y1 > py) != (y2 > py):
                xi = x1 + (py - y1) * (x2 - x1) / (y2 - y1)
                if px < xi:
                    hit = not hit
            ax, ay = (x1 - 15.0) * plan.SCALE, (y1 - 15.0) * plan.SCALE
            bx, by = (x2 - 15.0) * plan.SCALE, (y2 - 15.0) * plan.SCALE
            dx, dy = bx - ax, by - ay
            t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / max(dx * dx + dy * dy, 1e-9)))
            best = min(best, math.hypot(x - (ax + dx * t), y - (ay + dy * t)))
        inside = inside or hit
    for cx, cy, rx, ry in plan.ISLETS:
        ccx = (cx - 15.0) * plan.SCALE
        ccy = (cy - 15.0) * plan.SCALE
        r = math.hypot((x - ccx) / (rx * plan.SCALE), (y - ccy) / (ry * plan.SCALE))
        if r <= 1.0:
            inside = True
            best = min(best, (1.0 - r) * min(rx, ry) * plan.SCALE)
    return best if inside else -best


def section_weight(plan, x, y):
    """(weight, kind) of the nearest shore section, for the beach bands."""
    best, kind = float("inf"), None
    for _, k, pts in plan.BEACHES:
        for a, b in zip(pts, pts[1:]):
            ax, ay = (a[0] - 15.0) * plan.SCALE, (a[1] - 15.0) * plan.SCALE
            bx, by = (b[0] - 15.0) * plan.SCALE, (b[1] - 15.0) * plan.SCALE
            dx, dy = bx - ax, by - ay
            t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / max(dx * dx + dy * dy, 1e-9)))
            d = math.hypot(x - (ax + dx * t), y - (ay + dy * t))
            if d < best:
                best, kind = d, k
    return best, kind


def height(plan, x, y, inland):
    if inland < 0:
        return -min(30.0, -inland * 0.3)  # sea bed: at most 30 m deep
    z = plan.BASE_M
    f = min(1.0, max(0.0, (inland - 50.0) / 500.0))
    f = f * f * (3.0 - 2.0 * f)
    crest = 0.0
    for hx, hy, peak, sigma in plan.HILLS:
        dx = (x - (hx - 15.0) * plan.SCALE) / (sigma * plan.SCALE)
        dy = (y - (hy - 15.0) * plan.SCALE) / (sigma * plan.SCALE)
        crest = max(crest, peak * math.exp(-0.5 * (dx * dx + dy * dy)))
    z += crest * f
    # cliff coasts stand CLIFF_LIFT_M above the sea
    d_sec, kind = section_weight(plan, x, y)
    if kind == "cliff" and d_sec < 3000.0:
        ramp = min(1.0, max(0.0, inland / plan.CLIFF_FADE_M))
        z += plan.CLIFF_LIFT_M * ramp * ramp * (3.0 - 2.0 * ramp)
    for fx, fy, flat, radius in plan.FLATS:
        d = math.hypot(x - (fx - 15.0) * plan.SCALE, y - (fy - 15.0) * plan.SCALE)
        w = max(0.0, 1.0 - d / (radius * plan.SCALE))
        w = w * w * (3.0 - 2.0 * w)
        z = z + (flat - z) * w
    return z


def terrain_colour(plan, x, y, step_m):
    inland = shore_distance(plan, x, y)
    z = height(plan, x, y, inland)
    if z <= 0.6:
        return lerp(SHALLOW, SEA, min(1.0, (-z) / 20.0))
    # slope from two neighbours: rock on the steep faces
    zx = height(plan, x + step_m, y, shore_distance(plan, x + step_m, y))
    zy = height(plan, x, y + step_m, shore_distance(plan, x, y + step_m))
    slope = max(abs(zx - z), abs(zy - z)) / step_m
    d_sec, kind = section_weight(plan, x, y)
    if inland < 60.0 and kind in ("sand", "shingle", "lava"):
        base = {"sand": SAND, "shingle": SHINGLE, "lava": LAVA}[kind]
        return lerp(SHALLOW, base, min(1.0, inland / 20.0))
    if slope > 0.75:
        return shade(ROCK if z < 400 else ROCK_HIGH, 0.92 + min(0.16, slope * 0.08))
    # no snow on a Mediterranean island: green lowlands, brown above 250 m, rock on the summits
    if z < 30.0:
        c = lerp(GRASS_LOW, GRASS_HIGH, z / 30.0)
    elif z < 250.0:
        c = lerp(GRASS_HIGH, lerp(GRASS_HIGH, BROWN, 0.35), (z - 30.0) / 220.0)
    elif z < 600.0:
        c = lerp(lerp(GRASS_HIGH, BROWN, 0.35), ROCK, (z - 250.0) / 350.0)
    else:
        c = ROCK_HIGH
    # a soft hillshade from the slope, so the relief reads without a render
    return shade(c, 1.06 - min(0.28, slope * 0.22))


def render(plan, size, size_m=None):
    from PIL import Image
    xs = [p[0] for poly in plan.LAND.values() for p in poly]
    ys = [p[1] for poly in plan.LAND.values() for p in poly]
    x0 = (min(xs) - 15.0) * plan.SCALE - 500.0
    x1 = (max(xs) - 15.0) * plan.SCALE + 500.0
    y0 = (min(ys) - 15.0) * plan.SCALE - 500.0
    y1 = (max(ys) - 15.0) * plan.SCALE + 500.0
    span = max(x1 - x0, y1 - y0)
    step = span / size
    img = Image.new("RGB", (size, size))
    px = img.load()
    for j in range(size):
        y = y0 + (j + 0.5) * step
        for i in range(size):
            x = x0 + (i + 0.5) * step
            px[i, j] = terrain_colour(plan, x, y, step)
    return img, (x0, y0, step)


def to_px(x, y, origin):
    x0, y0, step = origin
    return ((x - x0) / step, (y - y0) / step)


def draw_roads(img, plan, origin, network, route_id="fondo"):
    """Roads from the built network (points every 4 m, metres), not from the corner sketch, so the lines
    follow the road instead of cutting across the bays."""
    from PIL import ImageDraw
    draw = ImageDraw.Draw(img)
    scale = img.size[0] / 256.0
    def poly(points):
        return [to_px(p[0], p[1], origin) for p in points]
    edges = {e["id"]: e["points"] for e in network["edges"]}
    for points in edges.values():
        pts = poly(points)
        draw.line(pts, fill=ROAD_EDGE, width=max(2, int(4 * scale)), joint="curve")
        draw.line(pts, fill=ROAD, width=max(1, int(1.6 * scale)), joint="curve")
    route = next((r for r in network["routes"] if r["id"] == route_id), None)
    if route:
        pts = []
        for edge in route["edges"]:
            chain = edges.get(edge["id"])
            if not chain:
                continue
            pts += poly(list(reversed(chain)) if edge["reverse"] else chain)
        draw.line(pts, fill=ROUTE, width=max(2, int(2.4 * scale)), joint="curve")
    return img


def hud_card(img, plan, origin, network, route_id="fondo"):
    """The map in the HUD shape: rounded card, roads and route on top, a rider dot at the Gran Fondo start."""
    from PIL import Image, ImageDraw
    size = 512
    # roads first, on the source resolution: their coordinates are in that image's pixels
    map_img = img.copy()
    draw_roads(map_img, plan, origin, network, route_id)
    map_img = map_img.resize((size, size))
    card = Image.new("RGBA", (size + 24, size + 24), (0, 0, 0, 0))
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, size, size), radius=28, fill=255)
    card.paste(map_img, (12, 12), mask)
    draw = ImageDraw.Draw(card)
    draw.rounded_rectangle((12, 12, 12 + size, 12 + size), radius=28, outline=(255, 255, 255, 230), width=3)
    card.paste(map_img, (12, 12), mask)
    # rider dot at the start of the Gran Fondo
    sx, sy = to_px((16 - 15.0) * plan.SCALE, (13 - 15.0) * plan.SCALE, origin)
    sx, sy = sx * size / img.size[0] + 12, sy * size / img.size[1] + 12
    draw.ellipse((sx - 7, sy - 7, sx + 7, sy + 7), fill=START, outline=ROUTE, width=3)
    return card


# 104.31: ground colours per world, taken from the MI_Ground_* tints in setup_materials.py. low/high are the
# meadow and the dry floor, rock the faces, snow the winter layer (snow_m is its line; None = no snow)
WORLD_PALETTE = {
    "Jungle": dict(low=(0.36, 0.53, 0.3), high=(0.5, 0.58, 0.4), rock=(0.5, 0.58, 0.4), far=(0.05, 0.13, 0.03)),
    "Alps": dict(low=(0.55, 0.8, 0.36), high=(0.6, 0.7, 0.5), rock=(0.75, 0.75, 0.75), snow=(0.96, 0.97, 0.99),
                 snow_m=1400.0),
    "Stelvio": dict(low=(0.55, 0.8, 0.36), high=(0.6, 0.7, 0.5), rock=(0.75, 0.75, 0.75), snow=(0.96, 0.97, 0.99),
                    snow_m=2650.0),
    "Sella": dict(low=(0.55, 0.8, 0.36), high=(0.6, 0.7, 0.5), rock=(0.75, 0.75, 0.75), snow=(0.96, 0.97, 0.99),
                  snow_m=2900.0),
    "Coast": dict(low=(0.5, 0.72, 0.34), high=(0.8, 0.82, 0.68), rock=(1.0, 0.96, 0.88), sand=(0.95, 0.9, 0.78),
                  sand_m=1.5, mid=(0.62, 0.55, 0.42), water=True),  # dry brown above 250 m, like MI_Ground_Coast
    "Desert": dict(low=(1.02, 0.92, 0.82), high=(0.95, 0.74, 0.58), rock=(0.95, 0.80, 0.68)),
    "City": dict(low=(0.55, 0.58, 0.52), high=(0.45, 0.48, 0.44), rock=(0.6, 0.6, 0.58)),
    "Ice": dict(low=(0.86, 0.93, 1.0), high=(0.6, 0.7, 0.82), rock=(0.55, 0.62, 0.72), snow=(0.95, 0.97, 1.0),
                snow_m=0.0),
    "Neon": dict(low=(0.55, 0.5, 0.7), high=(0.14, 0.15, 0.22), rock=(0.35, 0.32, 0.45)),
    "Villages": dict(low=(0.42, 0.74, 0.28), high=(0.72, 0.5, 0.36), rock=(0.85, 0.82, 0.74)),
}
WATER = (36, 80, 92)


def col(rgb, k=1.0):
    return tuple(max(0, min(255, int(round(c * 255.0 * k)))) for c in rgb[:3])


def world_image(dump, size=None):
    """The dumped ground as one picture: height bands, rock on the steep faces, a soft hillshade, then roads."""
    from PIL import Image, ImageDraw
    n = dump["size"]
    step = dump["step_m"]
    grid = dump["grid"]
    pal = WORLD_PALETTE.get(dump["world"], WORLD_PALETTE["Villages"])
    # 5 % to 95 % of the *land* heights: the sea must not pull the bottom of the colour band down, and one
    # summit must not squeeze the rest
    land = sorted(z for row in grid for z in row if z > 0.5)
    if not land:
        land = sorted(z for row in grid for z in row if z > -9998)
    lo = land[int(len(land) * 0.05)] if land else 0.0
    top = land[int(len(land) * 0.95)] if land else 100.0
    snow_m = pal.get("snow_m")
    # a 5x5 box for the shading only: one road shelf in a 55 m pixel otherwise reads as a starburst
    sm = [[0.0] * n for _ in range(n)]
    for j in range(n):
        for i in range(n):
            total, count = 0.0, 0
            for dj in range(-2, 3):
                for di in range(-2, 3):
                    v = grid[min(max(j + dj, 0), n - 1)][min(max(i + di, 0), n - 1)]
                    if v > -9998:
                        total, count = total + v, count + 1
            sm[j][i] = total / count if count else -9999.0
    img = Image.new("RGB", (n, n))
    px = img.load()
    # 104.31: the dump is world X across, Y down; the HUD map (PaintMap) turns it a quarter: world Y to the
    # right, world X up. Painting in the dump's frame left the terrain 90 degrees off the route lines
    for row in range(n):
        for column in range(n):
            i, j = n - 1 - row, column  # image (column, row) -> grid sample (x, y)
            z = grid[j][i]
            if z <= -9998:
                px[column, row] = SEA if pal.get("water") else (14, 16, 18)  # no landscape, sea where there is one
                continue
            zs = sm[j][i] if sm[j][i] > -9998 else z
            zx = sm[j][i + 1] if i + 1 < n else zs
            zy = sm[j + 1][i] if j + 1 < n else zs
            slope = max(abs(zx - zs), abs(zy - zs)) / max(step, 0.01)
            # a light from the north-west: the face turned to it is bright, the one away from it dark
            lit = (zx - zs) * 0.7 - (zy - zs) * 0.9
            k = 1.0 + max(-0.32, min(0.26, lit / max(step, 0.01) * 0.55))
            # below the waterline: the sea bed. Only a world with a sea paints water — the others sit at 0 m
            # and a dip under 0 is no lake
            if pal.get("water") and z < -1.0:
                px[column, row] = lerp(SHALLOW, SEA, min(1.0, -z / 20.0))
                continue
            if snow_m is not None and z >= snow_m:
                px[column, row] = col(pal["snow"], k)
            elif "sand_m" in pal and z <= pal["sand_m"]:
                px[column, row] = col(pal["sand"], k)
            elif slope > 0.75:
                px[column, row] = col(pal["rock"], k)
            else:
                # green floor -> dry middle band -> rock on the tops, so the height reads as terrain
                # at least 40 m of range: a flat world (a city at 0 m, a neon grid) must not turn its
                # one-metre noise into a full colour band
                t = max(0.0, min(1.0, (z - lo) / max(40.0, top - lo)))
                mid = pal.get("mid", pal["high"])
                if t < 0.55:
                    c = lerp(col(pal["low"]), col(mid), t / 0.55)
                else:
                    c = lerp(col(mid), col(pal["rock"]), (t - 0.55) / 0.45)
                px[column, row] = shade(c, k)
    draw = ImageDraw.Draw(img)
    ox, oy = dump["origin"]
    scale = n / 256.0
    for line in dump["roads"]:
        pts = [((y - oy) / step, n - 1 - (x - ox) / step) for x, y in line]  # the HUD frame, see above
        draw.line(pts, fill=ROAD_EDGE, width=max(2, int(4 * scale)), joint="curve")
        draw.line(pts, fill=ROAD, width=max(1, int(1.6 * scale)), joint="curve")
    if size and size != n:
        img = img.resize((size, size))
    return img


def world_dump(name):
    path = os.path.join(ROOT, "Saved", "MapPreview", name + ".json")
    with open(path) as f:
        return json.load(f)


def gallery(names, size=256):
    """One self-contained page with every world's map, so the whole set is a single look."""
    import base64
    import io
    tiles = []
    for name in names:
        try:
            img = world_image(world_dump(name), size)
        except (OSError, ValueError, KeyError, TypeError):
            tiles.append('<figure class="missing"><div>kein Dump</div><figcaption>%s</figcaption></figure>' % name)
            continue
        buf = io.BytesIO()
        img.save(buf, "PNG")
        b64 = base64.b64encode(buf.getvalue()).decode()
        tiles.append('<figure><img src="data:image/png;base64,%s" alt="%s"><figcaption>%s</figcaption></figure>'
                     % (b64, name, name))
    return """<!doctype html><meta charset="utf-8"><title>Wattlands Minikarten</title>
<style>
:root { --bg: #f6f4ee; --fg: #2a2822; --muted: #6b6557; --card: #fffdf7; --line: #ddd6c6 }
@media (prefers-color-scheme: dark) { :root:not([data-theme="light"]) {
  --bg: #16181a; --fg: #e9e5da; --muted: #a09a8c; --card: #1f2225; --line: #33373b; color-scheme: dark } }
body { margin: 0; padding: 24px max(16px, env(safe-area-inset-right)) 40px max(16px, env(safe-area-inset-left));
  background: var(--bg); color: var(--fg); font: 15px/1.45 -apple-system, "Helvetica Neue", Arial, sans-serif }
h1 { font-size: 1.6rem; margin: 0 0 4px }
p.sub { color: var(--muted); margin: 0 0 20px }
.grid { display: grid; gap: 16px; grid-template-columns: repeat(auto-fill, minmax(220px, 1fr)) }
figure { margin: 0; background: var(--card); border: 1px solid var(--line); border-radius: 12px; padding: 10px }
img { width: 100%; display: block; border-radius: 8px }
figcaption { margin-top: 8px; font-size: .85rem; letter-spacing: .04em; text-transform: uppercase; color: var(--muted) }
.missing div { padding: 60px 0; text-align: center; color: var(--muted) }
</style>
<h1>Wattlands Minikarten</h1>
<p class="sub">aus den gebackenen Höhen und Straßen der Karten gemalt (Prototyp 104.31)</p>
<div class="grid">__TILES__</div>""".replace("__TILES__", "".join(tiles))


def selftest():
    errors = []
    def expect(cond, what):
        if not cond:
            errors.append(what)
    expect(lerp(SEA, SAND, 0.0) == SEA and lerp(SEA, SAND, 1.0) == SAND, "lerp ends")
    expect(shade(SEA, 2.0) == (72, 160, 184), "shade doubles")
    plan = load_plan()
    # a point far out at sea is below zero, the summit is high, the cliff coast stands at the lift
    expect(height(plan, 500000.0, 500000.0, -300.0) < 0.0, "sea is below zero")
    peak = height(plan, (plan.HILLS[0][0] - 15.0) * plan.SCALE, (plan.HILLS[0][1] - 15.0) * plan.SCALE, 1e6)
    expect(abs(peak - (plan.BASE_M + plan.HILLS[0][2])) < 1.0, "summit height")
    # the land outlines carry the -15 sketch offset; without it every inland is off by kilometres
    sx, sy = plan.metres((12.8, 0.8))  # Capo Sud, on the shore
    expect(abs(shore_distance(plan, sx, sy) - plan.shore_distance(plan.to_sketch((sx, sy)))) < 30.0,
           "shore distance follows coast_plan")
    # 104.31: the painter for the dumped worlds (Scripts/dump_world_maps.py), on a tiny hand-made dump
    dump = dict(world="Alps", step_m=10.0, origin=[0.0, 0.0], size=4,
                grid=[[-9999.0, -5.0, 0.0, 1.0], [10.0, 200.0, 1400.0, 2100.0],
                      [5.0, 5.0, 5.0, 5.0], [5.0, 5.0, 5.0, 5.0]],
                roads=[])
    img = world_image(dump)
    expect(img.size == (4, 4), "world image size")
    # image (column, row) = (grid y, n-1-grid x): world Y to the right, world X up, like the HUD map
    expect(img.getpixel((1, 1))[2] > 180 and abs(img.getpixel((1, 1))[0] - img.getpixel((1, 1))[2]) < 12,
           "snow above the snow line")  # shaded by the steep face, so not pure white
    expect(img.getpixel((0, 3)) == (14, 16, 18), "no ground is dark")
    expect(img.getpixel((1, 2))[0] == img.getpixel((1, 2))[1], "a steep face is rock, not green")
    if errors:
        for e in errors:
            print("selftest FAILED:", e)
        return 1
    print("selftest ok")
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description="Paint the mini map of a world from its data.")
    ap.add_argument("--out", default=os.path.join(ROOT, "Saved", "MapPreview", "coast.png"))
    ap.add_argument("--hud", default="", help="write the HUD card mock and the plain map next to it")
    ap.add_argument("--size", type=int, default=320)
    ap.add_argument("--world", action="append", default=[],
                    help="paint a world from its dump (Scripts/dump_world_maps.py), repeatable")
    ap.add_argument("--gallery", default="", help="write every dumped world as one HTML page")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv)
    if args.selftest:
        return selftest()
    if args.world or args.gallery:
        folder = os.path.join(ROOT, "Saved", "MapPreview")
        if not os.path.isdir(folder):
            print("WL minimap: no dumps in %s, run Scripts/dump_world_maps.py first" % folder)
            return 1
        names = args.world or sorted(os.path.splitext(n)[0] for n in os.listdir(folder) if n.endswith(".json"))
        names = [n for n in names if os.path.exists(os.path.join(folder, n + ".json"))]
        os.makedirs(folder, exist_ok=True)
        for name in names:
            img = world_image(world_dump(name), args.size)
            img.save(os.path.join(folder, name + ".png"))
            print("WL minimap: %s.png (%d px)" % (name, args.size))
        if args.gallery:
            with open(args.gallery, "w") as f:
                f.write(gallery(names))
            print("WL minimap: %s (%d worlds)" % (args.gallery, len(names)))
        return 0
    from PIL import Image
    plan = load_plan()
    img, origin = render(plan, args.size)
    with open(os.path.join(ROOT, "Scripts", "coast_network.json")) as f:
        network = json.load(f)
    plain = draw_roads(img.copy(), plan, origin, network)
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    plain.save(args.out)
    print("WL minimap: %s (%d px)" % (args.out, args.size))
    if args.hud:
        hud_card(plain, plan, origin, network).save(args.hud)
        print("WL minimap: %s (HUD card)" % args.hud)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
