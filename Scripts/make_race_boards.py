"""113.1: draws the race board atlas into RawAssets/Ads/race_boards.png (4096 x 2048, 2 x 4 tiles of 2048 x 512 px).

The boards along the City's race course and the cloth on the crowd barriers of its finish straight show one tile
each: the Wattlands logo and six invented sponsors in navy, orange, white and petrol. M_RaceBoard
(setup_materials.py) picks the tile with the scalars TileX/TileY; import_assets.py imports every PNG in RawAssets/Ads.
The names are world content like the placards' slogans, not UI: German, no T().

Each tile is drawn at the board's aspect (5 x 0.9 m) and stretched to 2048 x 512; on the board it reads undistorted.
Usage:
  python3 -I Scripts/make_race_boards.py              # writes the atlas
  python3 -I Scripts/make_race_boards.py --selftest   # draws in memory and checks it (check.sh)
"""
import colorsys
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_ads import NAVY, ORANGE, line  # noqa: E402  (Pillow check, brand colours, bbox-exact text)
from make_placards import arrow_up, bolt, font, luminance  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Ads", "race_boards.png")
OUT_PASS = os.path.join(ROOT, "RawAssets", "Ads", "pass_boards.png")  # 122
COLS, ROWS = 2, 4           # as RaceBoardCols/RaceBoardRows in WLRoadLife.cpp and RACE_BOARD_UV
TILE_W, TILE_H = 2048, 512
CW, CH = 2048, 369          # the board's aspect, 5 x 0.9 m
WHITE, PETROL = (245, 246, 248), (0, 92, 104)


def logo(d, x, y, r, ink, bg):
    """make_ads.py's logo: a ring like a chainring with the bolt in it."""
    d.ellipse([x - r, y - r, x + r, y + r], fill=ink)
    d.ellipse([x - r * 0.77, y - r * 0.77, x + r * 0.77, y + r * 0.77], fill=bg)
    bolt(d, x, y, r / 110, WHITE if bg != WHITE else ink)


def wheel(d, x, y, r, ink, bg):
    d.ellipse([x - r, y - r, x + r, y + r], outline=ink, width=int(r * 0.2))
    d.ellipse([x - r * 0.16, y - r * 0.16, x + r * 0.16, y + r * 0.16], fill=ink)
    for dx, dy in ((1, 0), (0, 1), (0.7, 0.7), (0.7, -0.7)):
        d.line([x - dx * r * 0.9, y - dy * r * 0.9, x + dx * r * 0.9, y + dy * r * 0.9], fill=ink, width=int(r * 0.07))


def peaks(d, x, y, r, ink, bg):
    d.polygon([(x - r, y + r * 0.7), (x - r * 0.3, y - r * 0.7), (x + r * 0.1, y), (x + r * 0.4, y - r * 0.4),
               (x + r, y + r * 0.7)], fill=ink)


def cup(d, x, y, r, ink, bg):
    d.ellipse([x + r * 0.2, y - r * 0.45, x + r, y + r * 0.35], outline=ink, width=int(r * 0.16))
    d.rounded_rectangle([x - r * 0.8, y - r * 0.6, x + r * 0.6, y + r * 0.6], int(r * 0.3), fill=ink)
    d.rectangle([x - r, y + r * 0.72, x + r * 0.8, y + r * 0.86], fill=ink)


def wind(d, x, y, r, ink, bg):
    for dy, x0, x1 in ((-0.55, -0.6, 1.0), (0.0, -1.0, 0.7), (0.55, -0.3, 1.0)):
        d.rounded_rectangle([x + x0 * r, y + (dy - 0.15) * r, x + x1 * r, y + (dy + 0.15) * r], int(r * 0.15), fill=ink)


def climb(d, x, y, r, ink, bg):
    arrow_up(d, x, y, r, ink)


def flash(d, x, y, r, ink, bg):
    bolt(d, x, y, r / 80, ink)


