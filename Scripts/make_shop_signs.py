"""113.3: draws the shop atlas of the City into RawAssets/Ads/city_shops.png (4096 x 4096).

Everything the street fronts of make_city_buildings.py show that is not the kit's: 16 name signs of invented shops,
8 shop windows with the room behind them, 4 roller shutters (two with invented graffiti), and a row of surfaces for
awnings, frames and roof gear. The layout (TILES) stands in make_city_buildings.py, which needs no Pillow.
import_assets.py imports every PNG in RawAssets/Ads. The names are world content like the placards: German, no T().

Usage:
  python3 -I Scripts/make_shop_signs.py              # writes the atlas
  python3 -I Scripts/make_shop_signs.py --selftest   # draws in memory and checks it (check.sh)
"""
import colorsys
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_ads import font as ads_font, line  # noqa: E402  (Pillow check, bbox-exact text)
from make_city_buildings import SHEET, SHUTTERS, SIGNS, TILES, WINDOWS  # noqa: E402
from make_placards import luminance  # noqa: E402
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Ads", "city_shops.png")
FONTS = "/System/Library/Fonts/Supplemental/"
CREAM, WHITE, INK = (236, 226, 212), (244, 244, 246), (24, 25, 29)

# sign: ground, lettering, name, what it is, typeface. All shops are invented
SHOPS = {
    "baker": ((92, 38, 26), CREAM, "Krustenkranz", "BÄCKEREI", "Baskerville.ttc"),
    "cafe": ((24, 58, 46), CREAM, "Café Leerlauf", "KAFFEE & KUCHEN", "Georgia Bold.ttf"),
    "books": ((28, 38, 74), CREAM, "Kapitel Neun", "BUCHHANDLUNG", "Baskerville.ttc"),
    "flowers": ((226, 232, 226), (24, 84, 58), "Blattgeflüster", "BLUMEN", "Georgia Bold.ttf"),
    "bikes": ((34, 36, 42), (240, 98, 34), "RADSTAND 7", "FAHRRÄDER", "Impact.ttf"),
    "pharmacy": (WHITE, (176, 24, 34), "Quendel-Drogerie", "SEIT 1911", "Georgia Bold.ttf"),
    "market": ((0, 88, 98), WHITE, "TÜTE & KORB", "LEBENSMITTEL", "Impact.ttf"),
    "kiosk": ((26, 30, 64), (120, 214, 228), "SPÄTSCHICHT", "KIOSK", "Impact.ttf"),
    "ice": ((238, 226, 230), (170, 40, 84), "Traubenpost", "WEINHANDLUNG", "Georgia Bold.ttf"),
    "pub": ((22, 46, 34), (224, 206, 184), "Zum Flachen Reifen", "WIRTSHAUS", "Baskerville.ttc"),
    "workshop": ((40, 54, 82), WHITE, "SCHRAUBWERK", "WERKSTATT", "Impact.ttf"),
    "tools": ((58, 60, 64), (232, 120, 60), "NAGEL & MUTTER", "EISENWAREN", "Impact.ttf"),
    "keys": ((46, 48, 54), WHITE, "KLICKKLACK", "SCHLÜSSEL", "Impact.ttf"),
    "hair": ((116, 26, 40), CREAM, "Zweitband", "ANTIQUARIAT", "Georgia Bold.ttf"),
    "records": ((112, 30, 30), WHITE, "RILLE 33", "SCHALLPLATTEN", "Impact.ttf"),
    "snack": ((150, 34, 26), WHITE, "SCHARFE KURVE", "IMBISS", "Impact.ttf"),
}
PAINT = {"green": (28, 62, 48), "navy": (30, 42, 72), "red": (104, 30, 30), "petrol": (14, 78, 86), "charcoal": (46, 48, 52),
         "white": (206, 206, 204), "steel": (38, 40, 44), "zinc": (128, 133, 138), "louver": (150, 154, 158),
         "planks": (104, 78, 60), "stone": (122, 119, 116), "soffit": (62, 58, 56)}
