"""Builds the South Tyrolean houses and the pass buildings of the Sella Ronda as glTF/GLB.

Two kinds of house from one builder: the farmhouse (white or cream plaster ground floor, wooden upper
floor, shuttered windows, balcony under the eaves) and the hay barn (dark boards on a stone
foundation, stone-slab roof, one big door). Size, roof pitch, overhang and colours are parameters, so
the world gets a row of different houses from five exported variants instead of five copies of one.
On top of them stand the eight buildings of the four passes (72.3): two hotels, a mountain hut with a
terrace, a souvenir shop, a rest stop, a wooden restaurant with flags and the two cable-car stations.
The villages (72.4) add the church with its onion dome and the wayside chapel, the three-storey block,
the apartment house with balconies, the arcade house and the ski rental of Colfosco, and three plain
village houses for Plan de Gralba.
The details of the courtyards and the roadside (72.5) come from a third builder, `build_prop`: the
woodpile, the milk churn, the well, the bus shelter, the fence panel, the wayside shrine and the cross.
The pass squares (74.1) add five pieces there: the gravel apron with its kerb and terrace base, the car
park, the Coppi memorial, the lift pylon and the one-metre lift cable the builder stretches over a span.
The plants of the ring (73.1) come from `build_plant`: the larch and the zirbe of the wood, the mugo
pine of the tree line and the alpine flowers of the meadows — of which only the flowers stand in the
world, since 73.4 puts the Poly Haven scan in the wood and keeps the built trees as models. The rock,
snow and water above the tree line (73.2) come from `build_rock`: the Dolomite wall and the scree fan,
the two snow drifts, the brook and the dry bed. The far backdrops of the ring (73.3) come from
`build_backdrop` (76.4): the real ground around the ring out of the Terrarium height tiles, one actor
31 km across. Everything is kept low-poly (about 38 to 1500 triangles each) because the villages
and the plants line long stretches of the lap.

Coordinates in Blender: meters, X = along the long side, Y = across (the front faces +Y), Z = up,
origin on the ground in the middle of the footprint. Unreal imports that with X lateral and -Y
forward, the mesh keeps its size.

Usage (headless):
  blender -b --python Scripts/make_sella_models.py -- --out RawAssets/Models/Sella [--render DIR]
  python3 -I Scripts/make_sella_models.py --selftest      # geometry only, no Blender needed
"""
import argparse
import math
import os
import sys

# The geometry below is plain Python so the self-test runs without Blender (check.sh does that).
try:
    import bpy
except ImportError:  # python3 -I --selftest
    bpy = None


# Palette of the villages (linear RGB, roughness). The eye sees them under the Dolomiten sun.
PLASTER_WHITE = ((0.86, 0.83, 0.76), 0.85)
PLASTER_CREAM = ((0.90, 0.85, 0.72), 0.85)
WOOD_DARK = ((0.16, 0.10, 0.06), 0.80)   # boards of the barn, upper floors
WOOD_MID = ((0.34, 0.21, 0.11), 0.75)    # balcony, railings
TILE = ((0.22, 0.08, 0.05), 0.80)        # brick-red roof of the farmhouses
SLAB = ((0.22, 0.22, 0.21), 0.92)        # grey stone-slab roof of the barns
STONE = ((0.44, 0.42, 0.38), 0.90)       # foundation, door reveal
SHUTTER_GREEN = ((0.13, 0.22, 0.14), 0.70)
SHUTTER_BROWN = ((0.26, 0.16, 0.09), 0.70)
GLASS = ((0.03, 0.05, 0.07), 0.15)
METAL = ((0.55, 0.56, 0.57), 0.40)       # galvanised churn and lid
WATER = ((0.05, 0.09, 0.11), 0.10)       # the surface in the well
CLAY_PLASTER = ((0.63, 0.49, 0.34), 0.92)  # sun-dried clay plaster of the huts, a warm ochre
CLAY_BLOCK = ((0.45, 0.33, 0.22), 0.94)    # exposed clay blocks: parapet, yard wall
CLAY_FLAT = ((0.50, 0.42, 0.30), 0.96)     # packed earth of a flat roof
STRAW = ((0.47, 0.41, 0.25), 0.95)         # thatch of the round hut's dome
FIELDSTONE = ((0.36, 0.34, 0.30), 0.93)    # fieldstone base, darker and greyer than the cut sill
RED_LACQUER = ((0.40, 0.05, 0.04), 0.50)  # the columns and window frames of the Chinese courtyard
TILE_GREY = ((0.22, 0.23, 0.24), 0.82)      # grey roof tiles of the Chinese village
TILE_DARK = ((0.10, 0.10, 0.11), 0.80)      # ridge cap of the Chinese roof and its ornaments
# 106.18 coast houses: sun-baked terracotta, whitewashed lime roofs, pale pink plaster and Aegean-blue or
# bougainvillea shutters. No ochre (the user does not like yellow)
PLASTER_PINK = ((0.83, 0.62, 0.58), 0.85)
SHUTTER_BLUE = ((0.03, 0.13, 0.42), 0.55)
SHUTTER_ROSE = ((0.52, 0.10, 0.24), 0.60)
TILE_COAST = ((0.32, 0.09, 0.045), 0.82)
LIME_ROOF = ((0.82, 0.81, 0.77), 0.90)
# Plants (73.1). The larch is the light one, the zirbe the dark conifer beside it; the alpine flowers keep
# the saturated colour the meadow scans cannot reach.
BARK = ((0.20, 0.14, 0.09), 0.85)
# The needles sit deeper than the meadow scans around them; the pale sage the first pass had read as
# painted cardboard in the render
LARCH = ((0.16, 0.26, 0.06), 0.78)
STONE_PINE = ((0.05, 0.11, 0.05), 0.75)
MUGO = ((0.12, 0.22, 0.12), 0.72)
LEAF = ((0.14, 0.25, 0.11), 0.70)        # the broad leaves of the mountain plants
ALPENROSE = ((0.62, 0.10, 0.30), 0.55)   # magenta flowers of the Alpenrose
GENTIAN = ((0.10, 0.16, 0.55), 0.50)     # the deep blue of the Enzian
CROCUS = ((0.42, 0.22, 0.50), 0.55)      # the lilac of the Herbstzeitlose
# Rock, snow and water (73.2). The Dolomite is the pale grey that turns pink at sunset, broken by darker
# ledges; the brook carries the milky green of glacier water.
DOLOMITE = ((0.30, 0.28, 0.25), 0.90)    # the sunlit faces of a wall, a warm grey — not the white of snow
DOLOMITE_DARK = ((0.18, 0.17, 0.15), 0.90)   # the shaded ledges and the blocks of a stone field
SNOW = ((0.90, 0.92, 0.95), 0.55)
BACKDROP = ((1.0, 1.0, 1.0), 0.92)       # 76.4: white, the backdrop's vertex colours carry the cover
GRAVEL = ((0.26, 0.24, 0.21), 0.92)      # the bed and the banks of a water course
BROOK = ((0.10, 0.24, 0.26), 0.12)       # clear mountain water, lighter than the well of 72.5
# The pass squares (74.1): the white of the bay markings and the bronze of the Coppi relief
PAINT = ((0.80, 0.79, 0.75), 0.70)
BRONZE = ((0.20, 0.13, 0.06), 0.45)

# 75.2/75.3: the vehicles and animals of the passes and the pastures
LACQUER_RED = ((0.42, 0.03, 0.02), 0.30)    # tank and fenders of the motorbike
LACQUER_BLUE = ((0.03, 0.06, 0.20), 0.30)   # 122: two more paints for it
LACQUER_GREY = ((0.22, 0.23, 0.24), 0.30)
BULB = ((0.95, 0.92, 0.85), 0.40)           # 122: glows at night (landmark_materials)
RUBBER = ((0.02, 0.02, 0.02), 0.90)         # tyres
LEATHER = ((0.03, 0.03, 0.035), 0.60)       # seat, grips, top case
ENGINE = ((0.10, 0.10, 0.11), 0.45)         # engine block, the camper's bumpers
CAMPER = ((0.80, 0.80, 0.78), 0.40)         # white gel coat of the camper
COW_BROWN = ((0.22, 0.13, 0.07), 0.90)      # Braunvieh
COW_GREY = ((0.40, 0.38, 0.34), 0.90)       # Tyrolean Grauvieh
MUZZLE = ((0.05, 0.045, 0.04), 0.80)
HORN = ((0.60, 0.54, 0.42), 0.60)
UDDER = ((0.52, 0.32, 0.28), 0.70)
WOOL = ((0.68, 0.64, 0.56), 0.95)
GOAT = ((0.28, 0.20, 0.13), 0.90)
DOG = ((0.52, 0.36, 0.18), 0.85)

# Crowns and trunks are shaded smooth (73.4): flat facets are what turned the conifers into
# stacked party hats. Everything else — walls, roofs, rock — keeps its flat faces.
SMOOTH = {"bark", "larch", "stone_pine", "mugo"}

# Five variants: three farmhouses and two barns, each line a size, a roof and a material choice.
VARIANTS = (
    dict(name="farmhouse_a", style="farmhouse", width=9.0, depth=7.2, wall=3.1, upper=2.5,
         pitch=26.0, overhang=1.0, windows=5, balcony=True,
         wall_mat="plaster_white", upper_mat="wood_mid", roof_mat="tile", shutter_mat="shutter_green"),
    dict(name="farmhouse_b", style="farmhouse", width=7.6, depth=6.4, wall=2.9, upper=2.2,
         pitch=30.0, overhang=0.9, windows=3, balcony=True,
         wall_mat="plaster_cream", upper_mat="wood_dark", roof_mat="slab", shutter_mat="shutter_green"),
    dict(name="farmhouse_c", style="farmhouse", width=11.0, depth=8.0, wall=3.4, upper=2.8,
         pitch=24.0, overhang=1.1, windows=5, balcony=True,
         wall_mat="plaster_white", upper_mat="wood_mid", roof_mat="tile", shutter_mat="shutter_brown"),
    dict(name="stadel_a", style="stadel", width=5.4, depth=6.6, wall=3.4, upper=0.0,
         pitch=38.0, overhang=0.5, windows=0, balcony=False,
         wall_mat="wood_dark", upper_mat="wood_dark", roof_mat="slab", shutter_mat="wood_mid"),
    dict(name="stadel_b", style="stadel", width=4.6, depth=5.8, wall=3.0, upper=0.0,
         pitch=34.0, overhang=0.45, windows=0, balcony=False,
         wall_mat="wood_mid", upper_mat="wood_dark", roof_mat="slab", shutter_mat="wood_mid"),
)

MATERIALS = dict(plaster_white=PLASTER_WHITE, plaster_cream=PLASTER_CREAM, wood_dark=WOOD_DARK,
                 wood_mid=WOOD_MID, tile=TILE, slab=SLAB, stone=STONE, glass=GLASS,
                 shutter_green=SHUTTER_GREEN, shutter_brown=SHUTTER_BROWN, metal=METAL, water=WATER,
                 bark=BARK, larch=LARCH, stone_pine=STONE_PINE, mugo=MUGO, leaf=LEAF,
                 alpenrose=ALPENROSE, gentian=GENTIAN, crocus=CROCUS, dolomite=DOLOMITE,
                 dolomite_dark=DOLOMITE_DARK, snow=SNOW, gravel=GRAVEL, brook=BROOK, backdrop=BACKDROP,
                 clay_plaster=CLAY_PLASTER, clay_block_wall=CLAY_BLOCK, clay_flat=CLAY_FLAT, straw=STRAW,
                 fieldstone=FIELDSTONE, red_lacquer=RED_LACQUER, tile_grey=TILE_GREY,
                 tile_dark=TILE_DARK, plaster_pink=PLASTER_PINK, shutter_blue=SHUTTER_BLUE,
                 shutter_rose=SHUTTER_ROSE, tile_coast=TILE_COAST, lime_roof=LIME_ROOF,
                 paint=PAINT, bronze=BRONZE, lacquer_red=LACQUER_RED, lacquer_blue=LACQUER_BLUE,
                 lacquer_grey=LACQUER_GREY, bulb=BULB, rubber=RUBBER,
                 leather=LEATHER, engine=ENGINE, camper=CAMPER, cow_brown=COW_BROWN, cow_grey=COW_GREY,
                 muzzle=MUZZLE, horn=HORN, udder=UDDER, wool=WOOL, goat=GOAT, dog=DOG)

# The buildings of the four passes (72.3), one line each: a storey count and the one feature that names
# it. Which pass gets which is the object list in section 5.3 of the concept; the placement is 72.5.
PASS = (
    dict(name="hotel_big", kind="hotel", width=24.0, depth=11.0, storeys=4, pitch=16.0, overhang=1.1,
         windows=7, wall_mat="plaster_cream", roof_mat="tile", shutter_mat="shutter_green"),
    dict(name="hotel_small", kind="hotel", width=16.0, depth=9.0, storeys=3, pitch=20.0, overhang=0.9,
         windows=5, wall_mat="plaster_white", roof_mat="slab", shutter_mat="shutter_brown"),
    dict(name="mountain_hut", kind="hut", width=13.0, depth=8.0, storeys=2, pitch=30.0, overhang=1.1,
         windows=4, wall_mat="wood_dark", roof_mat="slab", shutter_mat=None),
    dict(name="souvenir_shop", kind="shop", width=9.0, depth=6.0, storeys=1, pitch=22.0, overhang=0.8,
         windows=2, wall_mat="plaster_cream", roof_mat="tile", shutter_mat=None),
    dict(name="rest_stop", kind="reststop", width=15.0, depth=9.0, storeys=1, pitch=14.0, overhang=0.9,
         windows=4, wall_mat="plaster_white", roof_mat="slab", shutter_mat=None),
    dict(name="wood_restaurant", kind="restaurant", width=14.0, depth=8.0, storeys=2, pitch=24.0,
         overhang=1.0, windows=4, wall_mat="wood_mid", roof_mat="tile",
         shutter_mat="shutter_brown"),
    dict(name="valley_station", kind="station", width=12.0, depth=8.0, storeys=2, pitch=10.0,
         overhang=0.7, windows=3, wall_mat="stone", roof_mat="slab", shutter_mat=None),
    dict(name="summit_station", kind="station", width=9.0, depth=7.0, storeys=2, pitch=12.0,
         overhang=0.7, windows=2, wall_mat="stone", roof_mat="slab", shutter_mat=None),
)

# One image per pass: the buildings the object list puts there (section 5.3 of the concept) — the hut
# stands at three passes, the big hotel and the valley station at two each.
PASS_SCENES = (
    ("gardena", ("hotel_small", "mountain_hut", "valley_station")),
    ("pordoi", ("hotel_big", "mountain_hut", "souvenir_shop", "summit_station", "valley_station",
                "rest_stop")),
    ("sella", ("hotel_big", "mountain_hut", "souvenir_shop", "summit_station")),
    ("campolongo", ("hotel_small", "wood_restaurant")),
)

# The villages of the Sella Ronda (72.4), one line each: what the place needs besides the pass buildings.
# Corvara has the church and the three-storey block, Colfosco the apartment house with balconies, the
# arcade house and the ski rental (section 5.3 of the concept), Plan de Gralba three plain village houses.
# A village house is the farmhouse builder with a plaster facade; `wall` is the height of the body.
VILLAGE = (
    dict(name="church_corvara", kind="church", width=14.0, depth=10.0, wall=7.0, storeys=0,
         pitch=30.0, overhang=0.8, windows=3, wall_mat="plaster_white", roof_mat="slab",
         shutter_mat=None),
    dict(name="chapel", kind="chapel", width=4.6, depth=4.0, wall=3.2, storeys=0, pitch=35.0,
         overhang=0.45, windows=1, wall_mat="plaster_white", roof_mat="slab", shutter_mat=None),
    dict(name="block_corvara", kind="block", width=18.0, depth=10.0, wall=9.0, storeys=3,
         pitch=14.0, overhang=0.9, windows=6, wall_mat="plaster_cream", roof_mat="slab",
         shutter_mat="shutter_green"),
    dict(name="apartment_colfosco", kind="apartment", width=16.0, depth=11.0, wall=9.0, storeys=3,
         pitch=18.0, overhang=1.0, windows=5, wall_mat="plaster_white", roof_mat="slab",
         shutter_mat="shutter_brown"),
    dict(name="arcade_house", kind="arcade", width=13.0, depth=9.0, wall=6.3, storeys=1,
         arcade=1.8, pitch=20.0, overhang=1.0, windows=4, wall_mat="plaster_white",
         roof_mat="slab", shutter_mat="shutter_brown"),
    dict(name="ski_rental", kind="ski_rental", width=12.0, depth=8.0, wall=4.2, storeys=1,
         pitch=16.0, overhang=0.9, windows=3, wall_mat="plaster_cream", roof_mat="slab",
         shutter_mat=None),
    dict(name="village_a", kind="house", style="farmhouse", width=9.0, depth=7.4, wall=3.0, upper=2.6,
         pitch=26.0, overhang=1.0, windows=4, balcony=True, wall_mat="plaster_cream",
         upper_mat="wood_mid", roof_mat="slab", shutter_mat="shutter_green"),
    dict(name="village_b", kind="house", style="farmhouse", width=7.6, depth=6.6, wall=2.9, upper=2.3,
         pitch=30.0, overhang=0.9, windows=3, balcony=True, wall_mat="plaster_white",
         upper_mat="wood_dark", roof_mat="tile", shutter_mat="shutter_brown"),
    dict(name="village_c", kind="house", style="farmhouse", width=8.6, depth=7.0, wall=3.0, upper=2.4,
         pitch=28.0, overhang=0.9, windows=4, balcony=True, wall_mat="plaster_white",
         upper_mat="wood_mid", roof_mat="slab", shutter_mat="shutter_green"),
)

# One picture per village: the buildings the object list puts there (section 5.3 of the concept). The
# chapel stands at the roadside, so it shares the picture with the houses of Plan de Gralba.
VILLAGE_SCENES = (
    ("corvara", ("church_corvara", "block_corvara", "village_b", "village_c")),
    ("colfosco", ("apartment_colfosco", "arcade_house", "ski_rental", "village_a")),
    ("gralba", ("village_a", "chapel", "village_b")),
)

# The details of the courtyards and the roadside (72.5), from sections 5.1 and 5.3 of the concept: the
# woodpile at the roadside and beside the barns, churn and well at the village edge, the bus shelter of the
# valley, the fence panels of the meadows, the wayside shrine and the cross at the junctions. One line
# each: the width `render_sheet` needs, the height the self-test checks and the kind that picks the builder.
PROPS = (
    dict(name="wood_stack", kind="wood", width=1.9, height=1.46),
    dict(name="milk_churn", kind="churn", width=0.4, height=0.59),
    dict(name="well", kind="well", width=2.0, height=2.60),
    dict(name="bus_stop", kind="bus", width=3.5, height=2.54),
    dict(name="fence", kind="fence", width=3.9, height=1.16),
    dict(name="shrine", kind="shrine", width=1.1, height=3.62),
    dict(name="cross", kind="cross", width=1.6, height=3.45),
    # 74.1: the pass squares — the gravel apron of a square, its car park, the Coppi monument at the Pordoi
    # and the two parts of a lift line (pylon and one metre of cable, stretched in the builder)
    dict(name="pass_ground", kind="paving", width=20.0, height=0.34),
    dict(name="parking", kind="parking", width=14.0, height=0.26),
    dict(name="coppi", kind="coppi", width=1.8, height=1.90),
    # 122: the summit stele and the kilometre stone of the Stelvio (build_maps screws the printed plates on), the view
    # deck of the Sella, the flag of the passes and the food stop of the car-free day
    dict(name="cima_coppi", kind="stele", width=1.6, height=2.20),
    dict(name="end_stone", kind="kmstone", width=1.0, height=1.20),
    dict(name="view_terrace", kind="deck", width=12.0, height=1.45),
    dict(name="pass_flag", kind="flag", width=1.75, height=6.0),
    dict(name="food_stop", kind="food", width=4.2, height=2.70),
    dict(name="lift_pylon", kind="pylon", width=4.2, height=11.5),
    dict(name="lift_cable", kind="cable", width=1.0, height=0.10),
    # 120.1: the wires between two poles of a power line (pole_crossarm_merged at scale 1.4); the ends hang 0.8 m up
    dict(name="power_span", kind="wires", width=40.0, height=0.815),
    # 74.2: what the people of the pass squares hold in both hands — a sandwich for the eaters, a camera
    # for the photographers. Both ride in the hands of the hold pose (build_maps places them there)
    dict(name="snack", kind="snack", width=0.36, height=0.13),
    dict(name="camera", kind="camera", width=0.30, height=0.13),
)

