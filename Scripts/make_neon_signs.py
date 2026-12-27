"""117.2: draws the neon sign atlas of the Neon world into RawAssets/Ads/neon_signs.png (2048 x 2048, 8 x 3 upright tiles).

The atlas is a mask, not a picture: R = main tube in the colour of the sign, G = second tube, nearly white, B = the
panel behind them. M_NeonSign (setup_materials.py) picks the tile and the colour per instance, import_assets.py imports every
PNG in RawAssets/Ads (this one without sRGB). Words and symbols are world content, not UI: German, invented, no brands.

A panel is 1.6 x 4.2 m, a tile 256 x 682 px, drawn four times as large.
Usage:
  python3 -I Scripts/make_neon_signs.py              # writes the atlas
  python3 -I Scripts/make_neon_signs.py --selftest   # draws in memory and checks it (check.sh)
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_placards import arrow_up, bolt, font, heart, star  # noqa: E402  (Pillow check, poster font, shapes)
from PIL import Image, ImageDraw  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Ads", "neon_signs.png")
SIZE, COLS, ROWS = 2048, 8, 3   # as Motifs in WLNeon.h and NEON_SIGN_UV in setup_materials.py
TILE_W, TILE_H = 256, 682
RIM = 12                        # px of the tile that stay black, so mip levels do not bleed into the neighbour
S = 4                           # supersampling
W, H = TILE_W * S, TILE_H * S
T = 11 * S                      # tube width: 7 cm on the panel
CX = W // 2


def word(d, text, top, bottom):
    """Letters stacked from top to bottom, as large as the panel allows."""
    row = (bottom - top) / len(text)
    for size in range(900, 40, -10):
        f = font(size)
        boxes = [d.textbbox((0, 0), c, font=f) for c in text]
        if max(b[2] - b[0] for b in boxes) <= W * 0.62 and max(b[3] - b[1] for b in boxes) <= row * 0.84:
            break
    for i, (c, b) in enumerate(zip(text, boxes)):
        d.text((CX - (b[0] + b[2]) / 2, top + row * (i + 0.5) - (b[1] + b[3]) / 2), c, font=f, fill=255)


def ring(d, x, y, r, w=T):
    d.ellipse([x - r, y - r, x + r, y + r], outline=255, width=int(w))


def tube(d, points, w=T):
    d.line(points, fill=255, width=int(w), joint="curve")
    for x, y in (points[0], points[-1]):
        d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=255)


def closed(d, points, w=T):
    tube(d, points + points[:2], w)


def arc(x, y, rx, ry, a0, a1, n=40):
    return [(x + rx * math.cos(math.radians(a0 + (a1 - a0) * i / n)), y + ry * math.sin(math.radians(a0 + (a1 - a0) * i / n)))
            for i in range(n + 1)]


def bowl(r, g, y, k):
    closed(r, arc(CX, y, k, k * 0.85, 0, 180))
    for dx in (-0.45, 0.0, 0.45):
        tube(g, [(CX + dx * k + math.sin(t / 3) * k * 0.09, y - k * 0.2 - t * k * 0.045) for t in range(16)], T * 0.7)


def wheel(r, g, y, k):
    ring(r, CX, y, k)
    for i in range(6):
        a = math.pi * i / 6
        tube(g, [(CX - math.cos(a) * k * 0.8, y - math.sin(a) * k * 0.8), (CX + math.cos(a) * k * 0.8, y + math.sin(a) * k * 0.8)], T * 0.35)


def cup(r, g, y, k):
    closed(r, [(CX - k, y - k * 0.5), (CX + k * 0.6, y - k * 0.5), (CX + k * 0.45, y + k * 0.6), (CX - k * 0.85, y + k * 0.6)])
    tube(r, arc(CX + k * 0.6, y, k * 0.4, k * 0.35, -80, 80))
    for dx in (-0.5, 0.1):
        tube(g, [(CX + dx * k + math.sin(t / 2.5) * k * 0.1, y - k * 0.75 - t * k * 0.035) for t in range(16)], T * 0.7)


def note(r, g, y, k):
    r.ellipse([CX - k * 0.75, y + k * 0.35, CX - k * 0.05, y + k * 0.9], fill=255)
    tube(r, [(CX - k * 0.1, y + k * 0.6), (CX - k * 0.1, y - k * 0.9), (CX + k * 0.6, y - k * 0.5), (CX + k * 0.55, y)])


def chainring(r, g, y, k):
    ring(r, CX, y, k * 0.86)
    for i in range(16):
        a = math.tau * i / 16
        tube(r, [(CX + math.cos(a) * k * 0.86, y + math.sin(a) * k * 0.86), (CX + math.cos(a) * k, y + math.sin(a) * k)], T * 0.8)
    ring(g, CX, y, k * 0.24)
    for i in range(5):
        a = math.tau * i / 5 - math.pi / 2
        tube(g, [(CX + math.cos(a) * k * 0.28, y + math.sin(a) * k * 0.28), (CX + math.cos(a) * k * 0.74, y + math.sin(a) * k * 0.74)], T * 0.7)


def moon(r, g, y, k):
    closed(r, arc(CX, y, k, k, 50, 310) + arc(CX + k * 0.42, y, k * 0.78, k * 0.78, 282, 78))
    star(g, CX + k * 0.45, y, k * 0.24, 255)


def mountain(r, g, y, k):
    closed(r, [(CX - k, y + k * 0.7), (CX - k * 0.25, y - k * 0.8), (CX + k * 0.15, y), (CX + k * 0.4, y - k * 0.35), (CX + k, y + k * 0.7)])
    tube(g, [(CX - k * 0.5, y - k * 0.25), (CX - k * 0.25, y - k * 0.05), (CX - k * 0.05, y - k * 0.3)], T * 0.7)


def cat(r, g, y, k):
    closed(r, [(CX - k * 0.8, y - k), (CX - k * 0.35, y - k * 0.6), (CX + k * 0.35, y - k * 0.6), (CX + k * 0.8, y - k)]
           + arc(CX, y + k * 0.05, k * 0.85, k * 0.8, 0, 180))
    for s in (-1, 1):
        g.ellipse([CX + s * k * 0.36 - k * 0.12, y - k * 0.2, CX + s * k * 0.36 + k * 0.12, y + k * 0.12], fill=255)
        for dy in (0.3, 0.5):
            tube(g, [(CX + s * k * 0.2, y + k * dy), (CX + s * k * 0.6, y + k * (dy - 0.06))], T * 0.4)


def umbrella(r, g, y, k):
    closed(r, arc(CX, y, k, k * 0.9, 180, 360))
    tube(g, [(CX, y), (CX, y + k * 0.75)] + arc(CX + k * 0.22, y + k * 0.75, k * 0.22, k * 0.22, 180, 0))


def key(r, g, y, k):
    ring(r, CX, y - k * 0.7, k * 0.55, T * 1.5)
    for line in ([(CX, y - k * 0.15), (CX, y + k * 1.2)], [(CX, y + k * 1.15), (CX + k * 0.5, y + k * 1.15)],
                 [(CX, y + k * 0.7), (CX + k * 0.4, y + k * 0.7)]):
        tube(r, line, T * 1.5)
    g.ellipse([CX - k * 0.14, y - k * 0.84, CX + k * 0.14, y - k * 0.56], fill=255)


def dice(r, g, y, k):
    for dy, pips in ((-1.0, ((0, 0), (-1, -1), (1, 1), (-1, 1), (1, -1))), (1.0, ((0, 0), (-1, -1), (1, 1)))):
        c, a = y + dy * k, k * 0.78
        r.rounded_rectangle([CX - a, c - a, CX + a, c + a], int(a * 0.25), outline=255, width=T)
        for px, py in pips:
            x, v = CX + px * a * 0.48, c + py * a * 0.48
            g.ellipse([x - a * 0.14, v - a * 0.14, x + a * 0.14, v + a * 0.14], fill=255)


def robot(r, g, y, k):
    r.rounded_rectangle([CX - k * 0.85, y - k * 0.6, CX + k * 0.85, y + k * 0.7], int(k * 0.2), outline=255, width=T)
    tube(r, [(CX, y - k * 0.6), (CX, y - k)])
    r.ellipse([CX - k * 0.13, y - k * 1.2, CX + k * 0.13, y - k * 0.94], fill=255)
    for s in (-1, 1):
        g.ellipse([CX + s * k * 0.38 - k * 0.17, y - k * 0.28, CX + s * k * 0.38 + k * 0.17, y + k * 0.06], fill=255)
    tube(g, [(CX - k * 0.4, y + k * 0.38), (CX + k * 0.4, y + k * 0.38)], T * 0.8)


def wave(r, g, y, k):
    for i, d in enumerate((g, r, r, g)):
        tube(d, [(CX - k + t * k / 20, y + (i - 1.5) * k * 0.55 + math.sin(t / 40 * math.tau * 1.5) * k * 0.2) for t in range(41)])


def corner(r, g, y, k):
    """Straight on, then round to the right."""
    tube(r, [(CX - k * 0.55, y + k * 1.3), (CX - k * 0.55, y)] + arc(CX, y, k * 0.55, k * 0.55, 180, 270) + [(CX + k * 0.3, y - k * 0.55)], T * 2)
    r.polygon([(CX + k * 0.25, y - k), (CX + k * 0.95, y - k * 0.55), (CX + k * 0.25, y - k * 0.1)], fill=255)


def down(r, g, y, k):
    layer = Image.new("L", (W, H))
    arrow_up(ImageDraw.Draw(layer), CX, H - y, k, 255)
    r.bitmap((0, 0), layer.transpose(Image.FLIP_TOP_BOTTOM), fill=255)
    for i in range(3):
        v = y - k * (1.35 + i * 0.4)
        tube(g, [(CX - k * 0.5, v - k * 0.25), (CX, v), (CX + k * 0.5, v - k * 0.25)])


def flash(r, g, y, k):
    bolt(r, CX, y, k / 62, 255)


def stars(r, g, y, k):
    star(r, CX, y, k, 255)


def love(r, g, y, k):
    heart(r, CX, y, k, 255)


# (word, symbol) in atlas order, row-major from the top left; WLNeon.h uses the numbers
MOTIFS = [
    ("NUDELN", bowl), ("KINO", None), ("HOTEL", None), ("BAR", None), ("24H", None), ("RAD", wheel), ("CAFE", cup), ("MUSIK", note),
    ("FISCH", None), ("BLUMEN", None), (None, down), (None, corner), (None, chainring), (None, flash), (None, moon), (None, mountain),
    (None, cat), (None, umbrella), (None, key), (None, dice), (None, stars), (None, love), (None, robot), (None, wave),
]


def draw_tile(text, symbol):
    r, g, b = (Image.new("L", (W, H)) for _ in range(3))
    dr, dg = ImageDraw.Draw(r), ImageDraw.Draw(g)
    edge = (RIM + 5) * S
    ImageDraw.Draw(b).rounded_rectangle([edge, edge, W - edge, H - edge], 20 * S, fill=255)
    dg.rounded_rectangle([edge, edge, W - edge, H - edge], 20 * S, outline=255, width=int(T * 0.45))
    top, bottom, k = H * 0.06, H * 0.94, W * 0.33
    if text and symbol:
        word(dr, text, top, H * 0.72)
        symbol(dr, dg, H * 0.86, W * 0.24)
    elif text:
        word(dr, text, top, bottom)
    else:
        large = symbol in (dice, down, corner, key)
        symbol(dr, dg, H * 0.5, k * 1.25 if large else k)
        if not large:  # bars above and below fill the upright panel
            for i in range(3):
                for s in (-1, 1):
                    v = H * 0.5 + s * H * (0.29 + i * 0.045)
                    tube(dr, [(CX - k * (0.95 - i * 0.28), v), (CX + k * (0.95 - i * 0.28), v)], T * 0.8)
    return Image.merge("RGB", [c.resize((TILE_W, TILE_H), Image.LANCZOS) for c in (r, g, b)])


def corner_of(i):
    """The rows are 682.67 px high, as the material divides the texture by three."""
    return (i % COLS) * TILE_W, round((i // COLS) * SIZE / ROWS)


def atlas():
    out = Image.new("RGB", (SIZE, SIZE))
    for i, motif in enumerate(MOTIFS):
        out.paste(draw_tile(*motif), corner_of(i))
    return out


def selftest():
    img = atlas()
    assert len(MOTIFS) == COLS * ROWS == 24, len(MOTIFS)
    seen = set()
    for i, (text, symbol) in enumerate(MOTIFS):
        name = text or symbol.__name__
        x, y = corner_of(i)
        tile = img.crop((x, y, x + TILE_W, y + TILE_H))
        for box in ((0, 0, TILE_W, RIM), (0, TILE_H - RIM, TILE_W, TILE_H), (0, 0, RIM, TILE_H), (TILE_W - RIM, 0, TILE_W, TILE_H)):
            assert tile.crop(box).getbbox() is None, "%s: light in the rim" % name
        r, g, _ = (c.tobytes() for c in tile.split())
        lit = sum(1 for a, b in zip(r, g) if a > 127 or b > 127) / (TILE_W * TILE_H)
        assert 0.05 <= lit <= 0.45, "%s: %.0f %% tubes" % (name, lit * 100)
        assert sum(1 for a in r if a > 127) > 0.03 * TILE_W * TILE_H, "%s: hardly any light in the colour of the sign" % name
        seen.add(tile.tobytes())
    assert len(seen) == len(MOTIFS), "two tiles alike"
    print("neon signs selftest ok (%d tiles)" % len(MOTIFS))


def main():
    if "--selftest" in sys.argv:
        selftest()  # computes only: the check must not rewrite RawAssets
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    atlas().save(OUT)
    print(OUT)


if __name__ == "__main__":
    main()
