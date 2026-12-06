"""Draws the bike textures into RawAssets/Bikes/Textures (Pillow + numpy, like make_rider_textures.py).

Only the high detail level samples them (47.1); mid and low keep flat colours, which is what the bots'
instance colours need. The UVs come from the mesh helpers (bike_mesh.box_uv for frame and cockpit,
bike_mesh.revolve and torus for the wheels), so every tile knows its layout:
- T_BikePaint_N   fine orange peel of the clear coat, tiled in metres on the painted tubes
- T_BikePaint_R   the same relief as roughness, so the coat catches the light unevenly
- T_BikeCarbon_N  carbon twill (2x2) of the fork blades and the seatpost, tiled in metres
- T_BikeRim_P     print for the rims: a dark face with bright turning marks and lettering, because the game
                  tints the slot near black and only a lighter texel still shows. UV is one turn (U) across
                  the section (V) of the revolved rim, so the tile is 4096 px wide and only ~280 high
- T_BikeTyre_P    sidewall lettering and a fine rubber grain, same layout; the two flanks sit at V 0.30 and
                  0.79. The rubber stays at 0.4 of the tint so the white letters read on it
The V spans and flank positions below are those of the aero/road wheel at LOD0, the close-up the card shows.
City and BMX sections are up to 1.8x deeper and the mid LOD's rim section is shallower, so their lettering
comes out a little larger or smaller and the texels slightly stretched; one tile serves every bike.
- T_BikeSaddle_N  leather grain with the seam: a bead with stitch dents along U 0.5, the saddle's centre
                  line in the planar UV of bike_mesh.planar_uv
Usage:
  python3 -I Scripts/make_bike_textures.py
  python3 -I Scripts/make_bike_textures.py --selftest   (seams and lettering position, check.sh)
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_rider_textures import normal_map, waves  # noqa: E402  same seamless tiles as the rider's cloth

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Bikes", "Textures")
SIZE = 512      # paint and carbon tile
PRINT_W = 4096  # width of the rim and tyre print; the height follows the UV rectangle, see _print_height()
# Physical size of the print slots, measured on the built wheels: U is one turn of the wheel, V the closed
# rim resp. tyre section. The tiles carry square texels (see _print_height) and the labels keep their real
# size, otherwise the lettering smears 25 times along the circumference.
TYRE_U, TYRE_V = 2.136, 0.0819
RIM_U, RIM_V = 2.020, 0.1409
# The flat sidewalls resp. disc faces in V, read from the vertex normals of the built wheels
TYRE_BANDS = (0.30, 0.79)
RIM_BANDS = (0.22, 0.78)
TYRE_LABEL = ("WATTLANDS  700x28C", 0.009)  # text and height in metres
RIM_LABEL = ("WATTLANDS  AERO", 0.008)


def save(data, name):
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name)
    Image.fromarray((np.clip(data, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)).save(path)
    print(path)


def paint():
    """Orange peel: shallow, irregular dents of two sizes over a slow waviness. Strength stays low, a
    clear coat is nearly flat; the roughness tile is what reads from a metre away."""
    rng = np.random.default_rng(11)
    h = waves(SIZE, [(13, 17, 0.40, 0.3), (9, -11, 0.35, 1.6), (23, 19, 0.25, 2.9)])
    h += rng.normal(0.0, 0.12, (SIZE, SIZE))
    return normal_map(h, 1.6), 0.80 + 0.20 * (h - h.min()) / np.ptp(h)


def carbon():
    """2x2 twill: each row shifts the over/under by one thread, so the tow floats read as the diagonal
    pattern of a real weave. The height is a rounded profile per thread, not a square wave."""
    y, x = np.mgrid[0:SIZE, 0:SIZE]
    over = ((np.floor(x / SIZE * 8) + np.floor(y / SIZE * 8)) % 4 < 2)
    tow = np.sin(np.pi * ((x / SIZE * 8) % 1.0)) * np.sin(np.pi * ((y / SIZE * 8) % 1.0))
    h = np.where(over, tow, -0.55 * tow)
    return normal_map(h, 2.4)  # the tows span 1/8 of the tile: weak slopes per pixel need the extra push


def _font(size):
    """A plain sans font if the system has one; the fallback bitmap font is small but keeps the tile
    valid, and the selftest only needs the lettering to be inside the slot."""
    for name in ("DejaVuSans-Bold.ttf", "Arial Bold.ttf", "Helvetica.ttc", "Arial.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    try:
        return ImageFont.load_default(size)  # Pillow >= 10.1 scales the bitmap fallback, older ones ignore it
    except TypeError:
        return ImageFont.load_default()


def _print_height(v_span, u_span):
    """Tile height in px so a texel is square on the wheel. The U side is 2 m per turn, V only 8 cm, so a
    square tile would stretch every drawn letter 25 times along the circumference."""
    return max(8, int(round(PRINT_W * v_span / u_span / 4.0)) * 4)


def _fit_font(d, text, px):
    """The largest font whose rendered text is no higher than px, so the label keeps its real size."""
    for size in range(px + 2, 5, -1):
        font = _font(size)
        x0, y0, x1, y1 = d.textbbox((0, 0), text, font=font)
        if y1 - y0 <= px:
            return font, (x1 - x0, y1 - y0)
    raise AssertionError("no font fits %r into %d px" % (text, px))


def _stamp(img, d, text, font, u, v, flip_u=False, flip_v=False):
    """The label centred at (u, v). The UV axes run opposite ways on the two flanks of a section, so one
    copy is mirrored and the other turned, or one flank would show the print backwards."""
    x0, y0, x1, y1 = d.textbbox((0, 0), text, font=font)
    layer = Image.new("L", (x1 - x0 + 4, y1 - y0 + 4), 0)
    ImageDraw.Draw(layer).text((2 - x0, 2 - y0), text, fill=255, font=font)
    if flip_u:
        layer = layer.transpose(Image.FLIP_LEFT_RIGHT)
    if flip_v:
        layer = layer.transpose(Image.FLIP_TOP_BOTTOM)
    img.paste(layer, (int(u * img.width - layer.width / 2), int(v * img.height - layer.height / 2)), layer)


def rim_print():
    """A dark rim face (0.30 of the slot's tint) with bright lettering and turning marks: the tint
    multiplies, so only texels lighter than the face can show. V runs from the tyre bed (0) over the brake
    track to the other side (1); the lettering sits on the two disc faces, twice per turn."""
    h = _print_height(RIM_V, RIM_U)
    img = Image.new("L", (PRINT_W, h), 77)
    d = ImageDraw.Draw(img)
    # the machined face between the spoke bed and the brake track: a slightly lighter band on both sides
    for v in RIM_BANDS:
        d.rectangle((0, int((v - 0.06) * h), PRINT_W, int((v + 0.06) * h)), fill=105)
    # fine turning marks around the rim: thin circumferential lines, invisible from afar, structure up
    # close. They stay off the lettering bands
    for v in (0.12, 0.15, 0.18, 0.62, 0.65, 0.69, 0.86):
        d.line((0, int(v * h), PRINT_W, int(v * h)), fill=128)
    text, mm = RIM_LABEL
    font, _ = _fit_font(d, text, int(round(mm / RIM_V * h)))
    for u in (0.25, 0.75):
        _stamp(img, d, text, font, u, RIM_BANDS[0], flip_u=True, flip_v=False)
        _stamp(img, d, text, font, u, RIM_BANDS[1], flip_u=False, flip_v=True)
    return np.asarray(img, dtype=float) / 255.0


def tyre_print():
    """Rubber sidewall: 0.4 of the tyre's tint with a fine grain, and white size lettering on both flanks,
    twice per turn. The labels are 9 mm high, like a real sidewall print, and keep that size because the
    tile's texels are square (see _print_height)."""
    h = _print_height(TYRE_V, TYRE_U)
    img = Image.new("L", (PRINT_W, h), 102)
    d = ImageDraw.Draw(img)
    text, mm = TYRE_LABEL
    font, _ = _fit_font(d, text, int(round(mm / TYRE_V * h)))
    for u in (0.25, 0.75):
        _stamp(img, d, text, font, u, TYRE_BANDS[0], flip_u=False, flip_v=True)
        _stamp(img, d, text, font, u, TYRE_BANDS[1], flip_u=True, flip_v=False)
    a = np.asarray(img, dtype=float) / 255.0
    rng = np.random.default_rng(5)
    return a * (1.0 + rng.normal(0.0, 0.025, a.shape))


def saddle():
    """Leather grain plus the seam: a raised bead with stitch dents along U 0.5, the saddle's centre line
    (bike_mesh.planar_uv puts U 0.5 there). The saddle is tinted near black, so the seam has to read as
    relief, not as a colour."""
    rng = np.random.default_rng(3)
    h = waves(SIZE, [(61, -53, 0.12, 1.1), (83, 71, 0.10, 2.4)])  # fine grain, no stripes
    h += rng.normal(0.0, 0.10, (SIZE, SIZE))
    y, x = np.mgrid[0:SIZE, 0:SIZE] / float(SIZE)
    bead = np.exp(-((x - 0.5) / 0.012) ** 2)  # 1.2 % of the saddle width across
    stitches = 0.55 + 0.45 * np.cos(2.0 * np.pi * 40.0 * y)  # 40 stitches over the saddle's length
    return normal_map(h + 2.5 * bead * stitches, 1.4)


def selftest():
    """A seam would show as a jump between the first and last column; lettering that crosses the U edge
    would be cut in half on the wheel."""
    peel_n, peel_r = paint()
    for relief in (peel_n, carbon(), saddle()):
        assert relief[..., 2].mean() > 0.79, "normal map points sideways instead of out"
        assert relief[..., :2].std() > 0.02, "normal map is flat"
        for axis, name in ((1, "U"), (0, "V")):
            jump = np.abs(np.take(relief, 0, axis=axis) - np.take(relief, -1, axis=axis)).max()
            inner = np.abs(np.diff(relief, axis=axis)).max()
            assert jump <= inner + 0.04, "tile edge is not seamless in %s (%.3f vs %.3f)" % (name, jump, inner)
    assert 0.15 < np.ptp(peel_r) < 0.25, "roughness range is off, the coat would not catch the light"
    for name, tile, v_span, u_span, bands in (("rim", rim_print(), RIM_V, RIM_U, RIM_BANDS),
                                              ("tyre", tyre_print(), TYRE_V, TYRE_U, TYRE_BANDS)):
        h = _print_height(v_span, u_span)
        assert tile.shape == (h, PRINT_W), "%s print has the wrong size" % name
        # Square texels: on a square tile the letters would smear 25 times along the circumference
        assert 0.9 < (PRINT_W / u_span) / (h / v_span) < 1.1, "%s: the texels are not square" % name
        # Bright lettering near the U edges would be cut in half at the wheel's seam
        edge = np.concatenate((tile[:, :12], tile[:, -12:]), axis=1)
        assert edge.max() < 0.75, "%s: lettering runs into the U seam" % name
        # The game tints the slot near black; only texels well above the rubber could still show
        assert tile.max() > 0.9, "%s: no lettering drawn" % name
        assert tile.mean() < 0.55, "%s: the print is too bright for its tint" % name
        # Both labels sit on their flank, and they keep their drawn size in metres, not only in pixels: a
        # stretched tile shows a 1.7 m long smear instead of a 10 cm sidewall print
        for band_v in bands:
            y0 = int((band_v - 0.08) * h)
            band = tile[y0:int((band_v + 0.08) * h), :PRINT_W // 2]
            rows = np.where(band.max(axis=1) > 0.9)[0]
            cols = np.where(band.max(axis=0) > 0.9)[0]
            assert rows.size and cols.size, "%s: no label on the flank at V %.2f" % (name, band_v)
            centre = (y0 + (rows[0] + rows[-1]) / 2.0) / float(h)
            assert abs(centre - band_v) < 0.03, "%s: the label at V %.2f sits at %.3f" % (name, band_v, centre)
            height_mm = (rows[-1] - rows[0] + 1) / float(h) * v_span * 1000.0
            width_cm = (cols[-1] - cols[0] + 1) / float(PRINT_W) * u_span * 100.0
            assert 5.0 < height_mm < 13.0, "%s: the label is %.1f mm high" % (name, height_mm)
            assert 3.0 < width_cm < 30.0, "%s: the label is %.1f cm long" % (name, width_cm)
    # The spans are measured on the aero wheel and cannot be re-derived here, but a tyre section is always
    # thinner than a deep rim's: this catches the two constants swapped, which no other assertion would
    assert TYRE_V < RIM_V, "the rim and tyre section spans are swapped"
    # The seam must sit on the saddle's centre line, where planar_uv puts U 0.5, and run along V
    # Mean over the rows: the grain averages out, the seam's slope keeps its sign and adds up
    slope = np.abs(np.diff(saddle()[..., 0], axis=1).mean(axis=0))
    assert slope.max() > 3.0 * np.median(slope), "no seam in the saddle relief"
    assert 0.47 < (slope.argmax() + 0.5) / SIZE < 0.53, "the saddle seam is not on the centre line"
    print("selftest ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()  # computes only: the check must not rewrite RawAssets
    else:
        peel_n, peel_r = paint()
        save(peel_n, "T_BikePaint_N.png")
        save(peel_r, "T_BikePaint_R.png")
        save(carbon(), "T_BikeCarbon_N.png")
        save(rim_print(), "T_BikeRim_P.png")
        save(tyre_print(), "T_BikeTyre_P.png")
        save(saddle(), "T_BikeSaddle_N.png")