# 75.2 and 75.3: what lives at the passes and on the pastures (section 5.6 of the concept) — the motorbike
# and the camper of the pass squares (the coach is the pack's bus), the helmet the riders hold, the two
# cows, the sheep and the goat of the meadows above 1 600 m and the little dog on the leash. Length along X,
# the head or the front at +X; `width` is the X span the render lays them out by, `height` the top the
# self-test checks.
LIFE = (
    dict(name="motorbike", kind="motorbike", width=2.10, height=1.20),
    dict(name="motorbike_blue", kind="motorbike", paint="lacquer_blue", width=2.10, height=1.20),  # 122
    dict(name="motorbike_grey", kind="motorbike", paint="lacquer_grey", width=2.10, height=1.20),
    dict(name="camper", kind="camper", width=6.78, height=3.05),
    dict(name="helmet", kind="helmet", width=0.30, height=0.28),
    dict(name="cow_brown", kind="cow", coat="cow_brown", graze=False, width=2.44, height=1.45),
    dict(name="cow_grey", kind="cow", coat="cow_grey", graze=True, width=2.17, height=1.38),
    dict(name="sheep", kind="sheep", width=1.23, height=0.92),
    dict(name="goat", kind="goat", width=1.19, height=1.08),
    dict(name="dog", kind="dog", width=0.74, height=0.56),
)

# The plants of the ring (73.1), from section 5.4 of the concept: the larch and the zirbe of the wood, the
# mugo pine of the tree line and the three alpine flowers of the meadows. Only the flowers stand in the
# world; the two conifers and the mugo pine are built models kept aside (73.4), because the wood of the
# lap is the Poly Haven scan. `width` is the model's widest span — a ragged whorl is wider than twice its
# radius on one side — and the selftest holds it to that.
VEGETATION = (
    dict(name="larch", kind="larch", width=5.0, height=18.0),
    dict(name="stone_pine", kind="stone_pine", width=6.8, height=14.0),
    dict(name="mugo_pine", kind="mugo_pine", width=3.4, height=1.60),
    dict(name="alpenrose", kind="alpenrose", width=1.0, height=0.42),
    dict(name="gentian", kind="gentian", width=0.28, height=0.30),
    dict(name="autumn_crocus", kind="autumn_crocus", width=0.24, height=0.25),
)

# Rock, snow and water of the ring (73.2), the built part of section 5.5 of the concept: the 12 m wall
# piece of the Dolomite, the scree fan under it, the snow in the gullies and at the verge, and the two water
# courses. The boulders and the stone fields of the same table come from Poly Haven (alpine_rock).
ROCK = (
    dict(name="dolomite_wall", kind="wall", width=12.0, height=9.0),
    dict(name="scree_fan", kind="scree", width=12.0, height=2.6),
    dict(name="snow_patch", kind="snow", width=10.0, height=0.45),
    dict(name="snow_edge", kind="snow_edge", width=4.0, height=0.30),
    dict(name="stream", kind="stream", width=12.0, height=0.34),   # width is the length along the road
    dict(name="dry_bed", kind="dry_bed", width=12.0, height=0.34),
)

# 76.4 The far ground of the ring, items 9-12 of section 5.5 of the concept: since 76.4 not four built
# backdrops (73.3, 81.4) but the real relief around the ring (build_backdrop, Scripts/dem.py).
BACKDROP_STEP = 100.0      # metres between the grid points of the far part: 290 x 270 over 29 x 27 km
BACKDROP_NEAR_STEP = 25.0  # ...and of the near part around the ring: 600 x 520 over 15 x 13 km
BACKDROP_HOLE_M = 400.0    # the far part sinks this deep under the near one
BACKDROP_TREE_LINE = 2000.0  # m: the wood of the far slopes ends here, a little above the ring's 1 900 m
BACKDROP_SNOW = 2900.0     # m: the gentle ground above keeps its snow through the summer
# The colours of the cover as linear albedo: the glTF carries them linear, the mesh build stores them as
# sRGB bytes that the VertexColor node reads raw (the pastures glowed lime), and M_Backdrop's power of 2.2
# undoes that encoding (setup_materials.py); tuned by eye on the rendered map
BACKDROP_FOREST = (0.16, 0.22, 0.12)
BACKDROP_MEADOW = (0.32, 0.4, 0.17)
BACKDROP_SCREE = (0.5, 0.48, 0.44)
BACKDROP_ROCK = (0.62, 0.6, 0.56)
BACKDROP_ROCK_DARK = (0.44, 0.42, 0.39)
BACKDROP_SNOW_COLOR = (0.93, 0.94, 0.96)
# 122: the paler walls and duller pastures of the recorded passes: meadow, dark rock, pale rock (the Alps keep the ones above)
BACKDROP_PASSES = ((0.26, 0.31, 0.16), (0.47, 0.46, 0.44), (0.66, 0.65, 0.62))
STELVIO_NEAR_STEP = 40.0   # 122: coarser than the Sella's, the Stelvio lies in the base package
# 122: with a relief under the road (AWLRoad::ReliefDm) the landscape shows the same ground near it and sinks 40 m between
# these distances; the backdrop comes up from 60 m below there. The numbers go to build_maps.py too
SINK_M = (250.0, 450.0)
SINK_DEPTH_M = 60.0
# 122: the two groups that stand over the ring in a 10 m grid with ledges: Sella group and Sassolungo. x0, x1, y0, y1 on the
# grid of the near part
SELLA_ROCKS = ((7509.0, 11509.0, 3513.0, 8513.0), (1709.0, 4209.0, 5713.0, 8213.0))
SELLA_ROCK_STEP = 10.0
BACKDROP_BELOW = 20.0      # m the relief stays under the road within BACKDROP_CLEAR_M of it
BACKDROP_CLEAR_M = 150.0   # beyond this the relief may rise above the road...
BACKDROP_RISE = 1.5        # ...at no more than this grade (56 deg), so no real hillside stands on the
                           # carriageway; 0.6 cut Piz Boe 1.3 km off the road down to 650 m over it

STOREY_H = 3.0  # one storey of a pass building
PASS_DOOR_W = 1.8  # the pass buildings have a double entrance, wider than the farmhouse door
VILLAGE_DOOR_W = 1.4  # a house door in the villages, between the farmhouse door and the double entrance

ROOF_THICKNESS = 0.14
GABLE_THICKNESS = 0.12
FOUNDATION = 0.45  # stone base of the barn, the farmhouse stands on a flat sill

# Openings. The door sits in the middle of the front, so a ground-floor window keeps its inner shutter
# clear of the door leaf; the upper row starts above the balcony rail, whose top runs at 1.02 m.
WINDOW_W = 0.80
WINDOW_Z = 0.95          # sill of the ground-floor windows
GROUND_H = 1.20
UPPER_SILL = 1.10
SHUTTER_W = 0.36
DOOR_W = 1.10
DOOR_H = 2.15
BALCONY_RAIL = 1.02


class Mesh:
    """Vertices, faces and the material name of every face; plain lists so the builder stays testable."""

    def __init__(self):
        self.verts = []
        self.faces = []
        self.mats = []
        self.parts = {}
        self.spans = []  # (part, first face, last face) so the self-test can weigh each solid alone
        self.flat = set()  # 122: faces that stay flat in a smooth relief
        self.smooth = False  # 76.4: a relief shades smooth everywhere
        self.colors = None  # 76.4: one linear RGB per vertex, exported as COLOR_0

    def add(self, verts, faces, mat, part=None):
        """`mat` is one material for every face, or one per face — a banded rock body (73.3) changes its
        material from bed to bed and still has to stay one closed part for the volume check."""
        base = len(self.verts)
        self.verts.extend(verts)
        self.faces.extend(tuple(i + base for i in f) for f in faces)
        mats = [mat] * len(faces) if isinstance(mat, str) else list(mat)
        assert len(mats) == len(faces), "%s faces, %d materials" % (len(faces), len(mats))
        self.mats.extend(mats)
        if part:
            self.parts[part] = self.parts.get(part, 0) + 1  # one per call, not per face
            self.spans.append((part, len(self.faces) - len(faces), len(self.faces)))

    def volume(self, first, last):
        """Signed volume of the closed faces in [first, last): positive when they wind outward."""
        total = 0.0
        for f in self.faces[first:last]:
            a = self.verts[f[0]]
            for i in range(1, len(f) - 1):  # fan, quads included
                b, c = self.verts[f[i]], self.verts[f[i + 1]]
                total += (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0])
                          + a[2] * (b[0] * c[1] - b[1] * c[0])) / 6.0
        return total

    def tris(self):
        return sum(len(f) - 2 for f in self.faces)

    def bounds(self):
        xs = [v[0] for v in self.verts]
        ys = [v[1] for v in self.verts]
        zs = [v[2] for v in self.verts]
        return (min(xs), max(xs)), (min(ys), max(ys)), (min(zs), max(zs))

    def part_bounds(self, part):
        """(lowest, highest) z of one part, so the self-test can check that a post reaches the ground."""
        zs = [self.verts[i][2] for p, first, last in self.spans if p == part
              for f in self.faces[first:last] for i in f]
        assert zs, "no part called %s" % part
        return min(zs), max(zs)

    def part_box(self, part):
        """(x, y, z) ranges of one part (all its boxes together), for the parts that have to meet another."""
        vs = [self.verts[i] for p, first, last in self.spans if p == part
              for f in self.faces[first:last] for i in f]
        assert vs, "no part called %s" % part
        return tuple((min(v[k] for v in vs), max(v[k] for v in vs)) for k in range(3))


def add_box(mesh, center, size, mat, part=None):
    """Axis-aligned box as six quads, wound outward."""
    cx, cy, cz = center
    hx, hy, hz = size[0] / 2.0, size[1] / 2.0, size[2] / 2.0
    verts = [(cx - hx, cy - hy, cz - hz), (cx + hx, cy - hy, cz - hz),
             (cx + hx, cy + hy, cz - hz), (cx - hx, cy + hy, cz - hz),
             (cx - hx, cy - hy, cz + hz), (cx + hx, cy - hy, cz + hz),
             (cx + hx, cy + hy, cz + hz), (cx - hx, cy + hy, cz + hz)]
    faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    mesh.add(verts, faces, mat, part)


def add_quad(mesh, corners, mat, part=None):
    mesh.add(list(corners), [(0, 1, 2, 3)], mat, part)


def add_cylinder(mesh, center, radius, height, sides, mat, part=None, axis="z", radius_top=None):
    """Closed prism with `sides` corners: the milk churn, the posts of the well, the logs of the woodpile.
    `center` is the middle of the first cap and `height` runs along +axis. axis="y" lays the tube down the
    depth, so a log shows its cut ends to the front."""
    cx, cy, cz = center
    top_r = radius if radius_top is None else radius_top

    def at(a, b, c):
        # one right-handed mapping per axis, so the winding below faces outward in every case; "x" (75.3, the
        # barrel of an animal's body) is the cyclic turn of "z"
        if axis == "x":
            return (cx + c, cy + a, cz + b)
        return (cx + a, cy + c, cz - b) if axis == "y" else (cx + a, cy + b, cz + c)

    ring = [(math.cos(2 * math.pi * i / sides), math.sin(2 * math.pi * i / sides)) for i in range(sides)]
    verts = [at(a * radius, b * radius, 0.0) for a, b in ring]
    verts += [at(a * top_r, b * top_r, height) for a, b in ring]
    faces = [(i, (i + 1) % sides, sides + (i + 1) % sides, sides + i) for i in range(sides)]
    faces += [(sides, sides + i, sides + i + 1) for i in range(1, sides - 1)]
    faces += [(0, i + 1, i) for i in range(1, sides - 1)]
    mesh.add(verts, faces, mat, part)


def add_cone(mesh, center, radius, height, sides, mat, part=None):
    """Closed cone standing on its base ring at `center`: the dome of the mugo pine, the flower of a
    mountain plant. A cone of add_cylinder(radius_top=0) would carry zero-area faces that Blender's
    validate() drops, so the point is its own vertex."""
    cx, cy, cz = center
    ring = [(math.cos(2 * math.pi * i / sides), math.sin(2 * math.pi * i / sides)) for i in range(sides)]
    verts = [(cx + a * radius, cy + b * radius, cz) for a, b in ring]
    verts.append((cx, cy, cz + height))
    faces = [(i, (i + 1) % sides, sides) for i in range(sides)]
    faces += [(0, i + 1, i) for i in range(1, sides - 1)]  # base fan, facing down
    mesh.add(verts, faces, mat, part)


def wobble(i, seed):
    """Deterministic 0..1 for vertex i of a crown tier. The same model has to come out on every run, and an
    even ring is exactly what makes a built conifer look like a party hat."""
    return ((i * 2654435761 + seed * 40503) & 0xFFFF) / 65535.0


def add_tier(mesh, center, radius, height, sides, mat, part=None, seed=0):
    """One whorl of a conifer crown: a ragged skirt whose branch tips hang at different heights, a waist two
    thirds up and a point. add_cone's straight sides stack into a party hat; the uneven, bent ring reads as
    the silhouette of a spruce once a few of these overlap, and the trunk stays hidden inside them."""
    cx, cy, cz = center
    verts = []
    for ring in (0, 1):
        for i in range(sides):
            a = 2.0 * math.pi * i / sides
            w = wobble(i, seed + 7 * ring)
            # the skirt is the silhouette: its radius swings wide so single branch tips stick out, and its
            # rim hangs and lifts, or every tier ends in a straight horizontal line
            r = radius * (0.52 if ring else 1.0) * (0.70 + 0.38 * w)
            drop = height * 0.40 * wobble(i, seed + 3) if ring == 0 else 0.0
            verts.append((cx + math.cos(a) * r, cy + math.sin(a) * r * 0.88,
                          cz + height * (0.62 if ring else 0.0) - drop))
    verts.append((cx, cy, cz + height))
    apex = 2 * sides
    faces = [(i, (i + 1) % sides, sides + (i + 1) % sides, sides + i) for i in range(sides)]
    faces += [(sides + i, sides + (i + 1) % sides, apex) for i in range(sides)]
    faces += [(0, i + 1, i) for i in range(1, sides - 1)]  # base fan, facing down
    mesh.add(verts, faces, mat, part)


def add_slab(mesh, top, mat, part=None):
    """Roof slab from four top corners, extruded straight down (Z) by ROOF_THICKNESS."""
    t = ROOF_THICKNESS
    verts = list(top) + [(x, y, z - t) for (x, y, z) in top]
    faces = [(0, 1, 2, 3), (7, 6, 5, 4), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]
    mesh.add(verts, faces, mat, part)


def add_gable(mesh, half_depth, z_top, ridge, x_outer, x_inner, mat, part=None):
    """Thin triangular prism closing the roof at one end; x_outer is the outside of the wall."""
    outer = [(x_outer, -half_depth, z_top), (x_outer, half_depth, z_top), (x_outer, 0.0, ridge)]
    inner = [(x_inner, -half_depth, z_top), (x_inner, half_depth, z_top), (x_inner, 0.0, ridge)]
    faces = [(0, 1, 2), (5, 4, 3), (0, 3, 4, 1), (1, 4, 5, 2), (2, 5, 3, 0)]
    if x_outer < x_inner:  # the gable at -X: the same winding would face into the house
        faces = [tuple(reversed(f)) for f in faces]
    mesh.add(outer + inner, faces, mat, part)


def window_xs(width, count):
    """Evenly spaced across the front, pulled in far enough that the outer shutters stay on the wall."""
    if count < 2:  # no row at all, or a single bay with nowhere even to spread it
        return []
    half = min((width - 1.6) / 2.0, width / 2.0 - (WINDOW_W / 2.0 + SHUTTER_W + 0.02))
    return [-half + i * (2 * half) / (count - 1) for i in range(count)]


def door_clearance(door_w=DOOR_W):
    """Smallest distance from the middle a ground-floor window may sit: half door, half window, the
    shutter beside the window and 2 cm of air between that shutter and the door leaf."""
    return door_w / 2.0 + WINDOW_W / 2.0 + SHUTTER_W + 0.04


def ground_window_xs(variant):
    """The front row without the place the door takes."""
    clear = door_clearance()
    return [x for x in window_xs(variant["width"], variant["windows"]) if abs(x) >= clear]


def upper_window_height(variant):
    """Tall, but ending clear of the roof slab that hangs down over the facade."""
    pitch = math.radians(variant["pitch"])
    z_top = variant["wall"] + variant["upper"]
    # the window plane is 10 cm in front of the wall, the slab is ROOF_THICKNESS deep
    roof_lo = z_top - 0.10 * math.tan(pitch) - ROOF_THICKNESS / math.cos(pitch)
    return min(0.95, roof_lo - 0.05 - (variant["wall"] + UPPER_SILL))


def add_window(mesh, x, y, z, w, h, mat_glass, mat_shutter=None):
    """Dark glass quad facing out of the facade, plus two open shutters unless the caller wants none."""
    add_quad(mesh, [(x - w / 2, y, z), (x - w / 2, y, z + h), (x + w / 2, y, z + h), (x + w / 2, y, z)],
             mat_glass, "windows")
    if mat_shutter:
        for side in (-1, 1):
            cx = x + side * (w / 2 + SHUTTER_W / 2 + 0.02)
            # in front of the wall, not inside it: the panels hang on the outside of the facade
            add_box(mesh, (cx, y + 0.03, z + h / 2), (SHUTTER_W, 0.06, h), mat_shutter, "shutters")


def add_balcony(mesh, width, y_front, z_floor, mat_floor, mat_rail):
    """Floor slab on the front, top and bottom rail, balusters every 28 cm, two posts and two rails per end."""
    length = width - 1.2
    depth = 0.85  # stays inside the roof overhang, so the balcony hangs in the dry
    add_box(mesh, (0.0, y_front + depth / 2, z_floor), (length, depth, 0.10), mat_floor, "balcony")
    rail_z = z_floor + BALCONY_RAIL - 0.04
    add_box(mesh, (0.0, y_front + depth, rail_z), (length, 0.07, 0.08), mat_rail, "balcony")
    add_box(mesh, (0.0, y_front + depth, z_floor + 0.30), (length, 0.05, 0.06), mat_rail, "balcony")
    count = max(2, int(length / 0.28))
    for i in range(1, count):  # the two ends are taken by the corner posts
        x = -length / 2 + i * length / count
        add_box(mesh, (x, y_front + depth, z_floor + 0.64), (0.035, 0.035, 0.70), mat_rail, "balcony")
    for side in (-1, 1):
        add_box(mesh, (side * length / 2, y_front + depth / 2, z_floor + 0.50), (0.07, 0.07, 1.0),
                mat_rail, "balcony")
        add_box(mesh, (side * length / 2, y_front + depth, z_floor + 0.50), (0.07, 0.07, 1.0),
                mat_rail, "balcony")
        # the corner posts carry two rails along the depth, otherwise they stand there for nothing
        for z in (rail_z, z_floor + 0.55):
            add_box(mesh, (side * length / 2, y_front + depth / 2, z), (0.07, depth, 0.06),
                    mat_rail, "balcony")


def add_roof(mesh, width, depth, z_top, pitch, overhang, roof_mat, gable_mat):
    """Gable roof overhanging all four sides: two slabs, the ridge cap and the two gable ends."""
    ridge = z_top + (depth / 2.0) * math.tan(pitch)
    y_eave = depth / 2.0 + overhang
    z_eave = z_top - overhang * math.tan(pitch)
    x_side = width / 2.0 + overhang
    add_slab(mesh, [(-x_side, 0.0, ridge), (x_side, 0.0, ridge), (x_side, y_eave, z_eave),
                    (-x_side, y_eave, z_eave)], roof_mat, "roof")
    add_slab(mesh, [(-x_side, 0.0, ridge), (-x_side, -y_eave, z_eave), (x_side, -y_eave, z_eave),
                    (x_side, 0.0, ridge)], roof_mat, "roof")
    add_box(mesh, (0.0, 0.0, ridge - 0.05), (width + 2 * overhang - 0.02, 0.16, 0.14),
            roof_mat, "roof")
    # The gable sits 2 cm low: level with the roof planes its edges flicker against them.
    for side in (-1, 1):
        x_outer = side * width / 2.0
        add_gable(mesh, depth / 2.0, z_top - 0.02, ridge - 0.02, x_outer,
                  x_outer - side * GABLE_THICKNESS, gable_mat, "gable")


