"""76.4 Heights of real mountains from the free Terrarium tiles (Mapzen / AWS Open Data "Terrain Tiles",
https://registry.opendata.aws/terrain-tiles/, no login): 256 x 256 PNG tiles in Web Mercator whose colour is
the height, h = R * 256 + G + B / 256 - 32768 m. At zoom 13 a pixel is about 13 m in the Dolomites.

The Sella map is the real ring 1:1 (Scripts/gpx_route.py: metres east and north of the first GPX point), so
the real mountains around it stand where they are: make_sella_models.build_backdrop cuts SELLA_EXTENT out of
the tiles. Plain Python (zlib only), so it runs inside Blender and in the self-test alike.

  python3 -I Scripts/dem.py --selftest
  python3 -I Scripts/dem.py --fetch           # the tiles of Sella (132), Stelvio and Alps (36) into RawAssets/DEM
"""
import json
import math
import os
import struct
import sys
import urllib.request
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDER = os.path.join(ROOT, "RawAssets", "DEM")
URL = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/%d/%d/%d.png"
ZOOM = 13
TILE = 256

# The origin of the Sella map and the mean latitude of its track
# that gpx_route.to_local scales the longitude with. Measured against Scripts/sella_route.json: the lap lies
# on the converted track with a mean gap of 12 m (what the cleaning moved), no shift between the two.
SELLA_ORIGIN = (46.458715, 11.7021)
SELLA_MEAN_LAT = 46.50478725508475
M_PER_DEG = 111132.0  # gpx_route.EARTH_M_PER_DEG
# The landscape of the map (x 2 684..15 788 m, y 1 038..12 126 m) and 8 km of real ground around it in map
# metres: the far mountains of the horizon in every direction
SELLA_EXTENT = (2684.0 - 8000.0, 15788.0 + 8000.0, 1038.0 - 8000.0, 12126.0 + 8000.0)
# The near part around the ring, in a finer grid: the landscape and about 1 km beyond it (the Sella group
# stands 1.3 km off the road, the Sassolungo 400 m past the landscape's west edge). Its edges lie on the
# far grid (whole 100 m from SELLA_EXTENT), so both meshes meet on one grid line at the same height and
# the far one sinks just inside it (make_sella_models.build_backdrop)
SELLA_NEAR = (1684.0, 16784.0, 38.0, 13138.0)
EARTH_M = 6378137.0
# 122: the test of the real hillside: 2 km of the Pordoi climb (km 40.5 to 42.5 of the marks) and 450 m round them, the
# relief runs out over the outer 250 m
PORDOI_TEST = (8780.0, 10380.0, 2140.0, 3400.0)
PORDOI_TEST_FADE_M = 250.0

# 120.1: the skyline of the fictional Alps world, the basin of Zermatt (Matterhorn, Dom, Weisshorn round a deep
# valley). ALPS_ORIGIN lies under the middle of the map's landscape, map metres count from there
ALPS_ORIGIN = (46.02, 7.75)
ALPS_EXTENT = (-12000.0, 12000.0, -12000.0, 12000.0)
ALPS_ZOOM = 12  # about 27 m per pixel, enough for an 80 m grid

# 122: the Stelvio map is the recorded pass 1:1 like the Sella: origin and
# mean latitude of that track. The near part is the landscape (route and 1 500 m) and 1 km more, the far one 7 km more
STELVIO_ORIGIN = (46.617859, 10.595232)
STELVIO_MEAN_LAT = 46.55307917813505
STELVIO_NEAR = (-13400.0, 2600.0, -12500.0, 2700.0)
STELVIO_EXTENT = (-20400.0, 9600.0, -19500.0, 9700.0)
# 122: the two worlds on a recorded track: origin, mean latitude, extent, near part, route file
WORLDS = {"sella": (SELLA_ORIGIN, SELLA_MEAN_LAT, SELLA_EXTENT, SELLA_NEAR, "sella_route.json"),
          "stelvio": (STELVIO_ORIGIN, STELVIO_MEAN_LAT, STELVIO_EXTENT, STELVIO_NEAR, "stelvio_route.json")}


