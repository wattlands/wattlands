"""The island coast: road network, land, places and routes as one JSON for AWLRoad's network mode.

The design is a sketch on a 30 x 30 grid (30 units = 40 km), drawn as an artifact (PLAN 104). This
script scales it to metres centred on the origin, samples every edge every 4 m, gives the roads
heights from a coarse hill field with grades held at 12 %, lays the bridge decks over the water and
checks the result. AWLRoad reads the JSON the same way it reads Scripts/sella_route.json.

Usage:
  python3 -I Scripts/coast_plan.py             # writes Scripts/coast_network.json and a plan SVG
  python3 -I Scripts/coast_plan.py --svg Saved/RoutePlan/coast-network.svg
  python3 -I Scripts/coast_plan.py --selftest
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_JSON = os.path.join(ROOT, "Scripts", "coast_network.json")
OUT_SVG = os.path.join(ROOT, "Saved", "RoutePlan", "coast-network.svg")

SKETCH_M = 30.0          # the sketch grid, in units
WORLD_M = 40000.0        # what those 30 units are worth in the world
SCALE = WORLD_M / SKETCH_M
STEP_M = 4.0             # point spacing of the built line, like the recorded routes
MAX_GRADE = 0.12         # no road steeper than 12 % (103.1: a 150 W rider must not stall)
SEA_M = -8.0             # ground under water, flat sand bottom
BRIDGE_CLEAR_M = 4.0     # deck height over the water at its lowest (104.29: 4 m instead of 6)
BASE_M = 5.0             # the land sits this high above the sea before the hills start (105.1: 5 m instead of 10,
                         # so the coastal roads run just above the beach)
# 104.25: where a cliff section declares the shore, the land stands this high above the sea, full within
# CLIFF_FADE_M of the waterline; the cliff face below it is the shore profile in AWLRoad::TerrainHeight
CLIFF_LIFT_M = 55.0
CLIFF_FADE_M = 40.0

# Hills of the island: sketch x, y, peak height above the sea in m, spread in sketch units
# 105.10: Isola dei Pini is a sand island — sand ground everywhere (the C++ bake paints the "Sand" layer inside
# its outline), sand tracks instead of asphalt, and a palm forest instead of the trees of the other islands
SAND_LANDS = {"isola_pini"}
SAND_EDGES = {"piniost", "piniwest"}

HILLS = [
    (2.4, 8.8, 900.0, 3.2),    # Monte Serra, the summit above the pass
    (5.4, 12.6, 600.0, 2.0),   # Passo Serra
    (8.5, 21.5, 330.0, 4.0),   # the southern hills behind the coast
    (11.5, 16.0, 260.0, 3.0),  # the hinterland
    (13.0, 9.0, 160.0, 2.5),   # the vineyards' slope
    (25.2, 11.8, 120.0, 1.6),  # the ridge of Isola Lunga
    (25.0, 23.8, 35.0, 1.8),   # the dunes of Isola dei Pini (105.10: a sand island, 90 m read as a mountain)
    (27.8, 2.2, 60.0, 0.9),    # the lighthouse island
    # 105.1: low rolling hills on the coastal plains and the islands, so the ground keeps rising from the beach
    # instead of lying flat at the land base
    (14.6, 8.6, 110.0, 1.2),   # behind the north coast
    (14.4, 19.0, 140.0, 1.6),  # behind the Lido
    (11.0, 27.6, 90.0, 1.2),   # above the salt pans
    (23.0, 15.8, 70.0, 0.9),   # the pine hill of Isola Lunga
    (24.6, 10.0, 60.0, 0.8),   # above Porto Isola
]

# Roads: name, stage (1 = mainland, built first; 2 = islands, bridges), bridge kind, sketch polyline
EDGES = {
    "nord1": ("Portavela Nord", 1, None, [[16, 13], [15.7, 11.8]]),
    "nord2": ("Küstenstraße Nord", 1, None,
              [[15.7, 11.8], [15.9, 10.6], [15.2, 9.4], [14.6, 8.2], [13.6, 7.4], [13.2, 6.6], [12.3, 6],
               [11.6, 5.6]]),
    "capo": ("Strada delle Scogliere", 1, None, [[11.6, 5.6], [11, 4.6], [11.6, 3.8], [12.6, 3], [12.9, 2],
                                                 [12.8, 0.8]]),
    "pass1": ("Passo Serra Nord", 1, None, [[11.6, 5.6], [10.8, 5.6], [9.6, 5.4], [8.8, 6.4], [7.6, 6.6],
                                            [7.2, 7.8], [6.2, 8.4], [6.6, 9.4], [5.4, 10.2], [5, 11.4],
                                            [5.8, 12.4]]),
    "pass2": ("Passo Serra Süd", 1, None, [[5.8, 12.4], [5.4, 13.6], [6.4, 14.6], [6.8, 15.8], [8, 17]]),
    "monte": ("Monte Serra", 1, None, [[5.8, 12.4], [4.6, 12.6], [3.8, 12], [3.4, 11], [2.8, 10], [2.4, 8.8]]),
    "vigne": ("Strada dei Vigneti", 1, None, [[5.8, 12.4], [7.4, 12.8], [9.2, 12.2], [11, 11.8], [13, 11.4],
                                              [14.6, 11], [15.7, 11.8]]),
    "tal": ("Valle Verde", 1, None, [[8, 17], [9.2, 16.4], [10.6, 16.2], [11.6, 15.2], [12.8, 15], [13.8, 14.2],
                                     [15, 13.9], [16, 13]]),
    "lido": ("Lungomare", 1, None, [[16, 13], [16.3, 14.4], [16.6, 15.8], [16.9, 17.4], [17.1, 19], [17.2, 20.6],
                                    [16.6, 22], [15.8, 23.4], [14.5, 25]]),
    "sud1": ("Marina Süd", 1, None, [[14.5, 25], [13.2, 25.8]]),
    "sud2": ("Hinterland Süd", 1, None, [[13.2, 25.8], [11.8, 25.4], [10.6, 26], [9.4, 25], [8.8, 23.6],
                                         [7.8, 22.6], [8.4, 21.2], [7.6, 19.8], [8.2, 18.4], [8, 17]]),
    "saline": ("Strada delle Saline", 1, None, [[13.2, 25.8], [13.6, 27], [13.2, 28.4], [12.4, 29.4]]),
    "ponte": ("Ponte Lungo", 2, "beam", [[16, 13], [17, 13.1], [18.4, 12.8], [19.8, 12.9], [21.5, 12.8]]),
    "west": ("Isola Lunga West", 2, None, [[21.5, 12.8], [21.4, 11.4], [22, 10.2], [22.2, 9], [23, 8], [24, 7.2]]),
    "ost": ("Costa dei Surfisti", 2, None, [[24, 7.2], [25, 7.9], [25.7, 9.2], [25.5, 10.4], [26, 11.6],
                                            [25.6, 12.8], [25.9, 14.2], [25.3, 15.4], [25, 16.8], [24.4, 17.6],
                                            [23.8, 18.5]]),
    "westsud": ("Pineta", 2, None, [[21.5, 12.8], [21.9, 14.2], [21.5, 15.4], [22.3, 16.6], [22.8, 17.8],
                                    [23.8, 18.5]]),
    "sospeso": ("Ponte Sospeso", 2, "suspension", [[23.8, 18.5], [24.1, 19.6], [24.4, 20.6], [24.6, 21.5]]),
    "piniost": ("Dune di Pini", 2, None, [[24.6, 21.5], [25.8, 21.8], [26.5, 22.8], [26.6, 24], [26, 25.2],
                                          [24.9, 25.9], [23.9, 25.4], [23.2, 24]]),
    "piniwest": ("Pini Kammweg", 2, None, [[24.6, 21.5], [24, 22.3], [23.6, 23.1], [23.2, 24]]),
    "laguna": ("Lagunenbrücken", 2, "deck", [[23.2, 24], [22, 24.5], [20.8, 24.2], [19.6, 24.8], [18.4, 24.6],
                                              [17.2, 25.2], [16, 25], [14.5, 25]]),
    "faro": ("Faro-Damm", 2, "causeway", [[24, 7.2], [24.8, 6.2], [25.6, 5.6], [26.4, 4.6], [27.2, 3.8],
                                          [28, 2.5]]),
}

# Edge start, end and bridge kind, the tables the height code works from
E_START = {k: v[3][0] for k, v in EDGES.items()}
E_END = {k: v[3][-1] for k, v in EDGES.items()}
E_BRIDGE = {k: v[2] for k, v in EDGES.items()}

# 104.21 bays: along a coastal road the shore lies this far seaward of it, so the sea is in sight from the
# saddle instead of a green meadow a kilometre wide. 104.24: 60 m instead of 173 — the user wanted the road
# closer to the water
BAY_OFFSET = 0.045
# The hand-drawn shore before the bays. Only the sea side of a bay is read from it: whichever offset probe
# lies outside this outline is the sea
MAINLAND_HAND = [
    [0, 0], [13.4, 0], [14, 1.2], [13.3, 2.4], [14, 3.4], [12.8, 4], [11.6, 4.3], [11.4, 4.9],
    [12.2, 5.3], [13.6, 5.9], [14.4, 6.6], [15.4, 7.6], [16.4, 8.8], [16.4, 10.4], [16.6, 11.8],
    [17.2, 12.6], [16.9, 13.6], [17.2, 15], [17.6, 17], [17.8, 19], [17.9, 21], [17.3, 22.6],
    [16.4, 24], [15.6, 24.4], [15, 25.6], [14.2, 26.4], [14.6, 27.8], [13.6, 29], [13, 30], [0, 30],
]


def inside(polygon, p):
    """Ray casting; a point exactly on the outline counts as inside (roads run along the shore)."""
    x, y = p
    hit = False
    for i in range(len(polygon)):
        x1, y1 = polygon[i]
        x2, y2 = polygon[(i + 1) % len(polygon)]
        if (y1 > y) != (y2 > y):
            xi = x1 + (y - y1) * (x2 - x1) / (y2 - y1)
            if x < xi:
                hit = not hit
    return hit


def bay_shore(chain, t0, t1, offset=BAY_OFFSET, reverse=False, step=0.12, centre=None):
    """The shore of a bay: the road between the length fractions t0 and t1, pushed away from the hand-drawn
    shore — whichever side of the road lies outside it is the sea. The road keeps its corners, the shore takes
    their outside; `reverse` walks the bay the other way, as the outline does along the cape. Points every
    `step` sketch units. 105.1: on an island the hand-drawn mainland says nothing about the sea side; `centre`
    names a point inland instead, and the sea is the side facing away from it."""
    pts = [tuple(p) for p in chain]
    seg = [math.dist(a, b) for a, b in zip(pts, pts[1:])]
    total = sum(seg)
    arc = [0.0]
    for d in seg:
        arc.append(arc[-1] + d)
    lo, hi = min(t0, t1) * total, max(t0, t1) * total
    count = max(2, int((hi - lo) / step) + 1)
    line = []
    i = 0
    for k in range(count + 1):
        at = lo + (hi - lo) * k / count
        while i < len(seg) - 1 and arc[i + 1] < at:
            i += 1
        f = (at - arc[i]) / max(seg[i], 1e-9)
        line.append((pts[i][0] + (pts[i + 1][0] - pts[i][0]) * f,
                     pts[i][1] + (pts[i + 1][1] - pts[i][1]) * f))

    def hit_distance(p, n):
        """How far the ray from p along n runs until it crosses the hand-drawn shore (sketch units)."""
        best = float("inf")
        for i in range(len(MAINLAND_HAND)):
            a, b = MAINLAND_HAND[i], MAINLAND_HAND[(i + 1) % len(MAINLAND_HAND)]
            dx, dy = b[0] - a[0], b[1] - a[1]
            den = n[0] * dy - n[1] * dx
            if abs(den) < 1e-9:
                continue
            t = ((a[0] - p[0]) * dy - (a[1] - p[1]) * dx) / den
            u = ((a[0] - p[0]) * n[1] - (a[1] - p[1]) * n[0]) / den
            if t > 1e-9 and 0.0 <= u <= 1.0:
                best = min(best, t)
        return best

    def seaward(a, b):
        """The unit normal of the segment a-b that points to the sea: the side whose shore is nearer. A probe
        at some fixed distance lies inside the land at a shallow bay whatever its length, the shore itself does
        not."""
        tx, ty = b[0] - a[0], b[1] - a[1]
        n = math.hypot(tx, ty) or 1.0
        nx, ny = -ty / n, tx / n
        mx, my = (a[0] + b[0]) * 0.5, (a[1] + b[1]) * 0.5
        if centre is not None:
            return (nx, ny) if nx * (mx - centre[0]) + ny * (my - centre[1]) >= 0.0 else (-nx, -ny)
        fwd, back = hit_distance((mx, my), (nx, ny)), hit_distance((mx, my), (-nx, -ny))
        # a road seaward of the old shore (one already running along the water) has the land on its near side,
        # so the rule turns around there
        if not inside(MAINLAND_HAND, (mx, my)):
            return (nx, ny) if fwd >= back else (-nx, -ny)
        return (nx, ny) if fwd <= back else (-nx, -ny)

    out = []
    for k, p in enumerate(line):
        n1 = seaward(line[k - 1], p) if k > 0 else seaward(p, line[min(k + 1, len(line) - 1)])
        n2 = seaward(p, line[min(k + 1, len(line) - 1)]) if k < len(line) - 1 else n1
        # the corner joins the two offset lines (miter) instead of pushing the vertex out on the average
        # normal, which folds the shore across the road at the sharp turns of a coastal route
        mx, my = n1[0] + n2[0], n1[1] + n2[1]
        m = math.hypot(mx, my)
        if m < 1e-6:
            mx, my, scale = n1[0], n1[1], 1.0
        else:
            mx, my = mx / m, my / m
            scale = min(2.0, 1.0 / max(mx * n1[0] + my * n1[1], 0.5))
        out.append([round(p[0] + mx * offset * scale, 3), round(p[1] + my * offset * scale, 3)])
    if reverse:
        out.reverse()
    return out


# Land, as closed polygons in sketch units; everything outside them is sea. 104.21: the mainland's north, east
# and south shores follow their roads as bays, so the coastal roads run beside the water. 105.1: every coastal
# road has its bay now (the north coast, both long islands, the pine island), the harbour towns sit at a cove,
# and the mainland is an island of its own instead of running into the map's rim
ISLA_LUNGA_CENTRE = (23.9, 12.6)
PINI_CENTRE = (24.9, 23.6)
LAND = {
    "mainland": [
        # the west and north shores, clear of the passes; Monte Serra falls to the sea at the shore's 35 %
        [0.9, 27.2], [0.6, 22.0], [1.0, 17.0], [0.6, 12.0], [0.8, 6.0], [1.4, 3.0], [3.0, 2.4], [5.0, 2.8],
        [6.8, 3.6], [8.4, 4.2], [9.6, 4.0], [10.5, 3.2], [11.3, 2.2], [11.8, 1.2], [12.2, 0.4], [12.95, 0.3],
        *bay_shore(EDGES["capo"][3], 0.97, 0.15, reverse=True),
        # Calafonda's cove, then the north coast along its road
        [11.4, 4.9], [12.0, 5.25],
        *bay_shore(EDGES["nord2"][3], 0.95, 0.06, reverse=True),
        *bay_shore(EDGES["nord1"][3], 0.9, 0.2, reverse=True),
        # Portavela's harbour front
        [16.5, 12.5], [16.6, 13.2],
        # the Lido runs at the water from Portavela to Marina Serena
        *bay_shore(EDGES["lido"][3], 0.05, 0.92),
        # Marina Serena's cove: the lagoon bridges land at the quay
        [14.95, 24.75], [14.85, 25.2], [14.6, 25.45], [14.2, 25.75], [13.95, 26.3],
        # starts past Marina Serena: a bay cut through the town's levelled flat puts half of it into the sea
        *bay_shore(EDGES["saline"][3], 0.25, 0.96),
        # the south shore under the hinterland
        [12.0, 29.9], [10.6, 27.6], [9.0, 27.2], [7.0, 28.2], [4.5, 28.8], [2.4, 28.6],
    ],
    "isola_lunga": [
        # Porto Isola on the northern tip, the Ponte Sospeso abutment on the southern one
        [24.05, 6.95],
        *bay_shore(EDGES["ost"][3], 0.02, 0.98, centre=ISLA_LUNGA_CENTRE),
        [23.85, 18.8],
        *bay_shore(EDGES["westsud"][3], 0.97, 0.04, reverse=True, centre=ISLA_LUNGA_CENTRE),
        [21.15, 12.8],
        *bay_shore(EDGES["west"][3], 0.04, 0.96, centre=ISLA_LUNGA_CENTRE),
    ],
    "isola_pini": [
        [24.45, 21.05],
        *bay_shore(EDGES["piniost"][3], 0.03, 0.97, centre=PINI_CENTRE),
        [22.85, 24.15], [22.8, 23.5], [23.3, 22.6], [23.9, 21.5],
    ],
    "faro": [[26, 4.8], [27, 3.2], [28.4, 1.6], [29.2, 2.2], [28.6, 3.8], [27.2, 5]],
}
# Two islets the lagoon bridges hop over: centre, radius x, radius y, sketch units
ISLETS = [(20.8, 24.2, 0.7, 0.45), (18.4, 24.6, 0.6, 0.4)]

# Where the villages and harbours stand the ground is levelled: x, y, height in m, radius in sketch units
FLATS = [
    # 105.1: the harbour towns sit just above their quays (they stood at 8 to 22 m, a kilometre from the sea)
    (16, 13, 6.0, 0.9),       # Portavela, the harbour town on its bay
    (11.6, 5.6, 6.0, 0.6),    # Calafonda, the fishing village in its cove
    (14.5, 25, 5.0, 0.7),     # Marina Serena on the lagoon
    (24, 7.2, 5.0, 0.5),      # Porto Isola
    (8, 17, 260.0, 0.6),      # Borgo Serra in the hills
    # 105.1: the lighthouse stands on top of its cliff; the causeway road climbs the rock to it
    (28.2, 2.2, 100.0, 0.5),  # the lighthouse on its rock
    # 104.29: the island landings of the bridges stay low, so a deck crosses the water at a low height and the
    # island roads climb after the abutment (105.1: the Faro causeway lands on the lighthouse rock itself)
    (21.5, 12.8, 6.0, 0.30),   # Ponte Lungo on Isola Lunga — wide enough that the ramp stays under 12 %
    (24.6, 21.5, 6.0, 0.30),   # Ponte Sospeso on Isola dei Pini
    (23.2, 24, 6.0, 0.30),     # Lagunenbrücken on the lagoon shore
    # 125.2: the level ground of the salt pans beside the Strada delle Saline. Several overlapping flats, because
    # one alone is only level in its very middle (the hill behind falls towards the sea at 11 %)
    (13.24, 27.965, 4.0, 0.42),
    (13.21, 28.08, 4.0, 0.42),
    (13.18, 28.195, 4.0, 0.42),
]
# 125.2: the salt pans themselves: middle of the grid, 107 m inland of the road, and the direction of its rows (along the road)
SALT_PANS = ((13.21, 28.08), (-0.4, 1.4))

PLACES = [
    ("Portavela", "town", 16, 13),
    ("Calafonda", "village", 11.6, 5.6),
    ("Marina Serena", "harbour", 14.5, 25),
    ("Porto Isola", "harbour", 24, 7.2),
    ("Borgo Serra", "village", 8, 17),
    ("Faro", "lighthouse", 28, 2.5),
    ("Capo Nord", "cape", 12.8, 0.8),
    ("Capo Sud", "cape", 12.4, 29.4),
    ("Passo Serra", "pass", 5.8, 12.4),
    ("Monte Serra", "summit", 2.4, 8.8),
]

# Shore sections: kind decides sand, pebble, lava or cliff in the terrain; sketch polyline along the shore.
# 104.21: the three coastal bays carry their beach on the new shore. 105.1: the holiday coast — sand along every
# coastal road; the cliffs only stand at the two capes, Capo Nord and the lighthouse rock
BEACHES = [
    ("Lido Lungo", "sand", bay_shore(EDGES["lido"][3], 0.14, 0.74)),
    ("Spiaggia Serena", "sand", bay_shore(EDGES["saline"][3], 0.27, 0.58)),
    ("Spiaggia delle Saline", "sand", bay_shore(EDGES["saline"][3], 0.62, 0.94)),
    ("Cala Bianca", "shingle", bay_shore(EDGES["capo"][3], 0.42, 0.82)),
    ("Spiaggia del Nord", "sand", bay_shore(EDGES["nord2"][3], 0.1, 0.9)),
    # 105.1: from 0.18, where the cape's shore starts; from 0.02 it ran through Calafonda, 540 m inland, and
    # lifted the land around the village 50 m above its quay
    ("Scogliera del Capo", "cliff", bay_shore(EDGES["capo"][3], 0.18, 0.4)),
    ("Scogliera del Faro", "cliff", bay_shore(EDGES["capo"][3], 0.84, 0.99)),
    ("Spiaggia Ovest", "sand", bay_shore(EDGES["west"][3], 0.08, 0.92, centre=ISLA_LUNGA_CENTRE)),
    ("Costa dei Surfisti", "sand", bay_shore(EDGES["ost"][3], 0.05, 0.95, centre=ISLA_LUNGA_CENTRE)),
    ("Pineta", "sand", bay_shore(EDGES["westsud"][3], 0.1, 0.9, centre=ISLA_LUNGA_CENTRE)),
    ("Dune di Pini", "sand", bay_shore(EDGES["piniost"][3], 0.06, 0.94, centre=PINI_CENTRE)),
    ("Spiaggia Nera", "lava", [[28.5, 3.9], [27.3, 4.9]]),
    ("Scogliera della Lanterna", "cliff", [[28.5, 1.7], [29.15, 2.25], [28.75, 3.4]]),
]

# 125.1: what the beach life of a section looks like; without an entry it is a lido (WLBeachProps)
BEACH_STYLES = {"Costa dei Surfisti": "surf"}

# 125.1: no road of the island runs straight any more. Every corner is rounded with BEND_R_M and the line swings
# sideways by two sines, (metres, wavelength in m), fading in over SWING_FADE_M behind both nodes. The Pineta runs
# too close to the water for the full swing
BEND_R_M = 150.0
SWING = ((10.0, 470.0), (16.0, 1310.0))
SWING_FADE_M = 250.0
SWING_FACTOR = {"westsud": 0.5}
# 125.1: hairpins instead of the steepest straights: from m, turns, width of the group in m, advance per turn in m
HAIRPINS = {"monte": (2900.0, 10, 170.0, 130.0), "pass1": (7900.0, 6, 170.0, 130.0), "pass2": (2700.0, 6, 170.0, 130.0)}
HAIRPIN_R_M = 14.0
HAIRPIN_ENTRY_R_M = 30.0  # the bend that leads into and out of a group
HAIRPIN_LEAD_M = 70.0     # and the straight before it that the bend may use

# 125.1: the best times of the straight roads do not compare with the new ones (WLRoadNetwork.h, Revision)
REVISION = 2

# The twelve routes: the edges in riding order; the script works out the direction of each one
ROUTES = [
    ("fondo", "Gran Fondo", "loop", [16, 13], [16, 13],
     ["nord1", "nord2", "pass1", "pass2", "sud2", "sud1", "laguna", "piniost", "sospeso", "ost", "faro", "faro",
      "west", "ponte"]),
    ("drei", "Drei Brücken", "loop", [16, 13], [16, 13],
     ["ponte", "westsud", "sospeso", "piniwest", "laguna", "lido"]),
    ("haefen", "Vier Häfen", "open", [11.6, 5.6], [24, 7.2],
     ["nord2", "nord1", "lido", "laguna", "piniwest", "sospeso", "ost"]),
    ("sprint", "Promenaden-Sprint", "open", [11.6, 5.6], [14.5, 25], ["nord2", "nord1", "lido"]),
    ("kom", "Passo Serra", "open", [16, 13], [11.6, 5.6], ["tal", "pass2", "pass1"]),
    ("monte", "Monte Serra", "open", [16, 13], [2.4, 8.8], ["nord1", "vigne", "monte"]),
    ("huegel", "Hügelacht", "loop", [16, 13], [16, 13],
     ["nord1", "vigne", "pass2", "tal", "nord1", "nord2", "pass1", "vigne", "nord1"]),
    ("scogliere", "Scogliere", "open", [16, 13], [12.8, 0.8], ["nord1", "nord2", "capo"]),
    ("saline", "Salz und Sand", "open", [16, 13], [12.4, 29.4], ["lido", "sud1", "saline"]),
    ("hop", "Inselhüpfen", "open", [16, 13], [28, 2.5], ["ponte", "westsud", "ost", "faro"]),
    ("acht", "Inselacht", "loop", [23.8, 18.5], [23.8, 18.5],
     ["sospeso", "piniost", "piniwest", "sospeso", "westsud", "west", "ost"]),
    ("lagune", "Lagunen-Lasso", "loop", [14.5, 25], [14.5, 25], ["laguna", "piniost", "piniwest", "laguna"]),
]

# Timed segments on the network: name, edge, from m, to m, sprint or climb
SEGMENTS = [
    ("Ponte Lungo", "ponte", 250.0, 4250.0, "sprint"),
    ("Lido-Sprint", "lido", 800.0, 6800.0, "sprint"),
    ("Passo Serra KOM", "pass1", 1000.0, None, "climb"),
    ("Monte Serra KOM", "monte", 500.0, None, "climb"),
]


def metres(p):
    """Sketch grid to world metres, centred on the origin (the game's origin is the middle of the map)."""
    return (p[0] - SKETCH_M * 0.5) * SCALE, (p[1] - SKETCH_M * 0.5) * SCALE


def to_sketch(p):
    """World metres back to the sketch grid, for the land checks."""
    return p[0] / SCALE + SKETCH_M * 0.5, p[1] / SCALE + SKETCH_M * 0.5


def node_id(p):
    """ponytail: the id is the sketch-grid position rounded to 1 cm (13 m in the world); nodes nearer than
    that would merge, which the endpoint check in the selftest catches. Switch to explicit node names when
    a junction ever needs two nodes that close."""
    return "%g_%g" % (round(p[0], 2), round(p[1], 2))


def on_land(p, land):
    if any(inside(poly, p) for poly in land.values()):
        return True
    return any(((p[0] - cx) / rx) ** 2 + ((p[1] - cy) / ry) ** 2 <= 1.0 for cx, cy, rx, ry in ISLETS)


def shore_distance(p):
    """Metres from a sketch point to the nearest shore outline: the coast, the islands and the islets."""
    best = float("inf")
    for poly in LAND.values():
        for i in range(len(poly)):
            x1, y1 = poly[i]
            x2, y2 = poly[(i + 1) % len(poly)]
            dx, dy = x2 - x1, y2 - y1
            t = max(0.0, min(1.0, ((p[0] - x1) * dx + (p[1] - y1) * dy) / (dx * dx + dy * dy)))
            best = min(best, math.dist(p, (x1 + dx * t, y1 + dy * t)))
    for cx, cy, rx, ry in ISLETS:
        r = math.hypot(p[0] - cx, p[1] - cy) - 0.5 * (rx + ry)
        best = min(best, max(r, 0.0))
    return best * SCALE


def cliff_weight(p):
    """104.25: how much of a cliff this coast is, 1 near a cliff section and 0 near a beach, blended over
    240 m so the land does not step 55 m at a section boundary. Mirrors WLCliffSectionWeight in
    WLRoadNetwork.h; the plateau ends 600 to 1200 m inland and leaves the hills alone. 105.1: it also ends
    600 to 1200 m from the nearest cliff section, so the new west and north shores of the mainland are beach."""
    x, y = metres(p)
    cliff, beach = float("inf"), float("inf")
    for _, kind, pts in BEACHES:
        for a, b in zip(pts, pts[1:]):
            (ax, ay), (bx, by) = metres(a), metres(b)
            dx, dy = bx - ax, by - ay
            t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / max(dx * dx + dy * dy, 1e-9)))
            d = math.hypot(x - (ax + dx * t), y - (ay + dy * t))
            if kind == "cliff":
                cliff = min(cliff, d)
            else:
                beach = min(beach, d)
    if cliff == float("inf"):
        return 0.0
    w = 1.0 if beach == float("inf") else max(0.0, min(1.0, 0.5 + (beach - cliff) / 240.0))
    if w <= 0.0:
        return 0.0
    reach = max(0.0, min(1.0, 1.0 - max(0.0, cliff - 600.0) / 600.0))
    if reach <= 0.0:
        return 0.0
    inland = shore_distance(p)
    return w * reach * max(0.0, min(1.0, 1.0 - max(0.0, inland - 600.0) / 600.0))