def build(variant):
    """One house: body, roof, gable ends, windows and shutters, door, optional balcony."""
    width, depth = variant["width"], variant["depth"]
    wall, upper = variant["wall"], variant["upper"]
    pitch = math.radians(variant["pitch"])
    overhang = variant["overhang"]
    farmhouse = variant["style"] == "farmhouse"
    mesh = Mesh()

    if not farmhouse:
        add_box(mesh, (0.0, 0.0, FOUNDATION / 2), (width + 0.2, depth + 0.2, FOUNDATION),
                "stone", "base")
        add_box(mesh, (0.0, 0.0, FOUNDATION + wall / 2), (width, depth, wall),
                variant["wall_mat"], "body")
        z_top = FOUNDATION + wall
    else:
        # the upper floor stands 8 cm proud of the plaster, so its flat top has to end below the sloping
        # roof surface, otherwise it pokes through the slab at the eave as a bright line across the roof
        drop = 0.08 * math.tan(pitch) + 0.02
        add_box(mesh, (0.0, 0.0, wall / 2), (width, depth, wall), variant["wall_mat"], "body")
        add_box(mesh, (0.0, 0.0, wall + (upper - drop) / 2), (width + 0.16, depth + 0.16, upper - drop),
                variant["upper_mat"], "body")
        z_top = wall + upper

    add_roof(mesh, width, depth, z_top, pitch, overhang, variant["roof_mat"],
             variant["upper_mat"] if farmhouse else variant["wall_mat"])

    y_front = depth / 2.0
    if farmhouse:
        # One row per storey; the door takes the place in the middle of the ground-floor row.
        xs = window_xs(width, variant["windows"])
        for x in ground_window_xs(variant):
            add_window(mesh, x, y_front + 0.02, WINDOW_Z, WINDOW_W, GROUND_H, "glass",
                       variant["shutter_mat"])
        # the wooden upper floor stands 8 cm proud of the plaster: its windows sit on its own face
        for x in xs:
            add_window(mesh, x, y_front + 0.10, wall + UPPER_SILL, WINDOW_W,
                       upper_window_height(variant), "glass", variant["shutter_mat"])
        add_quad(mesh, [(-DOOR_W / 2, y_front + 0.02, 0.0), (-DOOR_W / 2, y_front + 0.02, DOOR_H),
                        (DOOR_W / 2, y_front + 0.02, DOOR_H), (DOOR_W / 2, y_front + 0.02, 0.0)],
                 variant.get("door_mat", "wood_mid"), "door")
    else:
        # The barn opens with one wide board door to the front, under a hatch in the boards.
        boards = "wood_mid" if variant["wall_mat"] == "wood_dark" else "wood_dark"
        for i in range(9):
            x = -width / 2 + (i + 0.5) * width / 9.0
            if abs(x) < 1.35:
                continue  # leave the door free
            # stop 20 cm under the wall top: the roof slab already reaches down into the facade there
            add_box(mesh, (x, y_front + 0.025, FOUNDATION + (wall - 0.2) / 2),
                    (0.05, 0.04, wall - 0.2), boards, "boards")
        door_z = FOUNDATION + wall * 0.8
        # the hatch stops under the slab that hangs into the facade, whatever the roof pitch
        hatch_top = min(FOUNDATION + wall * 0.95, z_top - ROOF_THICKNESS - 0.02)
        add_quad(mesh, [(-1.1, y_front + 0.02, FOUNDATION), (-1.1, y_front + 0.02, door_z),
                        (1.1, y_front + 0.02, door_z), (1.1, y_front + 0.02, FOUNDATION)],
                 boards, "door")
        add_quad(mesh, [(-0.6, y_front + 0.02, FOUNDATION + wall * 0.82),
                        (-0.6, y_front + 0.02, hatch_top),
                        (0.6, y_front + 0.02, hatch_top),
                        (0.6, y_front + 0.02, FOUNDATION + wall * 0.82)], "glass", "windows")
        add_quad(mesh, [(width / 2 + 0.01, -0.5, z_top - 0.9), (width / 2 + 0.01, 0.5, z_top - 0.9),
                        (width / 2 + 0.01, 0.5, z_top - 0.25),
                        (width / 2 + 0.01, -0.5, z_top - 0.25)], "glass", "windows")

    if variant["balcony"]:
        add_balcony(mesh, width, y_front, wall, variant["upper_mat"], "wood_mid")
    return mesh


def pass_windows(variant):
    """(x, storey) of every front window; the ground floor keeps the middle free for the entrance."""
    xs = window_xs(variant["width"], variant["windows"])
    return [(x, storey) for storey in range(variant["storeys"])
            for x in xs if storey > 0 or abs(x) >= door_clearance(PASS_DOOR_W)]


def build_pass(variant):
    """One pass building: a body of storeys under a gable roof and the one thing that names it."""
    width, depth = variant["width"], variant["depth"]
    kind = variant["kind"]
    storeys = variant["storeys"]
    pitch = math.radians(variant["pitch"])
    height = storeys * STOREY_H
    mesh = Mesh()

    add_box(mesh, (0.0, 0.0, height / 2), (width, depth, height), variant["wall_mat"], "body")
    # a stone plinth: these stand on the gravel of the pass, not on a lawn
    add_box(mesh, (0.0, 0.0, 0.15), (width + 0.5, depth + 0.5, 0.30), "stone", "base")
    add_roof(mesh, width, depth, height, pitch, variant["overhang"], variant["roof_mat"],
             variant["wall_mat"])

    y_front = depth / 2.0
    for x, storey in pass_windows(variant):
        add_window(mesh, x, y_front + 0.02, storey * STOREY_H + 1.0, WINDOW_W, 1.10, "glass",
                   variant["shutter_mat"])
    # the entrance sits in the middle of the ground floor, on top of the plinth
    add_quad(mesh, [(-PASS_DOOR_W / 2, y_front + 0.02, 0.30), (-PASS_DOOR_W / 2, y_front + 0.02, 2.6),
                    (PASS_DOOR_W / 2, y_front + 0.02, 2.6), (PASS_DOOR_W / 2, y_front + 0.02, 0.30)],
             "wood_mid", "door")

    if kind == "hotel":
        # a balcony band under every upper storey, as the hotels at the Gardena and the Pordoi wear them
        for storey in range(1, storeys):
            z = storey * STOREY_H
            add_box(mesh, (0.0, y_front + 0.45, z), (width * 0.86, 0.9, 0.12), "wood_mid", "balcony")
            add_box(mesh, (0.0, y_front + 0.9, z + 0.95), (width * 0.86, 0.07, 0.08), "wood_mid",
                    "balcony_rail")
            for i in range(1, 9):
                add_box(mesh, (-width * 0.43 + i * width * 0.86 / 9, y_front + 0.9, z + 0.48),
                        (0.035, 0.035, 0.9), "wood_mid", "baluster")
    elif kind == "hut":
        # the terrace deck sits level with the plinth, so it stays clear of the door and the windows;
        # the posts run up to the rail, otherwise the rail would float above the deck
        add_box(mesh, (0.0, y_front + 1.6, 0.19), (width * 0.8, 3.2, 0.22), "wood_mid", "terrace")
        add_box(mesh, (0.0, y_front + 3.2, 1.22), (width * 0.8, 0.08, 0.08), "wood_mid", "terrace_rail")
        for x in (-width * 0.4, 0.0, width * 0.4):
            add_box(mesh, (x, y_front + 3.2, 0.63), (0.09, 0.09, 1.26), "wood_mid", "terrace_post")
    elif kind == "shop":
        # the awning hangs on the facade 11 cm below the roof underside and drops away far enough that
        # it stays out of the roof slab; it covers both shop windows
        add_slab(mesh, [(-width * 0.46, y_front + 0.02, 2.75), (width * 0.46, y_front + 0.02, 2.75),
                        (width * 0.46, y_front + 1.42, 2.25), (-width * 0.46, y_front + 1.42, 2.25)],
                 "shutter_green", "awning")
        # the sign hangs off the awning's front edge, clear of its underside at 2.11 m
        add_box(mesh, (0.0, y_front + 1.44, 1.87), (width * 0.5, 0.06, 0.44), "wood_mid", "sign")
    elif kind == "reststop":
        # the canopy stands free in front of the eave, otherwise it would run into the roof of the
        # one-storey body: four posts carry it, the fascia on the front edge names the place
        add_box(mesh, (0.0, y_front + 3.3, 2.82), (width * 0.9, 4.2, 0.16), variant["roof_mat"],
                "canopy")
        for y in (y_front + 1.26, y_front + 5.34):
            for x in (-width * 0.4, width * 0.4):
                add_box(mesh, (x, y, 1.37), (0.12, 0.12, 2.74), "stone", "canopy_post")
        add_box(mesh, (0.0, y_front + 5.4, 2.5), (width * 0.45, 0.08, 0.44), "tile", "sign")
    elif kind == "restaurant":
        # three flags on poles that rise above the eave, on one side so the entrance stays free
        for i, flag in enumerate(("tile", "plaster_cream", "shutter_green")):
            x = width * (0.08 + 0.18 * i)
            add_box(mesh, (x, y_front + 1.6, 3.6), (0.12, 0.12, 7.2), "wood_mid", "flagpole")
            add_box(mesh, (x + 0.5, y_front + 1.6, 6.85), (1.0, 0.03, 0.6), flag, "flags")
    else:  # station
        # the canopy the cabins stop under, on two legs, and the masts that carry them
        add_box(mesh, (0.0, y_front + 2.0, 5.2), (width, 4.0, 0.18), variant["roof_mat"], "canopy")
        for x in (-width * 0.35, width * 0.35):
            add_box(mesh, (x, y_front + 3.6, 2.6), (0.16, 0.16, 5.2), "stone", "canopy_post")
        for x in (-width * 0.25, width * 0.25):
            add_box(mesh, (x, -depth / 2.0 - 1.2, 4.0), (0.35, 0.35, 8.0), "stone", "masts")
    return mesh


def storey_xs(variant, storey):
    """Front windows of one storey; the ground floor keeps the place of the entrance free."""
    xs = window_xs(variant["width"], variant["windows"])
    if storey == 0:
        clear = door_clearance(VILLAGE_DOOR_W)
        xs = [x for x in xs if abs(x) >= clear]
    return xs


def add_side_window(mesh, x, y, z, w, h, mat, side):
    """Glass quad in an end wall: `x` is the wall plane, the window spreads along Y. `side` is the way
    the wall faces, +1 or -1 along X; the window plane has to point the same way."""
    corners = [(x, y - w / 2.0, z), (x, y + w / 2.0, z), (x, y + w / 2.0, z + h),
               (x, y - w / 2.0, z + h)]
    if side < 0:
        corners.reverse()
    add_quad(mesh, corners, mat, "windows")


def add_pyramid(mesh, center, z_base, size, mat, part=None):
    """Closed square pyramid, the roof of a bell turret."""
    cx, cy = center
    h = size / 2.0
    verts = [(cx - h, cy - h, z_base), (cx + h, cy - h, z_base), (cx + h, cy + h, z_base),
             (cx - h, cy + h, z_base), (cx, cy, z_base + size * 0.75)]
    faces = [(3, 2, 1, 0), (0, 1, 4), (1, 2, 4), (2, 3, 4), (3, 0, 4)]
    mesh.add(verts, faces, mat, part)


def add_chimney(mesh, variant, x):
    """A chimney and its cap on the ridge; without one the roofs of the villages read as cardboard."""
    ridge = (variant["wall"] + variant.get("upper", 0.0)
             + variant["depth"] / 2.0 * math.tan(math.radians(variant["pitch"])))
    add_box(mesh, (x, 0.0, ridge + 0.1), (0.7, 0.7, 1.8), "stone", "chimney")
    add_box(mesh, (x, 0.0, ridge + 1.06), (0.9, 0.9, 0.12), "stone", "chimney")


def add_arches(mesh, piers, half, spring_z, top_z, y, mat, part="arch"):
    """The wall above the openings of an arcade: a round arch per bay, flat up to the ceiling."""
    for left, right in zip(piers, piers[1:]):
        x0, x1 = left + half, right - half
        # a flattened arch where the bay is wider than it is high, so the rise stays under the ceiling
        radius = min((x1 - x0) / 2.0, top_z - spring_z - 0.15)
        # four quads along the semicircle, so the opening reads as an arch and not as a rectangle
        pts = [(x0 + i * (x1 - x0) / 4.0,
                spring_z + radius * math.sin(math.acos(1.0 - 2.0 * i / 4.0))) for i in range(5)]
        verts, faces = [], []
        for (ax, az), (bx, bz) in zip(pts, pts[1:]):
            base = len(verts)
            verts += [(ax, y, az), (ax, y, top_z), (bx, y, top_z), (bx, y, bz)]
            faces.append((base, base + 1, base + 2, base + 3))
        mesh.add(verts, faces, mat, part)


def add_tower_dome(mesh, center, cornice_z, shaft, mat_wall, mat_roof):
    """Cornice, octagonal drum and onion dome of the church tower, in the Dolomite onion shape."""
    cx, cy = center
    add_box(mesh, (cx, cy, cornice_z + 0.12), (shaft + 0.5, shaft + 0.5, 0.24), "stone", "cornice")
    r = shaft * 0.52
    z_drum = cornice_z + 0.24

    def ring(radius, z):
        return [(cx + radius * math.cos(math.radians(22.5 + 45 * i)),
                 cy + radius * math.sin(math.radians(22.5 + 45 * i)), z) for i in range(8)]

    bottom, top = ring(r, z_drum), ring(r, z_drum + 0.7)
    verts = bottom + top + [(cx, cy, z_drum), (cx, cy, z_drum + 0.7)]
    faces = [(i, (i + 1) % 8, 8 + (i + 1) % 8, 8 + i) for i in range(8)]
    faces += [(16, (i + 1) % 8, i) for i in range(8)]                  # bottom cap, facing down
    faces += [(17, 8 + i, 8 + (i + 1) % 8) for i in range(8)]          # top cap, facing up
    mesh.add(verts, faces, mat_wall, "drum")
    # onion profile: (radius factor, height factor), bulging out and tapering to the point
    profile = ((1.00, 0.00), (1.20, 0.28), (1.14, 0.58), (0.86, 0.98), (0.52, 1.38),
               (0.26, 1.66))
    rings = [ring(r * f, z_drum + 0.7 + h * r) for f, h in profile]
    verts, faces = [], []
    for low, high in zip(rings, rings[1:]):
        base = len(verts)
        verts += low + high
        faces += [(base + i, base + (i + 1) % 8, base + 8 + (i + 1) % 8, base + 8 + i)
                  for i in range(8)]
    # the point closes the top: a fan from the last ring outwards, not a ring of degenerate quads
    apex = z_drum + 0.7 + 1.86 * r
    base = len(verts) - 8
    verts.append((cx, cy, apex))
    last = len(verts) - 1
    faces += [(base + i, base + (i + 1) % 8, last) for i in range(8)]
    mesh.add(verts, faces, mat_roof, "dome")
    add_box(mesh, (cx, cy, apex + 0.40), (0.07, 0.07, 0.9), "stone", "cross")
    add_box(mesh, (cx, cy, apex + 0.58), (0.42, 0.07, 0.07), "stone", "cross")


def build_village(variant):
    """One building of a village (72.4). A plain village house is the farmhouse builder with a plaster
    facade; the church, the chapel, the block, the apartment house, the arcade house and the ski rental
    stand on their own here."""
    if variant["kind"] == "house":
        mesh = build(variant)
        add_chimney(mesh, variant, -variant["width"] * 0.3)
        return mesh
    width, depth = variant["width"], variant["depth"]
    kind = variant["kind"]
    height = variant["wall"]
    pitch = math.radians(variant["pitch"])
    overhang = variant["overhang"]
    y_front = depth / 2.0
    mesh = Mesh()
    roof = (variant["roof_mat"], variant["wall_mat"])

    if kind == "church":
        add_box(mesh, (0.0, 0.0, height / 2.0), (width, depth, height), variant["wall_mat"], "body")
        add_roof(mesh, width, depth, height, pitch, overhang, *roof)
        # the apse at the back, under a flat stone roof: a sloped slab would leave the flat box top
        # poking out of the roof surface at its low end
        add_box(mesh, (0.0, -depth / 2.0 - 1.5, 2.53), (width * 0.42, 3.0, 5.06), variant["wall_mat"],
                "apse")
        add_slab(mesh, [(-width * 0.21, -depth / 2.0 - 3.1, 5.15),
                        (width * 0.21, -depth / 2.0 - 3.1, 5.15),
                        (width * 0.21, -depth / 2.0 + 0.05, 5.15),
                        (-width * 0.21, -depth / 2.0 + 0.05, 5.15)], variant["roof_mat"], "apse_roof")
        # entrance in the front, a stone frame around it and a tall window above
        door_x = -1.6
        add_quad(mesh, [(door_x - 0.9, y_front + 0.02, 0.0), (door_x - 0.9, y_front + 0.02, 2.9),
                        (door_x + 0.9, y_front + 0.02, 2.9), (door_x + 0.9, y_front + 0.02, 0.0)],
                 "wood_mid", "door")
        for side in (-1, 1):
            add_box(mesh, (door_x + side * 0.99, y_front + 0.06, 1.45), (0.18, 0.12, 2.9), "stone",
                    "door_frame")
        add_box(mesh, (door_x, y_front + 0.06, 2.99), (2.16, 0.12, 0.24), "stone", "door_frame")
        add_window(mesh, door_x, y_front + 0.02, 4.3, 1.0, 2.0, "glass")
        for side in (-1, 1):
            for y in (-3.0, 0.0, 3.0):
                add_side_window(mesh, side * (width / 2.0 + 0.02), y, 2.6, 0.8, 2.4, "glass", side)
        # the tower stands in front of the facade, its onion dome above everything in the village
        tower_x = width / 2.0 - 2.6
        tower_y = y_front + 1.9
        add_box(mesh, (tower_x, tower_y, 7.5), (3.8, 3.8, 15.0), variant["wall_mat"], "tower")
        add_window(mesh, tower_x, tower_y + 1.92, 12.6, 0.9, 1.6, "glass")
        for side in (-1, 1):
            add_side_window(mesh, tower_x + side * 1.92, tower_y, 12.6, 0.9, 1.6, "glass", side)
        add_tower_dome(mesh, (tower_x, tower_y), 15.0, 3.8, variant["wall_mat"],
                       variant["roof_mat"])
    elif kind == "chapel":
        add_box(mesh, (0.0, 0.0, height / 2.0), (width, depth, height), variant["wall_mat"], "body")
        add_roof(mesh, width, depth, height, pitch, overhang, *roof)
        for side in (-1, 1):
            for y in (-1.0, 1.0):
                add_box(mesh, (side * width / 2.0, y, height / 2.0), (0.26, 0.26, height), "stone",
                        "pilaster")
        add_quad(mesh, [(-0.55, y_front + 0.02, 0.0), (-0.55, y_front + 0.02, 2.15),
                        (0.55, y_front + 0.02, 2.15), (0.55, y_front + 0.02, 0.0)],
                 "wood_mid", "door")
        add_window(mesh, 0.0, y_front + 0.02, 2.30, 0.55, 0.60, "glass")
        for side in (-1, 1):
            add_side_window(mesh, side * (width / 2.0 + 0.02), 0.0, 1.7, 0.55, 1.0, "glass", side)
        # a bell turret on the ridge at the front, with its own little pyramid roof; the opening has to
        # sit above the roof surface at its own depth, or the roof hides it
        turret_y = depth / 2.0 - 1.2
        add_box(mesh, (0.0, turret_y, height - 0.6 + 0.9), (0.9, 0.9, 1.8), variant["wall_mat"],
                "turret")
        add_window(mesh, 0.0, turret_y + 0.47, height + 0.73, 0.38, 0.5, "glass")
        add_pyramid(mesh, (0.0, turret_y), height + 1.2, 0.98, variant["roof_mat"], "turret_roof")
    elif kind in ("block", "apartment"):
        add_box(mesh, (0.0, 0.0, height / 2.0), (width, depth, height), variant["wall_mat"], "body")
        add_roof(mesh, width, depth, height, pitch, overhang, *roof)
        add_chimney(mesh, variant, width * 0.28)
        for storey in range(variant["storeys"]):
            for x in storey_xs(variant, storey):
                add_window(mesh, x, y_front + 0.02, storey * STOREY_H + 0.95, WINDOW_W, 1.10,
                           "glass", variant["shutter_mat"])
        add_quad(mesh, [(-VILLAGE_DOOR_W / 2, y_front + 0.02, 0.0),
                        (-VILLAGE_DOOR_W / 2, y_front + 0.02, 2.3),
                        (VILLAGE_DOOR_W / 2, y_front + 0.02, 2.3),
                        (VILLAGE_DOOR_W / 2, y_front + 0.02, 0.0)], "wood_mid", "door")
        if kind == "apartment":
            # a balcony over the full width on every upper storey: a slab and a solid parapet, the way the
            # apartment houses of Colfosco have them; geraniums stand on the parapet
            for storey in range(1, variant["storeys"]):
                z_floor = storey * STOREY_H
                add_box(mesh, (0.0, y_front + 0.65, z_floor), (width - 1.0, 1.3, 0.18), "stone",
                        "balcony")
                add_box(mesh, (0.0, y_front + 1.25, z_floor + 0.59), (width - 1.0, 0.12, 1.0),
                        variant["wall_mat"], "balcony_rail")
                for x in (-width * 0.30, -width * 0.15, 0.0, width * 0.15, width * 0.30):
                    add_box(mesh, (x, y_front + 1.25, z_floor + 1.16), (0.45, 0.16, 0.14), "tile",
                            "flowers")
        else:
            # a flat canopy over the entrance
            add_slab(mesh, [(-1.3, y_front + 0.02, 2.62), (1.3, y_front + 0.02, 2.62),
                            (1.3, y_front + 1.15, 2.48), (-1.3, y_front + 1.15, 2.48)],
                     variant["roof_mat"], "canopy")
    elif kind == "arcade":
        # the ground floor is a walkway: a recessed wall, the side walls and four piers carrying the house
        arcade = variant["arcade"]
        add_box(mesh, (0.0, -arcade / 2.0, 1.7), (width, depth - arcade, 3.4), variant["wall_mat"],
                "body")
        for side in (-1, 1):
            # 2 cm behind the facade: the end piers stand in the same plane and two coplanar faces
            # would shimmer and render as dark bands
            add_box(mesh, (side * (width / 2.0 - 0.2), y_front - arcade / 2.0 - 0.01, 1.7),
                    (0.4, arcade - 0.02, 3.4), variant["wall_mat"], "arcade_wall")
        piers = [-width / 2.0 + 0.35, -width / 6.0, width / 6.0, width / 2.0 - 0.35]
        for x in piers:
            add_box(mesh, (x, y_front - 0.275, 1.7), (0.55, 0.55, 3.4), "stone", "pier")
        add_arches(mesh, piers, 0.275, 2.15, 3.4, y_front - 0.03, variant["wall_mat"])
        add_box(mesh, (0.0, 0.0, 3.4 + (height - 3.4) / 2.0), (width, depth, height - 3.4),
                variant["wall_mat"], "body")
        add_roof(mesh, width, depth, height, pitch, overhang, *roof)
        for x in window_xs(width, variant["windows"]):  # the upper storey keeps the full row
            add_window(mesh, x, y_front + 0.02, 3.4 + 0.95, WINDOW_W, 1.10, "glass",
                       variant["shutter_mat"])
        add_quad(mesh, [(-0.7, y_front - arcade + 0.02, 0.0), (-0.7, y_front - arcade + 0.02, 2.4),
                        (0.7, y_front - arcade + 0.02, 2.4), (0.7, y_front - arcade + 0.02, 0.0)],
                 "wood_dark", "door")
    else:  # ski rental: shop windows down to the ground and a sign over them
        add_box(mesh, (0.0, 0.0, height / 2.0), (width, depth, height), variant["wall_mat"], "body")
        add_roof(mesh, width, depth, height, pitch, overhang, *roof)
        add_chimney(mesh, variant, -width * 0.3)
        for x in (-3.6, -1.2, 1.2):
            add_quad(mesh, [(x - 1.0, y_front + 0.02, 0.9), (x - 1.0, y_front + 0.02, 2.9),
                            (x + 1.0, y_front + 0.02, 2.9), (x + 1.0, y_front + 0.02, 0.9)],
                     "glass", "shop_window")
        add_quad(mesh, [(3.2, y_front + 0.02, 0.0), (3.2, y_front + 0.02, 2.4),
                        (4.6, y_front + 0.02, 2.4), (4.6, y_front + 0.02, 0.0)],
                 "wood_mid", "door")
        add_box(mesh, (0.0, y_front + 0.06, 3.5), (width * 0.55, 0.12, 0.7), "wood_mid", "sign")
    return mesh