# (background, ink, accent, brand, second line, symbol) in atlas order, row-major from the top left. All invented
TILES = [
    (NAVY, WHITE, ORANGE, "WATTLANDS", "DAS RENNEN", logo),
    (ORANGE, NAVY, WHITE, "KURBELKRAFT", "ENERGIERIEGEL", flash),
    (WHITE, NAVY, ORANGE, "TRITTFEST", "REIFEN", wheel),
    (PETROL, WHITE, WHITE, "WINDSCHATTEN", "HELME", wind),
    (NAVY, WHITE, WHITE, "STEILHANG", "KAFFEE", cup),
    (WHITE, PETROL, PETROL, "GIPFELBROT", "BÄCKEREI", peaks),
    (ORANGE, WHITE, WHITE, "WATTLANDS", "DAS RENNEN", logo),
    (PETROL, WHITE, ORANGE, "HÖHENMETER", "REISEN", climb),
]


def draw_tile(spec):
    bg, ink, accent, brand, second, symbol = spec
    if bg == ORANGE:
        bg = (205, 44, 0)   # dark enough for white ink (3:1), and red enough not to turn yellow when the sun overexposes it
    img = Image.new("RGB", (CW, CH), bg)
    d = ImageDraw.Draw(img)
    symbol(d, 215, CH / 2, 125, accent, bg)
    # The brand as high as the board and the second line beside it allow, readable from a moving bike
    for size in range(290, 100, -5):
        f, g = font(size), font(int(size * 0.36))
        b, s = d.textbbox((0, 0), brand, font=f), d.textbbox((0, 0), second, font=g)
        x = 400 + b[2] - b[0] + 50
        if x + 45 + s[2] - s[0] <= CW - 80 and b[3] - b[1] <= CH * 0.66:
            break
    line(d, brand, f, 400, (CH - (b[3] - b[1])) / 2, ink)
    d.rectangle([x, CH * 0.24, x + 10, CH * 0.76], fill=accent)
    line(d, second, g, x + 45, (CH - (s[3] - s[1])) / 2, ink)
    return img.resize((TILE_W, TILE_H), Image.LANCZOS)