def terrain(p):
    """The coarse ground height under the road, in metres: land base plus a few smooth hills. The hills fade
    out towards the shore, so a harbour sits at the water; a cliff shore lifts the land instead (104.25), so
    the coastal roads run on top of it. Flats come last and keep the towns level."""
    if not on_land(p, LAND):
        return SEA_M
    z = BASE_M
    cliff = cliff_weight(p)
    if cliff > 0.0:
        f = min(1.0, max(0.0, shore_distance(p) / CLIFF_FADE_M))
        z += CLIFF_LIFT_M * cliff * f * f * (3.0 - 2.0 * f)
    f = min(1.0, max(0.0, (shore_distance(p) - 50.0) / 500.0))
    f = f * f * (3.0 - 2.0 * f)
    # the tallest hill wins rather than the hills adding up: a pass stays at its own height instead of
    # turning into the sum of the summit and the pass next to it
    crest = 0.0
    for hx, hy, peak, sigma in HILLS:
        d2 = (p[0] - hx) ** 2 + (p[1] - hy) ** 2
        crest = max(crest, peak * math.exp(-d2 / (2.0 * sigma * sigma)))
    z += crest * f
    for fx, fy, flat, radius in FLATS:
        w = 1.0 - min(1.0, math.dist(p, (fx, fy)) / radius)
        w = w * w * (3.0 - 2.0 * w)
        z = z + (flat - z) * w
    return z