def build_prop(variant):
    """One detail of the courtyards and the roadside (72.5). Every piece stands on the ground with its
    origin in the middle of the footprint and faces +Y like the houses."""
    kind = variant["kind"]
    mesh = Mesh()

    if kind == "wood":
        # Split logs with the cut ends to the front, under a plank lid on two posts: the pile that stands
        # at the barn and along the road of the villages.
        for row in range(4):
            for col in range(5):
                add_cylinder(mesh, (-0.50 + col * 0.25, -0.55, 0.12 + row * 0.24), 0.12, 1.10, 6,
                             "wood_mid", "log", axis="y")
        for side in (-1, 1):
            add_box(mesh, (side * 0.65, 0.0, 0.65), (0.10, 0.10, 1.30), "wood_dark", "post")
        # the lid slopes down to the front, so the rain runs off the cut ends instead of into the pile
        add_slab(mesh, [(-0.85, -0.65, 1.46), (0.85, -0.65, 1.46), (0.85, 0.65, 1.32),
                        (-0.85, 0.65, 1.32)], "wood_dark", "cover")
    elif kind == "churn":
        # The milk churn by the stable door: a tapered can with a lid and two handles.
        add_cylinder(mesh, (0.0, 0.0, 0.0), 0.17, 0.52, 8, "metal", "churn", radius_top=0.13)
        add_cylinder(mesh, (0.0, 0.0, 0.52), 0.15, 0.07, 8, "metal", "lid")
        for side in (-1, 1):
            add_box(mesh, (side * 0.19, 0.0, 0.36), (0.06, 0.05, 0.12), "metal", "handle")
    elif kind == "well":
        # The well at the village edge: a stone trough, two posts, the roof and the bucket on its rope.
        for y in (-0.55, 0.55):
            add_box(mesh, (0.0, y, 0.40), (1.80, 0.20, 0.80), "stone", "basin")
        for x in (-0.80, 0.80):
            add_box(mesh, (x, 0.0, 0.40), (0.20, 1.10, 0.80), "stone", "basin")
        add_box(mesh, (0.0, 0.0, 0.05), (1.70, 1.20, 0.10), "stone", "basin")
        add_quad(mesh, [(-0.68, -0.44, 0.60), (0.68, -0.44, 0.60), (0.68, 0.44, 0.60),
                        (-0.68, 0.44, 0.60)], "water", "face")
        for x in (-0.95, 0.95):
            add_box(mesh, (x, 0.0, 1.10), (0.12, 0.12, 2.20), "wood_dark", "post")
        add_box(mesh, (0.0, 0.0, 2.10), (1.98, 0.12, 0.12), "wood_dark", "beam")
        add_slab(mesh, [(-1.15, 0.0, 2.60), (1.15, 0.0, 2.60), (1.15, 0.75, 2.35),
                        (-1.15, 0.75, 2.35)], "slab", "roof")
        add_slab(mesh, [(-1.15, 0.0, 2.60), (-1.15, -0.75, 2.35), (1.15, -0.75, 2.35),
                        (1.15, 0.0, 2.60)], "slab", "roof")
        add_box(mesh, (0.0, 0.0, 1.80), (0.04, 0.04, 0.60), "wood_mid", "rope")
        add_box(mesh, (0.0, 0.0, 1.36), (0.24, 0.24, 0.28), "metal", "bucket")
    elif kind == "bus":
        # The shelter of the valley stop: back and side walls, a flat roof, a bench and the timetable.
        add_box(mesh, (0.0, -0.85, 1.05), (3.20, 0.12, 2.10), "wood_mid", "back")
        for side in (-1, 1):
            add_box(mesh, (side * 1.54, -0.15, 1.05), (0.12, 1.50, 2.10), "wood_mid", "wall")
        add_box(mesh, (0.0, -0.15, 2.22), (3.50, 1.90, 0.12), "slab", "roof")
        add_box(mesh, (0.0, -0.62, 0.50), (2.40, 0.42, 0.08), "wood_dark", "bench")
        for x in (-0.90, 0.90):
            add_box(mesh, (x, -0.62, 0.24), (0.08, 0.38, 0.44), "wood_dark", "bench")
        add_box(mesh, (1.10, -0.72, 1.55), (0.62, 0.06, 0.85), "plaster_white", "panel")
        # the board on the front edge of the roof names the stop
        add_box(mesh, (0.0, 0.72, 2.42), (1.10, 0.10, 0.24), "plaster_white", "sign")
    elif kind == "fence":
        # One panel of the pasture fence: two posts and three rails, 4 m long, so panels form a line.
        for side in (-1, 1):
            add_box(mesh, (side * 1.90, 0.0, 0.58), (0.11, 0.11, 1.16), "wood_dark", "post")
        for z in (0.32, 0.64, 0.96):
            add_box(mesh, (0.0, 0.0, z), (3.80, 0.06, 0.12), "wood_mid", "rail")
    elif kind == "shrine":
        # The wayside shrine of the Dolomites: stone base, white pillar, wooden case with its niche.
        add_box(mesh, (0.0, 0.0, 0.20), (0.62, 0.62, 0.40), "stone", "base")
        add_box(mesh, (0.0, 0.0, 1.15), (0.34, 0.34, 1.50), "plaster_white", "pillar")
        add_box(mesh, (0.0, 0.0, 2.35), (0.66, 0.52, 0.90), "wood_mid", "case")
        add_quad(mesh, [(-0.22, 0.27, 2.05), (-0.22, 0.27, 2.55), (0.22, 0.27, 2.55),
                        (0.22, 0.27, 2.05)], "glass", "face")
        add_slab(mesh, [(-0.55, 0.0, 3.05), (0.55, 0.0, 3.05), (0.55, 0.55, 2.80),
                        (-0.55, 0.55, 2.80)], "slab", "roof")
        add_slab(mesh, [(-0.55, 0.0, 3.05), (-0.55, -0.55, 2.80), (0.55, -0.55, 2.80),
                        (0.55, 0.0, 3.05)], "slab", "roof")
        add_box(mesh, (0.0, 0.0, 3.35), (0.07, 0.07, 0.55), "wood_dark", "cross")
        add_box(mesh, (0.0, 0.0, 3.45), (0.36, 0.06, 0.07), "wood_dark", "cross")
    elif kind == "paving":
        # 74.1: the gravel apron of a pass square, one thin slab with a fieldstone kerb on the roadside
        # edge (the model's +Y, the side that faces the road, like the facade of a house). The base is a
        # terrace wall: the builder sets the paving on the highest ground of the footprint, and on a pass
        # shoulder that can be 4 m above the downhill edge (35 % fall across 12 m of footprint)
        add_box(mesh, (0.0, 0.0, 0.13), (20.0, 14.0, 0.26), "gravel", "apron")
        add_box(mesh, (0.0, 6.95, 0.17), (20.0, 0.35, 0.34), "fieldstone", "kerb")
        add_box(mesh, (0.0, 0.0, -2.5), (20.0, 14.0, 5.0), "stone", "base")
    elif kind == "parking":
        # A gravel car park with five painted bays along the far side and the line at the entrance, on the
        # same terrace base as the aprons
        add_box(mesh, (0.0, 0.0, 0.12), (14.0, 8.0, 0.24), "gravel", "lot")
        for x in (-6.5, -3.9, -1.3, 1.3, 3.9, 6.5):
            add_box(mesh, (x, -1.8, 0.25), (0.12, 4.4, 0.02), "paint", "bay")
        add_box(mesh, (0.0, 0.4, 0.25), (13.0, 0.12, 0.02), "paint", "bay")
        add_box(mesh, (0.0, 0.0, -1.75), (14.0, 8.0, 3.5), "stone", "base")
    elif kind == "coppi":
        # The memorial of Fausto Coppi at the Pordoi: a stone base, a stele with the bronze relief and the
        # plaque of the dedication; the cap closes the stele's top at 1.80 m
        add_box(mesh, (0.0, 0.0, 0.18), (1.80, 1.20, 0.36), "stone", "base")
        add_box(mesh, (0.0, 0.0, 1.08), (1.00, 0.36, 1.44), "stone", "stele")
        add_box(mesh, (0.0, 0.0, 1.85), (1.10, 0.44, 0.10), "stone", "cap")
        add_box(mesh, (0.0, 0.21, 1.12), (0.84, 0.06, 1.06), "bronze", "relief")
        add_box(mesh, (0.0, 0.62, 0.24), (0.80, 0.04, 0.16), "bronze", "plaque")
        # 122: a small lamp in the base lights the relief at night
        add_box(mesh, (0.0, 0.52, 0.385), (0.40, 0.08, 0.05), "bulb", "lamp")
    elif kind == "stele":
        # A tapered slab of rough stone on a step; its front +Y is flat for the plate
        add_box(mesh, (0.0, 0.0, 0.15), (1.60, 0.90, 0.30), "fieldstone", "base")
        add_box(mesh, (0.0, -0.05, 1.05), (1.20, 0.40, 1.50), "stone", "stele")
        add_box(mesh, (0.0, -0.05, 1.95), (0.84, 0.34, 0.30), "stone", "stele")
        add_box(mesh, (0.0, -0.05, 2.15), (0.50, 0.28, 0.10), "stone", "cap")
    elif kind == "kmstone":
        # The stone where the climb begins: a pillar with a round head
        add_box(mesh, (0.0, 0.0, 0.35), (1.00, 0.34, 0.70), "stone", "stone")
        add_cylinder(mesh, (0.0, -0.17, 0.70), 0.50, 0.34, 16, "stone", "stone", axis="y")
    elif kind == "deck":
        # A view deck of planks on beams, a rail on three sides; +Y, the open one, faces the road
        add_box(mesh, (0.0, 0.0, 0.32), (12.0, 5.0, 0.08), "wood_mid", "deck")
        for y in (-2.2, 0.0, 2.2):
            add_box(mesh, (0.0, y, 0.14), (11.8, 0.20, 0.28), "wood_dark", "beam")
        for i in range(7):
            add_box(mesh, (-5.94 + i * 1.98, -2.44, 0.90), (0.10, 0.10, 1.08), "wood_dark", "post")
        for x in (-5.94, 5.94):
            for y in (-0.6, 1.2):
                add_box(mesh, (x, y, 0.90), (0.10, 0.10, 1.08), "wood_dark", "post")
        for z in (0.80, 1.40):
            add_box(mesh, (0.0, -2.44, z), (12.0, 0.08, 0.10), "wood_mid", "rail")
            for x in (-5.94, 5.94):
                add_box(mesh, (x, -0.60, z), (0.08, 3.60, 0.10), "wood_mid", "rail")
        for x in (-3.0, 3.0):  # benches that look over the rail
            add_box(mesh, (x, -1.30, 0.78), (2.0, 0.40, 0.06), "wood_dark", "bench")
            for dx in (-0.8, 0.8):
                add_box(mesh, (x + dx, -1.30, 0.555), (0.08, 0.36, 0.39), "wood_dark", "bench")
    elif kind == "flag":
        # A pole with a cloth in three folds, red, white and blue; the wind of a pass keeps it stretched
        add_cylinder(mesh, (0.0, 0.0, 0.0), 0.05, 6.0, 8, "metal", "pole", radius_top=0.03)
        edges = [(0.05 + 1.65 * i / 6.0, 0.10 * math.sin(i * math.pi / 2.0)) for i in range(7)]
        for k, mat in enumerate(("lacquer_red", "plaster_white", "lacquer_blue")):
            top, low = 5.80 - k * 0.36, 5.44 - k * 0.36
            for (xa, ya), (xb, yb) in zip(edges, edges[1:]):
                t = 0.008
                mesh.add([(xa, ya - t, low), (xb, yb - t, low), (xb, yb - t, top), (xa, ya - t, top),
                          (xa, ya + t, low), (xb, yb + t, low), (xb, yb + t, top), (xa, ya + t, top)],
                         [(0, 1, 2, 3), (5, 4, 7, 6), (4, 0, 3, 7), (1, 5, 6, 2), (3, 2, 6, 7), (4, 5, 1, 0)], mat, "cloth")
    elif kind == "food":
        # A long table with crates, cups and loaves under an awning on four posts; the front +Y faces the road
        for x in (-2.0, 2.0):
            for y, top in ((-1.1, 2.62), (1.1, 2.24)):
                add_box(mesh, (x, y, top / 2.0), (0.07, 0.07, top), "metal", "post")
        add_slab(mesh, [(-2.10, -1.25, 2.70), (2.10, -1.25, 2.70), (2.10, 1.35, 2.30), (-2.10, 1.35, 2.30)], "plaster_white", "awning")
        add_box(mesh, (0.0, 0.45, 0.80), (3.40, 0.80, 0.05), "wood_mid", "table")
        for x in (-1.5, 0.0, 1.5):
            for y in (0.15, 0.75):
                add_box(mesh, (x, y, 0.3875), (0.06, 0.06, 0.775), "wood_dark", "leg")
        for x, mat in ((-1.3, "wood_mid"), (-0.75, "shutter_green"), (1.25, "wood_mid")):
            add_box(mesh, (x, 0.35, 0.945), (0.45, 0.34, 0.24), mat, "crate")
        for i in range(8):
            add_cylinder(mesh, (-0.25 + 0.14 * i, 0.62, 0.825), 0.035, 0.10, 6, "plaster_white", "cup")
        for i in range(4):
            add_box(mesh, (-0.2 + 0.32 * i, 0.30, 0.875), (0.26, 0.12, 0.10), "straw", "bread")
        for x in (-1.4, 1.4):
            add_box(mesh, (x, -0.75, 0.25), (0.70, 0.45, 0.50), "wood_dark", "crate")
    elif kind == "pylon":
        # The pylon of a lift: four legs, the braces between them, the cross arm and the two sheave
        # trains. The cable runs under the sheaves along the model's +Y, so the map builder turns +Y onto
        # the line. The braces sit on the faces of the tower: a bar at the centre reaches no leg at all.
        for sx in (-1.0, 1.0):
            for sy in (-1.0, 1.0):
                add_box(mesh, (sx * 0.86, sy * 0.52, 5.50), (0.22, 0.22, 11.00), "metal", "leg")
        for z in (3.4, 7.0, 10.2):
            for y in (-0.52, 0.52):
                add_box(mesh, (0.0, y, z), (1.90, 0.12, 0.14), "metal", "brace")
            for x in (-0.86, 0.86):
                add_box(mesh, (x, 0.0, z), (0.12, 1.20, 0.14), "metal", "brace")
        # the arm lies on the four leg tops at 11.00 m, the sheaves hang under it at its two ends; its depth
        # covers the legs (their outer faces at y 0.63), a 0.40 m bar would float between them
        add_box(mesh, (0.0, 0.0, 11.20), (4.20, 1.30, 0.60), "metal", "arm")
        for sx in (-1.55, 1.55):
            add_box(mesh, (sx, 0.0, 10.90), (0.55, 0.50, 0.30), "metal", "sheave")
    elif kind == "cable":
        # One metre of lift cable along +X; the map builder stretches it to each span between two pylons
        add_box(mesh, (0.0, 0.0, 0.05), (1.0, 0.10, 0.10), "metal", "cable")
    elif kind == "wires":
        # Three wires over 40 m along X, stretched by the builder to the gap of two poles. Where they end the axis of a
        # wire is SAG over the ground plane, so the middle of the span rests on it. The insulators of the pole sit
        # 0.45 m either side of its middle, 0.63 m at scale 1.4
        sag, r, n = 0.8, 0.015, 8
        for y in (-0.63, 0.0, 0.63):
            verts = []
            for i in range(n + 1):
                x = -20.0 + 40.0 * i / n
                z = r + sag * (x / 20.0) ** 2  # so flat that parabola and catenary are the same
                verts += [(x, y - r, z - r), (x, y + r, z - r), (x, y + r, z + r), (x, y - r, z + r)]
            faces = [(0, 3, 2, 1), tuple(4 * n + k for k in range(4))]
            for i in range(n):
                a, b = 4 * i, 4 * i + 4
                faces += [(a + k, a + (k + 1) % 4, b + (k + 1) % 4, b + k) for k in range(4)]
            mesh.add(verts, faces, "engine", "wire")
    elif kind == "snack":
        # A sandwich, held flat in both hands: two slices of bread with the filling between them. The
        # straw tone is the crust, the lacquer the tomato in between
        add_box(mesh, (0.0, 0.0, 0.025), (0.36, 0.16, 0.05), "straw", "bread")
        add_box(mesh, (0.0, 0.0, 0.065), (0.32, 0.14, 0.03), "red_lacquer", "filling")
        add_box(mesh, (0.0, 0.0, 0.105), (0.36, 0.16, 0.05), "straw", "bread")
    elif kind == "camera":
        # A compact camera in both hands: the body, the lens towards +Y — the side Unreal imports as -Y, the
        # one the figure looks to — and the shutter button on top. The builder turns the camera with the
        # figure, so the lens always points where the figure looks
        add_box(mesh, (0.0, 0.0, 0.06), (0.30, 0.09, 0.12), "metal", "body")
        add_cylinder(mesh, (0.0, 0.045, 0.06), 0.045, 0.05, 10, "metal", "lens", axis="y")
        add_box(mesh, (0.10, 0.0, 0.125), (0.04, 0.04, 0.01), "metal", "button")
    else:  # the cross at the junction
        add_box(mesh, (0.0, 0.0, 0.20), (0.80, 0.60, 0.40), "stone", "base")
        add_box(mesh, (0.0, 0.0, 1.90), (0.18, 0.18, 3.00), "wood_dark", "post")
        add_box(mesh, (0.0, 0.0, 2.85), (1.60, 0.16, 0.20), "wood_dark", "beam")
        # the little slab roof over the top keeps snow and rain off the joint
        add_box(mesh, (0.0, 0.0, 3.42), (0.42, 0.28, 0.06), "slab", "cap")
    return mesh


