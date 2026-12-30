"""Draws the rider's own textures into RawAssets/Rider/Textures (Pillow + numpy, like make_ads.py).

The figure has cylindrical UV0 (U around the body axis, V = 1 - height / 1.8 m: glTF V runs downwards
and the engine keeps the mesh's UV0 as it is), so one tile follows the whole mesh. Everything is
generated here, no downloaded textures:
- T_RiderCloth_N   knit weave as a tangent-space normal map (jersey)
- T_RiderCloth_R   the same weave as roughness, so the thread tops catch the light
- T_RiderFolds_N   folds of the kit at waist, hip and armpits, one tile over the whole body (107.2)
- T_RiderJersey_P  print mask: white keeps the kit color, black bands are printed darker
                   (chevron across the chest, two stripes at the hem; 1.8 m of height spans the print)
- T_RiderSkin_N    pores and fine wrinkles as a tangent-space normal map
- T_RiderSkin_M    R mottling, G gloss of the skin (129.4)
- T_RiderFace_M    face mask for UV1 (38.14): R brows and stubble (in the eye atlas: pupil), G lips, B sclera,
                   A iris
- T_RiderHair_N/_M hair strands along V as normal map and shade mask (100.4, M_RiderHair)
The tiles are seamless by construction (integer sine cycles per tile; the knit's faint grain and the hair
strands are random, wrapped with np.roll and whole cycles in V), so no seam shows where the UV wraps around the body or
where a tile repeats.
Usage:
  python3 -I Scripts/make_rider_textures.py
  python3 -I Scripts/make_rider_textures.py --selftest   (seam and print position, check.sh)
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Rider", "Textures")
SIZE = 512    # weave and skin tile; one pixel is about 0.15 mm on the body
PRINT = 1024  # the print spans the full 1.8 m height, thin stripes need the higher resolution


def waves(size, terms):
    """Sum of tilted sine waves, integer cycles per tile: the result tiles seamlessly.
    terms: (cycles_x, cycles_y, amplitude, phase)."""
    y, x = np.mgrid[0:size, 0:size] / float(size)
    h = np.zeros((size, size))
    for fx, fy, amplitude, phase in terms:
        h += amplitude * np.sin(2.0 * np.pi * (fx * x + fy * y) + phase)
    return h


def normal_map(height, strength):
    """Tangent-space normal from central differences with wrap-around, so the tile edge has no seam.
    Green is -dh/dV, the DirectX and Unreal convention; a glTF/OpenGL map has it the other way round,
    which is why the importer flips the ones it reads."""
    height = height / np.ptp(height)
    gx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * strength
    gy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * strength
    n = np.dstack((-gx, -gy, np.ones_like(height)))
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return n * 0.5 + 0.5  # 0..1 like every other map, save() scales to 255


def save(data, name):
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name)
    Image.fromarray((data * 255.0 + 0.5).astype(np.uint8)).save(path)
    print(path)


def cloth():
    """Knit: 30 courses across the tile, two diagonal thread families crossing them, fibre fuzz on top.
    Roughness follows the weave for the close view and a few-centimetre wave for the sheen from
    further away: a uniform roughness reads as plastic in the garage."""
    rng = np.random.default_rng(7)
    h = waves(SIZE, [(0, 30, 0.55, 0.0), (0, 60, 0.12, 1.7), (26, 12, 0.18, 0.4), (26, -12, 0.18, 2.1)])
    h += rng.normal(0.0, 0.04, (SIZE, SIZE))  # too faint to show a tile edge
    normal = normal_map(h, 0.7)  # 129.4: at 1.5 the courses drew contour lines round the body a few metres away
    sheen = waves(SIZE, [(3, 4, 0.50, 0.7), (5, -3, 0.35, 1.9), (2, -6, 0.20, 2.6)])
    smooth = 0.55 * (h - h.min()) / np.ptp(h) + 0.45 * (sheen - sheen.min()) / np.ptp(sheen)
    return normal, 0.82 + 0.18 * smooth  # multiplied with RoughnessFactor in the material


FOLDS = 1024


def folds():
    """107.2: the folds of the kit, one tile over the whole body (UV0: U around it, V down 1.8 m). A stooped rider's
    jersey bunches across the waist and pulls in slanted folds from the armpits; the shorts crease at the hip.
    Ridges are sines bent by slower sines: sharp on top, wide between, whole cycles in U so the seam closes."""
    y, x = np.mgrid[0:FOLDS, 0:FOLDS] / float(FOLDS)
    z = (1.0 - y) * 1.8  # height on the body in metres
    tau = 2.0 * np.pi

    def ridges(phase):
        return (1.0 - np.abs(np.sin(phase))) ** 1.6

    def band(center, width):
        return np.exp(-((z - center) / width) ** 2)

    bend = 1.5 * np.sin(tau * x + 2.2) + 0.9 * np.sin(tau * 2 * x + 0.6) + 0.6 * np.sin(tau * 5 * x + 7.0 * z + 1.9) + 0.35 * np.sin(tau * 9 * x - 11.0 * z)
    # A fold runs a hand's width and ends: patches, not hoops around the body
    patch = np.clip(0.5 + 0.5 * np.sin(tau * 3 * x + 13.0 * z + 0.4) + 0.4 * np.sin(tau * 7 * x - 21.0 * z + 2.0), 0.0, 1.0)
    waist = band(1.08, 0.09) * patch * ridges(tau * 5.0 * z + bend)
    hip = 0.6 * band(0.90, 0.06) * (1.0 - patch) * ridges(tau * 6.0 * z + 1.3 * bend)
    armpit = 0.8 * band(1.30, 0.10) * (0.4 + 0.6 * patch) * ridges(tau * (3 * x + 3.0 * z) + 0.6 * bend)
    height = waist + hip + armpit
    # 129.4: the side seams of the jersey, from the hem to under the arm
    for u in (0.25, 0.75):
        height -= 0.10 * np.exp(-((x - u) / 0.0018) ** 2) * np.clip((z - 1.0) / 0.01, 0.0, 1.0) * np.clip((1.24 - z) / 0.02, 0.0, 1.0)
    return normal_map(height, 7.0)


def jersey_print():
    """Black is printed as a darker shade of the kit color, white keeps it. U 0.5 is the chest center,
    so the chevron dips there; the stripes sit just above the hem at z 1.005 and 1.045 m."""
    y, x = np.mgrid[0:PRINT, 0:PRINT]
    # The mesh samples a row at its glTF v, and v = 1 - z / 1.8: a row's height in metres is (1 - y/PRINT) * 1.8
    v, u = 1.0 - y / float(PRINT), x / float(PRINT)
    mask = np.ones((PRINT, PRINT))
    # Half-widths in v: 0.02 is a 7 cm band on the chest, 0.008 is 3 cm. Thinner lines vanish into the
    # mip levels at riding distance; the stripes sit 4 cm apart, so they stay two stripes up close
    mask[np.abs(v - (1.245 / 1.8 + 0.06 * np.abs(u - 0.5))) < 0.02] = 0.0
    for z in (1.005, 1.045):
        mask[np.abs(v - z / 1.8) < 0.008] = 0.0
    return mask


def skin():
    """Pores as sharp little domes on long, shallow wrinkles."""
    pores = waves(SIZE, [(37, 29, 0.30, 0.9), (41, -33, 0.30, 2.4), (61, 57, 0.15, 0.2)])
    pores = np.clip(pores, 0.0, None) ** 2
    pores /= pores.max()
    wrinkles = waves(SIZE, [(6, 9, 0.30, 0.3), (11, -7, 0.20, 1.1)])
    return normal_map(0.75 * pores + 0.25 * wrinkles, 1.5)


def skin_tone():
    """129.4: R mottling, the blood under the skin in patches of 1 to 5 cm; G gloss in finer patches. 0.5 is neutral; B is
    unused."""
    blood = waves(256, [(3, 2, 0.5, 0.3), (-2, 4, 0.5, 2.1), (5, -3, 0.35, 1.2), (7, 6, 0.3, 4.0), (-9, 8, 0.2, 0.9), (13, -11, 0.15, 3.3)])
    gloss = waves(256, [(6, 5, 0.4, 1.0), (-8, 7, 0.4, 0.2), (15, -12, 0.3, 2.7), (21, 19, 0.25, 5.0)])
    return np.dstack([(h - h.min()) / np.ptp(h) for h in (blood, gloss, blood)])


def hair():
    """100.4: strands for Rider_Hair. The short cut and the ponytail both run with the height on the
    cylindrical UV0, so strands are columns: each column a random thickness, smoothed with its neighbours
    around the wrap, and pulled in and out along V by integer cycles, so clumps form and the tile repeats
    without a seam. Returns the normal map (strand relief) and a mask: R the per-strand shade (0 dark root
    side of a clump, 1 its lit top), which the material spreads around the hair colour."""
    rng = np.random.default_rng(100)
    cols = rng.normal(0.0, 1.0, SIZE)
    kernel = np.array([0.25, 0.5, 1.0, 0.5, 0.25])
    cols = sum(w * np.roll(cols, k - 2) for k, w in enumerate(kernel))  # strands 2-4 px wide, wrapping
    clump = rng.normal(0.0, 1.0, SIZE)
    clump = sum(np.roll(clump, k) for k in range(-12, 13)) / 25.0  # clumps about 25 strands wide
    y, x = np.mgrid[0:SIZE, 0:SIZE] / float(SIZE)
    cycles = rng.integers(1, 4, SIZE)  # per column 1-3 swells along V: integer, so V wraps too
    phase = rng.uniform(0.0, 2.0 * np.pi, SIZE)
    along = 0.75 + 0.25 * np.sin(2.0 * np.pi * cycles[None, :] * y + phase[None, :])
    height = (cols[None, :] * along + 1.5 * clump[None, :]) * np.ones((SIZE, 1))
    shade = (height - height.min()) / np.ptp(height)
    mask = np.dstack((shade, shade, shade))
    return normal_map(height, 2.0), mask


# 38.14: the face mask. UV1 comes in two parts (make_rider_model.py, face_uv): the head skin is projected
# frontally into the left two thirds, the eyeballs into a small disc atlas in the right one. The tile is
# drawn in mask space (v = 0 at the chin, 1 at the brow) and stored at row (1 - v), so the shader, which
# samples row = glTF V * size, reads the chin at glTF V 1 and the brow at 0 (the export also flips the
# authored V). The face frame is anatomical, not metric: proportions of the brow-to-chin height and the
# head half width, so both figures share the tile.
FACE = 1024
FACE_U = (0.02, 0.64)   # face projection; 0.33 is the middle line, 0.31 maps half the head width
EYE_ATLAS = (0.85, 0.55)  # both eyeballs, sclera radius 0.045, iris 0.022 (89.2)
BROW_U, BROW_W, BROW_V, MOUTH_V = 0.122, 0.052, 0.905, 0.415  # brows over each eye; MOUTH_V on the mouth line
# 89.2: the modelled mouth line sits at v 0.415 in the middle and curves up into the smile (make_rider_model.py,
# smile); at 0.36 and straight the lip band lay on the chin under it and read as a second mouth
SMILE = 1.65  # v the mouth line rises per u^2 off the middle line (129.4: with smile() down from 5 to 1.5 mm)


def face_mask():
    """One RGBA tile for M_RiderSkin: R brows and stubble (mixed towards the hair colour), G lips (lip
    tone), B sclera (white), A iris (eye colour); inside the iris R darkens it to the pupil (89.2). Soft edges keep the blends from banding at close range;
    the neutral value is 0 everywhere, so body parts without a face UV stay plain skin."""
    y, x = np.mgrid[0:FACE, 0:FACE]
    u, v = x / float(FACE), 1.0 - y / float(FACE)  # mask space: row 0 is the brow, v = 0 the chin
    mask = np.zeros((FACE, FACE, 4))
    face = (u > FACE_U[0]) & (u < FACE_U[1]) & (v > 0.0) & (v < 1.0)

    def ellipse(cu, cv, ru, rv, soft=0.003):
        d = np.sqrt(((u - cu) / ru) ** 2 + ((v - cv) / rv) ** 2)
        return np.clip((1.0 - d) / soft, 0.0, 1.0) if soft else (d <= 1.0).astype(float)

    # Brows: an arc over each eye, above the eye line but below the helmet rim. The centres sit over the
    # eyes: face_uv projects them to u 0.452 and 0.209 (38.14 review: 0.064 was half that, so the brows
    # met over the nose as one band)
    for side in (-1.0, 1.0):
        cu = 0.33 + side * BROW_U
        brow = ellipse(cu, BROW_V, BROW_W, 0.016, 0.02)
        # A brow is a band, not a blob: fade its lower edge back out
        brow *= np.clip((v - (BROW_V - 0.012)) / 0.01, 0.0, 1.0)
        mask[..., 0] = np.maximum(mask[..., 0], brow)
    # Stubble on the jaw and sides of the mouth: a low, noisy share of the hair colour, never on the lips
    jaw = np.clip((0.62 - v) / 0.18, 0.0, 1.0) * np.clip((v - 0.05) / 0.12, 0.0, 1.0)
    # 89.2: speckled from seeded noise; the product of two sines before drew a regular net over the chin
    jaw *= 0.10 + 0.20 * np.random.default_rng(89).random((FACE, FACE))
    mv = v - SMILE * (u - 0.33) ** 2  # v measured from the curved mouth line
    # the stubble fades out towards the lips; a hard cut-out drew a light ring round the mouth
    jaw *= 1.0 - np.clip((1.0 - np.sqrt(((u - 0.33) / 0.115) ** 2 + ((mv - MOUTH_V) / 0.045) ** 2)) / 0.5, 0.0, 1.0)
    mask[..., 0] = np.maximum(mask[..., 0], jaw * face)
    # Lips: a soft band with the mouth line kept closed in the middle (no gap in the geometry, no dark
    # slit in the mask); the lower lip is a little fuller than the upper one
    # 89.2: narrower and softer than before: the lip tone follows the skin (M_RiderSkin), but a hard wide
    # band still read as painted on
    d = np.sqrt(((u - 0.33) / 0.085) ** 2 + ((mv - MOUTH_V + 0.004) / 0.028) ** 2)
    lips = np.clip((1.0 - d) / 0.25, 0.0, 1.0) * (0.85 + 0.15 * (mv < MOUTH_V))
    mask[..., 1] = lips * face
    # Eyes: sclera disc, iris disc inside it; the same atlas serves both eyeballs
    # 89.2: the white fades into the lids instead of ending in a hard ring (the eyes stared), the iris is
    # a little larger with a dark pupil and a darker rim (R inside the iris, M_RiderSkin darkens by R x A;
    # outside the atlas A is 0, so the brows are untouched)
    cu, cv = EYE_ATLAS
    mask[..., 2] = ellipse(cu, cv, 0.045, 0.045, 0.45)
    mask[..., 3] = ellipse(cu, cv, 0.022, 0.022, 0.12)
    rim = np.clip((np.sqrt((u - cu) ** 2 + (v - cv) ** 2) - 0.015) / 0.007, 0.0, 1.0)
    pupil = ellipse(cu, cv, 0.008, 0.008, 0.25)
    mask[..., 0] = np.where(mask[..., 3] > 0.0, np.maximum(0.45 * rim, pupil), mask[..., 0])
    return mask


def selftest():
    """A seam would show as a jump between the first and last column, a wrong print position would
    move the bands out of the jersey (glTF V 0.177 to 0.462 on the high mesh) or off the chest."""
    normal, rough = cloth()
    hair_normal, hair_mask = hair()
    for relief in (normal, skin(), hair_normal):
        assert relief[..., 2].mean() > 0.79, "normal map points sideways instead of out"
        assert relief[..., :2].std() > 0.02, "normal map is flat: no weave and no pores"
        for axis, name in ((1, "U"), (0, "V")):
            jump = np.abs(np.take(relief, 0, axis=axis) - np.take(relief, -1, axis=axis)).max()
            inner = np.abs(np.diff(relief, axis=axis)).max()
            assert jump <= inner + 0.04, "tile edge is not seamless in %s (%.3f vs %.3f)" % (name, jump, inner)
    # 107.2: the folds close around the body and stay on the kit: flat skin above the collar and below the knee
    fold = folds()
    assert np.abs(fold[:, 0] - fold[:, -1]).max() <= np.abs(np.diff(fold, axis=1)).max() + 0.04, "folds have a seam in U"
    lean = np.abs(fold[..., :2] - 0.5).max(axis=2)
    row = lambda z: int((1.0 - z / 1.8) * FOLDS)
    assert lean[row(1.18):row(1.0)].max() > 0.08, "no folds at the waist"
    assert lean[:row(1.62)].max() < 0.02 and lean[row(0.6):].max() < 0.02, "folds outside the kit"
    assert np.ptp(rough) > 0.1, "roughness is constant, the weave would not catch the light"
    # 100.4: strands run along V (the height): across U the relief changes much more than along V
    across = np.abs(np.diff(hair_normal[..., 0], axis=1)).mean()
    along = np.abs(np.diff(hair_normal[..., 0], axis=0)).mean()
    assert across > 4.0 * along, "hair strands do not run along V (%.4f across, %.4f along)" % (across, along)
    assert np.ptp(hair_mask[..., 0]) > 0.9, "hair shade has no spread between strands"
    mask = jersey_print()
    column = mask[:, PRINT // 2] < 0.5
    v = np.where(column)[0] / float(PRINT)  # the mesh reads this row as v = 1 - z / 1.8
    assert v.min() > 0.177 and v.max() < 0.462, "print outside the jersey's V range (%.3f..%.3f)" % (
        v.min(), v.max())
    # Three bands at the chest centre: the chevron and the two hem stripes, each with a white gap
    edges = np.flatnonzero(np.diff(np.concatenate(([0], column.astype(int), [0]))))
    assert len(edges) == 6, "expected chevron and two hem stripes, found %d band(s)" % (len(edges) // 2)
    assert np.abs(v - (1.0 - 1.245 / 1.8)).min() < 0.005, "chevron is not at the chest (z 1.245 m)"
    assert np.abs(v - (1.0 - 1.045 / 1.8)).min() < 0.004, "hem stripes are missing (z 1.045 m)"
    # The chevron dips: at the chest centre it sits lower (a smaller texture row) than at the side
    dip = (np.where(column)[0][0] - np.where(mask[:, 0] < 0.5)[0][0]) / float(PRINT)
    assert dip > 0.015, "the chevron does not dip at the chest (%.3f)" % dip
    # 38.14: the face mask must carry all four channels and leave everything outside the face and the eye
    # atlas at zero; the brows sit above the eyes, the iris inside the sclera, the lips on the mouth line
    face = face_mask()
    assert face.shape == (FACE, FACE, 4), face.shape
    for channel, name in enumerate("RGBA"):
        assert face[..., channel].max() > 0.9, "face mask channel %s is empty" % name
    at = lambda uv: face[int((1.0 - uv[1]) * FACE), int(uv[0] * FACE)]
    for uv, name in (((0.75, 0.20), "outside the face"), ((0.50, 0.65), "beside the eyes"),
                     ((0.10, 0.95), "the forehead")):
        assert at(uv).max() == 0.0, "face mask is not neutral at %s" % name
    for cu in (0.209, 0.452):  # where face_uv projects the two eyes
        assert at((cu, BROW_V))[0] > 0.9, "no brow over the eye at u %.3f" % cu
    assert at((0.33, BROW_V))[0] < 0.2, "the brows meet over the nose (unibrow)"
    assert at((0.33, MOUTH_V))[1] > 0.8, "no lips on the mouth line"
    # 89.2: the band follows the smile: lips at the raised corner, none on the chin below the middle
    assert at((0.33 + 0.06, MOUTH_V + SMILE * 0.06 ** 2))[1] > 0.3, "the lips do not follow the smile"
    assert at((0.33, MOUTH_V - 0.05))[1] == 0.0, "lip tone on the chin under the mouth"
    assert at(EYE_ATLAS)[2] > 0.9 and at(EYE_ATLAS)[3] > 0.9, "no sclera or iris in the eye atlas"
    assert at((EYE_ATLAS[0] + 0.032, EYE_ATLAS[1]))[3] < 0.1, "the iris is as wide as the sclera"
    assert at(EYE_ATLAS)[0] > 0.9, "no pupil in the middle of the iris"
    assert at((EYE_ATLAS[0] + 0.012, EYE_ATLAS[1]))[0] < 0.1, "the iris is all pupil"
    assert 0.1 < at((EYE_ATLAS[0] + 0.019, EYE_ATLAS[1]))[0] < 0.5, "the iris has no darker rim"
    assert FACE_U[1] < EYE_ATLAS[0] - 0.045, "the eye atlas overlaps the face projection"
    print("selftest ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()  # computes only: the check must not rewrite RawAssets
    else:
        normal, rough = cloth()
        save(normal, "T_RiderCloth_N.png")
        save(rough, "T_RiderCloth_R.png")
        save(folds(), "T_RiderFolds_N.png")
        save(jersey_print(), "T_RiderJersey_P.png")
        save(skin(), "T_RiderSkin_N.png")
        save(skin_tone(), "T_RiderSkin_M.png")
        save(face_mask(), "T_RiderFace_M.png")
        hair_normal, hair_mask = hair()
        save(hair_normal, "T_RiderHair_N.png")
        save(hair_mask, "T_RiderHair_M.png")