def dense(pts, d=2.0):
    """The polyline with a point at least every `d` metres; the corners stay."""
    out = []
    for a, b in zip(pts, pts[1:]):
        n = max(1, round(math.dist(a, b) / d))
        out += [(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n) for i in range(n)]
    return out + [pts[-1]]


def fillet(pts, radius):
    """Rounds the corners of a polyline: an arc of radius(index of the corner), at most 0.4 of the shorter leg."""
    out = [pts[0]]
    for i, (a, q, c) in enumerate(zip(pts, pts[1:], pts[2:]), 1):
        la, lc = math.dist(a, q), math.dist(q, c)
        u = ((a[0] - q[0]) / la, (a[1] - q[1]) / la)
        v = ((c[0] - q[0]) / lc, (c[1] - q[1]) / lc)
        turn = math.pi - math.acos(max(-1.0, min(1.0, u[0] * v[0] + u[1] * v[1])))
        if turn < math.radians(1.0):
            out.append(q)
            continue
        half = math.tan(turn * 0.5)
        t = min(radius(i) * half, 0.4 * la, 0.4 * lc)
        r = t / half
        bx, by = u[0] + v[0], u[1] + v[1]
        d = r / math.cos(turn * 0.5) / math.hypot(bx, by)
        cx, cy = q[0] + bx * d, q[1] + by * d
        a0 = math.atan2(q[1] + u[1] * t - cy, q[0] + u[0] * t - cx)
        a1 = math.atan2(q[1] + v[1] * t - cy, q[0] + v[0] * t - cx)
        da = (a1 - a0 + math.pi) % (2.0 * math.pi) - math.pi
        n = max(2, int(abs(da) * r / 2.0))
        out += [(cx + r * math.cos(a0 + da * k / n), cy + r * math.sin(a0 + da * k / n)) for k in range(n + 1)]
    return out + [pts[-1]]