def build_life(variant):
    """75.2/75.3 One vehicle or animal of LIFE. Low-poly like the props: they are seen from the saddle at
    10 to 60 m. Every piece stands on the ground with its origin in the middle of the footprint; the front
    (the head of an animal, the headlight of a vehicle) points to +X, so the map builder lays them along
    the road or turns them freely on a pasture."""
    kind = variant["kind"]
    mesh = Mesh()

    def legs(xs, ys, size, top, mat):
        """Four legs from the ground up into the body."""
        for x in xs:
            for y in ys:
                add_box(mesh, (x, y, top / 2.0), (size, size, top), mat, "leg")

    if kind == "motorbike":
        # A touring bike on its stand: two wheels with their hubs, the engine between them, the red tank
        # and fenders, the seat, the fork, the headlight, the bar with its mirrors and the top case.
        for x in (-0.72, 0.72):
            add_cylinder(mesh, (x, -0.07, 0.32), 0.32, 0.14, 12, "rubber", "tyre", axis="y")
            add_cylinder(mesh, (x, -0.085, 0.32), 0.17, 0.17, 8, "metal", "hub", axis="y")
        add_box(mesh, (0.0, 0.0, 0.46), (0.56, 0.30, 0.40), "engine", "engine")
        add_box(mesh, (0.16, 0.0, 0.80), (0.58, 0.30, 0.26), variant.get("paint", "lacquer_red"), "tank")
        add_box(mesh, (-0.38, 0.0, 0.84), (0.62, 0.28, 0.12), "leather", "seat")
        add_box(mesh, (-0.74, 0.0, 0.70), (0.44, 0.18, 0.08), variant.get("paint", "lacquer_red"), "fender")
        add_box(mesh, (0.70, 0.0, 0.70), (0.08, 0.16, 0.76), "metal", "fork")
        add_box(mesh, (-0.42, 0.20, 0.40), (0.72, 0.09, 0.09), "metal", "exhaust")
        add_box(mesh, (0.80, 0.0, 0.94), (0.12, 0.20, 0.20), "glass", "lamp")
        add_box(mesh, (0.66, 0.0, 1.10), (0.06, 0.80, 0.05), "leather", "bar")
        for y in (-0.30, 0.30):
            add_box(mesh, (0.64, y, 1.17), (0.03, 0.12, 0.06), "metal", "mirror")
        add_box(mesh, (-0.86, 0.0, 0.98), (0.40, 0.40, 0.32), "leather", "case")
    elif kind == "camper":
        # A coachbuilt camper on a van chassis: the cab with its windscreen, the box with the alcove over
        # the cab, the side windows and the door (on +Y, the side the builder turns to the road), the
        # brown band, two bumpers, the headlights, the roof vent and four wheels.
        add_box(mesh, (2.70, 0.0, 1.15), (1.40, 2.10, 1.60), "camper", "cab")
        add_box(mesh, (-0.60, 0.0, 1.65), (5.30, 2.30, 2.60), "camper", "box")
        add_box(mesh, (2.45, 0.0, 2.50), (0.90, 2.30, 0.90), "camper", "alcove")
        add_box(mesh, (3.41, 0.0, 1.62), (0.04, 1.90, 0.56), "glass", "windscreen")
        for y in (-1.16, 1.16):
            add_box(mesh, (-0.60, y, 1.20), (5.30, 0.03, 0.16), "wood_mid", "band")
            for x in (0.60, -2.10):
                add_box(mesh, (x, y, 1.95), (1.00, 0.03, 0.60), "glass", "window")
        add_box(mesh, (1.30, 1.16, 1.40), (0.70, 0.03, 1.80), "plaster_cream", "door")
        for x in (3.43, -3.27):
            add_box(mesh, (x, 0.0, 0.50), (0.08, 2.20, 0.22), "engine", "bumper")
        for y in (-0.75, 0.75):
            add_box(mesh, (3.42, y, 0.82), (0.04, 0.30, 0.14), "metal", "lamp")
        add_box(mesh, (-1.50, 0.0, 3.00), (0.60, 0.60, 0.10), "camper", "vent")
        for x in (2.50, -1.70):
            for y in (0.88, -1.13):
                add_cylinder(mesh, (x, y, 0.36), 0.36, 0.25, 12, "rubber", "wheel", axis="y")
    elif kind == "helmet":
        # The rider's helmet, held in both hands: the shell, the visor towards +Y (where the figure looks)
        # and the chin guard under it.
        add_cylinder(mesh, (0.0, 0.0, 0.06), 0.15, 0.22, 10, "lacquer_red", "shell", radius_top=0.09)
        add_box(mesh, (0.0, 0.13, 0.16), (0.20, 0.06, 0.08), "glass", "visor")
        add_box(mesh, (0.0, 0.10, 0.03), (0.18, 0.08, 0.06), "lacquer_red", "chin")
    elif kind == "cow":
        # A cow of the pastures, Braunvieh or Grauvieh: the barrel on four legs, neck, head, muzzle, the two
        # horns and ears, the udder and the tail. The grazing one hangs its head to the grass.
        coat = variant["coat"]
        add_cylinder(mesh, (-0.85, 0.0, 1.02), 0.36, 1.70, 8, coat, "body", axis="x")
        legs((-0.62, 0.62), (-0.19, 0.19), 0.14, 0.82, coat)
        add_box(mesh, (-0.30, 0.0, 0.62), (0.32, 0.26, 0.16), "udder", "udder")
        add_box(mesh, (-0.86, 0.0, 0.88), (0.05, 0.05, 0.64), coat, "tail")
        if variant["graze"]:
            add_box(mesh, (0.98, 0.0, 0.90), (0.40, 0.30, 0.56), coat, "neck")
            add_box(mesh, (1.12, 0.0, 0.38), (0.30, 0.26, 0.50), coat, "head")
            add_box(mesh, (1.16, 0.0, 0.08), (0.24, 0.22, 0.16), "muzzle", "muzzle")
            horn_z, head_x = 0.62, 1.06
        else:
            add_box(mesh, (0.95, 0.0, 1.18), (0.40, 0.32, 0.42), coat, "neck")
            add_box(mesh, (1.22, 0.0, 1.18), (0.44, 0.26, 0.32), coat, "head")
            add_box(mesh, (1.48, 0.0, 1.08), (0.14, 0.24, 0.18), "muzzle", "muzzle")
            horn_z, head_x = 1.40, 1.12
        for y in (-0.17, 0.17):
            add_box(mesh, (head_x, y, horn_z), (0.06, 0.12, 0.10), "horn", "horn")
            add_box(mesh, (head_x - 0.04, y * 1.35, horn_z - 0.12), (0.06, 0.14, 0.08), coat, "ear")
    elif kind == "sheep":
        # A sheep in full wool with the dark face of the mountain breeds
        add_cylinder(mesh, (-0.50, 0.0, 0.62), 0.30, 1.00, 8, "wool", "body", axis="x")
        legs((-0.34, 0.34), (-0.13, 0.13), 0.07, 0.40, "muzzle")
        add_box(mesh, (0.60, 0.0, 0.80), (0.26, 0.16, 0.24), "muzzle", "head")
        for y in (-0.11, 0.11):
            add_box(mesh, (0.54, y, 0.86), (0.06, 0.10, 0.04), "muzzle", "ear")
    elif kind == "goat":
        # A goat on the scree: slim barrel, long legs, the head up with the beard and the horns swept back
        add_cylinder(mesh, (-0.45, 0.0, 0.70), 0.21, 0.90, 8, "goat", "body", axis="x")
        legs((-0.32, 0.32), (-0.10, 0.10), 0.06, 0.56, "goat")
        add_box(mesh, (0.46, 0.0, 0.86), (0.18, 0.14, 0.26), "goat", "neck")
        add_box(mesh, (0.58, 0.0, 0.96), (0.24, 0.13, 0.15), "goat", "head")
        add_box(mesh, (0.64, 0.0, 0.84), (0.04, 0.03, 0.10), "goat", "beard")
        for y in (-0.04, 0.04):
            add_box(mesh, (0.47, y, 1.05), (0.16, 0.03, 0.06), "horn", "horn")
        add_box(mesh, (-0.46, 0.0, 0.86), (0.06, 0.04, 0.10), "goat", "tail")
    else:  # the little dog on the leash, its collar at +X 0.24 m, 0.40 m up (build_maps ties the leash there)
        add_cylinder(mesh, (-0.24, 0.0, 0.32), 0.11, 0.50, 8, "dog", "body", axis="x")
        legs((-0.17, 0.17), (-0.06, 0.06), 0.05, 0.26, "dog")
        add_box(mesh, (0.32, 0.0, 0.44), (0.18, 0.12, 0.14), "dog", "head")
        add_box(mesh, (0.44, 0.0, 0.40), (0.12, 0.07, 0.07), "muzzle", "muzzle")
        add_box(mesh, (0.24, 0.0, 0.40), (0.04, 0.13, 0.10), "red_lacquer", "collar")
        for y in (-0.05, 0.05):
            add_box(mesh, (0.29, y, 0.53), (0.04, 0.04, 0.06), "dog", "ear")
        add_box(mesh, (-0.22, 0.0, 0.48), (0.04, 0.04, 0.16), "dog", "tail")
    return mesh


def build_plant(variant):
    """One plant of the ring (73.1): the conifers of the wood, the mugo pine of the scree and the alpine
    flowers of the meadows. Stands on the ground with its origin in the middle of the footprint, like the
    props, so the scatter can drop it onto any slope. Since 73.4 only the flowers stand in the world; the
    trees and the mugo pine are built models held ready for the far scenery (73.3)."""
    kind = variant["kind"]
    mesh = Mesh()

    def crown(radius, height, z, mat, part="crown", x=0.0, y=0.0, sides=8):
        add_cone(mesh, (x, y, z), radius, height, sides, mat, part)

    def tier(radius, height, z, mat, seed, lean=0.12):
        """A crown whorl, nudged off the axis so the tiers do not sit on one line: a plumb stack of rings is
        the other half of what makes a built tree look artificial."""
        add_tier(mesh, (lean * radius * math.sin(seed * 2.1), lean * radius * math.cos(seed * 1.7), z),
                 radius, height, 7, mat, "crown", seed)

    if kind in ("larch", "stone_pine"):
        # Bare trunk, then deep overlapping whorls: the larch in light tiers that let the sun through, the
        # zirbe in broad dark ones that hold the shade. Every tier overlaps the one under it, so the crown
        # closes into one mass and only the trunk under the lowest whorl shows. The trunk stops at the waist
        # of the top whorl: above it the whorl narrows to a hand's width, and a leaned apex would let the
        # trunk's tip and its cap poke out of the crown
        if kind == "larch":
            add_cylinder(mesh, (0.0, 0.0, 0.0), 0.30, 16.4, 6, "bark", "trunk", radius_top=0.06)
            for seed, (r, h, z) in enumerate(((2.60, 4.6, 2.40), (2.35, 4.4, 4.30), (2.10, 4.2, 6.30),
                                              (1.78, 3.9, 8.40), (1.35, 3.7, 10.70), (0.95, 4.0, 14.00)), 1):
                tier(r, h, z, "larch", seed)
        else:
            add_cylinder(mesh, (0.0, 0.0, 0.0), 0.42, 12.7, 6, "bark", "trunk", radius_top=0.10)
            for seed, (r, h, z) in enumerate(((3.60, 3.4, 1.50), (3.35, 3.3, 3.30), (3.00, 3.1, 5.10),
                                              (2.60, 3.0, 6.90), (2.00, 2.9, 8.90), (1.25, 3.1, 10.90)), 11):
                tier(r, h, z, "stone_pine", seed)
    elif kind == "mugo_pine":
        # The Latschenkiefer: a short trunk and three wide, low cones — a sprawling shrub, not a tree. The
        # cone bases stay near the ground, or the 3.4 m skirt hangs over air on the verge
        add_cylinder(mesh, (0.0, 0.0, 0.0), 0.12, 0.50, 6, "bark", "trunk", radius_top=0.08)
        crown(1.70, 1.52, 0.08, "mugo")
        crown(1.00, 1.00, 0.05, "mugo", x=-0.55, y=0.35)
        crown(1.00, 1.00, 0.05, "mugo", x=0.55, y=-0.35)
    elif kind == "alpenrose":
        # A low bush of two leafy domes, six magenta flowers emerging from the slope of the top one: at
        # 0.28 m out its cone rises to 0.21 m, so the base of each cup sits inside the foliage and only its
        # outer lip stands a couple of centimetres above the rim
        crown(0.50, 0.38, 0.0, "leaf", "foliage")
        crown(0.34, 0.26, 0.16, "leaf", "foliage")
        for i in range(6):
            a = 2 * math.pi * i / 6
            crown(0.06, 0.10, 0.18, "alpenrose", "flower",
                  x=0.28 * math.cos(a), y=0.28 * math.sin(a), sides=6)
    elif kind == "gentian":
        # The Enzian: four upright leaves and three blue trumpets over thin stems
        for x, y, h in ((-0.10, 0.02, 0.18), (0.10, -0.02, 0.16), (-0.02, 0.09, 0.14),
                        (0.03, -0.09, 0.13)):
            add_box(mesh, (x, y, h / 2.0), (0.03, 0.10, h), "leaf", "leaf")
        for x, y in ((-0.08, 0.02), (0.07, -0.03), (0.00, 0.09)):
            add_box(mesh, (x, y, 0.085), (0.02, 0.02, 0.17), "leaf", "stem")
            crown(0.055, 0.14, 0.16, "gentian", "flower", x=x, y=y, sides=6)
    else:  # the Herbstzeitlose
        # Four narrow leaves and three lilac cups on thin stems: the autumn flower carries no leaf
        for x, y, h in ((-0.07, 0.01, 0.16), (0.07, -0.01, 0.15), (-0.01, 0.07, 0.14),
                        (0.02, -0.07, 0.13)):
            add_box(mesh, (x, y, h / 2.0), (0.03, 0.05, h), "leaf", "leaf")
        for x, y in ((-0.06, 0.02), (0.05, -0.02), (0.00, 0.07)):
            add_box(mesh, (x, y, 0.07), (0.02, 0.02, 0.14), "leaf", "stem")
            crown(0.05, 0.10, 0.14, "crocus", "flower", x=x, y=y, sides=6)
    return mesh


def add_column(mesh, cx, half_width, y_front, y_back, h_front, h_back, mat, part=None, beds=5, phase=0):
    """A rock pillar built as a stack of beds, the way the Dolomite stands in horizontal bands. Every other bed
    stands 30 cm back, so the face steps in and out and each band catches its own light — one upright box of a
    single colour reads as a painted board. The top bed slopes from the front edge to the back one, which
    breaks the silhouette; a stack of level boxes reads as a staircase instead."""
    share = (0.26, 0.17, 0.24, 0.15, 0.18)          # uneven beds, not a course of bricks
    z = 0.0
    for i in range(beds):
        # the scatter turns every wall by a random yaw, so both faces are banded, and one bed is set back at
        # the front while its neighbour is set back at the back. `phase` staggers the bands of neighbouring
        # pillars, or the joints line up across the row and the wall looks like brickwork
        yf = y_front + (0.30 if (i + phase) % 2 else 0.0)
        yb = y_back - (0.30 if (i + phase) % 2 == 0 else 0.0)
        z1 = h_front * sum(share[:i + 1])
        top = z1 if i < beds - 1 else None
        verts = [(cx - half_width, yf, z), (cx + half_width, yf, z),
                 (cx + half_width, yb, z), (cx - half_width, yb, z)]
        if top is None:                              # the top bed leans back: a sloped crown instead of a flat
            verts += [(cx - half_width, yf, h_front), (cx + half_width, yf, h_front),
                      (cx + half_width, yb, h_back), (cx - half_width, yb, h_back)]
        else:
            verts += [(cx - half_width, yf, top), (cx + half_width, yf, top),
                      (cx + half_width, yb, top), (cx - half_width, yb, top)]
        faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
        mesh.add(verts, faces, mat, part)
        z = z1


def add_lens(mesh, cx, cy, rx, ry, height, sides, mat, part=None):
    """A flat mound on the ground with an elliptical footprint: a snow drift. Base ring, a ring at 60 % of
    the height and an apex, so the drift has a rounded shoulder instead of a cone's point."""
    ring = [(math.cos(2 * math.pi * i / sides), math.sin(2 * math.pi * i / sides)) for i in range(sides)]
    verts = [(cx + a * rx, cy + b * ry, 0.0) for a, b in ring]
    verts += [(cx + a * rx * 0.86, cy + b * ry * 0.86, height * 0.6) for a, b in ring]
    verts.append((cx, cy, height))
    faces = [(0, i + 1, i) for i in range(1, sides - 1)]  # base fan, facing down
    faces += [(i, (i + 1) % sides, sides + (i + 1) % sides, sides + i) for i in range(sides)]
    faces += [(sides + i, sides + (i + 1) % sides, 2 * sides) for i in range(sides)]
    mesh.add(verts, faces, mat, part)


def build_rock(variant):
    """One piece of the built rock, snow and water of the ring (73.2): the wall and the scree fan above the
    tree line, the two snow drifts and the two water courses. Stands on the ground with its origin in the
    middle of the footprint, like the plants, so a scatter layer can drop it onto any slope."""
    kind = variant["kind"]
    mesh = Mesh()
    if kind == "wall":
        # A Dolomite wall as a row of pillars, the way the Sella stands: vertical towers of different height,
        # each set a little forward or back of its neighbour, so the face has vertical fissures and a broken
        # top edge. The light and dark material alternates pillar by pillar, which is what makes the relief
        # readable at 30 m. A plinth runs under the whole row, so no pillar shows a floating base on a slope
        for n, (cx, hw, front, back, hf, hb, mat) in enumerate((
                (-4.70, 1.30, -1.30, 1.60, 5.2, 6.4, "dolomite_dark"),
                (-2.30, 1.10, -1.70, 1.40, 8.4, 9.0, "dolomite"),
                (0.05, 1.25, -0.80, 2.20, 6.6, 7.8, "dolomite_dark"),
                (2.30, 1.00, -1.50, 1.80, 7.4, 8.6, "dolomite"),
                (4.65, 1.35, -1.10, 2.00, 4.2, 5.0, "dolomite_dark"))):
            add_column(mesh, cx, hw, front, back, hf, hb, mat, "column", phase=n)
        # A few ledges stand 0.4 m proud of the pillar's deepest front: a band across a face is what breaks
        # it up at 30 m, where a bed's 30 cm step is no longer visible
        add_box(mesh, (-2.30, -1.65, 4.20), (2.30, 0.9, 0.55), "dolomite", "ledge")
        add_box(mesh, (2.35, -1.45, 3.10), (2.10, 0.8, 0.50), "dolomite", "ledge")
        add_box(mesh, (0.05, -0.75, 2.40), (2.60, 0.7, 0.45), "dolomite", "ledge")
        # The plinth stands 0.4 m proud of the deepest pillar: at 10 cm the two faces z-fight and the shadow
        # of one lands on the other, which renders as a black band across the foot of the wall
        add_box(mesh, (0.0, 0.1, 0.45), (12.0, 4.4, 0.9), "dolomite", "base")
    elif kind == "scree":
        # A scree fan: a ramp from the foot of the wall down to the road, with the blocks that came down on
        # top of it. The ramp's high edge is at -X, and each block sits cut into the slope, not on the ground
        # in front of it
        mesh.add([(-6.0, -6.0, 0.0), (-6.0, 6.0, 0.0), (6.0, 6.0, 0.0), (6.0, -6.0, 0.0),
                  (-6.0, -6.0, 2.6), (-6.0, 6.0, 2.6)],
                 [(0, 1, 2, 3), (0, 4, 5, 1), (5, 4, 3, 2), (1, 5, 2), (0, 3, 4)],
                 "dolomite", "fan")
        for x, z, size in ((-3.0, 2.00, (1.6, 1.4, 1.0)), (1.5, 1.05, (1.2, 1.1, 0.9)),
                           (4.0, 0.60, (1.0, 0.9, 0.8))):
            add_box(mesh, (x, 0.0, z), size, "dolomite_dark", "block")
    elif kind in ("snow", "snow_edge"):
        # a drift in the gully (10 x 3.2 m) and the remains at the shaded verge (4 x 1.2 m)
        rx, ry = (5.0, 1.6) if kind == "snow" else (2.0, 0.6)
        add_lens(mesh, 0.0, 0.0, rx, ry, variant["height"], 10, "snow", "drift")
    else:
        # A water course 12 m long along +X, with the gravel bed between two low banks. The stream carries
        # water, the dry bed only the stones the last flood left
        for y in (0.85, -0.85):
            add_box(mesh, (0.0, y, 0.17), (12.0, 0.7, 0.34), "gravel", "bank")
        add_box(mesh, (0.0, 0.0, 0.05), (12.0, 1.0, 0.10), "gravel", "bed")
        if kind == "stream":
            add_box(mesh, (0.0, 0.0, 0.095), (12.0, 1.0, 0.03), "brook", "water")
        else:
            for x, y, size in ((-4.0, 0.1, (0.7, 0.5, 0.16)), (-1.2, -0.2, (0.5, 0.4, 0.12)),
                               (2.0, 0.2, (0.6, 0.45, 0.14)), (4.4, -0.1, (0.45, 0.35, 0.10))):
                add_box(mesh, (x, y, 0.10), size, "dolomite_dark", "stone")
    return mesh