def decode_png(data):
    """Width, height, channels and the raw rows of an 8-bit RGB/RGBA PNG, filters undone. The Terrarium
    tiles are plain 8-bit RGB; palette, 16-bit and interlaced files are refused rather than misread."""
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos, idat, header = 8, b"", None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    width, height, depth, colour, _, _, interlace = header
    assert depth == 8 and colour in (2, 6) and interlace == 0, "unsupported PNG %s" % (header,)
    channels = 3 if colour == 2 else 4
    raw = zlib.decompress(idat)
    stride = width * channels
    rows, prev = [], bytearray(stride)
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = prev[i]
            c = prev[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    return width, height, channels, rows


def terrarium(rows, channels):
    """Heights in m of a decoded tile, row by row."""
    return [[r * 256.0 + g + b / 256.0 - 32768.0
             for r, g, b in zip(line[0::channels], line[1::channels], line[2::channels])] for line in rows]


def read_tile(path):
    with open(path, "rb") as f:
        _, _, channels, rows = decode_png(f.read())
    return terrarium(rows, channels)


def world_pixel(lat, lon, zoom=ZOOM):
    """Web Mercator pixel of a point at `zoom` (x east, y south), as floats."""
    n = TILE * 2 ** zoom
    x = (lon + 180.0) / 360.0 * n
    y = (1.0 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2.0 * n
    return x, y


def map_to_latlon(x, y, origin=SELLA_ORIGIN, mean_lat=SELLA_MEAN_LAT):
    """Map metres (x east, y north) back to the GPX latitude and longitude, gpx_route.to_local inverted."""
    return (origin[0] + y / M_PER_DEG,
            origin[1] + x / (M_PER_DEG * math.cos(math.radians(mean_lat))))


def extent_tiles(extent, zoom=ZOOM, origin=SELLA_ORIGIN, mean_lat=SELLA_MEAN_LAT):
    """The tiles (x, y) under a map rectangle (x0, x1, y0, y1) in metres."""
    corners = [world_pixel(*map_to_latlon(x, y, origin, mean_lat), zoom=zoom) for x in extent[:2] for y in extent[2:]]
    xs, ys = [c[0] for c in corners], [c[1] for c in corners]
    return [(tx, ty) for tx in range(int(min(xs) // TILE) - 1, int(max(xs) // TILE) + 2)
            for ty in range(int(min(ys) // TILE) - 1, int(max(ys) // TILE) + 2)]


def tile_path(tx, ty, zoom=ZOOM):
    return os.path.join(FOLDER, "%d_%d_%d.png" % (zoom, tx, ty))


class Field:
    """Heights in m at map metres, bilinear between the pixels of the tiles under `extent`. `load` reads a
    tile as rows of heights; the default reads RawAssets/DEM."""

    def __init__(self, extent=SELLA_EXTENT, zoom=ZOOM, load=None, origin=SELLA_ORIGIN, mean_lat=SELLA_MEAN_LAT):
        self.zoom, self.origin, self.mean_lat = zoom, origin, mean_lat
        load = load or (lambda tx, ty: read_tile(tile_path(tx, ty, zoom)))
        self.tiles = {t: load(*t) for t in extent_tiles(extent, zoom, origin, mean_lat)}

    def pixel(self, gx, gy):
        tile = self.tiles[(gx // TILE, gy // TILE)]
        return tile[gy % TILE][gx % TILE]

    def height(self, x, y):
        fx, fy = world_pixel(*map_to_latlon(x, y, self.origin, self.mean_lat), zoom=self.zoom)
        fx, fy = fx - 0.5, fy - 0.5  # pixel centres
        x0, y0 = int(math.floor(fx)), int(math.floor(fy))
        tx, ty = fx - x0, fy - y0
        top = self.pixel(x0, y0) * (1 - tx) + self.pixel(x0 + 1, y0) * tx
        bottom = self.pixel(x0, y0 + 1) * (1 - tx) + self.pixel(x0 + 1, y0 + 1) * tx
        return top * (1 - ty) + bottom * ty


def alps_field():
    return Field(ALPS_EXTENT, ALPS_ZOOM, origin=ALPS_ORIGIN, mean_lat=ALPS_ORIGIN[0])


def field_of(world):
    origin, mean_lat, extent, _, _ = WORLDS[world]
    return Field(extent, origin=origin, mean_lat=mean_lat)


def route_points(world):
    with open(os.path.join(ROOT, "Scripts", WORLDS[world][4])) as f:
        return json.load(f)["points"]


def route_shift(field, route):
    """The median gap in m between the tiles and the route's own heights (Sella 26.5 m, the GPS reads low)."""
    gaps = sorted(field.height(x, y) - z for x, y, z in route[::10])
    return gaps[len(gaps) // 2]


def relief_grid(world, box=None, step=20.0, field=None, route=None):
    """122: the real ground under a map for AWLRoad::ReliefDm: origin (x, y) in m, columns and the heights row by row
    (y ascending) in decimetres, shifted to the route's heights. `box` (x0, x1, y0, y1) in m, default the landscape."""
    field, route = field or field_of(world), route or route_points(world)
    near = WORLDS[world][3]
    x0, x1, y0, y1 = box or (near[0] + 800.0, near[1] - 800.0, near[2] + 800.0, near[3] - 800.0)
    shift = route_shift(field, route)
    columns, rows = int((x1 - x0) // step) + 1, int((y1 - y0) // step) + 1
    return (x0, y0), columns, [int(round((field.height(x0 + i * step, y0 + j * step) - shift) * 10.0))
                               for j in range(rows) for i in range(columns)]


def fetch(extent=SELLA_EXTENT, zoom=ZOOM, origin=SELLA_ORIGIN, mean_lat=SELLA_MEAN_LAT):
    """Downloads the tiles under the extent once (skipped when present)."""
    os.makedirs(FOLDER, exist_ok=True)
    for tx, ty in extent_tiles(extent, zoom, origin, mean_lat):
        path = tile_path(tx, ty, zoom)
        if os.path.exists(path):
            continue
        req = urllib.request.Request(URL % (zoom, tx, ty), headers={"User-Agent": "Wattlands-fetch/1.0"})
        with urllib.request.urlopen(req, timeout=60) as r:
            data = r.read()
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
        print("WL dem:", os.path.relpath(path, ROOT), len(data) // 1000, "kB")


def png(width, height, rgb_rows, filters):
    """A tiny 8-bit RGB PNG with the given filter byte per row — the encoder half of the self-test."""
    raw = b""
    prev = bytes(width * 3)
    for line, kind in zip(rgb_rows, filters):
        out = bytearray()
        for i, v in enumerate(line):
            a = line[i - 3] if i >= 3 else 0
            b = prev[i]
            c = prev[i - 3] if i >= 3 else 0
            pred = (0, a, b, (a + b) // 2)[kind] if kind < 4 else (
                lambda p: a if abs(p - a) <= abs(p - b) and abs(p - a) <= abs(p - c) else
                b if abs(p - b) <= abs(p - c) else c)(a + b - c)
            out.append((v - pred) & 255)
        raw += bytes([kind]) + bytes(out)
        prev = bytes(line)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def selftest():
    # every filter type round trips, and the colour reads back as the Terrarium height
    rows = [bytes((y * 7 + x * 13 + c * 31) % 256 for x in range(5) for c in range(3)) for y in range(5)]
    w, h, ch, back = decode_png(png(5, 5, rows, (0, 1, 2, 3, 4)))
    assert (w, h, ch) == (5, 5, 3) and [bytes(r) for r in back] == rows, "PNG filters do not round trip"
    one = terrarium([bytearray((128, 0, 0))], 3)[0][0]
    assert one == 0.0, "Terrarium 128/0/0 is sea level, got %s" % one
    assert terrarium([bytearray((140, 63, 128))], 3)[0][0] == 12 * 256 + 63 + 0.5, "Terrarium formula"
    # the tile of a known place: Piz Boè (46.509 N, 11.829 E) lies in tile 4365/2897 at zoom 13 (by hand: y = (1 - asinh(tan 46.509)/pi) / 2 * 8192 = 2897.9)
    x, y = world_pixel(46.509, 11.829)
    assert (int(x // TILE), int(y // TILE)) == (4365, 2897), "tile of Piz Boè %d/%d" % (x // TILE, y // TILE)
    # the map origin is the first GPX point, and a map point converts back to where gpx_route put it
    assert map_to_latlon(0.0, 0.0) == SELLA_ORIGIN, "origin"
    lat, lon = map_to_latlon(1000.0, 2000.0)
    back = ((lon - SELLA_ORIGIN[1]) * M_PER_DEG * math.cos(math.radians(SELLA_MEAN_LAT)),
            (lat - SELLA_ORIGIN[0]) * M_PER_DEG)
    assert abs(back[0] - 1000.0) < 1e-6 and abs(back[1] - 2000.0) < 1e-6, "map round trip %s" % (back,)
    # a field over synthetic tiles: height = world pixel column, so 1 km east rises by the pixels in a km
    field = Field((0.0, 2000.0, 0.0, 1000.0), load=lambda tx, ty: [[float(tx * TILE + i) for i in range(TILE)]
                                                                     for _ in range(TILE)])
    rise = field.height(1000.0, 500.0) - field.height(0.0, 500.0)
    per_px = 2 * math.pi * EARTH_M * math.cos(math.radians(SELLA_MEAN_LAT)) / (TILE * 2 ** ZOOM)
    assert abs(rise - 1000.0 / per_px) < 0.5, "bilinear slope %.3f px per km, expected %.3f" % (rise, 1000.0 / per_px)
    # 120.1: a place of its own: the middle of the Alps extent is its origin, in a tile of the extent
    tiles = extent_tiles(ALPS_EXTENT, ALPS_ZOOM, ALPS_ORIGIN, ALPS_ORIGIN[0])
    x, y = world_pixel(*ALPS_ORIGIN, zoom=ALPS_ZOOM)
    assert (int(x // TILE), int(y // TILE)) in tiles and len(tiles) <= 42, "%d Alps tiles" % len(tiles)
    # 122: the relief grid of the Stelvio is its field at the grid points, shifted to the route
    class Slope:
        @staticmethod
        def height(x, y):
            return 1000.0 + 0.1 * x + 0.2 * y
    flat = [(x, 0.0, 990.0 + 0.1 * x) for x in range(0, 500)]
    (gx, gy), columns, grid = relief_grid("stelvio", (0.0, 200.0, 40.0, 140.0), 20.0, Slope(), flat)
    assert (gx, gy, columns, len(grid)) == (0.0, 40.0, 11, 66), "relief grid %s" % ((gx, gy, columns, len(grid)),)
    for i, j in ((0, 0), (10, 5), (3, 2)):
        assert grid[j * columns + i] == round((Slope.height(20.0 * i, 40.0 + 20.0 * j) - 10.0) * 10.0), "relief at %d/%d" % (i, j)
    n, e = STELVIO_NEAR, STELVIO_EXTENT
    assert all((n[k] - e[k]) % 100 == 0 for k in range(4)) and e[0] < n[0] and n[1] < e[1], "STELVIO_NEAR off the far grid"
    print("WL dem selftest: PNG filters, Terrarium, tiles, map and field fine, %.1f m per pixel" % per_px)


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    elif "--fetch" in sys.argv:
        fetch()
        fetch(ALPS_EXTENT, ALPS_ZOOM, ALPS_ORIGIN, ALPS_ORIGIN[0])  # 120.1
        fetch(STELVIO_EXTENT, ZOOM, STELVIO_ORIGIN, STELVIO_MEAN_LAT)  # 122
    else:
        print(__doc__)