def swing(line, key):
    """125.1: shifts the line sideways by the two sines of SWING; the phase comes from the edge id."""
    s = distances(line)
    phase = sum(map(ord, key)) % 7 / 7.0 * math.tau
    factor = SWING_FACTOR.get(key, 1.0)
    out = []
    for i, p in enumerate(line):
        a, b = line[max(0, i - 1)], line[min(len(line) - 1, i + 1)]
        tx, ty = b[0] - a[0], b[1] - a[1]
        n = math.hypot(tx, ty)
        f = min(1.0, min(s[i], s[-1] - s[i]) / SWING_FADE_M)
        f = factor * f * f * (3.0 - 2.0 * f)
        o = f * sum(m * math.sin(math.tau * s[i] / wave + phase * (k + 1)) for k, (m, wave) in enumerate(SWING))
        out.append((p[0] - ty / n * o, p[1] + tx / n * o))
    return out


def hairpins(line, start_m, turns, width, advance):
    """125.1: replaces turns * advance metres of the line from start_m on with a zigzag of that many hairpins:
    two corners per turn, so each one is a U; the first and the last corner lead in and out of the group."""
    s = distances(line)
    at = [next(i for i, x in enumerate(s) if x >= m) for m in
          (start_m - HAIRPIN_LEAD_M, start_m, start_m + turns * advance, start_m + turns * advance + HAIRPIN_LEAD_M)]
    a, b = line[at[1]], line[at[2]]
    length = math.dist(a, b)
    tx, ty = (b[0] - a[0]) / length, (b[1] - a[1]) / length
    pts = [line[at[0]], a]
    for k in range(turns):
        side = width * (0.5 if k % 2 else -0.5)
        for along in ((k + 0.5) * length / turns - HAIRPIN_R_M, (k + 0.5) * length / turns + HAIRPIN_R_M):
            pts.append((a[0] + tx * along - ty * side, a[1] + ty * along + tx * side))
    pts += [b, line[at[3]]]
    last = len(pts) - 2
    return line[:at[0]] + dense(fillet(pts, lambda i: HAIRPIN_ENTRY_R_M if i in (1, last) else HAIRPIN_R_M)) \
        + line[at[3] + 1:]