def smoothstep(lo, hi, v):
    t = min(1.0, max(0.0, (v - lo) / (hi - lo)))
    return t * t * (3.0 - 2.0 * t)


def mix(a, b, t):
    return tuple(p + (q - p) * t for p, q in zip(a, b))


def backdrop_color(z, slope, tone, palette=(BACKDROP_MEADOW, BACKDROP_ROCK_DARK, BACKDROP_ROCK)):
    """76.4 The colour of one point of the backdrop (linear RGB, see BACKDROP_ROCK), from its real elevation in m, its slope in
    degrees and a smooth noise `tone` in 0..1: wood on the slopes up to the tree line and pasture on the
    gentle ground, scree above, the walls bare in a pale and a dark grey, snow on the gentle ground of the
    highest summits. Every class fades into the next over a band, so the colours run into each other the
    way the cover does — one material per triangle drew hard painted edges across every slope."""
    meadow, dark, pale = palette
    wood = mix(meadow, BACKDROP_FOREST, smoothstep(6.0, 18.0, slope + 8.0 * (tone - 0.5)))
    alpine = mix(meadow, BACKDROP_SCREE, smoothstep(2150.0, 2500.0, z + 300.0 * (tone - 0.5)))
    ground = mix(wood, alpine, smoothstep(BACKDROP_TREE_LINE - 120.0, BACKDROP_TREE_LINE + 120.0, z))
    rock = mix(dark, pale, smoothstep(0.3, 0.7, tone))
    color = mix(ground, rock, smoothstep(30.0, 44.0, slope))
    snow = smoothstep(BACKDROP_SNOW - 150.0, BACKDROP_SNOW + 100.0, z) * (1.0 - smoothstep(20.0, 40.0, slope))
    return mix(color, BACKDROP_SNOW_COLOR, snow)


def smooth_noise(x, y, cell=600.0, seed=5):
    """Value noise in 0..1 over a lattice of `cell` metres, smoothstep between the corners: patches of a few
    hundred metres instead of one value per triangle (a hash per face read as a chessboard, 76.4)."""
    gx, gy = math.floor(x / cell), math.floor(y / cell)
    tx, ty = x / cell - gx, y / cell - gy
    tx, ty = tx * tx * (3.0 - 2.0 * tx), ty * ty * (3.0 - 2.0 * ty)
    def corner_value(a, b):
        # a mixing hash: `wobble` is linear in its index, and neighbouring lattice corners came out in stripes
        h = ((int(gx + a) * 73856093) ^ (int(gy + b) * 19349663) ^ (seed * 83492791)) & 0xFFFFFFFF
        h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
        return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0
    corner = [[corner_value(a, b) for b in (0, 1)] for a in (0, 1)]
    return ((corner[0][0] * (1 - tx) + corner[1][0] * tx) * (1 - ty)
            + (corner[0][1] * (1 - tx) + corner[1][1] * tx) * ty)


def road_nearest(route, x0, y0, nx, ny, step):
    """For every grid point the nearest route point (x, y, z), by a two-pass vector distance transform over
    the grid: seeded with the route points, then swept forward and back with the 8 neighbours. Exact enough
    for a cap that rises over hundreds of metres, and linear in the grid — a search per point over 12 000
    route points would take minutes in plain Python."""
    near = [None] * ((nx + 1) * (ny + 1))

    def better(k, p, x, y):
        q = near[k]
        return q is None or (p[0] - x) ** 2 + (p[1] - y) ** 2 < (q[0] - x) ** 2 + (q[1] - y) ** 2

    for p in route:
        i, j = int(round((p[0] - x0) / step)), int(round((p[1] - y0) / step))
        if 0 <= i <= nx and 0 <= j <= ny and better(j * (nx + 1) + i, p, x0 + i * step, y0 + j * step):
            near[j * (nx + 1) + i] = p
    for rows, cols, around in ((range(ny + 1), range(nx + 1), ((-1, -1), (0, -1), (1, -1), (-1, 0))),
                               (range(ny, -1, -1), range(nx, -1, -1), ((1, 1), (0, 1), (-1, 1), (1, 0)))):
        for j in rows:
            for i in cols:
                k, x, y = j * (nx + 1) + i, x0 + i * step, y0 + j * step
                for di, dj in around:
                    ii, jj = i + di, j + dj
                    if 0 <= ii <= nx and 0 <= jj <= ny:
                        p = near[jj * (nx + 1) + ii]
                        if p is not None and better(k, p, x, y):
                            near[k] = p
    return near


