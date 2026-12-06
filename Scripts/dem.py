"""76.4 Heights of real mountains from the free Terrarium tiles (Mapzen / AWS Open Data "Terrain Tiles",
https://registry.opendata.aws/terrain-tiles/, no login): 256 x 256 PNG tiles in Web Mercator whose colour is
the height, h = R * 256 + G + B / 256 - 32768 m. At zoom 13 a pixel is about 13 m in the Dolomites.

The Sella map is the real ring 1:1 (Scripts/gpx_route.py: metres east and north of the first GPX point), so
the real mountains around it stand where they are: make_sella_models.build_backdrop cuts SELLA_EXTENT out of
the tiles. Plain Python (zlib only), so it runs inside Blender and in the self-test alike.

  python3 -I Scripts/dem.py --selftest
  python3 -I Scripts/dem.py --fetch       # the tiles under SELLA_EXTENT into RawAssets/DEM (132 tiles)
"""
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

# The origin of the Sella map: the first point of Saved/Sella_Ronda.gpx, and the mean latitude of the track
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


def extent_tiles(extent, zoom=ZOOM):
    """The tiles (x, y) under a map rectangle (x0, x1, y0, y1) in metres."""
    corners = [world_pixel(*map_to_latlon(x, y), zoom=zoom) for x in extent[:2] for y in extent[2:]]
    xs, ys = [c[0] for c in corners], [c[1] for c in corners]
    return [(tx, ty) for tx in range(int(min(xs) // TILE) - 1, int(max(xs) // TILE) + 2)
            for ty in range(int(min(ys) // TILE) - 1, int(max(ys) // TILE) + 2)]


def tile_path(tx, ty, zoom=ZOOM):
    return os.path.join(FOLDER, "%d_%d_%d.png" % (zoom, tx, ty))


class Field:
    """Heights in m at map metres, bilinear between the pixels of the tiles under `extent`. `load` reads a
    tile as rows of heights; the default reads RawAssets/DEM."""

    def __init__(self, extent=SELLA_EXTENT, zoom=ZOOM, load=None):
        self.zoom = zoom
        load = load or (lambda tx, ty: read_tile(tile_path(tx, ty, zoom)))
        self.tiles = {t: load(*t) for t in extent_tiles(extent, zoom)}

    def pixel(self, gx, gy):
        tile = self.tiles[(gx // TILE, gy // TILE)]
        return tile[gy % TILE][gx % TILE]

    def height(self, x, y):
        fx, fy = world_pixel(*map_to_latlon(x, y), zoom=self.zoom)
        fx, fy = fx - 0.5, fy - 0.5  # pixel centres
        x0, y0 = int(math.floor(fx)), int(math.floor(fy))
        tx, ty = fx - x0, fy - y0
        top = self.pixel(x0, y0) * (1 - tx) + self.pixel(x0 + 1, y0) * tx
        bottom = self.pixel(x0, y0 + 1) * (1 - tx) + self.pixel(x0 + 1, y0 + 1) * tx
        return top * (1 - ty) + bottom * ty


def fetch(extent=SELLA_EXTENT, zoom=ZOOM):
    """Downloads the tiles under the extent once (skipped when present)."""
    os.makedirs(FOLDER, exist_ok=True)
    for tx, ty in extent_tiles(extent, zoom):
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
    print("WL dem selftest: PNG filters, Terrarium, tiles, map and field fine, %.1f m per pixel" % per_px)


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    elif "--fetch" in sys.argv:
        fetch()
    else:
        print(__doc__)