def road_line(key):
    """The built line of an edge: bridges run from corner to corner, every other road with its bends."""
    pts = [metres(p) for p in EDGES[key][3]]
    if EDGES[key][2]:
        return resample(pts)
    line = swing(dense(fillet(pts, lambda i: BEND_R_M)), key)
    if key in HAIRPINS:
        line = hairpins(line, *HAIRPINS[key])
    return resample(line)


def resample(pts, step=STEP_M):
    """The polyline (metres) as points every `step` metres along it; the last point is the exact end."""
    seg = [math.dist(a, b) for a, b in zip(pts, pts[1:])]
    total = sum(seg)
    out = [pts[0]]
    k, at = 1, 0.0          # k-th multiple of step, arclength of pts[i]
    i = 0
    while k * step < total:
        while at + seg[i] < k * step:
            at += seg[i]
            i += 1
        f = (k * step - at) / seg[i]
        out.append((pts[i][0] + (pts[i + 1][0] - pts[i][0]) * f,
                    pts[i][1] + (pts[i + 1][1] - pts[i][1]) * f))
        k += 1
    # a last pair shorter than 2 m would read as a steep jump once the heights are rounded
    if total - (k - 1) * step < 2.0 and len(out) > 1:
        out.pop()
    out.append(pts[-1])
    return out


def distances(pts):
    s = [0.0]
    for a, b in zip(pts, pts[1:]):
        s.append(s[-1] + math.dist(a, b))
    return s


def steepest(pts, window=5.0):
    """The steepest grade over 5 m windows, the way Scripts/check_placement.py measures a built road, and
    over neighbouring pairs, so a single steep pitch between two samples cannot hide."""
    s = distances(pts)
    n = len(pts)
    worst = max((abs(b[2] - a[2]) / max(math.dist(a[:2], b[:2]), 1e-6) for a, b in zip(pts, pts[1:])),
                default=0.0)
    j = 1
    for i in range(n):
        while j < n and s[j] - s[i] < window:
            j += 1
        if j >= n:
            break
        f = (window - (s[j - 1] - s[i])) / max(s[j] - s[j - 1], 1e-6) if j > i + 1 else \
            window / max(s[j] - s[i], 1e-6)
        z = pts[j - 1][2] + (pts[j][2] - pts[j - 1][2]) * min(max(f, 0.0), 1.0)
        worst = max(worst, abs(z - pts[i][2]) / window)
    return worst


def limit_profile(target, s, z0, z1, grade=MAX_GRADE - 0.01 / STEP_M):
    """Height along the line: the target where it can be reached without breaking the grade, the
    closest reachable height otherwise. Both ends are pinned, so the line meets its neighbours."""
    n = len(s)
    total = s[-1]
    if abs(z1 - z0) > MAX_GRADE * total:
        raise SystemExit("edge ends %.1f m apart over %.0f m: no profile at %.0f %%"
                         % (z1 - z0, total, 100.0 * MAX_GRADE))
    out = []
    for i in range(n):
        lo = max(z0 - grade * s[i], z1 - grade * (total - s[i]))
        hi = min(z0 + grade * s[i], z1 + grade * (total - s[i]))
        out.append(min(max(target[i], lo), hi))
    # the band alone still lets a clamped point jump from one cone onto the other; walk the line both ways
    # and hold every pair of neighbouring points to the grade, which the pinned ends make possible
    for _ in range(50):
        moved = 0.0
        for i in range(1, n):
            ds = grade * (s[i] - s[i - 1])
            z = min(max(out[i], out[i - 1] - ds), out[i - 1] + ds)
            moved = max(moved, abs(z - out[i]))
            out[i] = z
        for i in range(n - 2, -1, -1):
            ds = grade * (s[i + 1] - s[i])
            z = min(max(out[i], out[i + 1] - ds), out[i + 1] + ds)
            moved = max(moved, abs(z - out[i]))
            out[i] = z
        if moved < 0.001:
            break
    return out


def relax_nodes(edges):
    """Node heights: start at the terrain, then pull every node into the range its neighbours allow, until it
    settles. Ends of bridge edges keep enough height for the deck, so the profile never dives under the water."""
    links, target = {}, {}
    for key, length in edges.items():
        a, b = node_id(E_START[key]), node_id(E_END[key])
        links.setdefault(a, []).append((b, length))
        links.setdefault(b, []).append((a, length))
        for node, sketch in ((a, E_START[key]), (b, E_END[key])):
            h = terrain(sketch)
            if E_BRIDGE[key]:
                h = max(h, BRIDGE_CLEAR_M)
            target[node] = max(target.get(node, -1e9), h)
    height = dict(target)
    # ponytail: 500 relaxation passes over the 24 nodes; a shortest-path solve if the network ever grows
    for _ in range(500):
        moved = 0.0
        for node, nb in links.items():
            lo = max(height[o] - MAX_GRADE * L for o, L in nb)
            hi = min(height[o] + MAX_GRADE * L for o, L in nb)
            if lo > hi + 1e-6:
                raise SystemExit("node %s: neighbours force %.1f m but allow %.1f m" % (node, lo, hi))
            z = min(max(target[node], lo), hi)
            moved = max(moved, abs(z - height[node]))
            height[node] = z
        if moved < 0.01:
            break
    return height


def bridge_profile(t, clear, kind):
    """Deck height over the water: never below the clearance, with a hump that suits the bridge kind."""
    # 104.29: lower humps — the bridges read as ramps into the sky instead of crossings
    hump = {"suspension": 4.0, "beam": 1.2, "deck": 0.6, "causeway": 0.6}[kind]
    return clear + hump * math.sin(math.pi * t)


def bridge_water(line):
    """104.29: which samples of a bridge edge span water. A bridge edge is a road on its islands and a deck
    over the water between them; only the water part keeps the low profile, the land part follows the ground
    (the C++ ground corridor flattens it). Returns sample flags and the runs [start_m, end_m]."""
    wet = [not on_land(to_sketch(p), LAND) for p in line]
    # the deck dips 20 m inside the water, not at its edge: the last ramp metres stay road on the ground, so
    # the corridor flattens them instead of filling the shallows beside the abutment
    wet = [all(wet[max(0, i - 5):i + 6]) for i in range(len(wet))]
    return wet


def water_ranges(s, wet):
    """The wet samples as [from_m, to_m] runs, dropping runs under 40 m (a slip of water under the abutment)."""
    out, i, n = [], 0, len(wet)
    while i < n:
        if not wet[i]:
            i += 1
            continue
        j = i
        while j + 1 < n and wet[j + 1]:
            j += 1
        if s[j] - s[i] >= 40.0:
            out.append([round(s[i], 1), round(s[j], 1)])
        i = j + 1
    return out