def dem_world(world="sella"):
    """122: (extent, near part) of a recorded world in Scripts/dem.py."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # Blender does not add it
    import dem
    return dem.WORLDS[world][2:4]


def rock_holes():
    """122: where the near part of the Sella sinks under the finer rock: one cell inside its edges, so the two overlap there."""
    return [(x0 + BACKDROP_NEAR_STEP, x1 - BACKDROP_NEAR_STEP, y0 + BACKDROP_NEAR_STEP, y1 - BACKDROP_NEAR_STEP)
            for x0, x1, y0, y1 in SELLA_ROCKS]


def hillside_patch():
    """122: the patch of the hillside test at the Pordoi: rectangle in m and fade, the same as in build_maps.py."""
    dem_world()
    import dem
    return dem.PORDOI_TEST, dem.PORDOI_TEST_FADE_M


def ledges(z, slope):
    """122: the beds of the Dolomites, which tiles of 30 m have smoothed away: on walls steeper than 40 degrees the height
    goes up in steps, one bed every 22 m."""
    t = z / 22.0
    return z + 7.0 * (math.floor(t) + smoothstep(0.35, 0.65, t - math.floor(t)) - t) * smoothstep(40.0, 55.0, slope)


def normal_z(verts, face):
    p, q, r = (verts[i] for i in face)
    u, v = [b - a for a, b in zip(p, q)], [b - a for a, b in zip(p, r)]
    n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    return abs(n[2]) / (math.sqrt(sum(c * c for c in n)) or 1.0)


def build_backdrop(field=None, route=None, extent=None, step=None, hole=None, world="sella", sink=None, patch=None, rock=False):
    """76.4 The real ground around the Sella ring, 1:1 and where it lies (the map is the GPX track in metres,
    Scripts/dem.py), in place of the four built backdrops of 73.3 / 81.4 — after two rounds of prisms the
    user still found them unreal. The landscape of the map hides whatever lies below it, so inside the ring
    only what really rises above it shows: the Sella group in the middle, the Sassolungo, the Pordoi and the
    Marmolada round about. Near the road the relief is capped below the road and may rise above it only
    beyond BACKDROP_CLEAR_M at BACKDROP_RISE, or a real hillside would stand on the carriageway. The
    elevation is shifted by the median gap between the tiles and the route's own heights (26 m, the GPS
    reads low), so the ground meets the map's road.
    Coordinates are the map's in metres with Unreal's Y: the glTF import turns Blender -Y into Unreal +Y,
    so north is written as -Y here and the actor stands at the origin.
    `hole` is a map rectangle another, finer backdrop covers, its edges on this grid: the points strictly
    inside it sink by BACKDROP_HOLE_M, so the two meshes meet on its edge at the same height and never
    show through each other. `hole` may be a list of them.
    122: `world` picks tiles and route. `sink` (from, to) in m is the rule of a course with a relief under it: the ground
    lies 60 m deep up to `from` beside the road and at its real height from `to` on, and what lies inside `from` is left
    out; `patch` ((x0, x1, y0, y1), fade) limits that rule to a rectangle, as AWLRoad::ReliefFadeM does. `rock` cuts
    ledges into the walls and shades them flat."""
    if field is None:
        extent = extent or dem_world(world)[0]
        import dem
        field = dem.field_of(world)
    if route is None:
        import dem
        route = dem.route_points(world)
    holes = [hole] if hole and not isinstance(hole[0], (tuple, list)) else hole or []
    step = step or BACKDROP_STEP
    x0, x1, y0, y1 = extent
    nx, ny = int((x1 - x0) // step), int((y1 - y0) // step)
    gaps = sorted(field.height(x, y) - z for x, y, z in route[::10])
    shift = gaps[len(gaps) // 2]
    near = road_nearest(route, x0, y0, nx, ny, step)
    natural = [field.height(x0 + i * step, y0 + j * step) - shift for j in range(ny + 1) for i in range(nx + 1)]

    def slope_at(i, j):
        zl, zr = natural[j * (nx + 1) + max(i - 1, 0)], natural[j * (nx + 1) + min(i + 1, nx)]
        zd, zu = natural[max(j - 1, 0) * (nx + 1) + i], natural[min(j + 1, ny) * (nx + 1) + i]
        return math.degrees(math.atan(math.hypot((zr - zl) / (step * (min(i + 1, nx) - max(i - 1, 0))),
                                                 (zu - zd) / (step * (min(j + 1, ny) - max(j - 1, 0))))))
    verts, inside = [], []
    for j in range(ny + 1):
        for i in range(nx + 1):
            x, y = x0 + i * step, y0 + j * step
            z = natural[j * (nx + 1) + i]
            if rock:
                z = ledges(z, slope_at(i, j))
            if any(h[0] < x < h[1] and h[2] < y < h[3] for h in holes):
                z -= BACKDROP_HOLE_M
            p, d = near[j * (nx + 1) + i], float("inf")
            if p is not None:
                d = math.hypot(p[0] - x, p[1] - y)
                share = 0.0
                if sink:
                    share = 1.0
                    if patch:
                        (px0, px1, py0, py1), fade = patch
                        share = smoothstep(0.0, fade, min(x - px0, px1 - x, y - py0, py1 - y))
                old = min(z, p[2] - BACKDROP_BELOW + max(0.0, d - BACKDROP_CLEAR_M) * BACKDROP_RISE)
                z = old + ((z - SINK_DEPTH_M * (1.0 - smoothstep(sink[0], sink[1], d))) - old) * share if share else old
            inside.append(bool(sink) and not patch and d < sink[0] - 50.0)
            verts.append((x, -y, z))
    # the slope at every point from its neighbours (central differences on the natural relief)
    colors = []
    for j in range(ny + 1):
        for i in range(nx + 1):
            x, y = x0 + i * step, y0 + j * step
            colors.append(backdrop_color(natural[j * (nx + 1) + i], slope_at(i, j), smooth_noise(x, y), BACKDROP_PASSES))
    faces = []
    for j in range(ny):
        for i in range(nx):
            a = j * (nx + 1) + i
            b, e = a + 1, a + nx + 1
            c = e + 1
            # counter-clockwise from above in Blender, where north runs along -Y
            faces += [f for f in ((a, c, b), (a, e, c)) if not all(inside[k] for k in f)]
    mesh = Mesh()
    if rock:
        steep = math.cos(math.radians(45.0))  # flat shading on the walls: edges instead of rounded humps
        mesh.flat = {k for k, f in enumerate(faces) if normal_z(verts, f) < steep}
    mesh.smooth = True  # a relief, not a box: facets of 25-100 m would show every triangle in the low sun
    mesh.add(verts, faces, "backdrop", "relief")
    mesh.colors = colors  # exported as the glTF's COLOR_0, which M_Backdrop reads (setup_materials.py)
    mesh.shift = shift
    return mesh


# 120.1: the landscape of the Alps map in m (the road's box and 1 500 m round it, rounded up to whole components of 252 m), x0, x1, y0, y1. The backdrop lies
# ALPS_HOLE_M under it and rises from ALPS_EDGE_M at its edge at no more than 45 degrees
ALPS_LANDSCAPE = (-1384.0, 3908.0, -2897.0, 2895.0)
ALPS_HOLE_M = -300.0
ALPS_EDGE_M = -60.0
ALPS_TOP_M = 2400.0    # the highest summit over the valley, below the fair clouds at 3.6 km (WLLook.h)
ALPS_STEP = 80.0
ALPS_COLOR_LIFT = 1000.0  # tree line and snow of backdrop_color are real heights: 1 000 m and 1 900 m on this map


def build_alps_backdrop(field=None, half=12000.0, step=ALPS_STEP):
    """120.1 Real mountains round the fictional pass of the Alps world: the basin of Zermatt (dem.ALPS_ORIGIN under
    the middle of the landscape), its valley floor at the map's zero and scaled to ALPS_TOP_M. `field` gives the
    heights in m at metres from that middle. Coordinates like build_backdrop: map metres, Unreal's Y as -Y."""
    if field is None:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # Blender does not add it
        import dem
        field = dem.alps_field()
    x0, x1, y0, y1 = ALPS_LANDSCAPE
    cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
    n = int(2 * half // step)
    xs, ys = [cx - half + i * step for i in range(n + 1)], [cy - half + j * step for j in range(n + 1)]
    real = [[field.height(x - cx, y - cy) for x in xs] for y in ys]
    under = sorted(real[j][i] for j, y in enumerate(ys) for i, x in enumerate(xs) if x0 <= x <= x1 and y0 <= y <= y1)
    base = under[len(under) // 4]
    scale = ALPS_TOP_M / (max(map(max, real)) - base)
    rel = [[(z - base) * scale for z in row] for row in real]
    verts, colors, faces = [], [], []
    for j, y in enumerate(ys):
        for i, x in enumerate(xs):
            out = math.hypot(max(x0 - x, 0.0, x - x1), max(y0 - y, 0.0, y - y1))
            verts.append((x, -y, min(rel[j][i], ALPS_EDGE_M + out) if out > 0.0 else ALPS_HOLE_M))
            il, ir, jl, jr = max(i - 1, 0), min(i + 1, n), max(j - 1, 0), min(j + 1, n)
            slope = math.hypot((rel[j][ir] - rel[j][il]) / (step * (ir - il)), (rel[jr][i] - rel[jl][i]) / (step * (jr - jl)))
            colors.append(backdrop_color(rel[j][i] + ALPS_COLOR_LIFT, math.degrees(math.atan(slope)), smooth_noise(x, y)))
            if i < n and j < n:
                a = j * (n + 1) + i
                faces += [(a, a + n + 2, a + 1), (a, a + n + 1, a + n + 2)]  # winding as in build_backdrop
    mesh = Mesh()
    mesh.smooth = True
    mesh.add(verts, faces, "backdrop", "relief")
    mesh.colors = colors
    mesh.scale = scale
    return mesh


def alps_horizon(mesh):
    """The largest elevation angle in degrees of the backdrop, 3.5 to 11 km from the middle of the landscape, per
    sector of 30 degrees: whether the chosen place really stands round the valley."""
    x0, x1, y0, y1 = ALPS_LANDSCAPE
    best = [0.0] * 12
    for x, y, z in mesh.verts:
        dx, dy = x - (x0 + x1) / 2.0, -y - (y0 + y1) / 2.0
        d = math.hypot(dx, dy)
        if 3500.0 <= d <= 11000.0:
            k = int(math.degrees(math.atan2(dy, dx)) % 360.0 // 30.0) % 12
            best[k] = max(best[k], math.degrees(math.atan2(z, d)))
    return best


def build_checked_alps_backdrop():
    mesh = build_alps_backdrop()
    horizon = alps_horizon(mesh)
    print("WL alps backdrop: %d triangles, scale %.2f, horizon %s deg" % (
        mesh.tris(), mesh.scale, " ".join("%.0f" % a for a in horizon)))
    assert sum(a >= 10.0 for a in horizon) >= 8, "the mountains do not stand round the valley"
    return mesh


def selftest():
    """Fails if a variant is not on the ground, loses its roof or is not recognisably a house, a pass
    building or a building of the villages — the houses first, then the pass buildings, then the
    villages, with the details of 72.5, the plants of 73.1 and the rock of 73.2."""
    # a row of zero or one bay has no spacing to spread: it yields nothing instead of dividing by zero
    assert window_xs(9.0, 0) == [] and window_xs(9.0, 1) == [], "window_xs: row of 0 or 1 bay"
    total = 0
    for v in VARIANTS:
        m = build(v)
        for f in m.faces:
            assert 3 <= len(f) <= 4, "%s: face with %d corners" % (v["name"], len(f))
        tris = m.tris()
        assert tris < 4000, "%s: %d triangles, too heavy for the villages" % (v["name"], tris)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert 3.0 <= z1 <= 12.0, "%s: height %.2f m" % (v["name"], z1)
        pitch = math.radians(v["pitch"])
        span_x = v["width"] + 2 * v["overhang"]
        span_y = v["depth"] + 2 * v["overhang"]
        assert abs((x1 - x0) - span_x) < 0.02, "%s: X span %.2f m != %.2f" % (v["name"], x1 - x0, span_x)
        assert abs((y1 - y0) - span_y) < 0.02, "%s: Y span %.2f m != %.2f" % (v["name"], y1 - y0, span_y)
        z_top = (FOUNDATION + v["wall"]) if v["style"] == "stadel" else (v["wall"] + v["upper"])
        rise = v["depth"] / 2.0 * math.tan(pitch)
        assert abs(z1 - (z_top + rise)) < 0.15, "%s: ridge %.2f, expected %.2f" % (
            v["name"], z1, z_top + rise)
        assert m.parts.get("roof", 0) >= 2, "%s: roof slabs missing" % v["name"]
        assert m.parts.get("body", 0) >= 1, "%s: body missing" % v["name"]
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        # every closed solid must wind outward, otherwise it reads black or vanishes in Unreal
        for part, first, last in m.spans:
            if part in ("gable", "roof", "body", "base", "balcony", "boards", "shutters"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        if v["style"] == "farmhouse" and v["windows"]:
            xs = window_xs(v["width"], v["windows"])
            ground = ground_window_xs(v)
            # every opening that was planned is in the mesh, and no extra one
            assert m.parts.get("windows", 0) == len(xs) + len(ground), "%s: %d windows, expected %d" % (
                v["name"], m.parts.get("windows", 0), len(xs) + len(ground))
            assert m.parts.get("shutters", 0) == 2 * (len(xs) + len(ground)), "%s: shutters" % v["name"]
            assert ground, "%s: no ground-floor window beside the door" % v["name"]
            for x in ground:
                # the inner shutter must clear the door leaf, not fold over it
                assert abs(x) >= door_clearance(), \
                    "%s: window at %.2f m crowds the door" % (v["name"], x)
            for x in xs:
                # the outer shutter still has to hang on the facade, not past its corner
                assert abs(x) + WINDOW_W / 2 + SHUTTER_W <= v["width"] / 2 + 1e-9, \
                    "%s: shutter at %.2f m hangs past the corner" % (v["name"], x)
            # the upper row hangs above the balcony rail and stays under the roof slab
            upper_top = v["wall"] + UPPER_SILL + upper_window_height(v)
            roof_lo = v["wall"] + v["upper"] - 0.10 * math.tan(pitch) - ROOF_THICKNESS / math.cos(pitch)
            assert v["wall"] + UPPER_SILL >= v["wall"] + BALCONY_RAIL, "%s: upper row behind the rail" % v["name"]
            assert upper_top <= roof_lo - 0.02, "%s: upper row ends at %.2f m, roof at %.2f" % (
                v["name"], upper_top, roof_lo)
            assert upper_window_height(v) >= 0.60, "%s: upper row too squat" % v["name"]
        if v["balcony"]:
            assert m.parts.get("balcony", 0) >= 10, "%s: balcony incomplete" % v["name"]
        if v["style"] == "stadel":
            assert m.parts.get("boards", 0) >= 4, "%s: front boards missing" % v["name"]
        total += tris
        print("WL house %-12s %4d tris, %.1f x %.1f m, ridge %.1f m, pitch %.0f deg" % (
            v["name"], tris, x1 - x0, y1 - y0, z1, v["pitch"]))
    print("WL sella houses selftest: %d variants, %d triangles together" % (len(VARIANTS), total))

    pass_total = 0
    for v in PASS:
        m = build_pass(v)
        tris = m.tris()
        assert tris < 3000, "%s: %d triangles, too heavy for a pass" % (v["name"], tris)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m" % (v["name"], z0)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        rows = pass_windows(v)
        assert m.parts.get("windows", 0) == len(rows), "%s: %d windows, expected %d" % (
            v["name"], m.parts.get("windows", 0), len(rows))
        if v["shutter_mat"]:
            assert m.parts.get("shutters", 0) == 2 * len(rows), "%s: shutters" % v["name"]
        else:
            assert not m.parts.get("shutters", 0), "%s: unshuttered windows got shutters" % v["name"]
        assert m.parts.get("body") == 1 and m.parts.get("base") == 1 and m.parts.get("roof") == 3, \
            "%s: body, plinth or roof missing" % v["name"]
        # the roof has to reach its ridge: without it nothing reaches the ridge height
        ridge = v["storeys"] * STOREY_H + v["depth"] / 2.0 * math.tan(math.radians(v["pitch"]))
        assert z1 >= ridge - 0.05, "%s: tops out at %.2f m, ridge is %.2f" % (v["name"], z1, ridge)
        storeys = v["storeys"]
        expected = {  # what the kind is: exact counts, so a missing slab cannot hide behind its posts
            "hotel": {"balcony": storeys - 1, "balcony_rail": storeys - 1,
                      "baluster": 8 * (storeys - 1)},
            "hut": {"terrace": 1, "terrace_rail": 1, "terrace_post": 3},
            "shop": {"awning": 1, "sign": 1},
            "reststop": {"canopy": 1, "canopy_post": 4, "sign": 1},
            "restaurant": {"flags": 3, "flagpole": 3},
            "station": {"canopy": 1, "canopy_post": 2, "masts": 2},
        }[v["kind"]]
        for part, count in expected.items():
            assert m.parts.get(part, 0) == count, "%s: %d x %s, expected %d" % (
                v["name"], m.parts.get(part, 0), part, count)
        for post in ("terrace_post", "canopy_post", "flagpole", "masts"):
            # everything that holds something up has to stand on the ground
            if post in expected:
                assert m.part_bounds(post)[0] < 1e-6, "%s: %s floats" % (v["name"], post)
        if "terrace" in expected:  # the deck stays below the window sills, so it cannot cut into them
            assert m.part_bounds("terrace")[1] < 0.45, "%s: terrace deck too high" % v["name"]
        pass_total += tris
        print("WL pass  %-15s %4d tris, %.1f x %.1f m, %.1f m high, %d storeys" % (
            v["name"], tris, x1 - x0, y1 - y0, z1, v["storeys"]))
    print("WL sella pass selftest: %d buildings, %d triangles together" % (len(PASS), pass_total))
    known = {v["name"] for v in PASS}
    for pass_name, names in PASS_SCENES:  # a typo here would only show as a KeyError while rendering
        assert set(names) <= known, "%s: unknown building %s" % (pass_name, sorted(set(names) - known))

    village_total = 0
    for v in VILLAGE:
        m = build_village(v)
        tris = m.tris()
        assert tris < 4000, "%s: %d triangles, too heavy for a village" % (v["name"], tris)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m" % (v["name"], z0)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        z_top = v["wall"] + v.get("upper", 0.0)
        ridge = z_top + v["depth"] / 2.0 * math.tan(math.radians(v["pitch"]))
        assert m.parts.get("roof") == 3 and m.parts.get("body"), "%s: body or roof missing" % v["name"]
        # the roof part alone has to reach the ridge; the highest vertex of the whole mesh is a
        # chimney cap or the cross and would hide a wrong pitch
        roof_top = m.part_bounds("roof")[1]
        assert roof_top >= ridge - 0.05, "%s: roof tops out at %.2f m, ridge is %.2f" % (
            v["name"], roof_top, ridge)
        kind = v["kind"]
        if kind in ("block", "apartment"):
            rows = sum(len(storey_xs(v, s)) for s in range(v["storeys"]))
            assert m.parts.get("windows") == rows, "%s: %d windows, expected %d" % (
                v["name"], m.parts.get("windows", 0), rows)
            assert m.parts.get("shutters") == 2 * rows, "%s: shutters" % v["name"]
            assert m.parts.get("door") == 1, "%s: entrance missing" % v["name"]
            assert m.parts.get("chimney") == 2, "%s: chimney without a cap" % v["name"]
            if kind == "apartment":
                # the ground floor needs no balcony, every upper storey one over the full width
                assert m.parts.get("balcony") == v["storeys"] - 1, "%s: balconies" % v["name"]
                assert m.parts.get("balcony_rail") == v["storeys"] - 1, "%s: parapets" % v["name"]
                assert m.parts.get("flowers") == 5 * (v["storeys"] - 1), "%s: flowers" % v["name"]
            else:
                assert m.parts.get("canopy") == 1, "%s: entrance canopy missing" % v["name"]
        elif kind == "church":
            assert m.parts.get("tower") == 1 and m.parts.get("drum") == 1 and m.parts.get("dome") == 1, \
                "%s: tower, drum or dome missing" % v["name"]
            assert m.parts.get("cross") == 2 and m.parts.get("apse") == 1, "%s: cross or apse" % v["name"]
            assert z1 > ridge + 2.0, "%s: tower only %.2f m high" % (v["name"], z1)
        elif kind == "chapel":
            assert m.parts.get("turret") == 1 and m.parts.get("turret_roof") == 1, \
                "%s: bell turret" % v["name"]
            assert m.parts.get("pilaster") == 4, "%s: corner pilasters" % v["name"]
        elif kind == "arcade":
            assert m.parts.get("pier") == 4 and m.parts.get("arch") == 3, "%s: arcade" % v["name"]
            assert m.parts.get("body") == 2, "%s: walkway or upper floor missing" % v["name"]
            assert m.parts.get("door") == 1, "%s: entrance missing" % v["name"]
        elif kind == "ski_rental":
            assert m.parts.get("shop_window") == 3 and m.parts.get("sign") == 1, "%s: shop front" % v["name"]
            assert m.parts.get("chimney") == 2, "%s: chimney without a cap" % v["name"]
        else:  # the village house comes from the farmhouse builder
            assert m.parts.get("windows", 0) >= v["windows"], "%s: windows" % v["name"]
            assert m.parts.get("balcony"), "%s: balcony missing" % v["name"]
            assert m.parts.get("chimney") == 2, "%s: chimney without a cap" % v["name"]
        for part, first, last in m.spans:
            if part in ("body", "roof", "base", "balcony", "gable", "apse", "apse_roof", "pier",
                        "turret", "turret_roof", "arcade_wall", "canopy", "sign", "tower", "drum",
                        "chimney"):
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        village_total += tris
        print("WL village %-18s %4d tris, %.1f x %.1f m, tops out at %.1f m, %d storeys" % (
            v["name"], tris, x1 - x0, y1 - y0, z1, v.get("storeys", 0)))
    print("WL sella village selftest: %d buildings, %d triangles together" % (len(VILLAGE),
                                                                             village_total))
    known = {v["name"] for v in VILLAGE}
    for village, names in VILLAGE_SCENES:
        assert set(names) <= known, "%s: unknown building %s" % (village, sorted(set(names) - known))
    # 72.5: every detail stands on the ground, is a closed solid and keeps the size the table promises;
    # the count per kind guards against a piece that silently loses an element
    expected = dict(wood=dict(log=20, post=2, cover=1), churn=dict(churn=1, lid=1, handle=2),
                    well=dict(basin=5, face=1, post=2, beam=1, roof=2, rope=1, bucket=1),
                    bus=dict(back=1, wall=2, roof=1, bench=3, panel=1, sign=1),
                    fence=dict(post=2, rail=3),
                    shrine=dict(base=1, pillar=1, case=1, roof=2, cross=2, face=1),
                    cross=dict(base=1, post=1, beam=1, cap=1),
                    # 74.1: the pass squares; the paving and the car park carry a terrace base under the
                    # ground plane, so their lowest vertex lies below zero on purpose
                    paving=dict(apron=1, kerb=1, base=1), parking=dict(lot=1, bay=7, base=1),
                    coppi=dict(base=1, stele=1, cap=1, relief=1, plaque=1, lamp=1),
                    stele=dict(base=1, stele=2, cap=1), kmstone=dict(stone=2), flag=dict(pole=1, cloth=18),
                    deck=dict(deck=1, beam=3, post=11, rail=6, bench=6), food=dict(post=4, awning=1, table=1, leg=6, crate=5, cup=8, bread=4),
                    pylon=dict(leg=4, brace=12, arm=1, sheave=2), cable=dict(cable=1), wires=dict(wire=3),
                    # 74.2: the two things the pass people hold
                    snack=dict(bread=2, filling=1), camera=dict(body=1, lens=1, button=1))
    props_total = 0
    for v in PROPS:
        m = build_prop(v)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        # every prop stands on the ground plane at 0, except the two terraces whose stone base reaches
        # below it; a sinking prop on top of that would have passed the old one-sided test
        if v["kind"] in ("paving", "parking"):
            assert z0 < -1e-6, "%s: terrace without a base below the ground plane (%.3f m)" % (
                v["name"], z0)
        else:
            assert abs(z0) <= 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground plane" % (
                v["name"], z0)
        assert abs(z1 - v["height"]) < 0.02, "%s: tops out at %.2f m, expected %.2f" % (
            v["name"], z1, v["height"])
        tris = m.tris()
        assert tris < 900, "%s: %d triangles, too heavy for a detail" % (v["name"], tris)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for part, first, last in m.spans:
            if part != "face":  # the water in the well is a single quad, not a solid
                assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        assert m.parts == expected[v["kind"]], "%s: parts %s, expected %s" % (
            v["name"], m.parts, expected[v["kind"]])
        if v["kind"] == "pylon":
            # the cross arm has to reach the legs: the first version was a slim bar between them and the
            # sheaves hung in the air (found in review of 74.1)
            arm, legs = m.part_box("arm"), m.part_box("leg")
            assert arm[1][0] <= legs[1][0] and arm[1][1] >= legs[1][1], (
                "%s: the arm does not reach the legs across the line" % v["name"])
            assert arm[2][0] <= legs[2][1], "%s: the arm does not rest on the leg tops" % v["name"]
            # build_maps hangs the cables on two fixed numbers: the sheave centres at ±1.55 m and their
            # underside at 10.75 m. check_placement skips every lift_cable, so a moved sheave would leave
            # the cables in the air without a word (found in review of 74.1)
            sheave = m.part_box("sheave")
            assert abs(sheave[0][0] + 1.825) <= 1e-6 and abs(sheave[0][1] - 1.825) <= 1e-6, (
                "%s: sheaves at x %.3f..%.3f, the cables hang at ±1.55" % (
                    v["name"], sheave[0][0], sheave[0][1]))
            assert abs(sheave[2][0] - 10.75) <= 1e-6, (
                "%s: sheave underside at %.3f m, the cables end at 10.75" % (v["name"], sheave[2][0]))
        props_total += tris
        print("WL prop %-12s %4d tris, %.1f x %.1f m, %.2f m high" % (
            v["name"], tris, x1 - x0, y1 - y0, z1))
    print("WL sella props selftest: %d details, %d triangles together" % (len(PROPS), props_total))
    # 75.2/75.3: the vehicles and animals stand on the ground, are closed solids, reach the declared top and
    # length and keep their parts; a wheel that sinks or a leg that misses the ground would show at once
    life_expected = dict(
        motorbike=dict(tyre=2, hub=2, engine=1, tank=1, seat=1, fender=1, fork=1, exhaust=1, lamp=1, bar=1,
                       mirror=2, case=1),
        camper=dict(cab=1, box=1, alcove=1, windscreen=1, band=2, window=4, door=1, bumper=2, lamp=2, vent=1,
                    wheel=4),
        helmet=dict(shell=1, visor=1, chin=1),
        cow=dict(body=1, leg=4, udder=1, tail=1, neck=1, head=1, muzzle=1, horn=2, ear=2),
        sheep=dict(body=1, leg=4, head=1, ear=2),
        goat=dict(body=1, leg=4, neck=1, head=1, beard=1, horn=2, tail=1),
        dog=dict(body=1, leg=4, head=1, muzzle=1, collar=1, ear=2, tail=1))
    life_total = 0
    for v in LIFE:
        m = build_life(v)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert abs(z1 - v["height"]) < 0.02, "%s: tops out at %.2f m, expected %.2f" % (v["name"], z1, v["height"])
        assert abs(x1 - x0 - v["width"]) < 0.02, "%s: %.2f m long, expected %.2f" % (v["name"], x1 - x0, v["width"])
        # the head reaches further than the tail: the middle of the barrel stays the origin, within 35 cm
        assert abs(x0 + x1) < 0.7, "%s: middle %.2f m off the origin" % (v["name"], (x0 + x1) / 2.0)
        tris = m.tris()
        assert tris < 900, "%s: %d triangles, too heavy" % (v["name"], tris)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for part, first, last in m.spans:
            assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        assert m.parts == life_expected[v["kind"]], "%s: parts %s, expected %s" % (
            v["name"], m.parts, life_expected[v["kind"]])
        if v["kind"] in ("cow", "sheep", "goat", "dog"):
            legs_box, body = m.part_box("leg"), m.part_box("body")
            assert legs_box[2][1] > body[2][0], "%s: the legs do not reach the body" % v["name"]
            tail = m.part_box("tail") if "tail" in m.parts else None
            assert tail is None or (tail[0][1] >= body[0][0] and tail[2][0] <= body[2][1]), (
                "%s: the tail hangs off the body" % v["name"])
        if v["kind"] in ("motorbike", "camper"):
            wheel = m.part_box("tyre" if v["kind"] == "motorbike" else "wheel")
            assert abs(wheel[2][0]) < 1e-6, "%s: the wheels do not touch the ground" % v["name"]
        life_total += tris
        print("WL life %-10s %4d tris, %.2f x %.2f m, %.2f m high" % (v["name"], tris, x1 - x0, y1 - y0, z1))
    print("WL sella life selftest: %d pieces, %d triangles together" % (len(LIFE), life_total))
    # 73.1: every plant stands on the ground, is a closed solid and stays light enough for the thousands of
    # flowers the scatter places; the exact part counts guard the build of each kind. 73.4 adds the width:
    # a ragged whorl reaches further on one side than twice its radius, so `width` is the widest span of the
    # model and the render lays the plants out by it
    expected = dict(larch=dict(trunk=1, crown=6), stone_pine=dict(trunk=1, crown=6),
                    mugo_pine=dict(trunk=1, crown=3), alpenrose=dict(foliage=2, flower=6),
                    gentian=dict(leaf=4, stem=3, flower=3),
                    autumn_crocus=dict(leaf=4, stem=3, flower=3))
    plants_total = 0
    for v in VEGETATION:
        m = build_plant(v)
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert abs(z1 - v["height"]) < 0.02, "%s: tops out at %.2f m, expected %.2f" % (
            v["name"], z1, v["height"])
        span = max(x1 - x0, y1 - y0)
        assert span <= v["width"] + 1e-6, "%s: %.2f m wide, declared %.2f m" % (v["name"], span, v["width"])
        tris = m.tris()
        assert tris < 200, "%s: %d triangles, too heavy for the scatter" % (v["name"], tris)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for part, first, last in m.spans:
            assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        assert m.parts == expected[v["kind"]], "%s: parts %s, expected %s" % (
            v["name"], m.parts, expected[v["kind"]])
        plants_total += tris
        print("WL plant %-13s %4d tris, %.1f x %.1f m, %.2f m high" % (
            v["name"], tris, x1 - x0, y1 - y0, z1))
    print("WL sella plants selftest: %d plants, %d triangles together" % (len(VEGETATION),
                                                                         plants_total))
    # 73.2: the built rock, snow and water — on the ground, closed, and each with the parts its kind needs;
    # the blocks of a scree fan must lie on the ramp, not on the ground in front of it
    rock_expected = dict(wall=dict(column=25, ledge=3, base=1), scree=dict(fan=1, block=3), snow=dict(drift=1),
                         snow_edge=dict(drift=1), stream=dict(bank=2, bed=1, water=1),
                         dry_bed=dict(bank=2, bed=1, stone=4))
    rock_total = 0
    for v in ROCK:
        m = build_rock(v)
        for f in m.faces:
            assert 3 <= len(f) <= 4, "%s: face with %d corners" % (v["name"], len(f))
        (x0, x1), (y0, y1), (z0, z1) = m.bounds()
        assert abs(z0) < 1e-6, "%s: lowest vertex at %.3f m, must sit on the ground" % (v["name"], z0)
        assert abs(x1 - x0 - v["width"]) < 0.02, "%s: X span %.2f m, expected %.2f" % (
            v["name"], x1 - x0, v["width"])
        assert abs(z1 - v["height"]) < 0.02, "%s: tops out at %.2f m, expected %.2f" % (
            v["name"], z1, v["height"])
        tris = m.tris()
        assert tris < 360, "%s: %d triangles, too heavy for the scatter" % (v["name"], tris)
        assert all(name in MATERIALS for name in m.mats), "%s: unknown material" % v["name"]
        for part, first, last in m.spans:
            assert m.volume(first, last) > 0, "%s: %s winds inward" % (v["name"], part)
        assert m.parts == rock_expected[v["kind"]], "%s: parts %s, expected %s" % (
            v["name"], m.parts, rock_expected[v["kind"]])
        rock_total += tris
        print("WL rock %-13s %4d tris, %.1f x %.1f m, %.2f m high" % (
            v["name"], tris, x1 - x0, y1 - y0, z1))
    print("WL sella rock selftest: %d pieces, %d triangles together" % (len(ROCK), rock_total))
    # 76.4: the backdrop over a synthetic relief — a 3 000 m peak 2 km off a straight road at 1 800 m — since
    # the real tiles are a download (Scripts/dem.py --fetch) the check run does not have
    class Synthetic:
        @staticmethod
        def height(x, y):
            return 1826.0 + 1200.0 * math.exp(-((x - 2000.0) ** 2 + (y - 2000.0) ** 2) / (2.0 * 500.0 ** 2))
    road = [(x, 0.0, 1800.0) for x in range(0, 4001, 4)]  # 26 m below the tiles: the shift takes it out
    b = build_backdrop(Synthetic(), road, (0.0, 4000.0, -1000.0, 3000.0), 50.0)
    holed = build_backdrop(Synthetic(), road, (0.0, 4000.0, -1000.0, 3000.0), 50.0, hole=(1000.0, 3000.0, 1000.0, 3000.0))
    sunk = [(p, q) for p, q in zip(b.verts, holed.verts) if p[2] != q[2]]
    assert sunk and all(abs(p[2] - q[2] - BACKDROP_HOLE_M) < 1e-6 and 1000.0 < p[0] < 3000.0
                        and 1000.0 < -p[1] < 3000.0 for p, q in sunk), "the hole sinks the wrong points"
    # the near backdrop's edges lie on the far grid, or the hole leaves a seam between the two meshes
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import dem
    x0, y0 = dem.SELLA_EXTENT[0], dem.SELLA_EXTENT[2]
    assert all((n - o) % BACKDROP_STEP == 0 for n, o in zip(dem.SELLA_NEAR, (x0, x0, y0, y0))), "SELLA_NEAR off the far grid"
    assert all((box[k] - dem.SELLA_NEAR[k // 2 * 2]) % BACKDROP_NEAR_STEP == 0 for box in SELLA_ROCKS for k in range(4)), "SELLA_ROCKS off the near grid"
    assert all((dem.STELVIO_NEAR[k + 1] - dem.STELVIO_NEAR[k]) % STELVIO_NEAR_STEP == 0 for k in (0, 2)), "STELVIO_NEAR off its grid"
    assert all((dem.SELLA_NEAR[k + 1] - dem.SELLA_NEAR[k]) % BACKDROP_NEAR_STEP == 0 for k in (0, 2)), \
        "the near grid does not end on SELLA_NEAR"
    assert abs(b.shift - 26.0) < 1.0, "shift %.2f m, expected the 26 m gap" % b.shift
    assert len(b.verts) == 81 * 81 and b.tris() == 2 * 80 * 80, "grid %d points" % len(b.verts)
    for f in b.faces:
        p, q, r = (b.verts[i] for i in f)
        assert (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]) > 0, "a face looks down"
    # the road points stand every 4 m, so the nearest lies up to 2 m along: 5 cm of slack on the cap
    for x, y, z in b.verts:
        d = abs(y)  # Blender -Y is north; the road runs along y = 0
        if d < BACKDROP_CLEAR_M:
            assert z <= 1800.0 - BACKDROP_BELOW + 0.05, "%.0f m beside the road the relief stands at %.0f m" % (d, z)
        assert z <= 1800.0 - BACKDROP_BELOW + max(0.0, d - BACKDROP_CLEAR_M) * BACKDROP_RISE + 0.05, \
            "the relief rises over the cap at %.0f m from the road" % d
    # 122: with a relief under the road: 60 m deep beside it, nothing left within 200 m, real from 450 m on; in a patch the
    # rule holds only inside; ledges keep the height of a wall within half a bed
    deep = build_backdrop(Synthetic(), road, (0.0, 4000.0, -1000.0, 3000.0), 50.0, sink=SINK_M)
    used = {i for f in deep.faces for i in f}
    assert deep.tris() < b.tris() and all(abs(deep.verts[i][1]) >= 150.0 for i in used), "faces beside the road"
    for (x, y, z), old in zip(deep.verts, b.verts):
        real = Synthetic.height(x, -y) - deep.shift
        assert abs(z - (real if abs(y) >= 450.0 else z)) < 1e-6 and z <= real + 1e-6, "sunk ground at %.0f/%.0f" % (x, y)
    part = build_backdrop(Synthetic(), road, (0.0, 4000.0, -1000.0, 3000.0), 50.0, sink=SINK_M, patch=((1000.0, 3000.0, -800.0, 800.0), 200.0))
    assert part.tris() == b.tris() and part.verts[0] == b.verts[0], "the patch reaches outside"
    k = 20 * 81 + 40  # (2000, 0), on the road in the middle of the patch
    assert abs(part.verts[k][2] - deep.verts[k][2]) < 1e-6, "the patch has not the new rule inside"
    assert all(abs(ledges(z, 90.0) - z) < 3.5 for z in range(1500, 3200)) and ledges(2000.0, 30.0) == 2000.0, "ledges"
    summit = max(b.verts, key=lambda v: v[2])
    assert abs(summit[0] - 2000.0) < 1.0 and abs(-summit[1] - 2000.0) < 1.0 and abs(summit[2] - 3000.0) < 1.0, \
        "the summit stands at %s, expected (2000, north 2000, 3000 m)" % (summit,)
    assert b.colors and len(b.colors) == len(b.verts) and set(b.mats) == {"backdrop"}, "one colour per point"
    summit_color = b.colors[b.verts.index(summit)]
    road_color = b.colors[0]  # the corner at the far south-west: low, flat, the valley floor
    assert min(summit_color) > 0.7, "the 3 000 m summit is not white: %s" % (summit_color,)
    assert road_color[1] > road_color[0] and road_color[1] > road_color[2], "the valley is not green: %s" % (road_color,)
    assert backdrop_color(1500.0, 3.0, 0.5) == BACKDROP_MEADOW, "flat valley floor is pasture"
    assert backdrop_color(1500.0, 30.0, 0.5) == BACKDROP_FOREST, "a valley slope is wood"
    assert backdrop_color(2400.0, 60.0, 1.0) == BACKDROP_ROCK and backdrop_color(2400.0, 60.0, 0.0) == BACKDROP_ROCK_DARK
    assert backdrop_color(3200.0, 10.0, 0.5) == BACKDROP_SNOW_COLOR, "the gentle summit keeps its snow"
    # no step anywhere: a degree of slope or ten metres of height change a colour by a few hundredths at most
    for z in range(1400, 3300, 10):
        for slope in range(0, 80):
            here, up, steep = backdrop_color(z, slope, 0.5), backdrop_color(z + 10, slope, 0.5), backdrop_color(z, slope + 1, 0.5)
            assert max(abs(p - q) for p, q in zip(here, up)) < 0.06 and max(abs(p - q) for p, q in zip(here, steep)) < 0.06, \
                "colour jumps at %d m, %d deg" % (z, slope)
    tones = {smooth_noise(x, 0.0) > 0.5 for x in range(0, 6000, 50)}
    flips = sum(1 for x in range(50, 6000, 50) if (smooth_noise(x, 0.0) > 0.5) != (smooth_noise(x - 50, 0.0) > 0.5))
    assert tones == {True, False} and flips < 30, "rock tone flips %d times over 6 km: no patches" % flips
    # 120.1: the Alps backdrop over a synthetic basin: flat floor, a ring of mountains 7 km out
    class Basin:
        @staticmethod
        def height(x, y):
            return 1600.0 + 2000.0 * math.exp(-((math.hypot(x, y) - 7000.0) / 1500.0) ** 2)
    a = build_alps_backdrop(Basin(), step=240.0)
    ax0, ax1, ay0, ay1 = ALPS_LANDSCAPE
    for x, y, z in a.verts:
        out = math.hypot(max(ax0 - x, 0.0, x - ax1), max(ay0 + y, 0.0, -y - ay1))
        assert z == ALPS_HOLE_M if out == 0.0 else z <= ALPS_EDGE_M + out + 1e-6, "%.0f m outside at %.0f m" % (out, z)
    assert abs(max(v[2] for v in a.verts) - ALPS_TOP_M) < 1e-6, "highest summit"
    assert min(alps_horizon(a)) >= 10.0 and len(a.colors) == len(a.verts), "horizon %s" % alps_horizon(a)
    f = [a.verts[i] for i in a.faces[0]]
    assert (f[1][0] - f[0][0]) * (f[2][1] - f[0][1]) - (f[1][1] - f[0][1]) * (f[2][0] - f[0][0]) > 0, "a face looks down"
    print("WL sella backdrop selftest: %d points, %d triangles, summit %s, valley %s" % (
        len(b.verts), b.tris(), tuple(round(c, 2) for c in summit_color), tuple(round(c, 2) for c in road_color)))


def to_blender(mesh, name):
    """Hands the plain lists to Blender in the order the faces expect their materials."""
    names = []
    for mat in mesh.mats:
        if mat not in names:
            names.append(mat)
    me = bpy.data.meshes.new(name)
    me.from_pydata(mesh.verts, [], mesh.faces)
    me.validate()
    me.update()
    # validate() drops broken faces; if that ever happens the faces and their materials fall out of step
    assert len(me.polygons) == len(mesh.mats), "%s: %d faces lost in validate()" % (
        name, len(mesh.mats) - len(me.polygons))
    for mat_name in names:
        color, rough = MATERIALS[mat_name]
        mat = bpy.data.materials.new("WL_" + mat_name)
        mat.use_nodes = True
        bsdf = mat.node_tree.nodes["Principled BSDF"]
        bsdf.inputs["Base Color"].default_value = (*color, 1.0)
        bsdf.inputs["Roughness"].default_value = rough
        me.materials.append(mat)
    for index, (poly, mat) in enumerate(zip(me.polygons, mesh.mats)):
        poly.material_index = names.index(mat)
        # flat boxes and slabs: smooth shading would round the corners. Crowns and trunks are smooth, or an
        # seven-sided whorl reads as seven flat facets instead of a mass of needles
        poly.use_smooth = mat in SMOOTH or (mesh.smooth and index not in mesh.flat)
    if mesh.colors:
        layer = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
        for value, rgb in zip(layer.data, mesh.colors):
            value.color = (*rgb, 1.0)
        me.color_attributes.active_color = layer
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    return obj


def export(variant, out_dir, builder=build, label="WL sella house:"):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    mesh = builder(variant)
    obj = to_blender(mesh, variant["name"])
    path = os.path.join(out_dir, variant["name"] + ".glb")
    os.makedirs(out_dir, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True,
                              export_apply=True, export_cameras=False, export_lights=False,
                              export_vertex_color="ACTIVE" if mesh.colors else "MATERIAL")
    print(label, path)


def setup_render_scene(res_x, res_y, ground=160.0):
    """Empty scene, three suns, a lawn and a camera: the same light as the People sheet."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = True
    scene.render.resolution_x = res_x
    scene.render.resolution_y = res_y
    world = bpy.data.worlds.new("WLWorld")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.42, 0.52, 0.62, 1.0)
    scene.world = world
    for name, energy, rot in (("key", 3.4, (48, 0, 25)), ("fill", 1.0, (65, 0, -120)),
                              ("rim", 1.4, (70, 0, 170))):
        light = bpy.data.objects.new(name, bpy.data.lights.new(name, "SUN"))
        light.data.energy = energy
        light.data.angle = math.radians(12)
        light.rotation_euler = [math.radians(a) for a in rot]
        scene.collection.objects.link(light)
    bpy.ops.mesh.primitive_plane_add(size=ground, location=(0, 0, 0))
    lawn = bpy.context.active_object
    lawn.name = "floor"
    floor_mat = bpy.data.materials.new("WL_ground")
    floor_mat.use_nodes = True
    floor_mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.22, 0.27, 0.16, 1.0)
    lawn.data.materials.append(floor_mat)
    cam_data = bpy.data.cameras.new("cam")
    cam_data.lens = 32  # wide enough that the outermost roof edges keep a margin
    # The backdrop of 76.4 is kilometres across and the camera stands kilometres off: Blender's 100 m clip
    # would cut it away and render the empty sky
    cam_data.clip_start = 1.0
    cam_data.clip_end = 100000.0
    cam = bpy.data.objects.new("cam", cam_data)
    scene.collection.objects.link(cam)
    scene.camera = cam
    return scene, cam


def aim(cam, target):
    from mathutils import Vector  # only the camera aim needs it
    cam.rotation_euler = (Vector(target) - Vector(cam.location)).to_track_quat("-Z", "Y").to_euler()


def render(out_dir, filename, label="WL sella houses render:"):
    os.makedirs(out_dir, exist_ok=True)
    scene = bpy.context.scene
    scene.render.filepath = os.path.join(out_dir, filename)
    bpy.ops.render.render(write_still=True)
    print(label, scene.render.filepath)


def render_sheet(out_dir, filename, variants=VARIANTS, builder=build, res_x=2400, res_y=1000,
                 label="WL sella houses render:", yaw=0.0):
    """A row seen from the front: the only way to judge the variants together. `yaw` turns every house
    about its own middle, so a feature on the side — the balcony of a Bavarian gable house — faces the
    camera as well."""
    gap = 4.0
    # a turned house takes more room: each stands in its own footprint, turned by yaw about its middle.
    # Width only, no roof overhang and no balcony: the gap is the plain wall distance, a little smaller
    # between the roof edges than the 4 m it names
    spans = [v["width"] * abs(math.cos(yaw)) + v.get("depth", v["width"]) * abs(math.sin(yaw))
             for v in variants]
    # built from the far end: the camera looks back along -Y, so +X lands on the left of the image
    total = sum(spans) + gap * (len(variants) - 1)
    # in front of the facades (+Y); the distance follows from the lens, and the margin is the projected
    # depth of a house: the near roof edge of the ends of the row projects outside the row width, and a
    # turned house shows its side as well. At yaw = 0 this is the plain building depth
    depth_span = max(v.get("depth", v["width"]) * abs(math.cos(yaw)) + v["width"] * abs(math.sin(yaw))
                     for v in variants)
    half_width = total / 2.0 + depth_span
    distance = half_width / math.tan(math.atan(18.0 / 32.0))
    # the empty scene comes first: it deletes every object, so the houses have to follow it. Its lawn has
    # to reach under the camera, or its near edge shows as a grey band at the bottom
    _, cam = setup_render_scene(res_x, res_y, max(160.0, 2.4 * distance))
    x = total
    for v, span in zip(variants, spans):
        x -= span
        obj = to_blender(builder(v), v["name"])
        obj.location.x = x + span / 2.0
        obj.rotation_euler.z = yaw
        x -= gap
    cam.location = (total / 2.0, distance, min(total * 0.08, 5.0))
    aim(cam, (total / 2.0, 0.0, 4.0))
    # the lawn is centred on the origin: shift it under the row
    bpy.data.objects["floor"].location.x = total / 2.0
    render(out_dir, filename, label)


def render_row(out_dir, filename, variants, scale=1.0, label="WL sella plant render:",
               builder=build_plant, margin=0.0):
    """One row of plants or rock pieces from the front, camera fitted to the tallest of them: a row of 18 m
    larches needs another distance and another aim than a row of 25 cm flowers, so the flowers are shown
    enlarged."""
    gap = 4.0
    res_x, res_y = 2400, 1400
    total = sum(v["width"] * scale for v in variants) + gap * (len(variants) - 1)
    _, cam = setup_render_scene(res_x, res_y, max(160.0, total * 2.0))
    x = total
    for v in variants:
        w = v["width"] * scale
        x -= w
        obj = to_blender(builder(v), v["name"])
        obj.scale = (scale, scale, scale)
        obj.location.x = x + w / 2.0
        x -= gap
    tall = max(v["height"] for v in variants) * scale
    # the vertical half-angle of the 32 mm lens on a 36 mm sensor, narrowed by the sheet's aspect; the row
    # must fit both ways, or a row of low plants overflows the picture sideways
    half_h = math.atan(18.0 / 32.0)
    half_v = math.atan(math.tan(half_h) * res_y / res_x)
    dist = max((tall * 1.15 / 2.0) / math.tan(half_v),
               (total / 2.0 + 2.0 + margin) / math.tan(half_h))
    # a flat row (the water courses, the snow drifts) would otherwise be seen from ground level as a sliver:
    # the camera rises with the distance it needs for the width
    cam.location = (total / 2.0, dist, max(tall * 0.55, dist * 0.25))
    aim(cam, (total / 2.0, 0.0, tall * 0.5))
    bpy.data.objects["floor"].location.x = total / 2.0
    render(out_dir, filename, label)


def render_closeup(variant, out_dir):
    """One house from the front corner, close enough to read shutters, balcony and roof edge."""
    _, cam = setup_render_scene(1400, 1000)
    to_blender(build(variant), variant["name"])
    w, d = variant["width"], variant["depth"]
    # at eye height: from up high the deep eave hides the upper windows behind it
    cam.location = (w * 0.75, d * 1.35 + 4.0, 2.4)
    aim(cam, (0.0, 0.0, 2.6))
    render(out_dir, variant["name"] + ".png")



def main():
    argv = sys.argv[1:]  # Blender keeps its own flags before "--", a plain python3 run has none
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="RawAssets/Models/Sella")
    parser.add_argument("--render", default=None)
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    selftest()
    if args.selftest:
        return
    if bpy is None:
        raise SystemExit("Blender module bpy missing: run this script with blender -b --python")
    for variant in VARIANTS:
        export(variant, args.out)
    for variant in PASS:
        export(variant, args.out, build_pass, "WL sella building:")
    for variant in VILLAGE:
        export(variant, args.out, build_village, "WL sella village:")
    for variant in PROPS:
        export(variant, args.out, build_prop, "WL sella prop:")
    for variant in VEGETATION:
        export(variant, args.out, build_plant, "WL sella plant:")
    for variant in LIFE:
        export(variant, args.out, build_life, "WL sella life:")
    for variant in ROCK:
        export(variant, args.out, build_rock, "WL sella rock:")
    # 76.4: the real ground around the ring, one actor at the map origin (build_maps.build_sella)
    export(dict(name="sella_backdrop"), args.out, lambda _: build_backdrop(hole=dem_world()[1]), "WL sella backdrop:")
    export(dict(name="sella_backdrop_near"), args.out,
           lambda _: build_backdrop(extent=dem_world()[1], step=BACKDROP_NEAR_STEP, hole=rock_holes()), "WL sella backdrop:")
    for i, box in enumerate(SELLA_ROCKS):  # 122
        export(dict(name="sella_backdrop_rock_%d" % (i + 1)), args.out,
               lambda _: build_backdrop(extent=box, step=SELLA_ROCK_STEP, rock=True), "WL sella backdrop:")
    # 122: the ground round the Stelvio, and the near part of the Sella for the test of the real hillside (build_maps.py)
    far, near = dem_world("stelvio")
    export(dict(name="stelvio_backdrop"), args.out, lambda _: build_backdrop(world="stelvio", hole=near, sink=SINK_M), "WL stelvio backdrop:")
    export(dict(name="stelvio_backdrop_near"), args.out,
           lambda _: build_backdrop(world="stelvio", extent=near, step=STELVIO_NEAR_STEP, sink=SINK_M), "WL stelvio backdrop:")
    export(dict(name="sella_backdrop_near_test"), args.out,
           lambda _: build_backdrop(extent=dem_world()[1], step=BACKDROP_NEAR_STEP, hole=rock_holes(), sink=SINK_M,
                                    patch=hillside_patch()), "WL sella backdrop:")
    export(dict(name="alps_backdrop"), args.out, lambda _: build_checked_alps_backdrop(), "WL alps backdrop:")  # 120.1
    if args.render:
        render_sheet(args.render, "sella_houses.png")
        for variant in VARIANTS:
            render_closeup(variant, args.render)
        render_sheet(args.render, "sella_passes.png", PASS, build_pass, 3000, 900,
                     "WL sella pass render:")
        render_sheet(args.render, "sella_villages.png", VILLAGE, build_village, 3000, 900,
                     "WL sella village render:")
        by_name = {v["name"]: v for v in PASS}
        for pass_name, names in PASS_SCENES:
            render_sheet(args.render, "pass_" + pass_name + ".png",
                         [by_name[name] for name in names], build_pass, 2400, 1000,
                         "WL sella pass render:")
        by_name = {v["name"]: v for v in VILLAGE}
        for village, names in VILLAGE_SCENES:
            render_sheet(args.render, "ort_" + village + ".png",
                         [by_name[name] for name in names], build_village, 2400, 1000,
                         "WL sella village render:")
        # 74.1: the pass squares on their own sheet — a 20 m apron on the courtyard sheet would shrink
        # the churn and the bucket to a few pixels
        square = [v for v in PROPS if v["kind"] in ("paving", "parking", "coppi", "pylon", "cable", "wires")]
        render_sheet(args.render, "sella_props.png",
                     [v for v in PROPS if v not in square], build_prop, 3000, 900,
                     "WL sella prop render:")
        render_sheet(args.render, "sella_square.png", square, build_prop, 2400, 900,
                     "WL sella square render:")
        # 75.2/75.3: vehicles and animals at true size, the small ones on a sheet of their own, three times
        render_row(args.render, "sella_life.png", [v for v in LIFE if v["height"] >= 0.9],
                   label="WL sella life render:", builder=build_life)
        render_row(args.render, "sella_life_small.png", [v for v in LIFE if v["height"] < 0.9], scale=3.0,
                   label="WL sella life render (3x):", builder=build_life)
        # the wood at its true size, the shrub four times and the flowers six times — a 25 cm cup or a 1.6 m
        # shrub beside an 18 m larch cannot be judged otherwise
        trees = [v for v in VEGETATION if v["height"] >= 5.0]
        shrub = [v for v in VEGETATION if 1.0 <= v["height"] < 5.0]
        flowers = [v for v in VEGETATION if v["height"] < 1.0]
        render_row(args.render, "sella_trees.png", trees)
        render_row(args.render, "sella_mugo.png", shrub, scale=2.0,
                   label="WL sella plant render (2x):")
        render_row(args.render, "sella_flowers.png", flowers, scale=6.0,
                   label="WL sella plant render (6x):")
        # the rock at true size, the drifts and the water courses twice: a 22 cm edge of snow does not read
        # beside a 16 m scree fan
        render_row(args.render, "sella_rock.png", [v for v in ROCK if v["kind"] in ("wall", "scree")],
                   label="WL sella rock render:", builder=build_rock)
        render_row(args.render, "sella_water.png",
                   [v for v in ROCK if v["height"] < 1.0], scale=2.0,
                   label="WL sella snow and water render (2x):", builder=build_rock)


if __name__ == "__main__":
    main()
