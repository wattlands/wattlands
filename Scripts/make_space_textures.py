"""Draws the textures of the space-station world into RawAssets/Space (Pillow + numpy, CC0 by construction).

deck_panels.png: tileable plating for the deck, walkway and hull. Panels 8 x 8 per texture, seams, rivets
                 and grime, so the deck does not read as one flat grey.
road_grating.png: the station road surface: perforated steel grating in 2 m plates, so the lap does not
                 ride on asphalt. Tileable, 8 m per tile.
star_sky.png:    4096 x 2048 equirectangular sky for the sky dome (26.3): the Milky Way as a band with dust lanes,
                 two nebulae and a spiral galaxy seen at an inclination (54.9). Everything is computed in
                 directions on the unit sphere, so nothing distorts at the poles. Stars and the place of the planet
                 are drawn by M_Sky (124, setup_space.py).
planet_day.png:  124: 4096 x 2048 equirectangular map of the planet below the station with its clouds: NASA Blue
                 Marble from RawAssets/Space/src (fetch_assets.py), a drawn planet while that file is missing.
deck_detail.png: 124: the relief of deck_panels: R, G the slope along U and V, B the roughness.
hull_wall.png:   124: 88 x 22 m of the station's hull wall, alpha 0 = windows.
Usage:
  python3 -I Scripts/make_space_textures.py [--selftest]
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Space")
PANELS = 8
SKY_SIZE = (4096, 2048)
# Sky landmarks. The Milky Way is a ribbon whose height above the horizon swings with the azimuth between
# 10 and 34 degrees: a straight great circle would dip below the deck for half of every lap. The galaxy
# hangs just below the ribbon. Elevations in rad, +Z is up
BAND_HEIGHT = 0.38
BAND_WOBBLE = (0.16, 0.05)
BAND_WIDTH = 0.10


def sky_dir(elevation, azimuth):
    """Unit direction from an elevation and an azimuth in rad."""
    return np.array([np.cos(elevation) * np.cos(azimuth),
                     np.cos(elevation) * np.sin(azimuth),
                     np.sin(elevation)], np.float32)


GALAXY_CENTRE = sky_dir(0.32, 1.05)
PLANET_SIZE = (4096, 2048)
PLANET_SOURCE = os.path.join(OUT, "src", "world.topo.bathy.200412.3x5400x2700.jpg")
HULL_SIZE = (2048, 1024)
HULL_WINDOWS = 29  # per tile of 88 m, one every 3.03 m; the shader darkens whole windows by this number
HULL_ROWS = ((6.0, 7.6), (12.6, 14.2))  # window rows, metres below the top of the wall


def band_height(lon):
    """Elevation of the middle of the Milky Way ribbon at a given azimuth (rad)."""
    return BAND_HEIGHT + BAND_WOBBLE[0] * np.sin(lon + 0.7) + BAND_WOBBLE[1] * np.sin(2 * lon + 2.1)


def tileable_noise(size, cells, rng):
    """Smooth noise over a size x size image that wraps at the edges (grid of cells x cells, wrapped)."""
    grid = rng.random((cells, cells))
    grid = np.vstack([grid, grid[:1]])
    grid = np.hstack([grid, grid[:, :1]])
    ys = np.arange(size) * cells / size
    xs = np.arange(size) * cells / size
    y0 = ys.astype(int)
    x0 = xs.astype(int)
    fy = (ys - y0)[:, None]
    fx = (xs - x0)[None, :]
    # Smoothstep instead of linear: linear interpolation leaves a visible diamond grid
    fy = fy * fy * (3 - 2 * fy)
    fx = fx * fx * (3 - 2 * fx)
    a = grid[np.ix_(y0, x0)]
    b = grid[np.ix_(y0, x0 + 1)]
    c = grid[np.ix_(y0 + 1, x0)]
    d = grid[np.ix_(y0 + 1, x0 + 1)]
    top = a * (1 - fx) + b * fx
    bottom = c * (1 - fx) + d * fx
    return top * (1 - fy) + bottom * fy


def deck_layers(size):
    """What deck_panels and deck_detail share: panel values, brushed grain, grime, the seams, the light lip beside them
    and the rivets (1 on a dome, 0 elsewhere)."""
    rng = np.random.default_rng(26)
    cell = size // PANELS
    # Base: per-panel brightness variation, then brushed detail and coarse grime
    panel = rng.random((PANELS, PANELS))
    panel = (panel - panel.min()) / max(1e-6, panel.max() - panel.min())
    base = np.repeat(np.repeat(panel, cell, axis=0), cell, axis=1)
    brushed = tileable_noise(size, 64, rng)
    grime = tileable_noise(size, 6, rng)
    # Seams: two pixels of groove on every panel border
    at = np.arange(size) % cell
    seam = (at < 2)[:, None] | (at < 2)[None, :]
    lip = ((at == 2)[:, None] | (at == 2)[None, :]) & ~seam
    # Rivets: every quarter panel a small dome on the seam, through a wrapped index grid, so a rivet on the border is
    # drawn on both edges and still tiles
    yy, xx = np.ogrid[-3:4, -3:4]
    dome = (yy * yy + xx * xx) < 6
    rivet = np.zeros((size, size), bool)
    shade = np.ones((size, size))
    patch = np.where(dome, 1.35, 1.0)
    patch[0, :] *= 0.8  # darker on the side away from the light
    row = np.arange(-3, 4)
    for py in range(PANELS):
        for px in range(PANELS):
            for k in (0.25, 0.75):
                for y, x in (((py + k) * cell, px * cell), (py * cell, (px + k) * cell)):
                    at_pixel = np.ix_((row + int(y)) % size, (row + int(x)) % size)
                    rivet[at_pixel] |= dome
                    shade[at_pixel] *= patch
    return base, brushed, grime, seam, lip, rivet, shade


def deck_panels(size=1024):
    """Grey-blue plating with seams, rivets and grime; tileable, meant for world UV at 20 m per tile."""
    base, brushed, grime, seam, lip, _, shade = deck_layers(size)
    rgb = np.stack([0.105 + 0.022 * base, 0.118 + 0.024 * base, 0.138 + 0.028 * base], axis=-1)
    rgb += (brushed - 0.5)[:, :, None] * 0.012
    rgb *= (0.86 + 0.28 * grime)[:, :, None]
    rgb[seam] *= 0.55
    rgb[lip] *= 1.18
    rgb *= shade[:, :, None]
    return Image.fromarray((np.clip(rgb, 0.0, 1.0) * 255).astype(np.uint8), "RGB")


def deck_detail(size=1024):
    """124: relief and roughness of deck_panels, from the same seams and rivets."""
    base, brushed, grime, seam, lip, rivet, _ = deck_layers(size)
    height = 0.05 * brushed + 0.3 * lip - 1.0 * seam + 0.6 * (rivet & ~seam)
    # The central difference over the edge of a seam gives 0.5 to 0.65: about 25 degrees
    strength = np.tan(np.radians(25)) / 0.55
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5
    n = np.stack([-dx * strength, -dy * strength, np.ones_like(dx)], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    rough = 0.35 + 0.25 * base
    rough[seam] = 0.8
    rough += 0.15 * np.clip((grime - 0.5) * 3.0, 0, 1)
    out = np.stack([n[..., 0] * 0.5 + 0.5, n[..., 1] * 0.5 + 0.5, np.clip(rough, 0, 1)], axis=-1)
    return Image.fromarray(np.round(out * 255).astype(np.uint8), "RGB")


def hull_wall(size=HULL_SIZE):
    """124: panels in three sizes, vents, pipe runs and dirt streaks on the hull, 88 x 22 m; alpha is 0 in the windows."""
    w, h = size
    rng = np.random.default_rng(124)
    x_m = (np.arange(w) + 0.5) / w * 88.0
    z_m = (np.arange(h) + 0.5) / h * 22.0  # metres below the top
    rgb = np.empty((h, w, 3))
    rgb[...] = (0.125, 0.138, 0.158)
    line = max(1, w // 1024)

    def area(x0, x1, z0, z1):
        return slice(int(z0 / 22 * h), int(z1 / 22 * h)), slice(int(x0 / 88 * w), int(x1 / 88 * w))

    # Belts of panels: height of the belt and length of its panels in m
    top = 0.0
    for height, length in ((4.0, 8.0), (5.5, 4.0), (2.5, 2.0), (4.0, 8.0), (3.5, 4.0), (2.5, 2.0)):
        for i in range(int(88 / length)):
            block = area(i * length, (i + 1) * length, top, top + height)
            rgb[block] *= rng.uniform(0.72, 1.25)
            rgb[block][:line] *= 1.35  # lit upper edge
            rgb[block][-line:] *= 0.35
            rgb[block][:, :line] *= 0.4
        top += height
    # Vent fields: dark slats
    for x0 in (10.5, 38.0, 57.5, 79.0):
        block = area(x0, x0 + 5.0, 17.0, 20.5)
        slats = ((z_m[block[0]] * 2.5) % 1.0 < 0.55)[:, None]
        rgb[block] = np.where(slats[:, :, None], 0.03, rgb[block] * 1.2)
    # Pipe runs between the window rows and under them: round shading across the pipe
    for z0, d in ((9.6, 0.5), (10.3, 0.35), (15.6, 0.6)):
        block = area(0, 88, z0, z0 + d)
        across = np.linspace(-1, 1, block[0].stop - block[0].start)[:, None, None]
        rgb[block] = np.array((0.17, 0.18, 0.20)) * (0.25 + 1.0 * np.sqrt(np.clip(1 - (across + 0.35) ** 2, 0, 1)))
        for x0 in np.arange(2.0, 88.0, 8.0):  # clamps
            rgb[area(x0, x0 + 0.3, z0 - 0.1, z0 + d + 0.1)] *= 0.5
    # Dirt runs down from the seams
    streak = noise2d(h, w, 256, rng)[:1].repeat(h, axis=0) * 0.6 + noise2d(h, w, 64, rng) * 0.4
    rgb *= (0.72 + 0.5 * streak)[:, :, None]

    pitch = 88.0 / HULL_WINDOWS
    lit = np.zeros((h, w))
    across = np.abs(x_m % pitch - pitch / 2)
    for z0, z1 in HULL_ROWS:
        mid = np.abs(z_m - (z0 + z1) / 2)
        frame = (mid < (z1 - z0) / 2 + 0.2)[:, None] & (across < 0.8)[None, :]
        pane = (mid < (z1 - z0) / 2)[:, None] & (across < 0.6)[None, :]
        rgb[frame] = (0.05, 0.055, 0.065)
        rgb[pane] = (0.015, 0.02, 0.028)
        lit[pane] = 1.0
    # Alpha is 0 in the windows, not 1: the PNG import of Unreal repaints the colour wherever alpha is 0
    out = np.concatenate([np.clip(rgb, 0, 1), 1 - lit[:, :, None]], axis=-1)
    return Image.fromarray((out * 255).astype(np.uint8), "RGBA")


def planet_day(size=PLANET_SIZE, source=PLANET_SOURCE):
    """124: the planet, equirectangular, clouds baked in. Blue Marble with its deserts drawn towards grey-brown (nothing
    yellow in this game), or a drawn planet while the picture is missing."""
    w, h = size
    rng = np.random.default_rng(1968)
    if source and os.path.exists(source):
        image = Image.open(source).convert("RGB").resize(size, Image.LANCZOS)
        hsv = np.asarray(image.convert("HSV")).astype(np.float32)
        hue = hsv[..., 0] * 360 / 255
        desert = np.clip((hue - 15) / 15, 0, 1) * np.clip((75 - hue) / 15, 0, 1)  # full from 30 to 60 degrees
        hsv[..., 1] *= 1 - 0.6 * desert
        rgb = np.asarray(Image.fromarray(hsv.astype(np.uint8), "HSV").convert("RGB")).astype(np.float32) / 255
    else:
        height = octaves(h, w, 6, rng, 7)
        land = np.clip((height - 0.52) * 60, 0, 1)[:, :, None]
        rise = np.clip((height - 0.52) * 5, 0, 1)[:, :, None]
        ground = np.array((0.10, 0.16, 0.10)) * (1 - rise) + np.array((0.30, 0.29, 0.28)) * rise
        rgb = (np.array((0.02, 0.07, 0.20)) * (1 - land) + ground * land).astype(np.float32)
    # Clouds: fine noise pushed around by a coarser one, so it curls, and gathered in fronts by a third
    noise = octaves(h, w, 24, rng, 6)
    push = [((octaves(h, w, 7, rng, 4) - 0.5) * w * 0.12).astype(int) for _ in range(2)]
    noise = noise[np.clip(np.arange(h)[:, None] + push[0], 0, h - 1), (np.arange(w)[None, :] + push[1]) % w]
    noise = noise + 0.8 * (octaves(h, w, 8, rng, 4) - 0.5)
    cover = np.clip((noise - np.quantile(noise, 0.50)) / 0.24, 0, 1)
    cover = (cover * cover * (3 - 2 * cover))[:, :, None]
    rgb = rgb * (1 - cover) + 0.95 * cover
    return Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8), "RGB")


def road_grating(size=512):
    """Perforated steel grating in 2 m plates, meant for world UV at 8 m per tile. Every other row of slots
    is shifted by half a step, so the surface reads as a grid and not as stripes."""
    rng = np.random.default_rng(27)
    cell = size // 4  # 2 m plates at 8 m per tile
    rgb = np.empty((size, size, 3))
    rgb[...] = (0.20, 0.21, 0.225)
    brushed = tileable_noise(size, 48, rng)
    rgb += (brushed - 0.5)[:, :, None] * 0.018
    grime = tileable_noise(size, 5, rng)
    rgb *= (0.9 + 0.2 * grime)[:, :, None]

    # Slots: 64 steps across the tile, each slot two steps wide and half a step high. At 8 m per tile a
    # step is 12.5 cm, the pitch of a real grating; coarser openings read as a conveyor belt
    step = size // 64
    yy, xx = np.mgrid[0:step, 0:2 * step]
    slot = ((yy - step * 0.5) / (step * 0.3)) ** 2 + ((xx - step) / (step * 0.85)) ** 2 < 1.0
    hole = np.zeros((size, size), bool)
    for row in range(0, size, step):
        offset = step if (row // step) % 2 else 0
        for col in range(0, size, 2 * step):
            ys = (np.arange(step) + row) % size
            xs = (np.arange(2 * step) + col + offset) % size
            block = hole[np.ix_(ys, xs)]
            block[slot] = True
            hole[np.ix_(ys, xs)] = block
    rgb[hole] *= 0.25
    lip = hole & ~np.roll(hole, -1, axis=0)  # the bar below a slot catches the light
    rgb[lip] *= 1.35
    rgb[~hole & np.roll(hole, -1, axis=0)] *= 0.8  # shadow above every slot

    # Plate seams and a bolt in every plate corner, like the deck but coarser
    coords = np.arange(size)
    seam = ((coords % cell) < 2)[:, None] | ((coords % cell) < 2)[None, :]
    rgb[seam] *= 0.6
    yy, xx = np.ogrid[-4:5, -4:5]
    bolt = np.ones((9, 9))
    bolt[(yy * yy + xx * xx) < 12] = 1.45
    bolt[0, :] *= 0.75
    row = np.arange(-4, 5)
    for py in range(4):
        for px in range(4):
            for y, x in (((py + 0.5) * cell, px * cell), (py * cell, (px + 0.5) * cell)):
                rgb[np.ix_((row + int(y)) % size, (row + int(x)) % size)] *= bolt[:, :, None]

    return Image.fromarray((np.clip(rgb, 0.0, 1.0) * 255).astype(np.uint8), "RGB")


def noise2d(h, w, cells, rng):
    """Bilinear value noise, `cells` cells wide and half as many high, wrapping left to right."""
    gw, gh = cells, max(1, cells // 2)
    grid = rng.random((gh + 1, gw + 1)).astype(np.float32)
    grid[:, -1] = grid[:, 0]
    xs = np.arange(w) * gw / w
    ys = np.arange(h) * gh / h
    x0 = xs.astype(int)
    y0 = ys.astype(int)
    fx = xs - x0
    fy = ys - y0
    fx = fx * fx * (3 - 2 * fx)
    fy = fy * fy * (3 - 2 * fy)
    fx = fx[None, :]
    fy = fy[:, None]
    a = grid[np.ix_(y0, x0)]
    b = grid[np.ix_(y0, x0 + 1)]
    c = grid[np.ix_(y0 + 1, x0)]
    d = grid[np.ix_(y0 + 1, x0 + 1)]
    top = a * (1 - fx) + b * fx
    bottom = c * (1 - fx) + d * fx
    return (top * (1 - fy) + bottom * fy).astype(np.float32)


def octaves(h, w, cells, rng, count=5):
    """Summed noise, 0..1: big soft clouds plus fine grain."""
    total = np.zeros((h, w), np.float32)
    amp, norm = 1.0, 0.0
    for o in range(count):
        total += noise2d(h, w, cells * 2 ** o, rng) * amp
        norm += amp
        amp *= 0.55
    return total / norm


def unit(v):
    v = np.asarray(v, np.float32)
    return v / np.linalg.norm(v)


def sky_directions(size):
    """Direction on the unit sphere for every pixel of an equirectangular image."""
    w, h = size
    lon = (np.arange(w) + 0.5) / w * 2 * np.pi
    lat = (0.5 - (np.arange(h) + 0.5) / h) * np.pi
    clat = np.cos(lat)[:, None]
    return np.stack([np.cos(lon)[None, :] * clat,
                     np.sin(lon)[None, :] * clat,
                     np.repeat(np.sin(lat)[:, None], w, axis=1)], axis=-1).astype(np.float32)


def star_sky(size=SKY_SIZE):
    """Equirectangular sky: Milky Way band with dust lanes, two nebulae and a spiral galaxy; the stars come from the shader (124)."""
    w, h = size
    rng = np.random.default_rng(26)
    dirs = sky_directions(size)

    # Milky Way: the distance to a ribbon that swings up and down with the azimuth. A wobbling ribbon
    # instead of the great circle of a real galaxy, so some stretch of it is above the deck wherever
    # the rider looks on the ring
    lat = np.arcsin(np.clip(dirs[..., 2], -1, 1))
    lon = np.arctan2(dirs[..., 1], dirs[..., 0])
    elevation = band_height(lon)
    band = np.exp(-((lat - elevation) / BAND_WIDTH) ** 2).astype(np.float32)
    clouds = octaves(h, w, 5, rng)
    clumps = octaves(h, w, 40, rng, 3)
    dust = np.clip((octaves(h, w, 14, rng, 6) - 0.42) * 4.0, 0, 1)  # dark lanes through the band
    glow = band * (0.2 + 1.3 * (0.15 * clouds + 0.85 * clumps)) * np.clip(1 - 0.72 * dust, 0.18, 1)
    # Core: the galaxy is brighter around one azimuth, where its centre would be
    core = np.exp(-(np.remainder(lon - 1.0 + np.pi, 2 * np.pi) - np.pi) ** 2 / 0.55 ** 2)
    glow = glow * (0.85 + 0.5 * core * band)
    # Keep the band below full white: a clipped band turns into one flat plate that blooms over the sky
    glow = np.clip(glow, 0, 0.8)

    rgb = np.zeros((h, w, 3), np.float32)
    rgb += (0.012 + 0.02 * clouds)[:, :, None]  # faint background glow, never pure black
    rgb += glow[:, :, None] * np.array([0.5, 0.53, 0.62], np.float32)

    # Nebulae: two soft coloured clouds off the band, so the sky has colour away from the Milky Way
    for direction, colour, radius in (([-0.8, 0.45, 0.25], (0.55, 0.16, 0.42), 0.22),
                                      ([0.55, 0.72, -0.35], (0.12, 0.42, 0.5), 0.18)):
        distance = np.arccos(np.clip(np.einsum("hwc,c->hw", dirs, unit(direction)), -1, 1))
        shape = np.exp(-(distance / radius) ** 2) ** 1.5
        rgb += (shape * (0.35 + 0.9 * clouds))[:, :, None] * np.array(colour, np.float32) * 0.55

    rgb = paint_galaxy(rgb, dirs, rng)
    return Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8), "RGB")


def paint_galaxy(rgb, dirs, rng):
    """54.9: a spiral galaxy hanging in the sky instead of the black hole — a warm core in a tilted disc,
    two blue-white arms with dust lanes between them, and a faint halo around it all. Seen at an
    inclination, so the disc reads as an ellipse and not as a circle on the dome."""
    centre = unit(GALAXY_CENTRE)
    cosine = np.einsum("hwc,c->hw", dirs, centre)
    angle = np.arccos(np.clip(cosine, -1, 1))
    # Local frame on the dome: u across the disc, v along the short axis. Dividing v by cos(inclination)
    # turns the circle of the dome back into the disc seen at an angle
    side = unit(np.cross(centre, [0, 0, 1]))
    up = np.cross(side, centre)
    u = np.einsum("hwc,c->hw", dirs, side)
    v = np.einsum("hwc,c->hw", dirs, up)
    tilt = 0.45  # cos of the inclination: 0 would be edge-on, 1 face-on
    x = u
    y = v / tilt
    r = np.sqrt(x * x + y * y)
    phi = np.arctan2(y, x)
    reach = 0.16  # angular radius of the visible disc in rad, about 9 degrees
    s = r / reach

    # Two arms wound the way a spiral winds: the phase shifts with the logarithm of the radius
    wind = 2 * (phi - 2.6 * np.log(np.maximum(s, 1e-3)) + 0.6)
    arms = (0.5 + 0.5 * np.cos(wind)) ** 1.6
    disc = np.exp(-s * 2.1) * (0.35 + 0.9 * arms)
    # Dust: the lanes trail each arm on its outer edge, darker than the arm is bright
    lane = (0.5 + 0.5 * np.cos(wind + 1.5)) ** 6
    dust = lane * np.exp(-s * 1.6) * 0.75
    disc *= np.clip(1 - dust, 0.25, 1)

    # Core: a small bright bulge, warm, with the disc's light piling up around it
    core = np.exp(-(s / 0.16) ** 2) * 1.9 + np.exp(-(s / 0.05) ** 2) * 1.2
    halo = np.exp(-(s / 0.55) ** 2) * 0.16

    warm = np.array([1.0, 0.86, 0.66], np.float32)
    cool = np.array([0.66, 0.76, 1.0], np.float32)
    # The arms stay cool, the core is warm: the sky does not turn into one beige blob
    blend = np.clip(core / (core + disc + 1e-3), 0, 1)[:, :, None]
    colour = cool[None, None, :] * (1 - blend) + warm[None, None, :] * blend
    glow = (disc * 0.85 + core * 0.55) * (0.85 + 0.3 * noise2d(dirs.shape[0], dirs.shape[1], 90, rng))
    # u and v only flip sign at the opposite direction, so r and the two-armed pattern repeat there: the
    # whole disc would hang a second time on the far side of the dome. Window by the angle to the centre and
    # only the one galaxy remains
    window = np.clip((0.5 - angle) / 0.08, 0, 1)
    glow *= window
    halo *= window
    rgb += glow[:, :, None] * colour + halo[:, :, None] * cool * 0.7
    return rgb


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, make in (("deck_panels", deck_panels), ("deck_detail", deck_detail), ("road_grating", road_grating),
                       ("hull_wall", hull_wall), ("star_sky", star_sky), ("planet_day", planet_day)):
        image = make()
        path = os.path.join(OUT, name + ".png")
        image.save(path)
        print(path, image.size)


def selftest():
    """The plating must stay in range, tile at the edges and keep its seams."""
    image = deck_panels(256)
    a = np.asarray(image).astype(float) / 255.0
    assert a.shape == (256, 256, 3), a.shape
    assert a.min() >= 0.0 and a.max() <= 1.0
    # Seam at x = 0 must be darker than the panel centre
    assert a[:, 0].mean() < a[:, 16].mean(), (a[:, 0].mean(), a[:, 16].mean())
    # Tiling: the seam pattern repeats every panel, so column 0 and column 32 are both seams
    assert abs(a[:, 0].mean() - a[:, 32].mean()) < 0.05, (a[:, 0].mean(), a[:, 32].mean())

    # 124: the relief belongs to the plating: its seams lie in the same columns, tilt by about 25 degrees and tile
    detail = np.asarray(deck_detail(256)).astype(float) / 255.0
    slope = np.hypot(detail[..., 0] * 2 - 1, detail[..., 1] * 2 - 1)
    assert 0.35 < slope[16, 255] < 0.5 and slope[16, 14:20].max() < 0.1, (slope[16, 255], slope[16, 14:20].max())
    for column in range(0, 256, 32):
        assert a[:, column].mean() < a[:, column + 16].mean()
        assert detail[:, column, 2].mean() > detail[:, column + 16, 2].mean() + 0.1
    assert (np.hypot(*(detail[..., k] * 2 - 1 for k in (0, 1))) < 1).all()

    # Hull wall: windows only in their rows, HULL_WINDOWS of them, and the wall itself has contrast
    hull = np.asarray(hull_wall((1024, 512))).astype(float) / 255.0
    assert hull.shape == (512, 1024, 4) and set(np.unique(hull[..., 3])) == {0.0, 1.0}
    rows = 1 - hull[..., 3].min(axis=1)
    assert rows[int(6.8 / 22 * 512)] == 1 and rows[int(10 / 22 * 512)] == 0 and rows[int(13.4 / 22 * 512)] == 1
    line = 1 - hull[int(6.8 / 22 * 512), :, 3]
    assert int((np.diff(line) > 0).sum()) == HULL_WINDOWS, (np.diff(line) > 0).sum()
    assert hull[..., :3].std() > 0.02

    # Planet, both the drawn one and (when it is there) the picture: wraps, half clouded, blue
    for source in (None, PLANET_SOURCE):
        planet = np.asarray(planet_day((512, 256), source)).astype(float) / 255.0
        assert planet.shape == (256, 512, 3)
        step = np.abs(np.diff(planet, axis=1)).mean()  # an ordinary column to the next
        assert np.abs(planet[:, 0] - planet[:, -1]).mean() < 0.01 + 1.5 * step, (np.abs(planet[:, 0] - planet[:, -1]).mean(), step)
        clouds = (planet.min(axis=2) > 0.5).mean()  # with the snow
        assert 0.2 < clouds < 0.6, clouds
        assert planet[..., 2].mean() > planet[..., 0].mean()

    # Road: the holes must be clearly darker than the bars, the plate seams must show and repeat
    road = np.asarray(road_grating(256)).astype(float) / 255.0
    assert road.shape == (256, 256, 3), road.shape
    assert road.min() >= 0.0 and road.max() <= 1.0
    # The darkest fifth is the slots: an absolute cutoff would only measure the grime noise and would
    # break as soon as the steel gets lighter
    gray = road.mean(axis=2)
    holes = gray <= np.percentile(gray, 20)
    assert gray[holes].mean() < 0.6 * gray[~holes].mean(), (gray[holes].mean(), gray[~holes].mean())
    assert road[:, 0].mean() < 0.85 * road[:, 32].mean(), (road[:, 0].mean(), road[:, 32].mean())
    assert abs(road[:, 0].mean() - road[:, 64].mean()) < 0.05, (road[:, 0].mean(), road[:, 64].mean())

    sky = np.asarray(star_sky((512, 256))).astype(float) / 255.0
    assert sky.shape == (256, 512, 3), sky.shape
    assert sky.max() > 0.75, sky.max()  # core of the galaxy
    assert sky.mean() < 0.25, sky.mean()  # space stays dark
    # The Milky Way band must stand out against the rest of the sky
    dirs = sky_directions((512, 256))
    lat = np.arcsin(np.clip(dirs[..., 2], -1, 1))
    lon = np.arctan2(dirs[..., 1], dirs[..., 0])
    band = np.abs(lat - band_height(lon)) < BAND_WIDTH * 0.5
    assert sky[band].mean() > 2.0 * sky[~band].mean(), (sky[band].mean(), sky[~band].mean())
    # The band must stay above the horizon over the whole ring, otherwise the deck hides it
    assert band_height(np.linspace(-np.pi, np.pi, 361)).min() > 0.1, band_height(lon).min()
    # 54.9: the galaxy must sit there as a bright core in a fainter disc, and the disc has to be an ellipse:
    # wider sideways (u) than towards the zenith (v), or it reads as a round smudge and not as a galaxy seen
    # at an angle.
    # First in the finished sky (the core is there, about 0.9 against 0.04 without it), then isolated, so
    # the ellipse is measured without the band
    centre = unit(GALAXY_CENTRE)
    to_centre = np.arccos(np.clip(np.einsum("hwc,c->hw", dirs, centre), -1, 1))
    assert sky[to_centre < 0.02].mean() > 0.5, sky[to_centre < 0.02].mean()
    gal = paint_galaxy(np.zeros_like(sky), dirs, np.random.default_rng(54))
    side = unit(np.cross(centre, [0, 0, 1]))
    up = np.cross(side, centre)
    u = np.einsum("hwc,c->hw", dirs, side)
    v = np.einsum("hwc,c->hw", dirs, up)
    r = np.sqrt(u * u + v * v)
    assert gal[r < 0.02].mean() > 0.35, gal[r < 0.02].mean()
    assert gal[(r > 0.05) & (r < 0.12)].mean() > 0.03, gal[(r > 0.05) & (r < 0.12)].mean()
    across = gal[(np.abs(u - 0.10) < 0.012) & (np.abs(v) < 0.012)].mean()
    along = gal[(np.abs(v - 0.10) < 0.012) & (np.abs(u) < 0.012)].mean()
    assert across > 1.5 * along, (across, along)
    # It has to be a galaxy and not a lamp: the core is far brighter than the disc out at the arms
    assert gal[r < 0.02].mean() > 4.0 * gal[(r > 0.10) & (r < 0.16)].mean(), \
        (gal[r < 0.02].mean(), gal[(r > 0.10) & (r < 0.16)].mean())
    # ... and only once: r repeats at the opposite point of the dome, so the galaxy would hang a
    # second time 180 degrees away if it were not windowed by the angle to its centre
    far = np.arccos(np.clip(np.einsum("hwc,c->hw", dirs, -centre), -1, 1))
    assert gal[far < 0.3].max() < 0.02, gal[far < 0.3].max()
    # The galaxy must hang above the horizon, otherwise the deck hides it
    assert centre[2] > 0.25
    print("make_space_textures selftest ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        main()