def build():
    edges = {}
    for key, (name, stage, bridge, _) in EDGES.items():
        line = road_line(key)
        s = distances(line)
        edges[key] = dict(id=key, name=name, stage=stage, bridge=bridge, points=line, s=s)

    height = relax_nodes({k: e["s"][-1] for k, e in edges.items()})

    out = []
    for key, e in edges.items():
        line, s = e["points"], e["s"]
        first, last = node_id(EDGES[key][3][0]), node_id(EDGES[key][3][-1])
        z0, z1 = height[first], height[last]
        kind = e["bridge"]
        water = []
        if kind:
            # 104.29: over the water the deck holds the clearance, on land it follows the ground: a deck that
            # kept its 4 m profile while crossing a 50 m headland lay inside the cliff
            wet = bridge_water(line)
            water = water_ranges(s, wet)
            target = [bridge_profile(si / s[-1], BRIDGE_CLEAR_M, kind) if wet[i]
                      else max(terrain(to_sketch(p)), BRIDGE_CLEAR_M) for i, (p, si) in enumerate(zip(line, s))]
            z = limit_profile(target, s, z0, z1)
            z[0], z[-1] = z0, z1
        else:
            target = [max(terrain(to_sketch(p)), BASE_M * 0.5) for p in line]
            z = limit_profile(target, s, z0, z1)
        pts = [[round(p[0], 2), round(p[1], 2), round(zi, 2)] for p, zi in zip(line, z)]
        climb = sum(max(b[2] - a[2], 0.0) for a, b in zip(pts, pts[1:]))
        grade = steepest(pts)
        out.append(dict(id=key, name=e["name"], stage=e["stage"], bridge=kind,
                        surface="sand" if key in SAND_EDGES else "asphalt", from_node=first,
                        to_node=last, length_m=round(s[-1], 1), climb_m=round(climb, 1),
                        max_grade=round(grade, 4), water=water, points=pts))

    by_id = {e["id"]: e for e in out}
    routes = []
    for rid, name, kind, start, end, keys in ROUTES:
        at = node_id(start)
        chain, total, climb = [], 0.0, 0.0
        for key in keys:
            e = by_id[key]
            if e["from_node"] == at:
                chain.append(dict(id=key, reverse=False))
                at = e["to_node"]
            elif e["to_node"] == at:
                chain.append(dict(id=key, reverse=True))
                at = e["from_node"]
            else:
                raise SystemExit("route %s: edge %s does not start at %s" % (rid, key, at))
            total += e["length_m"]
            # 104.15: a reversed edge is climbed the other way round: its descent becomes the route's
            # ascent (Monte Serra rides the 537 m descent of vigne upwards)
            zs = [p[2] for p in e["points"]]
            climb += sum(max(a - b, 0.0) for a, b in zip(zs, zs[1:])) if chain[-1]["reverse"] \
                else sum(max(b - a, 0.0) for a, b in zip(zs, zs[1:]))
        if at != node_id(end):
            raise SystemExit("route %s ends at %s, expected %s" % (rid, at, node_id(end)))
        routes.append(dict(id=rid, name=name, kind=kind, start=node_id(start), end=node_id(end),
                           length_m=round(total, 1), climb_m=round(climb, 1), revision=REVISION, edges=chain))

    segments = []
    for name, key, a, b, kind in SEGMENTS:
        e = by_id[key]
        b = e["length_m"] if b is None else b
        if not 0.0 <= a < b <= e["length_m"]:
            raise SystemExit("segment %s: %.0f to %.0f m on an edge of %.0f m"
                             % (name, a, b, e["length_m"]))
        segments.append(dict(name=name, edge=key, from_m=a, to_m=b, kind=kind, revision=0 if key == "ponte" else REVISION))  # the bridge did not change

    node_table = [(nid, metres(sketch), height[nid])
                  for nid, sketch in ((node_id(E_START[k]), E_START[k]) for k in EDGES)]
    node_table += [(node_id(E_END[k]), metres(E_END[k]), height[node_id(E_END[k])]) for k in EDGES]
    node_table = sorted({nid: (nid, pos, z) for nid, pos, z in node_table}.values())

    return dict(
        world="Coast", version=1, note="island coast design (PLAN 104.2): roads in metres, sea at Z 0",
        step_m=STEP_M, max_grade=MAX_GRADE, sea_m=SEA_M,
        note_step="points every step_m along the edge; the last pair is 4 to 6 m so the edge ends on its node",
        # 104.17: the same hill field TerrainHeight builds the ground from, so the roads do not sit on walls
        base_m=BASE_M,
        # 104.25: the cliff coast lift, read by AWLRoadNetwork.h (WLNetworkGroundCm)
        cliff_lift_m=CLIFF_LIFT_M, cliff_fade_m=CLIFF_FADE_M,
        hills=[dict(x=round(metres((hx, hy))[0], 1), y=round(metres((hx, hy))[1], 1), peak_m=peak,
                    sigma_m=round(sigma * SCALE, 1)) for hx, hy, peak, sigma in HILLS],
        flats=[dict(x=round(metres((fx, fy))[0], 1), y=round(metres((fx, fy))[1], 1), height_m=flat,
                    radius_m=round(radius * SCALE, 1)) for fx, fy, flat, radius in FLATS],
        # 125.2: the grid of the salt pans, read by AWLRoad::AddNetworkSaltPans
        salt_pans=dict(x=round(metres(SALT_PANS[0])[0], 1), y=round(metres(SALT_PANS[0])[1], 1),
                       yaw=round(math.degrees(math.atan2(SALT_PANS[1][1], SALT_PANS[1][0])), 1)),
        land=[dict(name=k, sand=k in SAND_LANDS, points=[[round(metres(p)[0], 1), round(metres(p)[1], 1)] for p in poly])
              for k, poly in LAND.items()],
        islets=[dict(x=round(metres((c[0], c[1]))[0], 1), y=round(metres((c[0], c[1]))[1], 1),
                     rx=round(c[2] * SCALE, 1), ry=round(c[3] * SCALE, 1)) for c in ISLETS],
        nodes=[dict(id=nid, x=round(v[0], 1), y=round(v[1], 1), z=round(z, 2))
               for nid, v, z in node_table],
        places=[dict(name=n, kind=k, x=round(metres((x, y))[0], 1), y=round(metres((x, y))[1], 1),
                     node=node_id((x, y))) for n, k, x, y in PLACES],
        beaches=[dict(name=n, kind=k, **({"style": BEACH_STYLES[n]} if n in BEACH_STYLES else {}), points=[[round(metres(p)[0], 1), round(metres(p)[1], 1)] for p in pts])
                 for n, k, pts in BEACHES],
        edges=out, routes=routes, segments=segments)


def plan_svg(data):
    """Overview of the network as one SVG, roads by stage, routes are listed in the JSON only."""
    import route_plan

    pts = [(p[0], p[1], 0.0) for e in data["edges"] for p in e["points"]]
    x0 = min(p[0] for p in pts) - 200.0
    y0 = min(p[1] for p in pts) - 200.0
    x1 = max(p[0] for p in pts) + 200.0
    y1 = max(p[1] for p in pts) + 200.0
    scale = (route_plan.SIZE - 40) / max(x1 - x0, y1 - y0)
    parts = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" style="background:#fff">'
             % (route_plan.SIZE, route_plan.SIZE)]
    for land in data["land"]:
        pixels = [(20 + (x - x0) * scale, 20 + (y1 - y) * scale) for x, y in land["points"]]
        parts.append('<polygon points="%s" fill="#c9cfa2" stroke="#7d8f6a"/>'
                     % " ".join("%.1f,%.1f" % p for p in pixels))
    for islet in data["islets"]:
        px, py = 20 + (islet["x"] - x0) * scale, 20 + (y1 - islet["y"]) * scale
        parts.append('<ellipse cx="%.1f" cy="%.1f" rx="%.1f" ry="%.1f" fill="#c9cfa2" stroke="#7d8f6a"/>'
                     % (px, py, islet["rx"] * scale, islet["ry"] * scale))
    for e in data["edges"]:
        colour = "#c0392b" if e["bridge"] else ("#1558c8" if e["stage"] == 2 else "#222")
        width = 3.0 if e["bridge"] else 2.0
        pixels = [(20 + (p[0] - x0) * scale, 20 + (y1 - p[1]) * scale) for p in e["points"]]
        parts.append(route_plan.polyline(pixels, colour, width))
    for place in data["places"]:
        px, py = 20 + (place["x"] - x0) * scale, 20 + (y1 - place["y"]) * scale
        parts.append('<circle cx="%.1f" cy="%.1f" r="4" fill="#fff" stroke="#222"/>' % (px, py))
        parts.append('<text x="%.1f" y="%.1f" font-family="sans-serif" font-size="13">%s</text>'
                     % (px + 6, py - 6, place["name"]))
    parts.append('<text x="%d" y="36" font-family="sans-serif" font-size="15" text-anchor="end">'
                 'Coast network, %d km</text>' % (route_plan.SIZE,
                                                  round(sum(e["length_m"] for e in data["edges"]) / 1000.0)))
    parts.append('</svg>')
    return "\n".join(parts)



