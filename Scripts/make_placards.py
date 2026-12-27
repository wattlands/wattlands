"""96.3: draws the spectators' placard atlas into RawAssets/Ads/placards.png (2048 x 2048, 4 x 4 tiles of 512 px).

Slogans and symbols the crowd holds up to the rider. M_Placard (setup_materials.py) picks one tile per card with
the scalars TileX/TileY; import_assets.py imports every PNG in RawAssets/Ads, so this needs no importer change.
The slogans are world content like the place names on the boards (WLWorldName), not UI: they stay German and do
not go through T()/WLSettings.

Each tile is drawn at the card's aspect (0.62 x 0.44 m, 705 x 500 px) and squeezed to 512 x 512; stretched back
over the card's face it reads undistorted. Symbols are polygons and ellipses, no emoji font.
Usage:
  python3 -I Scripts/make_placards.py              # writes the atlas
  python3 -I Scripts/make_placards.py --selftest   # draws in memory and checks it (check.sh)
"""
import hashlib
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_ads import font as ads_font, line  # noqa: E402  (Pillow check, fallback font, bbox-exact text)
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Ads", "placards.png")
TILE, GRID = 512, 4
CW, CH = 705, 500           # the card's aspect, 0.62 x 0.44 m
MARGIN = 24                 # in the final tile; plain background, so mip levels do not bleed into the neighbour
FIT = 0.88                  # text block at most this share of the card's width and height
# Tall poster faces first: a placard is read from a moving bike
FONTS = ["/System/Library/Fonts/Supplemental/Impact.ttf",
         "/System/Library/Fonts/Supplemental/Arial Narrow Bold.ttf",
         "/System/Library/Fonts/Supplemental/DIN Condensed Bold.ttf"]

BLACK, WHITE = (20, 20, 22), (250, 248, 240)
# 113.1: petrol and sky blue where yellow was (user: no yellow)
PETROL, SKY, RED, BLUE = (0, 92, 104), (120, 190, 235), (214, 30, 36), (24, 72, 170)
ORANGE, GREEN, DGREEN = (252, 110, 10), (60, 190, 70), (20, 120, 50)
RUST = (220, 80, 0)  # orange dark enough for white ink (3:1)


def font(size):
    for path in FONTS:
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    return ads_font(size)


def text_block(draw, lines, box, fill):
    """The lines centred in box (x0, y0, x1, y1), the font shrunk until the block fits FIT of the box."""
    x0, y0, x1, y1 = box
    w, h = (x1 - x0) * FIT, (y1 - y0) * FIT
    for size in range(400, 10, -4):
        f = font(size)
        boxes = [draw.textbbox((0, 0), t, font=f) for t in lines]
        gap = size * 0.12
        bw = max(b[2] - b[0] for b in boxes)
        bh = sum(b[3] - b[1] for b in boxes) + gap * (len(lines) - 1)
        if bw <= w and bh <= h:
            break
    y = (y0 + y1 - bh) / 2
    for t, b in zip(lines, boxes):
        line(draw, t, f, (x0 + x1 - (b[2] - b[0])) / 2, y, fill)
        y += b[3] - b[1] + gap


def heart(draw, cx, cy, r, fill):
    """The classic heart curve, r about its half width."""
    pts = []
    for i in range(120):
        t = math.tau * i / 120
        x = 16 * math.sin(t) ** 3
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        pts.append((cx + x * r / 16, cy - y * r / 16))
    draw.polygon(pts, fill=fill)


def bolt(draw, cx, cy, s, fill):
    """make_ads.py's logo bolt, scaled (s = 1 is its 156 px height)."""
    pts = [(18, -78), (-34, 8), (2, 8), (-14, 78), (42, -12), (4, -12)]
    draw.polygon([(cx + x * s, cy + y * s) for x, y in pts], fill=fill)


def star(draw, cx, cy, r, fill, points=5):
    pts = []
    for i in range(points * 2):
        a = -math.pi / 2 + i * math.pi / points
        rr = r if i % 2 == 0 else r * 0.42
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    draw.polygon(pts, fill=fill)


def arrow_up(draw, cx, cy, s, fill):
    draw.polygon([(cx, cy - s), (cx + s * 0.8, cy - s * 0.15), (cx + s * 0.3, cy - s * 0.15), (cx + s * 0.3, cy + s),
                  (cx - s * 0.3, cy + s), (cx - s * 0.3, cy - s * 0.15), (cx - s * 0.8, cy - s * 0.15)], fill=fill)


def smiley(draw, cx, cy, r, ink):
    draw.ellipse([cx - r, cy - r, cx + r, cy + r], outline=ink, width=int(r * 0.1))
    for ex in (-0.35, 0.35):
        draw.ellipse([cx + (ex - 0.09) * r, cy - 0.45 * r, cx + (ex + 0.09) * r, cy - 0.12 * r], fill=ink)
    draw.arc([cx - 0.58 * r, cy - 0.5 * r, cx + 0.58 * r, cy + 0.6 * r], 20, 160, fill=ink, width=int(r * 0.1))


def chequered(draw, x0, y0, w, h, n, m):
    for i in range(n):
        for j in range(m):
            c = BLACK if (i + j) % 2 == 0 else WHITE
            draw.rectangle([x0 + i * w / n, y0 + j * h / m, x0 + (i + 1) * w / n, y0 + (j + 1) * h / m], fill=c)


