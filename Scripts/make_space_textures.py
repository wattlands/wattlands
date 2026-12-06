"""Draws the textures of the space-station world into RawAssets/Space (Pillow + numpy, CC0 by construction).

deck_panels.png: tileable plating for the deck, walkway and hull. Panels 8 x 8 per texture, seams, rivets
                 and grime, so the deck does not read as one flat grey.
road_grating.png: the station road surface: perforated steel grating in 2 m plates, so the lap does not
                 ride on asphalt. Tileable, 8 m per tile.
star_sky.png:    4096 x 2048 equirectangular sky for the sky dome (26.3): stars in three brightness
                 classes, the Milky Way as a band with dust lanes, two nebulae, a planet and a spiral
                 galaxy seen at an inclination (54.9, in place of the black hole of 26.3). Everything is
                 computed in directions on the unit sphere, so nothing distorts at the poles.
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
# hangs just below the ribbon, the planet lower still. Elevations in rad, +Z is up
BAND_HEIGHT = 0.38
BAND_WOBBLE = (0.16, 0.05)
BAND_WIDTH = 0.10


def sky_dir(elevation, azimuth):
    """Unit direction from an elevation and an azimuth in rad."""
    return np.array([np.cos(elevation) * np.cos(azimuth),
                     np.cos(elevation) * np.sin(azimuth),
                     np.sin(elevation)], np.float32)


GALAXY_CENTRE = sky_dir(0.32, 1.05)
PLANET_CENTRE = sky_dir(0.21, 3.6)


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


def deck_panels(size=1024):
    """Grey-blue plating with seams, rivets and grime; tileable, meant for world UV at 20 m per tile."""
    rng = np.random.default_rng(26)
    cell = size // PANELS
    # Base: per-panel brightness variation, then brushed detail and coarse grime
    panel = rng.random((PANELS, PANELS))
    panel = (panel - panel.min()) / max(1e-6, panel.max() - panel.min())
    base = np.repeat(np.repeat(panel, cell, axis=0), cell, axis=1)
    rgb = np.stack([0.105 + 0.022 * base, 0.118 + 0.024 * base, 0.138 + 0.028 * base], axis=-1)
    brushed = tileable_noise(size, 64, rng)
    rgb += (brushed - 0.5)[:, :, None] * 0.012
    grime = tileable_noise(size, 6, rng)
    rgb *= (0.86 + 0.28 * grime)[:, :, None]

    # Seams: two pixels of dark groove on every panel border, a light lip on the outer side
    coords = np.arange(size)
    on_seam_y = (coords % cell) < 2
    on_seam_x = (coords % cell) < 2
    seam = on_seam_y[:, None] | on_seam_x[None, :]
    lip = ((coords % cell) == 2)[:, None] | ((coords % cell) == 2)[None, :]
    rgb[seam] *= 0.55
    rgb[lip & ~seam] *= 1.18

    # Rivets: every quarter panel a small dome on the seam, darker on the side facing the light. Placed
    # through a wrapped index grid, so a rivet on the border is drawn on both edges and still tiles.
    yy, xx = np.ogrid[-3:4, -3:4]
    patch = np.ones((7, 7))
    patch[(yy * yy + xx * xx) < 6] = 1.35
    patch[0, :] *= 0.8
    overlay = np.ones((size, size))
    row = np.arange(-3, 4)
    for py in range(PANELS):
        for px in range(PANELS):
            for k in (0.25, 0.75):
                for y, x in (((py + k) * cell, px * cell), (py * cell, (px + k) * cell)):
                    ys = (row + int(y)) % size
                    xs = (row + int(x)) % size
                    overlay[np.ix_(ys, xs)] *= patch
    rgb *= overlay[:, :, None]

    rgb = np.clip(rgb, 0.0, 1.0)
    return Image.fromarray((rgb * 255).astype(np.uint8), "RGB")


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
    """Equirectangular sky: Milky Way band with dust lanes, two nebulae, stars, one planet and a spiral galaxy."""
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

    # Stars: brighter where the band runs, three brightness classes, warm and cold ones mixed in
    count = int(w * h / 120)
    z = rng.uniform(-1, 1, count)
    lon = rng.uniform(0, 2 * np.pi, count)
    r = np.sqrt(1 - z * z)
    star_dirs = np.stack([r * np.cos(lon), r * np.sin(lon), z], axis=-1).astype(np.float32)
    density = 0.35 + 0.45 * np.exp(-((np.arcsin(np.clip(star_dirs[:, 2], -1, 1))
                                    - band_height(np.arctan2(star_dirs[:, 1], star_dirs[:, 0]))) / 0.3) ** 2)
    keep = rng.random(count) < density
    star_dirs = star_dirs[keep]
    count = len(star_dirs)
    bright = np.where(rng.random(count) < 0.01, rng.uniform(0.9, 1.7, count),
                      np.where(rng.random(count) < 0.08, rng.uniform(0.3, 0.65, count),
                               rng.uniform(0.08, 0.3, count))).astype(np.float32)
    tint = rng.uniform(0.85, 1.15, (count, 3)).astype(np.float32)
    tint[:, 1] *= rng.uniform(0.95, 1.05, count)
    px = ((np.arctan2(star_dirs[:, 1], star_dirs[:, 0]) % (2 * np.pi)) / (2 * np.pi) * w).astype(int) % w
    py = ((0.5 - np.arcsin(star_dirs[:, 2]) / np.pi) * h).astype(int).clip(0, h - 1)
    for dy, dx, weight in ((0, 0, 1.0), (0, -1, 0.25), (0, 1, 0.25), (-1, 0, 0.25), (1, 0, 0.25)):
        np.add.at(rgb, ((py + dy).clip(0, h - 1), (px + dx) % w), bright[:, None] * tint * weight)

    rgb = paint_planet(rgb, dirs, rng)
    rgb = paint_galaxy(rgb, dirs, rng)
    return Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8), "RGB")


def paint_planet(rgb, dirs, rng):
    """A banded gas giant in the sky, 20 degrees up: latitude bands, terminator, thin atmosphere rim."""
    centre = unit(PLANET_CENTRE)
    radius = 0.2  # angular radius in rad, about 11 degrees
    cosine = np.einsum("hwc,c->hw", dirs, centre)
    angle = np.arccos(np.clip(cosine, -1, 1))
    inside = angle < radius
    if not inside.any():
        return rgb
    # Impact parameter: 0 in the middle of the disc, 1 at its edge. The surface normal of the visible
    # hemisphere follows from it; taking the pixel direction itself would only vary with the angle around
    # the centre and paint streaks that meet in the middle
    r = np.clip(np.sin(angle) / np.sin(radius), 0, 1)
    forward = centre
    side = unit(np.cross(forward, [0, 0, 1]))
    up = np.cross(side, forward)
    tangent = dirs - cosine[:, :, None] * forward[None, None, :]
    tangent /= np.maximum(np.linalg.norm(tangent, axis=-1), 1e-6)[:, :, None]
    local_x = r * np.einsum("hwc,c->hw", tangent, side)
    local_y = r * np.einsum("hwc,c->hw", tangent, up)
    local_z = np.sqrt(np.clip(1 - r * r, 0, 1))

    # Bands: latitude stripes over the sunlit half, warm and cool. The noise only ruffles the band edges
    h, w = dirs.shape[:2]
    bands = 0.5 + 0.5 * np.sin(local_y * 14 + 0.12 * noise2d(h, w, 80, rng) * 14)
    colour = np.stack([0.95 - 0.3 * bands, 0.78 - 0.28 * bands, 0.5 - 0.26 * bands], axis=-1).astype(np.float32)
    normal = local_x[:, :, None] * side + local_y[:, :, None] * up + local_z[:, :, None] * forward
    light = np.einsum("hwc,c->hw", normal, unit([-0.55, 0.25, 0.79]))  # sun from the upper left
    body = colour * np.clip(light * 1.15 + 0.18, 0, 1)[:, :, None]
    # Rim: the atmosphere seen from the side, bright along the lit limb and fading inwards
    rim = np.exp(-(local_z / 0.1) ** 2) * np.clip(light + 0.3, 0, 1)
    body += (rim * 0.9)[:, :, None] * np.array([0.45, 0.7, 1.0], np.float32)
    return np.where(inside[:, :, None], body, rgb)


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
    for name, make in (("deck_panels", deck_panels), ("road_grating", road_grating), ("star_sky", star_sky)):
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
    assert sky.max() > 0.75, sky.max()  # stars reach full brightness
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
    # the ellipse is measured without stars and band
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
    # Planet and galaxy must hang above the horizon, otherwise the deck hides them
    assert unit(PLANET_CENTRE)[2] > 0.15 and centre[2] > 0.25
    print("make_space_textures selftest ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        main()