def straight_sight(line):
    """The median distance to which the road ahead stays within 7 m of the rider's heading, in metres."""
    seen = []
    for i in range(0, len(line) - 2, 25):
        a, b = line[i], line[i + 1]
        n = math.dist(a, b)
        tx, ty = (b[0] - a[0]) / n, (b[1] - a[1]) / n
        j = i + 1
        while j < len(line) and abs((line[j][0] - a[0]) * ty - (line[j][1] - a[1]) * tx) <= 7.0:
            j += 1
        seen.append((j - i) * STEP_M)
    seen.sort()
    return seen[len(seen) // 2]


def radii(line, gap=3):
    """The radius of the circle through every point and the ones `gap` samples before and behind it."""
    out = []
    for a, b, c in zip(line, line[gap:], line[2 * gap:]):
        cross = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        out.append(math.dist(a, b) * math.dist(b, c) * math.dist(a, c) / max(abs(2.0 * cross), 1e-6))
    return out


def test_bends(edges):
    """125.1: bends instead of rulers, hairpins a rider can take, legs with room for a slope between them."""
    for key, e in edges.items():
        if e["bridge"]:
            continue
        line = [p[:2] for p in e["points"]]
        assert straight_sight(line) < 200.0, (key, "straight sight", straight_sight(line))
        s = distances(line)
        first, turns, _, advance = HAIRPINS.get(key, (1e9, 0, 0.0, 0.0))
        i0 = next((i for i, x in enumerate(s) if x >= first - HAIRPIN_LEAD_M - 20.0), len(s))
        i1 = i0
        if turns:
            # the group ends where the line comes back to the old one: the way to there is longer than the advance
            old = swing(dense(fillet([metres(p) for p in EDGES[key][3]], lambda i: BEND_R_M)), key)
            so = distances(old)
            end = old[next(i for i, x in enumerate(so) if x >= first + turns * advance + HAIRPIN_LEAD_M + 20.0)]
            i1 = min(range(len(line)), key=lambda i: math.dist(line[i], end))
        r = radii(line)
        free = [x for i, x in enumerate(r) if not i0 - 6 <= i <= i1]
        assert min(free) >= 100.0, (key, "bend radius", min(free))
        if not turns:
            continue
        group = r[i0 - 6:i1]
        assert min(group) >= 12.0, (key, "hairpin radius", min(group))
        # legs: the middle of one leg to the nearest point of the road that lies more than 120 m of riding away
        mids = [i for i in range(i0, i1) if r[i] > 500.0 and r[i - 12] > 500.0 and r[i + 6] > 500.0]
        near = min(math.dist(line[i], line[j]) for i in mids for j in range(i0, i1) if abs(s[i] - s[j]) > 120.0)
        assert near >= 50.0, (key, "legs", near)
    # no road came nearer to another one than the sketch has it, but near the shared nodes
    keys = list(edges)
    for n, a in enumerate(keys):
        for b in keys[n + 1:]:
            ends = [metres(p) for k in (a, b) for p in (E_START[k], E_END[k])]
            pa = [p for p in edges[a]["points"][::5] if min(math.dist(p[:2], q) for q in ends) > 500.0]
            pb = [p for p in edges[b]["points"][::5] if min(math.dist(p[:2], q) for q in ends) > 500.0]
            if pa and pb:
                gap = min(math.dist(p[:2], q[:2]) for p in pa for q in pb)
                assert gap > 250.0, (a, b, "roads side by side", gap)


def selftest():
    data = build()
    edges = {e["id"]: e for e in data["edges"]}
    test_bends(edges)
    # 125.1: new roads, new best times; the surf beach has its own look
    assert all(x["revision"] == (0 if x.get("edge") == "ponte" else REVISION) for x in data["segments"] + data["routes"])
    assert [b["name"] for b in data["beaches"] if b.get("style") == "surf"] == ["Costa dei Surfisti"]
    # 125.2: the ground of the salt pans (4 x 31 m across, 8 x 46 m along the road) is level enough for a basin, and
    # the road keeps clear of it
    pans = data["salt_pans"]
    c, si = math.cos(math.radians(pans["yaw"])), math.sin(math.radians(pans["yaw"]))
    corners = [[(pans["x"] + c * u * 46.0 - si * v * 31.0, pans["y"] + si * u * 46.0 + c * v * 31.0)
                for v in range(-2, 3)] for u in range(-4, 5)]
    for r0, r1 in zip(corners, corners[1:]):
        for quad in zip(r0, r0[1:], r1, r1[1:]):
            zs = [terrain(to_sketch(p)) for p in quad]
            assert max(zs) - min(zs) <= 0.4, ("salt pan on a slope", quad[0], max(zs) - min(zs))
    gap = min(math.dist(p[:2], q) for p in edges["saline"]["points"] for r in corners for q in r)
    assert gap >= 14.0, ("salt pans at the road", gap)

    # every edge keeps the 4 m step and ends exactly on its node
    for e in data["edges"]:
        gaps = [math.dist(a[:2], b[:2]) for a, b in zip(e["points"], e["points"][1:])]
        assert all(g <= STEP_M + 0.03 for g in gaps[:-1]), (e["id"], max(gaps[:-1]))
        assert gaps[-1] <= 2.0 * STEP_M + 0.03, (e["id"], gaps[-1])  # the last pair ends on the node
        assert e["from_node"] != e["to_node"], e["id"]
        assert e["length_m"] > 100.0, e["id"]
        # the line really starts and ends on its node, and every edge sharing a node agrees on where it is
        for end, sketch in ((e["points"][0], E_START[e["id"]]), (e["points"][-1], E_END[e["id"]])):
            assert math.dist(end[:2], metres(sketch)) < 0.05, (e["id"], end[:2], metres(sketch))

    # no road steeper than the limit, and every land road on land
    for e in data["edges"]:
        assert e["max_grade"] <= MAX_GRADE + 0.002, (e["id"], e["max_grade"])
        if not e["bridge"]:
            assert all(on_land(to_sketch(pt[:2]), LAND) for pt in e["points"]), e["id"]
        else:
            wet = sum(1 for pt in e["points"] if not on_land(to_sketch(pt[:2]), LAND))
            assert wet >= len(e["points"]) * 0.25, (e["id"], wet, len(e["points"]))  # causeways also run on land
            assert min(pt[2] for pt in e["points"]) >= BRIDGE_CLEAR_M - 0.01, e["id"]
            # 104.29: the deck keeps its clearance over the water and follows the ground on land, otherwise
            # a low crossing lies inside the cliff behind its landing
            assert e["water"], (e["id"], "no water under the deck")
            buried = [pt for pt in e["points"] if not on_land(to_sketch(pt[:2]), LAND)
                      and pt[2] < BRIDGE_CLEAR_M - 0.01]
            assert not buried, (e["id"], buried[:3])
            # 105.1: and never stands high over it — the Faro causeway came down a 55 m cliff over open water
            high = max(pt[2] for pt in e["points"] if not on_land(to_sketch(pt[:2]), LAND))
            assert high <= 10.0, (e["id"], "deck over water", high)

    # 104.21: the bays bring the sea beside the coastal roads — the complaint was a green meadow with the
    # coastline a kilometre off. 104.24: the 60 %-within-300-m test alone also passed at 173 m, so the median
    # distance is what proves the shoreline really runs beside the road, and the minimum keeps the water off it
    # 105.1: every coastal road, not only the three bays of 104.21
    for eid in ("capo", "lido", "saline", "nord2", "west", "ost", "westsud", "piniost"):
        ds = sorted(shore_distance(to_sketch(pt[:2])) for pt in edges[eid]["points"])
        assert ds[len(ds) // 2] <= 100.0, (eid, "median", ds[len(ds) // 2])
        assert ds[0] >= 25.0, (eid, "min", ds[0])
    # 105.1: the user found a steppe with the sea out of sight; at least a third of the land roads in sight of it
    near = [shore_distance(to_sketch(pt[:2])) < 300.0 for e in data["edges"] for pt in e["points"][::5]
            if on_land(to_sketch(pt[:2]), LAND)]
    assert sum(near) >= 0.35 * len(near), ("within 300 m of the shore", sum(near) / len(near))

    # the network is one piece
    seen, todo = set(), [data["edges"][0]["from_node"]]
    adj = {}
    for e in data["edges"]:
        adj.setdefault(e["from_node"], []).append(e["to_node"])
        adj.setdefault(e["to_node"], []).append(e["from_node"])
    while todo:
        n = todo.pop()
        if n in seen:
            continue
        seen.add(n)
        todo.extend(adj[n])
    assert len(seen) == len(adj), (len(seen), len(adj))

    # 104.17: the hill field is in the file, measured in metres, and gives the designed summit height
    assert data["base_m"] > 0.0 and len(data["hills"]) == len(HILLS) and len(data["flats"]) == len(FLATS)
    def on_ground(px, py):
        if on_land((px, py), LAND):
            return True
        return any(((px - cx) / rx) ** 2 + ((py - cy) / ry) ** 2 <= 1.0 for cx, cy, rx, ry in ISLETS)

    for hill in data["hills"]:
        sketch = to_sketch((hill["x"], hill["y"]))
        # the lighthouse hill sits on its rock just off the outline, the rest on land
        assert hill["sigma_m"] > 100.0 and (on_ground(*sketch) or shore_distance(sketch) < 300.0), hill["x"]
    peak = max(h["peak_m"] for h in data["hills"])
    assert abs(terrain((HILLS[0][0], HILLS[0][1])) - (BASE_M + peak)) < 1e-6, "the summit must sit on its hill"

    # 104.25: the cliff coasts stand high, the lido keeps its beach at the water. The complaint on
    # 17.12.2026 was a flat green plain with the sea out of sight
    def median_z(eid):
        zs = sorted(pt[2] for pt in edges[eid]["points"])
        return zs[len(zs) // 2]
    # 105.1: only the cape keeps its cliff road; the other coastal roads run just above their beaches
    assert median_z("capo") >= 30.0, ("capo", median_z("capo"))
    for eid in ("lido", "nord2", "west", "ost", "westsud", "piniost", "saline"):
        assert median_z(eid) <= 15.0, (eid, median_z(eid))
    assert data["cliff_lift_m"] == CLIFF_LIFT_M and data["cliff_fade_m"] == CLIFF_FADE_M
    # 105.10: one sand island, its two roads sand tracks; the bridges onto it stay paved
    assert {l["name"] for l in data["land"] if l["sand"]} == SAND_LANDS
    assert {e["id"] for e in edges.values() if e["surface"] == "sand"} == SAND_EDGES
    sand = [LAND[k] for k in SAND_LANDS]
    for eid in SAND_EDGES:
        off = [pt for pt in edges[eid]["points"] if not any(inside(poly, to_sketch(pt[:2])) for poly in sand)]
        assert not off, (eid, "sand track off the sand island", off[:3])
    # 105.1: the harbours sit low at their coves with no cliff lift within 200 m — a trace of the 240 m blend is
    # allowed. The cape's cliff section once ran through Calafonda and stood the village in a 50 m pit; the hills
    # behind the harbours may rise
    for name, kind, x, y in PLACES:
        if kind not in ("town", "village", "harbour") or name == "Borgo Serra":
            continue
        assert terrain((x, y)) <= 8.0, (name, terrain((x, y)))
        for a in range(9):
            q = (x, y) if a == 8 else (x + 0.15 * math.cos(a / 8 * math.tau), y + 0.15 * math.sin(a / 8 * math.tau))
            assert cliff_weight(q) < 0.1, (name, q, cliff_weight(q))
    # 105.1: the new west and north shores of the mainland are beach, far from both cape cliffs
    for p in ((0.8, 12.0), (1.0, 6.0), (3.0, 2.6), (6.8, 3.8), (9.6, 4.2)):
        assert cliff_weight(p) == 0.0, (p, cliff_weight(p))

    # every place stands on a node of the network, so a start there can be found
    nodes = {e["from_node"] for e in data["edges"]} | {e["to_node"] for e in data["edges"]}
    for place in data["places"]:
        assert place["node"] in nodes, (place["name"], place["node"])
    assert len(data["nodes"]) == len(nodes), (len(data["nodes"]), len(nodes))

    # routes: as many as the design says, no route is a single edge, the Gran Fondo long enough for 100 km
    assert len(data["routes"]) == len(ROUTES)
    assert len({r["id"] for r in data["routes"]}) == len(ROUTES)
    fondo = next(r for r in data["routes"] if r["id"] == "fondo")
    assert fondo["length_m"] >= 100000.0, fondo["length_m"]
    for r in data["routes"]:
        assert len(r["edges"]) >= 2, r["id"]
        if r["kind"] == "loop":
            assert r["start"] == r["end"], r["id"]
        else:
            assert r["start"] != r["end"], r["id"]

    # lengths agree with the points, a climb is reported where the line rises
    for e in data["edges"]:
        pts = e["points"]
        length = sum(math.dist(a[:2], b[:2]) for a, b in zip(pts, pts[1:]))
        assert abs(length - e["length_m"]) < 1.0, (e["id"], length, e["length_m"])
        rise = sum(max(b[2] - a[2], 0.0) for a, b in zip(pts, pts[1:]))
        assert abs(rise - e["climb_m"]) < 1.0, (e["id"], rise, e["climb_m"])
        assert e["climb_m"] >= max(p[2] for p in pts) - pts[0][2] - 0.05, (e["id"], e["climb_m"])

    # 104.15: a route's climb counts what the rider climbs, so a reversed edge contributes its descent
    by_id = {e["id"]: e for e in data["edges"]}
    for r in data["routes"]:
        ridden = 0.0
        for re in r["edges"]:
            pts = by_id[re["id"]]["points"]
            zs = [p[2] for p in pts] if not re["reverse"] else [p[2] for p in reversed(pts)]
            ridden += sum(max(b - a, 0.0) for a, b in zip(zs, zs[1:]))
        assert abs(ridden - r["climb_m"]) < 1.0, (r["id"], ridden, r["climb_m"])

    # the committed JSON is what this script builds now; a build that drifted from it would ship stale roads
    if os.path.exists(OUT_JSON):
        with open(OUT_JSON, encoding="utf-8") as f:
            assert json.load(f) == data, "Scripts/coast_network.json is stale, run the script again"

    net = sum(e["length_m"] for e in data["edges"]) / 1000.0
    print("WL coast plan selftest: %d edges, %.1f km net, steepest %.1f %%, %d routes (Gran Fondo %.1f km)"
          % (len(data["edges"]), net, 100.0 * max(e["max_grade"] for e in data["edges"]),
             len(data["routes"]), fondo["length_m"] / 1000.0))


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", default=OUT_JSON)
    parser.add_argument("--svg", default=OUT_SVG)
    args = parser.parse_args(argv)

    data = build()
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(data, f, separators=(",", ":"))
    net = sum(e["length_m"] for e in data["edges"]) / 1000.0
    print("WL coast plan: %s, %d edges, %.1f km, %d routes"
          % (os.path.relpath(args.out, ROOT), len(data["edges"]), net, len(data["routes"])))
    if args.svg:
        os.makedirs(os.path.dirname(args.svg), exist_ok=True)
        with open(args.svg, "w", encoding="utf-8") as f:
            f.write(plan_svg(data))
        print("WL coast plan: %s" % os.path.relpath(args.svg, ROOT))
    for r in data["routes"]:
        print("WL coast plan:   route %-20s %6.2f km  %4.0f Hm  %s"
              % (r["name"], r["length_m"] / 1000.0, r["climb_m"], r["kind"]))
    for e in data["edges"]:
        print("WL coast plan:   %-20s %6.2f km  %4.0f Hm  %4.1f %% max%s"
              % (e["name"], e["length_m"] / 1000.0, e["climb_m"], 100.0 * e["max_grade"],
                 ("  bridge " + e["bridge"]) if e["bridge"] else ""))
    return 0


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        sys.exit(main(sys.argv[1:]))