STRIPES = {"stripe_red": (150, 34, 34), "stripe_green": (30, 88, 62), "stripe_navy": (36, 52, 96), "stripe_petrol": (12, 98, 108)}


def face(name, size):
    path = FONTS + name
    return ImageFont.truetype(path, size) if os.path.exists(path) else ads_font(size)


def shade(color, k):
    return tuple(max(0, min(255, int(c * k))) for c in color)


def grain(img, strength, rng, stretch=(1, 1)):
    """Uneven paint: noise of two sizes, so a surface is not one flat number."""
    w, h = img.size
    out = img
    for step in (3, 40):
        small = Image.frombytes("L", (max(2, w // step // stretch[0]), max(2, h // step // stretch[1])),
                                bytes(rng.randrange(256) for _ in range(max(2, w // step // stretch[0]) * max(2, h // step // stretch[1]))))
        noise = small.resize((w, h), Image.BICUBIC).point(lambda v: int(128 + (v - 128) * strength))
        out = ImageChops.overlay(out, Image.merge("RGB", [noise] * 3))
    return out


def sign(name, size):
    ground, ink, title, kind, typeface = SHOPS[name]
    w, h = size
    real = round(h * (5.46 if w == 2048 else 2.42) / 0.51)  # the board's own aspect; stretched to the tile at the end
    img = grain(Image.new("RGB", (real, h), ground), 0.05, random.Random(name))
    d = ImageDraw.Draw(img)
    d.rectangle([12, 12, real - 13, h - 13], outline=ink, width=3)
    for size in range(150, 30, -2):
        big, small = face(typeface, size), face("Arial Bold.ttf", int(size * 0.36))
        a, b = d.textbbox((0, 0), title, font=big), d.textbbox((0, 0), kind, font=small)
        gap = size * 0.55
        long = a[2] - a[0] + gap * 2 + b[2] - b[0]
        stacked = w != 2048
        if stacked and max(a[2] - a[0], b[2] - b[0]) < real - 70 and a[3] - a[1] + b[3] - b[1] + 16 < h - 52:
            break
        if not stacked and long < real - 110 and a[3] - a[1] < h * 0.6:
            break
    if stacked:
        top = (h - (a[3] - a[1] + b[3] - b[1] + 16)) / 2
        line(d, title, big, (real - a[2] + a[0]) / 2, top, ink)
        line(d, kind, small, (real - b[2] + b[0]) / 2, top + a[3] - a[1] + 16, ink)
    else:
        x = (real - long) / 2
        line(d, title, big, x, (h - (a[3] - a[1])) / 2, ink)
        x += a[2] - a[0] + gap
        d.rectangle([x - 3, h * 0.28, x + 2, h * 0.72], fill=ink)
        line(d, kind, small, x + gap, (h - (b[3] - b[1])) / 2, ink)
    return img.resize((w, h), Image.LANCZOS)


GOODS = {
    "baker": [(150, 88, 48), (124, 66, 36), (172, 108, 66), (96, 52, 32)],
    "cafe": [(214, 210, 204), (120, 62, 44), (60, 92, 84), (170, 130, 110)],
    "books": [(130, 36, 36), (32, 58, 98), (36, 88, 70), (198, 186, 172), (86, 46, 84), (188, 92, 52)],
    "flowers": [(204, 54, 92), (232, 224, 232), (132, 66, 150), (222, 98, 66), (170, 30, 48)],
    "bikes": [(190, 48, 36), (36, 92, 130), (220, 220, 222), (30, 110, 92)],
    "market": [(178, 44, 38), (48, 118, 58), (214, 104, 40), (210, 210, 214), (36, 84, 136), (120, 44, 96)],
    "bar": [(42, 96, 62), (110, 52, 30), (176, 190, 196), (140, 34, 36), (60, 110, 130)],
    "tools": [(166, 54, 38), (120, 126, 132), (48, 72, 104), (206, 206, 208), (70, 74, 78)],
}
ROOM = {"baker": (122, 84, 66), "cafe": (92, 72, 62), "books": (88, 70, 60), "flowers": (96, 116, 104), "bikes": (118, 122, 128),
        "market": (148, 154, 156), "bar": (66, 58, 64), "tools": (92, 96, 100)}


def item(d, kind, x, base, w, h, color, rng):
    """One thing on a shelf, standing on base."""
    if kind == "books":
        d.rectangle([x, base - h, x + w, base], fill=color)
        d.rectangle([x + 2, base - h * 0.8, x + w - 2, base - h * 0.7], fill=shade(color, 1.5))
    elif kind == "baker":
        d.rounded_rectangle([x, base - h * 0.55, x + w, base], int(h * 0.25), fill=color)
        for k in range(1, 4):
            d.line([x + w * k / 4 - 4, base - h * 0.45, x + w * k / 4 + 4, base - h * 0.2], fill=shade(color, 1.35), width=3)
    elif kind == "bar":
        d.rounded_rectangle([x, base - h * 0.62, x + w, base], 4, fill=color)
        d.rectangle([x + w * 0.35, base - h, x + w * 0.65, base - h * 0.5], fill=color)
        d.rectangle([x + 2, base - h * 0.45, x + w - 2, base - h * 0.18], fill=(212, 206, 200))
    else:
        d.rounded_rectangle([x, base - h, x + w, base], 5, fill=color)
        d.rectangle([x + 3, base - h * 0.66, x + w - 3, base - h * 0.36], fill=shade(color, 1.45 if sum(color) < 420 else 0.6))


def shelves(d, kind, x0, x1, y0, y1, rows, rng):
    d.rectangle([x0, y0, x1, y1], fill=shade(ROOM[kind], 0.42))
    step = (y1 - y0) / rows
    for r in range(rows):
        base = y0 + step * (r + 1) - 8
        x = x0 + 8
        while x < x1 - 14:
            w = {"books": rng.randint(9, 20), "bar": rng.randint(18, 26), "baker": rng.randint(46, 74)}.get(kind, rng.randint(24, 50))
            if x + w > x1 - 6:
                break
            if rng.random() > 0.08:
                item(d, kind, x, base, w, step * rng.uniform(0.55, 0.84), shade(rng.choice(GOODS[kind]), rng.uniform(0.75, 1.1)), rng)
            x += w + (2 if kind == "books" else rng.randint(5, 12))
        d.rectangle([x0, base, x1, base + 8], fill=shade(ROOM[kind], 0.95))
    for x in (x0, x1):
        d.rectangle([x - 5, y0, x + 5, y1], fill=shade(ROOM[kind], 0.8))


def bicycle(d, x, y, r, color):
    """Side view, wheels of radius r standing on y."""
    hub, other = (x, y - r), (x + 2.75 * r, y - r)
    for cx, cy in (hub, other):
        d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=(22, 22, 24), width=max(4, int(r * 0.09)))
        for k in range(9):
            a = math.tau * k / 18
            d.line([cx - math.cos(a) * r * 0.9, cy - math.sin(a) * r * 0.9, cx + math.cos(a) * r * 0.9, cy + math.sin(a) * r * 0.9],
                   fill=(150, 152, 156), width=1)
    crank, seat, head = (x + 1.2 * r, y - 0.85 * r), (x + 0.85 * r, y - 2.1 * r), (x + 2.35 * r, y - 2.15 * r)
    for a, b in ((hub, crank), (hub, seat), (crank, seat), (crank, head), (seat, head), (head, other)):
        d.line([a, b], fill=color, width=max(5, int(r * 0.12)))
    d.line([(seat[0] + 4, seat[1]), (seat[0] - 0.1 * r, seat[1] - 0.35 * r)], fill=(40, 40, 42), width=6)
    d.rounded_rectangle([seat[0] - 0.4 * r, seat[1] - 0.45 * r, seat[0] + 0.25 * r, seat[1] - 0.32 * r], 5, fill=(24, 24, 26))
    d.line([head, (head[0] - 0.08 * r, head[1] - 0.3 * r), (head[0] + 0.35 * r, head[1] - 0.34 * r), (head[0] + 0.42 * r, head[1] - 0.05 * r)],
           fill=(30, 30, 32), width=7)
    d.ellipse([crank[0] - 0.2 * r, crank[1] - 0.2 * r, crank[0] + 0.2 * r, crank[1] + 0.2 * r], outline=(60, 60, 64), width=5)


def window(name, size):
    """The room behind the glass: back wall with shelves, lamps with their light, the display in front."""
    w, h = size
    rng = random.Random("window" + name)
    wall = ROOM[name]
    img = Image.new("RGB", (w, h), shade(wall, 0.8))
    d = ImageDraw.Draw(img)
    d.polygon([(0, 0), (w, 0), (w - 90, 90), (90, 90)], fill=shade(wall, 0.55))            # ceiling
    d.polygon([(0, h), (w, h), (w - 90, h - 150), (90, h - 150)], fill=shade(wall, 0.36))  # floor
    for x0, x1 in ((0, 90), (w - 90, w)):
        inner, outer = (x1, x0) if x0 == 0 else (x0, x1)
        d.polygon([(outer, 0), (inner, 90), (inner, h - 150), (outer, h)], fill=shade(wall, 0.62))
    if name == "bikes":
        shelves(d, "tools", 110, 380, 130, 420, 3, rng)
        for x, c in ((430, 0), (690, 1)):
            bicycle(d, x, 330, 62, GOODS[name][c])
    elif name == "flowers":
        for x in range(150, w - 150, 105):
            d.rectangle([x, 170, x + 90, 420], fill=shade(wall, 0.6))
            for _ in range(46):
                cx, cy = x + rng.randint(4, 86), rng.randint(170, 400)
                d.ellipse([cx - 13, cy - 9, cx + 13, cy + 9], fill=shade((44, 104, 58), rng.uniform(0.5, 1.2)))
    else:
        for x0, x1 in ((112, 372), (386, 640), (654, 912)):
            if name == "cafe" and x0 == 386:
                d.rectangle([x0, 130, x1, 330], fill=(30, 34, 34))  # the menu board
                for k in range(7):
                    d.line([x0 + 22, 160 + k * 24, x0 + 22 + rng.randint(90, 200), 160 + k * 24], fill=(196, 198, 196), width=4)
                continue
            shelves(d, "bar" if name == "cafe" else name, x0, x1, 120, h - 170, 6 if name == "books" else 5, rng)
    # Counter or tables half way in, then the lamps
    if name in ("baker", "cafe", "bar", "tools"):
        d.rectangle([170, h - 250, w - 170, h - 120], fill=shade(PAINT["planks"], 0.8 if name != "tools" else 0.55))
        d.rectangle([155, h - 268, w - 155, h - 246], fill=shade(wall, 1.2))
        for x in range(200, w - 220, 64):
            item(d, "bar" if name in ("bar", "cafe") else name, x, h - 268, 40, 58, rng.choice(GOODS[name]), rng)
    img = img.filter(ImageFilter.GaussianBlur(2.4))
    light = Image.new("RGB", (w, h), 0)
    ld = ImageDraw.Draw(light)
    warm = (255, 214, 190) if name not in ("market", "bikes", "tools") else (226, 236, 250)
    for x in (230, 512, 794):
        ld.polygon([(x - 30, 100), (x + 30, 100), (x + 230, h - 90), (x - 230, h - 90)], fill=shade(warm, 0.26))
        ld.ellipse([x - 110, 10, x + 110, 210], fill=shade(warm, 0.4))
    img = ImageChops.screen(img, light.filter(ImageFilter.GaussianBlur(46)))
    d = ImageDraw.Draw(img)
    for x in (230, 512, 794):
        d.line([x, 0, x, 78], fill=(30, 30, 32), width=4)
        d.polygon([(x - 38, 112), (x + 38, 112), (x + 14, 76), (x - 14, 76)], fill=(36, 36, 40))
        d.ellipse([x - 24, 100, x + 24, 124], fill=shade(warm, 1.0))
    # The display right behind the glass is sharp
    d.rectangle([0, h - 62, w, h], fill=shade(wall, 0.9))
    d.rectangle([0, h - 62, w, h - 55], fill=shade(wall, 1.35))
    if name == "bikes":
        for x, c in ((70, 2), (560, 0)):
            bicycle(d, x + 95, h - 58, 118, GOODS[name][c])
    elif name == "flowers":
        for x in range(30, w - 60, 118):
            top = h - 62 - rng.randint(66, 84)
            for _ in range(60):
                a, r = rng.uniform(0, math.pi), rng.uniform(10, 86)
                cx, cy = x + 48 + math.cos(a) * r * 0.75, top - math.sin(a) * r
                d.ellipse([cx - 11, cy - 7, cx + 11, cy + 7], fill=shade((52, 112, 60), rng.uniform(0.55, 1.15)))
            bloom = rng.choice(GOODS[name])
            for _ in range(20):
                a, r = rng.uniform(0, math.pi), rng.uniform(20, 92)
                cx, cy = x + 48 + math.cos(a) * r * 0.75, top - math.sin(a) * r
                d.ellipse([cx - 12, cy - 12, cx + 12, cy + 12], fill=shade(bloom, rng.uniform(0.8, 1.1)))
                d.ellipse([cx - 4, cy - 4, cx + 4, cy + 4], fill=shade(bloom, 0.55))
            d.polygon([(x + 8, top), (x + 88, top), (x + 76, h - 60), (x + 20, h - 60)], fill=rng.choice([(150, 78, 60), (98, 102, 106), (206, 204, 200)]))
    else:
        x = 26
        while x < w - 110:
            if name == "books":
                wide, high = rng.randint(58, 78), rng.randint(92, 118)
                c = rng.choice(GOODS[name])
                d.rectangle([x, h - 62 - high, x + wide, h - 60], fill=c)
                d.rectangle([x + 10, h - 50 - high, x + wide - 10, h - 34 - high], fill=shade(c, 1.7))
                d.ellipse([x + wide / 2 - 14, h - 62 - high * 0.5, x + wide / 2 + 14, h - 34 - high * 0.5], fill=shade(c, 0.5))
            elif name in ("cafe", "bar"):
                wide = rng.randint(44, 60)
                if rng.random() < 0.5:
                    item(d, "bar", x, h - 60, 38, 128, rng.choice(GOODS["bar"]), rng)
                else:  # a cup on its saucer
                    d.rounded_rectangle([x, h - 104, x + 46, h - 68], 12, fill=(222, 220, 216))
                    d.ellipse([x + 38, h - 98, x + 62, h - 76], outline=(222, 220, 216), width=6)
                    d.rectangle([x - 8, h - 68, x + 58, h - 61], fill=(204, 202, 198))
            elif name == "baker":
                wide = rng.randint(88, 124)
                c = rng.choice(GOODS[name])
                d.ellipse([x, h - 132, x + wide, h - 50], fill=c)
                d.ellipse([x + 10, h - 128, x + wide - 14, h - 86], fill=shade(c, 1.18))
                for k in range(1, 4):
                    d.line([x + wide * k / 4 - 9, h - 122, x + wide * k / 4 + 9, h - 84], fill=shade(c, 1.5), width=5)
                d.rectangle([x, h - 70, x + wide, h - 58], fill=(92, 62, 48))
            else:
                wide, high = rng.randint(52, 92), rng.randint(64, 128)
                item(d, name, x, h - 60, wide, high, rng.choice(GOODS[name]), rng)
            x += wide + rng.randint(14, 34)
    # Reflection of a pale sky, sloping over the glass
    shine = Image.new("L", (w, h), 0)
    sd = ImageDraw.Draw(shine)
    for x, wide, k in ((90, 150, 30), (300, 50, 24), (680, 210, 26)):
        sd.polygon([(x + 160, 0), (x + 160 + wide, 0), (x + wide - 60, h), (x - 60, h)], fill=k)
    img = Image.composite(Image.new("RGB", (w, h), (196, 208, 222)), img, shine.filter(ImageFilter.GaussianBlur(5)))
    return grain(img, 0.06, rng)


def bubble(text, color, rim, size, rng):
    """One piece of graffiti on a transparent ground: fat letters, tilted each their own way, with rim and shadow."""
    img = Image.new("RGBA", (1500, 700), (0, 0, 0, 0))
    x = 90
    for c in text:
        f = face("Arial Rounded Bold.ttf", int(size * rng.uniform(0.9, 1.12)))
        glyph = Image.new("RGBA", (560, 640), (0, 0, 0, 0))
        g = ImageDraw.Draw(glyph)
        g.text((120, 90), c, font=f, fill=rim, stroke_width=int(size * 0.13), stroke_fill=rim)
        g.text((120, 90), c, font=f, fill=color, stroke_width=int(size * 0.055), stroke_fill=color)
        g.text((112, 80), c, font=f, fill=tuple(min(255, int(k * 1.35 + 24)) for k in color), stroke_width=0)
        wide = g.textbbox((120, 90), c, font=f)[2] - 120
        glyph = glyph.rotate(rng.uniform(-13, 13), Image.BICUBIC, center=(240, 300))
        img.alpha_composite(glyph, (int(x) - 60, int(rng.uniform(0, 44))))
        x += wide * 0.93
    return img.crop(img.getbbox())


def shutter(name, size):
    w, h = size
    rng = random.Random("shutter" + name)
    base = {"S": (120, 126, 132), "s": (52, 78, 92), "G": (134, 138, 142), "g": (86, 92, 96)}[name]
    img = Image.new("RGB", (w, h), base)
    d = ImageDraw.Draw(img)
    if name in "Gg":
        words = (("WATT", (30, 150, 170), (18, 22, 44)), ("HUI", (214, 60, 96), (244, 240, 244))) if name == "G" else (
            ("KETTE", (232, 98, 40), (24, 20, 30)),)
        for i, (text, color, rim) in enumerate(words):
            piece = bubble(text, color, rim, 300, rng)
            wide = 640 if len(words) == 2 and i == 0 else 330 if len(words) == 2 else 900
            piece = piece.resize((wide, int(piece.height * wide / piece.width)), Image.LANCZOS)
            y = (h - piece.height - 90) if i == 0 else 60
            x = 40 if i == 0 else w - wide - 50
            blot = Image.new("RGBA", piece.size, (*shade(color, 0.45), 255))
            img.paste(blot, (x + 14, y + 16), piece.getchannel("A"))
            img.paste(piece, (x, y), piece)
            for _ in range(9):  # runs of paint
                k = x + rng.randint(30, wide - 30)
                d.line([k, y + piece.height - 40, k, y + piece.height + rng.randint(0, 70)], fill=shade(color, 0.8), width=5)
        for _ in range(4):  # quick tags
            x, y, pen = rng.randint(60, w - 330), rng.randint(40, h - 150), rng.choice([(24, 24, 30), (232, 232, 236), (150, 30, 60)])
            d.line([(x + k * 13 + 22 * math.sin(k * 1.9), y + 34 * math.sin(k * 1.3 + x)) for k in range(18)], fill=pen, width=7, joint="curve")
    # The slats: light on the upper curve, a dark groove; drawn over the paint, as spray lies on the metal
    lines = Image.new("L", (1, 28))
    lines.putdata([int(128 + 52 * math.sin(math.pi * (0.12 + k / 27 * 1.15))) - (90 if k > 24 else 0) for k in range(28)])
    slats = Image.new("L", (w, h))
    strip = lines.resize((w, 28))
    for y in range(0, h, 28):
        slats.paste(strip, (0, y))
    img = ImageChops.overlay(img, Image.merge("RGB", [slats] * 3))
    # Dirt runs down and gathers at the foot
    dirt = Image.new("L", (w, h), 0)
    dd = ImageDraw.Draw(dirt)
    for y in range(h):
        dd.line([0, y, w, y], fill=int(90 * max(0, (y - h * 0.72) / (h * 0.28)) ** 2))
    for _ in range(60):
        x, y = rng.randrange(w), rng.randrange(h)
        dd.line([x, y, x, y + rng.randint(40, 300)], fill=rng.randint(16, 60), width=rng.randint(2, 9))
    img = Image.composite(Image.new("RGB", (w, h), (52, 46, 42)), img, dirt.filter(ImageFilter.GaussianBlur(3)))
    return grain(img, 0.12, rng)


def swatch(name, size):
    w, h = size
    rng = random.Random("swatch" + name)
    if name in STRIPES:
        img = Image.new("RGB", (w, h), (222, 218, 212))
        d = ImageDraw.Draw(img)
        for i in range(0, 12, 2):  # an even number, so neighbouring pieces of an awning go on in step
            d.rectangle([w * i / 12, 0, w * (i + 1) / 12 - 1, h], fill=STRIPES[name])
        d.rectangle([0, h * 0.79, w, h * 0.81], fill=(120, 116, 112))
        return grain(img, 0.05, rng)
    img = Image.new("RGB", (w, h), PAINT[name])
    d = ImageDraw.Draw(img)
    if name == "louver":
        for y in range(0, h, 18):
            d.rectangle([0, y, w, y + 8], fill=(74, 78, 82))
            d.rectangle([0, y + 9, w, y + 11], fill=(186, 190, 194))
    if name == "planks":
        for i in range(16):
            x = w * i / 16
            d.rectangle([x, 0, x + w / 16, h], fill=shade(PAINT[name], rng.uniform(0.72, 1.2)))
            d.line([x, 0, x, h], fill=shade(PAINT[name], 0.35), width=3)
        return grain(img, 0.2, rng)
    return grain(img, 0.12 if name in ("stone", "zinc") else 0.05, rng)


def atlas():
    out = Image.new("RGB", (SHEET, SHEET), (70, 70, 72))
    for key, (x, y, w, h) in TILES.items():
        kind, _, name = key.partition("_")
        draw = {"sign": sign, "window": window, "shutter": shutter}.get(kind)
        out.paste(draw(name, (w, h)) if draw else swatch(key, (w, h)), (x, y))
    return out


def selftest():
    assert set(SHOPS) == set(SIGNS) and set(GOODS) == set(WINDOWS) and len(SHUTTERS) == 4
    for name, (ground, ink, *_) in SHOPS.items():
        hi, lo = sorted((luminance(ground), luminance(ink)), reverse=True)
        assert (hi + 0.05) / (lo + 0.05) >= 3.0, "%s: contrast %.2f" % (name, (hi + 0.05) / (lo + 0.05))
    img = atlas()
    assert img.size == (SHEET, SHEET)
    for key, (x, y, w, h) in TILES.items():
        # No yellow (user): hue 40..70 degrees at any real saturation, as in make_race_boards.py
        tile = img.crop((x, y, x + w, y + h)).resize((w // 4, h // 4), Image.BOX)
        yellow = 0
        for n, c in tile.getcolors(w * h):
            hue, s, v = colorsys.rgb_to_hsv(*(k / 255 for k in c))
            yellow += n if s > 0.35 and v > 0.4 and 40 <= hue * 360 <= 70 else 0
        assert yellow < w * h / 16 * 0.004, "%s: %d yellow pixels" % (key, yellow)
    print("shop signs selftest ok (%d tiles)" % len(TILES))


def main():
    if "--selftest" in sys.argv:
        selftest()  # computes only: the check must not rewrite RawAssets
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    atlas().save(OUT)
    print(OUT)


if __name__ == "__main__":
    main()