def atlas():
    out = Image.new("RGB", (TILE_W * COLS, TILE_H * ROWS))
    for i, spec in enumerate(TILES):
        out.paste(draw_tile(spec), ((i % COLS) * TILE_W, (i // COLS) * TILE_H))
    return out


# 122: the prints of the passes, same 2 x 4 layout at a quarter of the size: the stickers of passing riders (clubs and
# mottos, all invented), the banner of the car-free day, the plates of the summit stele and the kilometre stone, the
# cloth of the food stop
PASS_W, PASS_H = 1024, 256
RED, BLUE, GREEN = (168, 28, 30), (24, 62, 130), (18, 92, 62)
STICKERS = ("RSC TALWIND", "VELO 48", "KETTE RECHTS", "BERGZIEGEN", "TEAM GEGENWIND", "2751", "RC SÜDHANG", "NIE WIEDER",
            "KURBEL e.V.", "WADENKRAMPF", "PEDALE 09", "LETZTE KEHRE", "GC MURMEL", "PASSFIEBER", "SCHIEBEN GILT", "KETTENBLATT",
            "RV ALPENTAL", "36 x 32", "WATTLANDS", "NOCH 48", "TOUR 26", "SERPENTINE", "ROLLT", "OBEN BLEIBEN")
PASS_PLATES = (None,
               (RED, WHITE, "SELLA RONDA BIKE DAY", "Vier Pässe ohne Motor"),
               ((58, 60, 62), WHITE, "CIMA COPPI", "Passo dello Stelvio 2751 m"),
               ((58, 60, 62), WHITE, "PRAD km 0", "Stilfser Joch 24,8 km"),
               (BLUE, WHITE, "VERPFLEGUNG", "Brot · Suppe · Tee"),
               None, None, None)


def fitted(d, text, width, height):
    for size in range(300, 8, -2):
        f = font(size)
        b = d.textbbox((0, 0), text, font=f)
        if b[2] - b[0] <= width and b[3] - b[1] <= height:
            return f, b
    raise AssertionError(text)


def draw_stickers():
    img = Image.new("RGB", (PASS_W, PASS_H), (232, 233, 230))
    d = ImageDraw.Draw(img)
    inks = ((NAVY, WHITE), (RED, WHITE), (WHITE, NAVY), (PETROL, WHITE), (BLUE, WHITE), (GREEN, WHITE), ((40, 40, 42), WHITE))
    for i, text in enumerate(STICKERS):
        col, row = i % 8, i // 8
        bg, ink = inks[(i * 3 + row) % len(inks)]
        card = Image.new("RGBA", (112, 62), (0, 0, 0, 0))
        c = ImageDraw.Draw(card)
        shape = c.ellipse if i % 5 == 2 else lambda box, **k: c.rounded_rectangle(box, 9, **k)
        shape([1, 1, 110, 60], fill=bg, outline=ink, width=3)
        f, b = fitted(c, text, 80 if i % 5 == 2 else 94, 30)
        c.text((56 - (b[0] + b[2]) / 2, 31 - (b[1] + b[3]) / 2), text, font=f, fill=ink)
        card = card.rotate((i * 37 % 23) - 11, expand=True, resample=Image.BICUBIC)
        img.paste(card, (26 + col * 122 + (i * 7 % 11) - 5, 14 + row * 76 + (i * 5 % 9) - 4), card)
    return img


def pass_atlas():
    out = Image.new("RGB", (PASS_W * COLS, PASS_H * ROWS), (58, 60, 62))
    for i, spec in enumerate(PASS_PLATES):
        if i == 0:
            tile = draw_stickers()
        elif spec is None:
            continue
        else:
            bg, ink, top, below = spec
            tile = Image.new("RGB", (PASS_W, PASS_H), bg)
            d = ImageDraw.Draw(tile)
            for text, middle, height in ((top, 92, 110), (below, 200, 46)):
                f, b = fitted(d, text, PASS_W - 100, height)
                d.text((PASS_W / 2 - (b[0] + b[2]) / 2, middle - (b[1] + b[3]) / 2), text, font=f, fill=ink)
        out.paste(tile, ((i % COLS) * PASS_W, (i // COLS) * PASS_H))
    return out


def no_yellow(img, name):
    # No yellow (user): hue 40..70 degrees at any real saturation
    for n, c in img.getcolors(img.size[0] * img.size[1]):
        h, s, v = colorsys.rgb_to_hsv(*(k / 255 for k in c))
        assert n < 50 or s < 0.3 or v < 0.3 or not 40 <= h * 360 <= 70, "%s: yellow %s" % (name, c)


def selftest():
    img = atlas()
    assert len(TILES) == COLS * ROWS and img.size == (4096, 2048), (len(TILES), img.size)
    for i, (_, ink, _, brand, _, _) in enumerate(TILES):
        tile = img.crop(((i % COLS) * TILE_W, (i // COLS) * TILE_H, (i % COLS + 1) * TILE_W, (i // COLS + 1) * TILE_H))
        bg = tile.getpixel((0, 0))
        hi, lo = sorted((luminance(bg), luminance(ink)), reverse=True)
        assert (hi + 0.05) / (lo + 0.05) >= 3.0, "%s: contrast %.2f" % (brand, (hi + 0.05) / (lo + 0.05))
        # A plain rim, so mip levels do not bleed print into the neighbour
        for box in ((0, 0, TILE_W, 40), (0, TILE_H - 40, TILE_W, TILE_H), (0, 0, 40, TILE_H), (TILE_W - 40, 0, TILE_W, TILE_H)):
            assert tile.crop(box).getcolors() == [((box[2] - box[0]) * (box[3] - box[1]), bg)], "%s: print at the rim" % brand
        no_yellow(tile, brand)
    passes = pass_atlas()
    assert passes.size == (2048, 1024) and len(PASS_PLATES) == COLS * ROWS and len(STICKERS) == 24, passes.size
    no_yellow(passes, "pass boards")
    print("race boards selftest ok (%d tiles)" % len(TILES))


def main():
    if "--selftest" in sys.argv:
        selftest()  # computes only: the check must not rewrite RawAssets
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    atlas().save(OUT)
    pass_atlas().save(OUT_PASS)
    print(OUT, OUT_PASS)


if __name__ == "__main__":
    main()