def kom(draw):
    """The climber's jersey: red dots on white, all whole and inside the tile's margin (a dot cut at the edge
    reads as a crop error): five staggered rows of six and five."""
    r = 34
    x0, y0 = MARGIN * CW / TILE + r + 2, MARGIN * CH / TILE + r + 2
    dx, dy = (CW - 2 * x0) / 5, (CH - 2 * y0) / 4
    for row in range(5):
        for col in range(6 - row % 2):
            x, y = x0 + (col + 0.5 * (row % 2)) * dx, y0 + row * dy
            draw.ellipse([x - r, y - r, x + r, y + r], fill=RED)


# (background, ink, lines, extra drawing) per tile, in atlas order (row-major from the top left). The tile
# index is what the game hashes into (WLRoadLife: PlacardMats[...] % 16)
def tiles():
    full = (0, 0, CW, CH)
    below = (0, CH * 0.52, CW, CH)  # text under a symbol
    return [
        (PETROL, WHITE, ["ALLEZ!"], None),
        (WHITE, RED, [], lambda d: heart(d, CW / 2, CH / 2 + 5, 200, RED)),
        (BLUE, WHITE, ["HOPP", "HOPP!"], None),
        (RUST, WHITE, ["WATT!"], lambda d: bolt(d, CW / 2, CH * 0.26, 1.35, WHITE), below),
        (RED, WHITE, ["FORZA!"], None),
        (WHITE, RED, [], kom),
        (WHITE, DGREEN, ["BERG!"], lambda d: arrow_up(d, CW / 2, CH * 0.27, 105, GREEN), below),
        (ORANGE, BLACK, ["GIB", "GAS!"], None),
        (BLUE, WHITE, [], lambda d: star(d, CW / 2, CH / 2 + 10, 215, WHITE)),
        (DGREEN, WHITE, ["WEITER", "SO!"], None),
        (SKY, BLACK, [], lambda d: smiley(d, CW / 2, CH / 2, 205, BLACK)),
        (BLACK, ORANGE, ["VAMOS!"], None),
        (WHITE, BLACK, ["KETTE", "RECHTS!"], None),
        (RED, WHITE, ["ATTACKE!"], None),
        (GREEN, BLACK, ["!!!"], None),
        (WHITE, BLACK, ["SPRINT!"], lambda d: chequered(d, CW * 0.18, CH * 0.08, CW * 0.64, CH * 0.4, 8, 4), below),
    ]


def draw_tile(spec):
    bg, ink, lines, extra = spec[:4]
    box = spec[4] if len(spec) > 4 else (0, 0, CW, CH)
    img = Image.new("RGB", (CW, CH), bg)
    d = ImageDraw.Draw(img)
    if extra:
        extra(d)
    if lines:
        text_block(d, lines, box, ink)
    tile = img.resize((TILE, TILE), Image.LANCZOS)
    # The margin in the background colour, exact: the selftest checks it and the mips need it
    frame = ImageDraw.Draw(tile)
    for r in ([0, 0, TILE, MARGIN - 1], [0, TILE - MARGIN, TILE, TILE], [0, 0, MARGIN - 1, TILE],
              [TILE - MARGIN, 0, TILE, TILE]):
        frame.rectangle(r, fill=bg)
    return tile


def atlas():
    out = Image.new("RGB", (TILE * GRID, TILE * GRID))
    for i, spec in enumerate(tiles()):
        out.paste(draw_tile(spec), ((i % GRID) * TILE, (i // GRID) * TILE))
    return out


def luminance(c):
    def ch(v):
        v /= 255.0
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * ch(c[0]) + 0.7152 * ch(c[1]) + 0.0722 * ch(c[2])


def selftest():
    img = atlas()
    assert img.size == (TILE * GRID, TILE * GRID), img.size
    specs = tiles()
    assert len(specs) == GRID * GRID, len(specs)
    digests = set()
    for i, spec in enumerate(specs):
        tile = img.crop(((i % GRID) * TILE, (i // GRID) * TILE, (i % GRID + 1) * TILE, (i // GRID + 1) * TILE))
        digests.add(hashlib.md5(tile.tobytes()).hexdigest())
        bg = spec[0]
        px = tile.load()
        for k in range(TILE):
            for p in ((k, 0), (k, TILE - 1), (0, k), (TILE - 1, k), (k, MARGIN - 1), (MARGIN - 1, k)):
                assert px[p] == bg, "tile %d: margin pixel %s is %s, not the background %s" % (i, p, px[p], bg)
        # Two colour clusters: the background and the most common colour clearly apart from it
        colours = sorted(tile.getcolors(TILE * TILE), reverse=True)
        ink = next(c for n, c in colours if sum(abs(a - b) for a, b in zip(c, bg)) > 120)
        hi, lo = sorted((luminance(bg), luminance(ink)), reverse=True)
        contrast = (hi + 0.05) / (lo + 0.05)
        assert contrast >= 3.0, "tile %d: contrast %.2f between %s and %s" % (i, contrast, bg, ink)
        # A single text line has to be large: the ink rows of the text are at least 22 % of the tile
        if len(spec[2]) == 1 and len(spec) == 4:
            rows = [y for y in range(TILE) if any(px[x, y] != bg for x in range(0, TILE, 2))]
            cap = (rows[-1] - rows[0] + 1) / TILE
            assert cap >= 0.22, "tile %d (%s): text only %.0f %% of the tile high" % (i, spec[2][0], cap * 100)
    assert len(digests) == GRID * GRID, "only %d distinct tiles" % len(digests)
    print("placards selftest ok (%d tiles)" % len(specs))


def main():
    if "--selftest" in sys.argv:
        selftest()  # computes only: the check must not rewrite RawAssets
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    atlas().save(OUT)
    print(OUT)


if __name__ == "__main__":
    main()
