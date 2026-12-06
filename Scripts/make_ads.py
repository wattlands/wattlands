"""Draws the Wattlands advertising texture into RawAssets/Ads (one shared texture for all boards).

Runs with the system Python (Pillow) before the import; the boards in the game sample this single
texture, so no text is rendered per sign.
Usage:
  python3 -I Scripts/make_ads.py
"""
import os

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    raise SystemExit("make_ads.py needs Pillow: python3 -m pip install pillow")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Ads", "wattlands_ad.png")
W, H = 1024, 512
ORANGE = (252, 76, 2)
NAVY = (12, 24, 40)

FONTS = ["/System/Library/Fonts/Supplemental/Arial Bold.ttf",
         "/System/Library/Fonts/Supplemental/Arial.ttf",
         "/System/Library/Fonts/Helvetica.ttc",
         "C:/Windows/Fonts/arialbd.ttf",   # Windows (PLAN 12.3)
         "C:/Windows/Fonts/arial.ttf"]


def font(size):
    for path in FONTS:
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    try:
        return ImageFont.load_default(size)  # scalable default since Pillow 10.1
    except TypeError:
        return ImageFont.load_default()


def line(draw, text, fnt, x, y, fill):
    box = draw.textbbox((0, 0), text, font=fnt)
    draw.text((x - box[0], y - box[1]), text, font=fnt, fill=fill)


def main():
    image = Image.new("RGB", (W, H), NAVY)
    draw = ImageDraw.Draw(image)
    # Diagonal orange band along the right edge, like the accent in the menu
    draw.polygon([(W, 0), (W, H), (W - 150, H), (W - 30, 0)], fill=ORANGE)
    # Logo: orange disc with a white bolt (watts), open at the front like a chainring
    cx, cy, r = 150, H // 2, 110
    draw.ellipse([cx - r, cy - r, cx + r, cy + r], fill=ORANGE)
    draw.ellipse([cx - r + 26, cy - r + 26, cx + r - 26, cy + r - 26], fill=NAVY)
    bolt = [(cx + 18, cy - 78), (cx - 34, cy + 8), (cx + 2, cy + 8), (cx - 14, cy + 78),
            (cx + 42, cy - 12), (cx + 4, cy - 12)]
    draw.polygon(bolt, fill=(255, 255, 255))
    line(draw, "WATTLANDS", font(108), 292, 150, (255, 255, 255))
    line(draw, "FAHREN. FÜHLEN. FREIHEIT.", font(34), 296, 330, ORANGE)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    image.save(OUT)
    print(OUT)


if __name__ == "__main__":
    main()
