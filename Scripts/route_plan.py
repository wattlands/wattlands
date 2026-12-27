"""Plan view of a recorded route: the built line over the raw recording, as SVG.

Answers "does the road really draw that S-curve, and where" without starting Unreal. The left/grey
line is the raw GPX track, the right/blue one the point list the world is built from (the JSON that
AWLRoad turns into its spline). Both are drawn in the same metres, north up, with a 100 m grid and a
200 m scale bar, so a wobble can be read off the picture.

Usage:
  python3 -I Scripts/route_plan.py Scripts/sella_route.json
  python3 -I Scripts/route_plan.py Scripts/sella_route.json --km 24.7,29.9,7.25 --span 600
  python3 -I Scripts/route_plan.py --selftest
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gpx_route import load, to_local  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Saved", "RoutePlan")
SIZE = 1200            # svg edge in pixels
GRID_M = 100.0
BAR_M = 200.0


def bounds(points, pad_m=40.0):
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    return min(xs) - pad_m, min(ys) - pad_m, max(xs) + pad_m, max(ys) + pad_m


def project(points, x0, y0, x1, y1, size=SIZE):
    """Metres to pixels: north up, the longer side fills the canvas, the box stays on it."""
    span = max(x1 - x0, y1 - y0)
    scale = (size - 2 * 20) / span
    out = []
    for x, y, *_ in points:
        out.append((20 + (x - x0) * scale, 20 + (y1 - y) * scale))
    return out


def polyline(pixels, color, width, opacity=1.0):
    d = " ".join("%.1f,%.1f" % p for p in pixels)
    return '<polyline points="%s" fill="none" stroke="%s" stroke-width="%s" stroke-opacity="%s"/>' % (
        d, color, width, opacity)


def plan_svg(built, raw, title, pad_m=40.0, size=SIZE):
    """One page: grid, raw track, built line, scale bar, title."""
    x0, y0, x1, y1 = bounds(built, pad_m)
    span = max(x1 - x0, y1 - y0)
    scale = (size - 2 * 20) / span
    parts = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
             'style="background:#fff">' % (size, size, size, size)]
    # 100 m grid, aligned to whole kilometres of the route's own coordinates
    gx = math.floor(x0 / GRID_M) * GRID_M
    while gx <= x1:
        px = 20 + (gx - x0) * scale
        parts.append('<line x1="%.1f" y1="20" x2="%.1f" y2="%d" stroke="#e8e8e8" stroke-width="1"/>' % (px, px, size - 20))
        gx += GRID_M
    gy = math.floor(y0 / GRID_M) * GRID_M
    while gy <= y1:
        py = 20 + (y1 - gy) * scale
        parts.append('<line x1="20" y1="%.1f" x2="%d" y2="%.1f" stroke="#e8e8e8" stroke-width="1"/>' % (py, size - 20, py))
        gy += GRID_M
    inside = [p for p in raw if x0 <= p[0] <= x1 and y0 <= p[1] <= y1]
    if len(inside) > 1:
        parts.append(polyline(project(inside, x0, y0, x1, y1, size), "#999999", 1.0))
    parts.append(polyline(project(built, x0, y0, x1, y1, size), "#1558c8", 2.0))
    # scale bar and a north arrow, bottom left / top right
    bar = BAR_M * scale
    parts.append('<line x1="20" y1="%d" x2="%.1f" y2="%d" stroke="#000" stroke-width="3"/>' % (size - 10, 20 + bar, size - 10))
    parts.append('<text x="24" y="%d" font-family="sans-serif" font-size="14">%d m</text>' % (size - 20, BAR_M))
    parts.append('<text x="%d" y="36" font-family="sans-serif" font-size="15" text-anchor="end">%s</text>' % (size - 20, title))
    parts.append('</svg>')
    return "\n".join(parts)


def window(points, km, span_m, step_m=4.0):
    """The stretch around km: the same length of built line, clipped to the drawing box by the caller."""
    n = len(points)
    center = int(round(km * 1000.0 / step_m)) % n
    half = int(round(span_m / (2.0 * step_m)))
    return [points[(center + k) % n] for k in range(-half, half + 1)]


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("route", nargs="?", default=os.path.join(ROOT, "Scripts", "sella_route.json"))
    parser.add_argument("--gpx", default=os.path.join(ROOT, "Assets", "Sella_Ronda", "sella_ronda.gpx"))
    parser.add_argument("--out", default=OUT)
    parser.add_argument("--km", default="24.7,29.9,7.25", help="centres of the zoomed stretches")
    parser.add_argument("--span", type=float, default=600.0, help="width of a zoomed stretch in m")
    args = parser.parse_args(argv)

    with open(args.route, encoding="utf-8") as f:
        built = [tuple(p) for p in json.load(f)["points"]]
    raw = to_local(load(args.gpx)) if os.path.exists(args.gpx) else []
    os.makedirs(args.out, exist_ok=True)
    name = os.path.splitext(os.path.basename(args.route))[0]

    path = os.path.join(args.out, name + "-lap.svg")
    with open(path, "w", encoding="utf-8") as f:
        f.write(plan_svg(built, raw, "%s: lap %.1f km" % (name, len(built) * 4.0 / 1000.0)))
    print("WL route plan: %s" % path)

    for km in [float(k) for k in args.km.split(",") if k.strip()]:
        stretch = window(built, km, args.span)
        path = os.path.join(args.out, "%s-km%04.1f.svg" % (name, km))
        with open(path, "w", encoding="utf-8") as f:
            f.write(plan_svg(stretch, raw, "%s: km %.1f, %d m wide" % (name, km, int(args.span))))
        print("WL route plan: %s" % path)
    return 0


def selftest():
    straight = [(float(i) * 4.0, 0.0, 100.0) for i in range(400)]
    bent = straight[:50] + [(200.0, 10.0, 100.0), (200.0, 30.0, 100.0)] + straight[50:]
    svg = plan_svg(bent, straight, "selftest")
    assert svg.startswith("<svg") and svg.endswith("</svg>"), "not an svg"
    assert svg.count("polyline") == 2, "raw and built line, got %d" % svg.count("polyline")
    # metres to pixels: the box spans 800 m over 1160 px, (0,0) lands bottom left, north points up
    pixels = project([(0.0, 0.0, 0.0), (800.0, 0.0, 0.0), (0.0, 800.0, 0.0)], 0.0, 0.0, 800.0, 800.0)
    assert pixels[0][0] == 20.0 and abs(pixels[1][0] - (SIZE - 20)) < 1e-6, pixels
    assert pixels[0][1] > 20.0 and pixels[2][1] < pixels[0][1], "north must point up: %s" % (pixels,)
    # a window centres on its kilometre and is `span` metres long, wrapping on the lap
    w = window(straight, 0.2, 600.0)
    assert len(w) == 151 and w[75] == straight[50], (len(w), w[75])
    print("WL route plan selftest: projection and window fine")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        sys.exit(main(sys.argv[1:]))
