"""Materials for the routes, separate editor run after import_assets.py.

The Interchange import runs asynchronously and would overwrite a reparent done in the same run.
- M_Color: solid-colored parts from C++ (lines, river, start arch, rider)
- M_Gltf: copy of the Interchange glTF material with usage flags, for the Poly Haven models and the imported
  material instances of the self-built houses (79.4)
- M_Ground (+ MI_Ground_*): landscape material, grass/forest floor mixed, rock on slopes
- M_Road, M_Trail: asphalt and forest trail in world coordinates
- M_Trail_Sand, M_Trail_Snow, M_Trail_Grass: soft stretches over the road (23.9)
- M_Trail_Ice: ice sheet over the road in the ice world, pale blue and glossy (23.4)
- M_Track: tire track band on soft ground, opacity per instance (23.9)
- M_Shoulder_Sand, _Snow, _Grass, _Coast, _Alps, _Jungle, _Sella: verge beside the asphalt in the landscape
  worlds (43.4, 71.1), textured like its ground; all but the coast snow in with MPC_Season in winter
- M_Sign: traffic sign board from the Sketchfab pack, its atlas as parameter (87.8)
- M_Decal (+ MI_Decal_*): road decals from Megascans/Fab, one instance per download (94.2)
- M_Stone_Slabs, M_Wood_Larch: Dolomite paving of the pass squares and the larch planks of the props (71.1)
- M_Stone_Wall, M_Stone_Wall_Dry: ashlar and dry stone of the roadside walls, triplanar (71.2)
- M_Facade (+ MI_Facade*, MI_Plaster_*): facades and plaster houses on cubes, windows stay the same size for every building size
- M_Water: single layer water with computed waves and shore foam (river and sea, lake later)
- M_Waterfall: translucent streaks for waterfalls
- M_Bike: textured bike at detail level 3 (47.1): paint peel, carbon weave, rim and tyre print, saddle seam
- M_Jersey: rider's jersey (base color, red dots for the climbing jersey, knit weave, printed chevron)
- M_RiderSkin: rider's skin (subsurface, tone from BaseColorFactor, pores, face mask, baked SkinShade vertex colour)
- M_RiderHair: rider's hair (strand normal and shade, tinted by BaseColorFactor)
- M_PersonCloth, M_PersonSkin: street figures (42.2): the rider's weave resp. pores plus the spectators' hop
- M_PersonAtlas: the Sketchfab street figures (87.10): their texture or colour per slot plus the same hop
- MPC_Night + M_BulbGlow: night level 0..1 for window light (M_Facade) and street lamps
- MPC_Weather: wetness 0..1 for road and forest trail (darker, smoother), M_Rain: raindrops
- MPC_Season: season 0..1 for autumn leaves (`Leaf`) and snow (`Snow`) in ground and foliage
- MPC_RVT: Blend 0..1 switches the ground blend of the props (94.3, off where there is no landscape)
Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/setup_materials.py -unattended -nullrhi
"""
import json
import os
import re

import unreal

registry = unreal.AssetRegistryHelpers.get_asset_registry()
mel = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
USAGES = (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,
          unreal.MaterialUsage.MATUSAGE_NANITE,
          unreal.MaterialUsage.MATUSAGE_SPLINE_MESH)


def asset_list(root, cls):
    return [str(d.package_name) for d in registry.get_assets_by_path(root, recursive=True)
            if str(d.asset_class_path.asset_name) == cls]


def new_material(name, fresh=False):
    """Creates the material anew (an existing one is replaced so changes here take effect).
    fresh: delete the asset instead of emptying it. delete_all_material_expressions leaves nodes behind, and an orphaned
    Single Layer Water output then breaks compilation ("No inputs to Single Layer Water Material")."""
    path = "/Game/Materials/" + name
    if fresh and assets.does_asset_exist(path):
        if not assets.delete_asset(path):
            # Otherwise the call would run into delete_all_material_expressions, which crashes on M_Jersey
            unreal.log_error("WL cannot delete %s" % path)
            unreal.SystemLibrary.quit_editor()
            raise SystemExit(1)
    if assets.does_asset_exist(path):
        mat = unreal.load_asset(path)
        mel.delete_all_material_expressions(mat)
        return mat
    return tools.create_asset(name, "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())


def finish(mat, usages=USAGES):
    for usage in usages:
        mel.set_material_usage(mat, usage)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    return mat


def node(mat, cls, x, y, **props):
    n = mel.create_material_expression(mat, cls, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def link(src, dst, dst_input="", src_output=""):
    mel.connect_material_expressions(src, src_output, dst, dst_input)


def mask(mat, src, channels, x, y):
    """ComponentMask with exactly these channels ("b", "rg"). New masks in UE 5.8 already have R and G enabled."""
    m = node(mat, unreal.MaterialExpressionComponentMask, x, y, **{c: c in channels for c in "rgba"})
    link(src, m)
    return m


def op(mat, cls, a, b, x, y):
    n = node(mat, cls, x, y)
    link(a, n, "A")
    link(b, n, "B")
    return n


def scalar(mat, name, value, x, y):
    return node(mat, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def rvt_asset(name, material_type):
    """94.3: a Runtime Virtual Texture the ground and road materials write into and that props sample, so
    rocks, fences, grass and kerbs blend into the surface they stand on. Created once and kept: the volume
    actors of every map point at these assets by path (build_maps.road())."""
    path = "/Game/Materials/" + name
    if assets.does_asset_exist(path):
        rvt = unreal.load_asset(path)
    else:
        rvt = tools.create_asset(name, "/Game/Materials", unreal.RuntimeVirtualTexture,
                                 unreal.RuntimeVirtualTextureFactory())
    rvt.set_editor_property("material_type", material_type)
    # 2^8 tiles of 256 px: 65536 px per axis, so a texel is 9 cm over the 5.8 km Alps landscape and 21 cm over
    # the 14 km Stelvio one — at least one texel across the 25 cm blend band everywhere. Pages are only
    # allocated where the camera looks.
    rvt.set_editor_property("tile_count", 8)
    rvt.set_editor_property("tile_size", 2)
    rvt.set_editor_property("tile_border_size", 2)
    # Season and weather change the ground colour at runtime, so the colour pages have to follow
    # (MPC_Season/Weather). The terrain height never changes, so RVT_Height is captured once.
    rvt.set_editor_property("continuous_update", material_type != unreal.RuntimeVirtualTextureMaterialType.WORLD_HEIGHT)
    rvt.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    assets.save_loaded_asset(rvt)
    unreal.log("WL RVT %s" % name)
    return rvt


def rvt_output(mat, color, height, x=1200, y=1500, opacity=None):
    """94.3: writes a surface into RVT_Ground (colour) and RVT_Height (world height). Everything fed in has to
    be camera-independent: the pages are rendered from a synthetic camera above each page, so a camera position
    or depth node would paint a different colour into every page and show seams. M_Ground's far effect and the
    camera fade of the props therefore stay out. Normals and roughness are not written: nothing samples them."""
    out = node(mat, unreal.MaterialExpressionRuntimeVirtualTextureOutput, x, y)
    link(color, out, "BaseColor")
    link(height, out, "WorldHeight")
    if opacity is not None:
        # 98.9: a surface that fades out writes only where it shows, so the ground under it stays in the texture
        link(opacity, out, "Opacity")


def world_z(mat, wp, x, y):
    """World height as a scalar: the WorldHeight channel of the runtime virtual textures."""
    return mask(mat, wp, "b", x, y)


def texture(mat, name, path, uv, x, y, kind="color"):
    sampler = {"color": unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
               "normal": unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
               "linear": unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR}[kind]
    t = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y, parameter_name=name,
             texture=unreal.load_asset(path), sampler_type=sampler,
             sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    if uv is not None:
        link(uv, t, "UVs")
    return t


# Data textures (ARM, roughness, metal) are linear with default compression -> "Linear Color" sampler.
# Sampler type and texture must match, otherwise the game falls back to the grey default material.
WHITE_LINEAR = "/InterchangeAssets/gltf/Textures/T_White_Linear"


def world_uv(mat, tile_param, tile_default, x, y):
    """World coordinates XY / tile size in m, projected from above."""
    wp = node(mat, unreal.MaterialExpressionWorldPosition, x - 600, y)
    xy = mask(mat, wp, "rg", x - 450, y)
    tile = scalar(mat, tile_param, tile_default, x - 600, y + 120)
    cm = node(mat, unreal.MaterialExpressionMultiply, x - 450, y + 120, const_b=100.0)
    link(tile, cm, "A")
    return op(mat, unreal.MaterialExpressionDivide, xy, cm, x - 300, y)


TRIPLANAR_UV = """
// Project along the dominant world axis of the normal. A wall stands vertical, and a projection from above
// (world_uv) would smear its faces into vertical stripes
float3 P = World * 0.01;
float3 N = abs(Normal);
float2 UV = N.z >= max(N.x, N.y) ? P.xy : (N.x >= N.y ? P.yz : P.xz);
return float4(UV / max(Tile, 0.01), 0.0, 0.0);
"""

# 94.1: macro noise as variation of the normal strength — k scales the tangent-space XY before renormalising,
# so a mountainside has patches of shallow and of pronounced relief instead of one even bump.
NORMAL_MACRO = """
float k = 1.0 + Amount * (Macro - 1.0);
return normalize(float3(Normal.xy * k, Normal.z));
"""


def triplanar_uv(mat, tile_param, tile_default, x, y):
    """World coordinates of the face's own plane, tile size in m: the same texture size on a wall's face as
    world_uv gives it on the ground."""
    custom = node(mat, unreal.MaterialExpressionCustom, x, y, code=TRIPLANAR_UV,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT4, description="TriplanarUV")
    inputs = []
    for name in ("World", "Normal", "Tile"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(node(mat, unreal.MaterialExpressionWorldPosition, x - 700, y), custom, "World")
    link(node(mat, unreal.MaterialExpressionVertexNormalWS, x - 700, y + 150), custom, "Normal")
    link(scalar(mat, tile_param, tile_default, x - 700, y + 300), custom, "Tile")
    return mask(mat, custom, "rg", x + 250, y)


def ph(asset_id, kind):
    """Path of an imported Poly Haven texture, kind = diff | nor_gl | arm."""
    return "/Game/PolyHaven/Textures/%s/%s_%s_2k" % (asset_id, asset_id, kind)


def fix_textures():
    """Normals and data textures linear, flip OpenGL normals (Y+) for Unreal."""
    for path in (asset_list("/Game/PolyHaven/Textures", "Texture2D") + asset_list("/Game/AmbientCG", "Texture2D")
                 + asset_list("/Game/Fab", "Texture2D")):
        tex = unreal.load_asset(path)
        name = path.rsplit("/", 1)[-1]
        # 94.2: Fab/Megascans names differ (`_Normal`, `_NormalGL`, `<id>_opacity`), so match those too —
        # a reimport also skips Interchange's own normal-map guess, this pass is what makes it stick
        # 94.4: Fab's packed glTF download names its normal `T_<id>_2K_N` (OpenGL like every glTF)
        if ("nor_gl" in name or "NormalGL" in name or name.endswith("_Normal") or name.endswith("_normal")
                or name.endswith("_N")):
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property("flip_green_channel", True)
        elif ("_arm_" in name or "Roughness" in name or "Metalness" in name
              or name.endswith("_opacity") or name.endswith("_Opacity")):
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        else:
            continue
        assets.save_asset(path, only_if_is_dirty=False)


def color_material():
    """M_Color: color (BaseColorFactor) times optional texture, roughness. AWLRoad and AWLBike set the color via MID."""
    # Rebuilt every run: the material is already in use (MIDs of the loaded start map), and deleting its
    # expressions in place trips an assertion, so the asset is deleted and created again like M_Jersey
    mat = new_material("M_Color", fresh=True)
    mat.set_editor_property("two_sided", True)
    tex = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -700, 0, parameter_name="BaseColorTexture",
               texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    color = node(mat, unreal.MaterialExpressionVectorParameter, -700, 300, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = op(mat, unreal.MaterialExpressionMultiply, tex, color, -300, 100)
    mel.connect_material_property(mul, "", MP.MP_BASE_COLOR)
    # Neon world (23.2): parts glow in GlowTint, which AWLBike sets to their own colour or, for a part
    # that is almost black, to a neon accent. Glow stays 0 in every other world.
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -700, 500, parameter_name="GlowTint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tint,
                                     scalar(mat, "Glow", 0.0, -450, 400), -100, 250),
                                  "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(scalar(mat, "RoughnessFactor", 0.9, -300, 400), "", MP.MP_ROUGHNESS)
    # The rider's helmet, glasses and shoes use M_Color too; without the flag they would fall back to
    # the default material on a skeletal mesh
    return finish(mat, USAGES + (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


# The normal sampler already unpacks to [-1,1] (UnpackNormalMap), so the amount scales the tangent part
# and the height is rebuilt: amount 0 is flat whatever the sample holds, amount 1 is the tile's own normal
BIKE_NORMAL = ("float2 n = Normal.rg * Amount;\n"
               "return float3(n, sqrt(saturate(1.0 - dot(n, n))));")
# Own bike maps (make_bike_textures.py, 47.1), sampled only at detail level 3. The normal and the roughness
# tile are scaled by an amount AWLBike sets per slot, so a slot without relief stays flat whatever the
# sampler holds; a missing tile therefore only costs the slots that asked for it.
BIKE_TEX = "/Game/Bikes/Textures/"
WHITE_SQUARE = "/Engine/EngineResources/WhiteSquareTexture"


def bike_tex(name):
    path = BIKE_TEX + name
    return path if assets.does_asset_exist(path) else None


def bike_material():
    """M_Bike: the bike at detail level 3. Base color = BaseColorFactor x BaseColorTexture (the rim and tyre
    print), plus a normal and a roughness tile at DetailTile repeats per UV unit. AWLBike sets texture, tile
    size and amounts per slot; the defaults render a slot as flat as M_Color does."""
    mat = new_material("M_Bike", fresh=True)
    mat.set_editor_property("two_sided", True)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -1400, 0)
    tiled = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "DetailTile", 2.0, -1400, 150), -1200, 100)
    factor = node(mat, unreal.MaterialExpressionVectorParameter, -900, -100, parameter_name="BaseColorFactor",
                  default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(
        op(mat, unreal.MaterialExpressionMultiply,
           texture(mat, "BaseColorTexture", WHITE_SQUARE, uv, -900, -350), factor, -600, -250),
        "", MP.MP_BASE_COLOR)
    # The normal decodes by hand: a slot without relief samples the same tile with amount 0, which has to
    # leave a flat normal, not the tile's slopes. Without the tile the pin stays off, and an uncoupled
    # normal is flat, so the material never falls back to the grey default.
    normal_path = bike_tex("T_BikePaint_N")
    if normal_path:
        decode = node(mat, unreal.MaterialExpressionCustom, -350, 450, code=BIKE_NORMAL,
                      output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="BikeNormal")
        inputs = []
        for name in ("Normal", "Amount"):
            ci = unreal.CustomInput()
            ci.set_editor_property("input_name", name)
            inputs.append(ci)
        decode.set_editor_property("inputs", inputs)
        link(mask(mat, texture(mat, "NormalTexture", normal_path, tiled, -900, 450, "normal"), "rg", -650, 450),
             decode, "Normal")
        link(scalar(mat, "NormalAmount", 0.0, -650, 600), decode, "Amount")
        mel.connect_material_property(decode, "", MP.MP_NORMAL)
    # Roughness: the factor alone unless the slot sets RoughAmount and brings the peel tile
    rough = scalar(mat, "RoughnessFactor", 0.9, -350, 1250)
    rough_path = bike_tex("T_BikePaint_R")
    if rough_path:
        lerp = node(mat, unreal.MaterialExpressionLinearInterpolate, -600, 800)
        link(node(mat, unreal.MaterialExpressionConstant, -900, 750, r=1.0), lerp, "A")
        link(mask(mat, texture(mat, "RoughnessTexture", rough_path, tiled, -900, 950, "linear"), "r", -650, 950),
             lerp, "B")
        link(scalar(mat, "RoughAmount", 0.0, -650, 1100), lerp, "Alpha")
        rough = op(mat, unreal.MaterialExpressionMultiply, lerp, rough, -250, 1050)
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    # Neon world (23.2): glows like M_Color; AWLBike sets GlowTint and Glow there
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -900, -650, parameter_name="GlowTint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tint,
                                     scalar(mat, "Glow", 0.0, -900, -500), -600, -600), "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


JERSEY = ("float2 cell = frac(UV / Spacing) - 0.5;\n"
          "float dots = (1.0 - step(Radius, length(cell))) * Dots;\n"
          "float3 cloth = lerp(Tint.rgb, DotColor.rgb, dots);\n"
          "return lerp(cloth, cloth * 0.25, 1.0 - Print);")

# Own rider maps (make_rider_textures.py, imported with the right settings by import_assets.py). Normals
# and the print mask are data, not color, so they are linear; the normal map needs the normal
# compression, otherwise the sampler type does not match and the game falls back to the grey default
# material. A tile that is missing leaves its input unconnected instead of a sampler without texture.
RIDER_TEX = "/Game/Rider/Textures/"


def rider_tex(name):
    path = RIDER_TEX + name
    return path if assets.does_asset_exist(path) else None


def jersey_material():
    """M_Jersey: the rider's kit. Base color and optional dots (climbing jersey) from the mesh UVs,
    so the dots stick to the fabric instead of floating in space. The own tiles add the knit weave as
    normal map and roughness variation and print a chevron across the chest and two stripes at the hem."""
    mat = new_material("M_Jersey", fresh=True)
    custom = node(mat, unreal.MaterialExpressionCustom, -200, 200, code=JERSEY,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Jersey")
    inputs = []
    for name in ("UV", "Tint", "DotColor", "Dots", "Spacing", "Radius", "Print"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -800, 100)
    link(uv, custom, "UV")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -800, 200, parameter_name="BaseColorFactor",
              default_value=unreal.LinearColor(0.15, 0.25, 0.55, 1)), custom, "Tint")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -800, 350, parameter_name="DotColor",
              default_value=unreal.LinearColor(0.85, 0.1, 0.1, 1)), custom, "DotColor")
    link(scalar(mat, "Dots", 0.0, -800, 500), custom, "Dots")
    link(scalar(mat, "Spacing", 0.08, -800, 600), custom, "Spacing")
    link(scalar(mat, "Radius", 0.25, -800, 700), custom, "Radius")
    # The print sits in UV0 as it is: v = 1 - z / 1.8 on this mesh, which is where the mask was drawn.
    # Without the tile a constant 1 prints nothing: an unconnected Custom input reads 0 in the shader,
    # which would darken the whole kit
    print_path = rider_tex("T_RiderJersey_P")
    if print_path:
        print_input = mask(mat, texture(mat, "JerseyPrint", print_path, uv, -800, 800, "linear"), "r", -600, 800)
    else:
        print_input = node(mat, unreal.MaterialExpressionConstant, -600, 800, r=1.0)
    link(print_input, custom, "Print")
    mel.connect_material_property(custom, "", MP.MP_BASE_COLOR)
    # Neon world (23.2): the kit glows in GlowTint, which AWLBike sets to the kit colour or, for a
    # near-black kit, to a neon accent. Dots and print stay in the base colour; Glow stays 0 elsewhere.
    glow_tint = node(mat, unreal.MaterialExpressionVectorParameter, -450, 1050, parameter_name="GlowTint",
                     default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, glow_tint,
                                     scalar(mat, "Glow", 0.0, -600, 1000), -150, 900),
                                  "", MP.MP_EMISSIVE_COLOR)
    # Weave: normal map and roughness on the same tiling, UV0 is one turn around the body per unit.
    # Without the roughness tile the factor alone keeps the kit as dull as before this step; a bare pin
    # would fall back to the engine default of 0.5
    tiled = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "WeaveTile", 24.0, -800, 1100), -600, 1100)
    normal_path, rough_path = rider_tex("T_RiderCloth_N"), rider_tex("T_RiderCloth_R")
    if normal_path:
        mel.connect_material_property(texture(mat, "ClothNormal", normal_path, tiled, -400, 1100, "normal"),
                                      "RGB", MP.MP_NORMAL)
    rough = scalar(mat, "RoughnessFactor", 0.7, -200, 1480)
    if rough_path:
        rough = op(mat, unreal.MaterialExpressionMultiply,
                   mask(mat, texture(mat, "ClothRoughness", rough_path, tiled, -400, 1350, "linear"), "r", -200, 1350),
                   rough, 50, 1400)
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    return finish(mat, (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def rider_skin_material():
    """M_RiderSkin: skin with pores instead of the colour-only glTF material, in the tan and roughness
    the figure exports with (Rider_Skin: 0.62/0.38/0.27, 0.55), so the slot looks as it did before.
    38.14: UV1 carries the face mask (T_RiderFace_M): R brows and stubble in the hair colour, G lips,
    B sclera, A iris; the eyes keep their gloss. 89.2: the lips are the skin times LipTint (a fixed lip
    colour turned salmon pink on dark skin), the iris is brown and R x A darkens its rim and pupil.
    Everything else samples the neutral 0 of the tile, so arms, hands and torso stay plain skin."""
    mat = new_material("M_RiderSkin", fresh=True)
    base = node(mat, unreal.MaterialExpressionVectorParameter, -800, 200, parameter_name="BaseColorFactor",
                default_value=unreal.LinearColor(0.62, 0.38, 0.27, 1))
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -1000, 400)
    tiled = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "PoreTile", 60.0, -1000, 500), -800, 400)
    pore_path = rider_tex("T_RiderSkin_N")
    if pore_path:
        mel.connect_material_property(texture(mat, "PoreNormal", pore_path, tiled, -600, 400, "normal"),
                                      "RGB", MP.MP_NORMAL)
    rough = scalar(mat, "RoughnessFactor", 0.55, -600, 700)
    mask_path = rider_tex("T_RiderFace_M")
    if mask_path:
        uv1 = node(mat, unreal.MaterialExpressionTextureCoordinate, -1600, 900, coordinate_index=1)
        face = texture(mat, "FaceMask", mask_path, uv1, -1400, 900, "linear")
        colors = (
            ("Base", base),
            ("Mask", face),
            ("Hair", node(mat, unreal.MaterialExpressionVectorParameter, -1400, 1000, parameter_name="HairColor",
                          default_value=unreal.LinearColor(0.045, 0.025, 0.015, 1))),
            ("Lip", node(mat, unreal.MaterialExpressionVectorParameter, -1400, 1100, parameter_name="LipTint",
                         default_value=unreal.LinearColor(0.80, 0.62, 0.60, 1))),
            ("Sclera", node(mat, unreal.MaterialExpressionVectorParameter, -1400, 1200, parameter_name="ScleraColor",
                            default_value=unreal.LinearColor(0.62, 0.58, 0.54, 1))),
            ("Iris", node(mat, unreal.MaterialExpressionVectorParameter, -1400, 1300, parameter_name="IrisColor",
                          default_value=unreal.LinearColor(0.10, 0.055, 0.025, 1))),
        )
        custom = node(mat, unreal.MaterialExpressionCustom, -600, 250,
                      code="float3 c = Base.rgb;\n"
                           "c = lerp(c, Hair.rgb, saturate(Mask.r));\n"
                           "c = lerp(c, Base.rgb * Lip.rgb, saturate(Mask.g));\n"
                           "c = lerp(c, Sclera.rgb, saturate(Mask.b));\n"
                           "c = lerp(c, Iris.rgb, saturate(MaskA));\n"
                           "c *= 1.0 - 0.95 * saturate(Mask.r * MaskA);\n"
                           "return c;",
                      output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Face")
        _custom_inputs(custom, [name for name, _ in colors] + ["MaskA"])
        for name, src in colors:
            link(src, custom, name)
        # The texture node's default output is RGB (float3); alpha has to be taken from its own pin
        link(face, custom, "MaskA", "A")
        base = custom
        # The sclera and the iris are wet, the skin around them is not
        eye_rough = node(mat, unreal.MaterialExpressionCustom, -600, 800,
                         code="return lerp(Rough, EyeRough, saturate(max(Mask.b, MaskA)));",
                         output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="EyeRoughness")
        _custom_inputs(eye_rough, ["Mask", "MaskA", "Rough", "EyeRough"])
        link(face, eye_rough, "Mask")
        link(face, eye_rough, "MaskA", "A")
        link(rough, eye_rough, "Rough")
        link(scalar(mat, "EyeRoughness", 0.08, -900, 850), eye_rough, "EyeRough")  # 100.3: wet, a sharp catchlight
        rough = eye_rough
    # 100.3: COLOR_0 from make_rider_model.skin_shade: R ambient occlusion (eye sockets, ears, folds), G one minus
    # the redder zones (ears, nose, cheeks, knees, knuckles, elbows). White is neutral: a mesh without it is open, no flush
    shade = node(mat, unreal.MaterialExpressionVertexColor, -900, 0)
    shaded = node(mat, unreal.MaterialExpressionCustom, -350, 250,
                  code="float3 c = Base.rgb * lerp(1.0, Shade.r, AOStrength);\n"
                       "return lerp(c, c * Flush.rgb, saturate(1.0 - Shade.g));",
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="SkinShade")
    _custom_inputs(shaded, ["Base", "Shade", "AOStrength", "Flush"])
    link(base, shaded, "Base")
    link(shade, shaded, "Shade")
    link(scalar(mat, "AOStrength", 0.75, -900, 150), shaded, "AOStrength")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -900, 100, parameter_name="FlushTint",
              default_value=unreal.LinearColor(1.0, 0.72, 0.70, 1)), shaded, "Flush")
    mel.connect_material_property(shaded, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    # 100.3: subsurface scattering (SSP_RiderSkin, see subsurface_profile) so light bleeds red through ears, nose
    # and the terminator instead of the skin reading as orange plastic; specular 0.35 is skin's F0 of ~2.8 %.
    # The sclera and the iris do not scatter: opacity is the scatter amount, 0 there renders them default lit
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SUBSURFACE_PROFILE)
    mat.set_editor_property("subsurface_profile", subsurface_profile("SSP_RiderSkin"))
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 700, r=0.35), "",
                                  MP.MP_SPECULAR)
    if mask_path:
        # ScatterAmount: the separable fallback (Config/DefaultEngine.ini, r.SSS.Burley.Quality=0) at full
        # scatter turned the face orange-red; half of it keeps the soft terminator without the tint
        scatter = node(mat, unreal.MaterialExpressionCustom, -350, 900,
                       code="return Amount * (1.0 - saturate(max(Mask.b, MaskA)));",
                       output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Scatter")
        _custom_inputs(scatter, ["Mask", "MaskA", "Amount"])
        link(face, scatter, "Mask")
        link(face, scatter, "MaskA", "A")
        link(scalar(mat, "ScatterAmount", 0.5, -600, 1000), scatter, "Amount")
        mel.connect_material_property(scatter, "", MP.MP_OPACITY)
    return finish(mat, (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def rider_hair_material():
    """100.4: M_RiderHair for the Rider_Hair slot (short cut and ponytail) instead of the flat M_Color.
    Strands from make_rider_textures.hair() run along V of the cylindrical UV0 (the height), so the relief
    stretches the highlight along the hair like an anisotropic sheen without the anisotropy pass; the shade
    mask spreads the hair colour from dark clump sides to lighter tops. Hair keeps the default specular 0.5
    (F0 4 %), glossier than the skin's 0.35. Scalp and ponytail are closed, so one-sided. BaseColorFactor is the hair
    colour, as on M_Color, so WLBike tints both alike. Tile: about 8 cm a repeat around the head and up it."""
    mat = new_material("M_RiderHair", fresh=True)
    color = node(mat, unreal.MaterialExpressionVectorParameter, -800, 0, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(0.075, 0.040, 0.020, 1))
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -1200, 300, u_tiling=8.0, v_tiling=22.0)
    rough = scalar(mat, "RoughnessFactor", 0.38, -800, 700)
    normal_path, mask_path = rider_tex("T_RiderHair_N"), rider_tex("T_RiderHair_M")
    base = color
    if mask_path:
        shade = mask(mat, texture(mat, "HairMask", mask_path, uv, -1000, 400, "linear"), "r", -800, 400)
        # Root: COLOR_0.b from make_rider_model.skin_shade, darker at the scalp and the top of the ponytail
        root = mask(mat, node(mat, unreal.MaterialExpressionVertexColor, -1000, 150), "b", -800, 150)
        base = node(mat, unreal.MaterialExpressionCustom, -500, 100,
                    code="return Color.rgb * lerp(0.55, 1.35, Shade) * Root;",
                    output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Strands")
        _custom_inputs(base, ["Color", "Shade", "Root"])
        link(color, base, "Color")
        link(shade, base, "Shade")
        link(root, base, "Root")
        # the dark sides of a clump are rougher, its tops catch the sheen
        factor = rough
        rough = node(mat, unreal.MaterialExpressionCustom, -500, 700, code="return Rough + 0.15 * (1.0 - Shade);",
                     output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="HairRoughness")
        _custom_inputs(rough, ["Rough", "Shade"])
        link(factor, rough, "Rough")
        link(shade, rough, "Shade")
    if normal_path:
        mel.connect_material_property(texture(mat, "HairNormal", normal_path, uv, -600, 1000, "normal"), "RGB",
                                      MP.MP_NORMAL)
    mel.connect_material_property(base, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    return finish(mat, (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def subsurface_profile(name):
    """100.3: a Subsurface Profile from the factory's skin defaults (Burley, so the mean free path sets the reach and
    scatter_radius is unused) with a quarter of the reach and a less
    saturated scatter colour: with the defaults (mean free path 2.7 mm, red reaching 11x further than green) the
    red channel alone bled into every contact shadow, a red seam under the glasses, the helmet rim and on the
    lips of the garage face. Set on every run, also on an existing asset."""
    path = "/Game/Materials/" + name
    profile = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
        name, "/Game/Materials", unreal.SubsurfaceProfile, unreal.SubsurfaceProfileFactory())
    settings = profile.get_editor_property("settings")
    settings.set_editor_property("mean_free_path_distance", 0.65)
    settings.set_editor_property("mean_free_path_color", unreal.LinearColor(1.0, 0.45, 0.35, 1.0))
    profile.set_editor_property("settings", settings)
    assets.save_loaded_asset(profile)
    return profile


def _custom_inputs(custom, names):
    inputs = []
    for name in names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)


def ground_material():
    """Landscape: layers A and B mixed by large-scale noise, rock R on steep slopes, snow S above SnowStartM height."""
    mat = new_material("M_Ground")
    layers = {}
    for i, (key, default) in enumerate((("A", "leafy_grass"), ("B", "forrest_ground_01"), ("R", "rocky_terrain_02"), ("S", "snow_02"))):
        y = i * 900
        uv = world_uv(mat, key + "TileM", 4.0, -1400, y)
        color = texture(mat, key + "Color", ph(default, "diff"), uv, -1100, y)
        tint = node(mat, unreal.MaterialExpressionVectorParameter, -1100, y + 260, parameter_name=key + "Tint",
                    default_value=unreal.LinearColor(1, 1, 1, 1))
        layers[key] = (op(mat, unreal.MaterialExpressionMultiply, color, tint, -850, y),
                       texture(mat, key + "Normal", ph(default, "nor_gl"), uv, -1100, y + 400, "normal"),
                       texture(mat, key + "ARM", ph(default, "arm"), uv, -1100, y + 650, "linear"))

    # Blend mask A/B: noise over ~40 m, BAmount = share of B
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -1400, 2800)
    noise = node(mat, unreal.MaterialExpressionNoise, -1200, 2800, scale=0.00025, levels=4,
                 output_min=0.0, output_max=1.0, quality=1)
    link(wp, noise, "Position")
    amount = scalar(mat, "BAmount", 0.5, -1200, 3000)
    inv = node(mat, unreal.MaterialExpressionOneMinus, -1000, 3000)
    link(amount, inv)
    diff = op(mat, unreal.MaterialExpressionSubtract, noise, inv, -850, 2800)
    sharp = node(mat, unreal.MaterialExpressionMultiply, -700, 2800, const_b=6.0)
    link(diff, sharp, "A")
    biased = node(mat, unreal.MaterialExpressionAdd, -550, 2800, const_b=0.5)
    link(sharp, biased, "A")
    mix_b = node(mat, unreal.MaterialExpressionSaturate, -400, 2800)
    link(biased, mix_b)

    # Rock: normals steeper than RockSlope (Z component of the normal)
    normal = node(mat, unreal.MaterialExpressionVertexNormalWS, -1400, 3300)
    nz = mask(mat, normal, "b", -1200, 3300)
    slope = scalar(mat, "RockSlope", 0.8, -1200, 3450)
    steep = op(mat, unreal.MaterialExpressionSubtract, slope, nz, -1000, 3300)
    steep_sharp = node(mat, unreal.MaterialExpressionMultiply, -850, 3300, const_b=8.0)
    link(steep, steep_sharp, "A")
    rock = node(mat, unreal.MaterialExpressionSaturate, -700, 3300)
    link(steep_sharp, rock)

    # Snow: faded in starting at SnowStartM world height over SnowBlendM, noise frays the border,
    # on rock faces it only holds halfway. Default 100 km = off (the three snow textures are still sampled).
    wz = mask(mat, wp, "b", -1200, 3550)
    snow_start = node(mat, unreal.MaterialExpressionMultiply, -1200, 3600, const_b=100.0)  # m -> cm
    link(scalar(mat, "SnowStartM", 100000.0, -1400, 3600), snow_start, "A")
    snow_blend = node(mat, unreal.MaterialExpressionMultiply, -1200, 3700, const_b=100.0)
    snow_blend_m = node(mat, unreal.MaterialExpressionMax, -1300, 3700, const_b=1.0)  # 0 would divide by 0
    link(scalar(mat, "SnowBlendM", 200.0, -1500, 3700), snow_blend_m, "A")
    link(snow_blend_m, snow_blend, "A")
    snow_rel = op(mat, unreal.MaterialExpressionDivide, op(mat, unreal.MaterialExpressionSubtract, wz, snow_start, -1000, 3550),
                  snow_blend, -850, 3550)
    # SnowSign -1: layer S below instead of above SnowStartM (sand on the beach)
    snow_rel = op(mat, unreal.MaterialExpressionMultiply, snow_rel, scalar(mat, "SnowSign", 1.0, -1000, 3650), -800, 3650)
    jitter = node(mat, unreal.MaterialExpressionAdd, -850, 3800, const_b=-0.5)  # noise 0..1 -> -0.5..0.5
    link(noise, jitter, "A")
    # Winter from MPC_Season: snow reaches down into the valley instead of hanging at the snow line
    season_snow = node(mat, unreal.MaterialExpressionCollectionParameter, -900, 3900,
                       parameter_name="Snow", collection=season_collection())
    snowy = op(mat, unreal.MaterialExpressionMax,
               op(mat, unreal.MaterialExpressionAdd, snow_rel, jitter, -700, 3550), season_snow, -650, 3700)
    snow_full = node(mat, unreal.MaterialExpressionSaturate, -550, 3550)
    link(snowy, snow_full)
    rock_half = node(mat, unreal.MaterialExpressionMultiply, -550, 3450, const_b=0.5)
    link(rock, rock_half, "A")
    rock_hold = node(mat, unreal.MaterialExpressionOneMinus, -400, 3450)
    link(rock_half, rock_hold)
    snow = op(mat, unreal.MaterialExpressionMultiply, snow_full, rock_hold, -400, 3550)

    # Large-scale brightness variation against visible tiling
    macro = node(mat, unreal.MaterialExpressionNoise, -1200, 3700, scale=0.00006, levels=3,
                 output_min=0.78, output_max=1.15, quality=1)
    link(wp, macro, "Position")

    def blend(a, b, r, s, y):
        ab = node(mat, unreal.MaterialExpressionLinearInterpolate, -300, y)
        link(a, ab, "A")
        link(b, ab, "B")
        link(mix_b, ab, "Alpha")
        abr = node(mat, unreal.MaterialExpressionLinearInterpolate, -150, y)
        link(ab, abr, "A")
        link(r, abr, "B")
        link(rock, abr, "Alpha")
        abrs = node(mat, unreal.MaterialExpressionLinearInterpolate, -50, y)
        link(abr, abrs, "A")
        link(s, abrs, "B")
        link(snow, abrs, "Alpha")
        return abrs

    def channel(t, ch, y):
        return mask(mat, t, ch, -600, y)

    A, B, R, S = layers["A"], layers["B"], layers["R"], layers["S"]
    base = op(mat, unreal.MaterialExpressionMultiply, blend(A[0], B[0], R[0], S[0], 0), macro, 0, 0)

    # Distance effect: from FarStartM camera distance the ground turns into patchy canopy green,
    # so slopes behind the scattered trees look wooded instead of bare. FarAmount 0 = off (city).
    cam = node(mat, unreal.MaterialExpressionCameraPositionWS, -1400, 4000)
    dist = op(mat, unreal.MaterialExpressionDistance, wp, cam, -1200, 4000)
    start = node(mat, unreal.MaterialExpressionMultiply, -1200, 4150, const_b=100.0)  # m -> cm
    link(scalar(mat, "FarStartM", 150.0, -1400, 4150), start, "A")
    width = node(mat, unreal.MaterialExpressionMultiply, -1200, 4350, const_b=100.0)
    blend_m = node(mat, unreal.MaterialExpressionMax, -1400, 4350, const_b=1.0)  # 0 would divide by 0
    link(scalar(mat, "FarBlendM", 250.0, -1550, 4350), blend_m, "A")
    link(blend_m, width, "A")
    far = node(mat, unreal.MaterialExpressionSaturate, -850, 4000)
    link(op(mat, unreal.MaterialExpressionDivide, op(mat, unreal.MaterialExpressionSubtract, dist, start, -1050, 4000), width, -950, 4000), far)
    far = op(mat, unreal.MaterialExpressionMultiply, far, scalar(mat, "FarAmount", 0.0, -850, 4150), -700, 4000)
    no_snow = node(mat, unreal.MaterialExpressionOneMinus, -700, 4150)  # snowy peaks stay white
    link(snow, no_snow)
    far = op(mat, unreal.MaterialExpressionMultiply, far, no_snow, -550, 4000)
    # Crowns about 12 m across, plus the large-scale variation
    crowns = node(mat, unreal.MaterialExpressionNoise, -1200, 4600, scale=0.0008, levels=3,
                  output_min=0.45, output_max=1.35, quality=1)
    link(wp, crowns, "Position")
    canopy = op(mat, unreal.MaterialExpressionMultiply,
                node(mat, unreal.MaterialExpressionVectorParameter, -1200, 4800, parameter_name="FarColor",
                     default_value=unreal.LinearColor(0.035, 0.07, 0.025, 1)),
                op(mat, unreal.MaterialExpressionMultiply, crowns, macro, -1000, 4600), -850, 4600)
    base_far = node(mat, unreal.MaterialExpressionLinearInterpolate, 150, 0)
    link(base, base_far, "A")
    link(canopy, base_far, "B")
    link(far, base_far, "Alpha")
    plain = base_far
    tint = season_tint(mat, 300, 250)
    seasoned = op(mat, unreal.MaterialExpressionMultiply, plain, tint, 400, 0)
    # snowy ground stays white: the season only tints what is not under snow
    base_far = node(mat, unreal.MaterialExpressionLinearInterpolate, 550, 0)
    link(seasoned, base_far, "A")
    link(plain, base_far, "B")
    link(snow, base_far, "Alpha")
    # 94.1: the macro noise also varies roughness and normal strength. Base color had it already, but a whole
    # slope carried one roughness and one normal strength, and that even sheen is what makes a surface read as
    # rendered. ALU only, no extra texture samples; MacroRough / MacroNormal = 0 switches each part off.
    macro_delta = op(mat, unreal.MaterialExpressionSubtract, macro,
                     node(mat, unreal.MaterialExpressionConstant, 150, 1350, r=1.0), 300, 1300)
    rough = blend(channel(A[2], "g", 800), channel(B[2], "g", 850), channel(R[2], "g", 900), channel(S[2], "g", 950), 800)
    rough_amount = op(mat, unreal.MaterialExpressionMultiply, macro_delta,
                      scalar(mat, "MacroRough", 1.0, 300, 1450), 450, 1300)
    rough_factor = node(mat, unreal.MaterialExpressionAdd, 600, 1300, const_b=1.0)  # 1 + amount * (macro - 1)
    link(rough_amount, rough_factor, "A")
    rough_out = node(mat, unreal.MaterialExpressionSaturate, 900, 800)
    link(op(mat, unreal.MaterialExpressionMultiply, rough, rough_factor, 750, 800), rough_out)

    normal_out = node(mat, unreal.MaterialExpressionCustom, 900, 400, code=NORMAL_MACRO,
                      output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="MacroNormal")
    _custom_inputs(normal_out, ("Normal", "Macro", "Amount"))
    link(blend(A[1], B[1], R[1], S[1], 400), normal_out, "Normal")
    link(macro, normal_out, "Macro")
    link(scalar(mat, "MacroNormal", 1.0, 700, 550), normal_out, "Amount")

    mel.connect_material_property(base_far, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(normal_out, "", MP.MP_NORMAL)
    mel.connect_material_property(rough_out, "", MP.MP_ROUGHNESS)
    mel.connect_material_property(blend(channel(A[2], "r", 1100), channel(B[2], "r", 1150), channel(R[2], "r", 1200), channel(S[2], "r", 1250), 1100), "", MP.MP_AMBIENT_OCCLUSION)
    # 94.3: what props standing on this ground blend into — the near colour with season tint and snow cover,
    # but built from `base` and not from base_far: the far effect is camera dependent (a synthetic camera per
    # page) and would paint every page a different colour
    near = node(mat, unreal.MaterialExpressionLinearInterpolate, 700, 300)
    link(op(mat, unreal.MaterialExpressionMultiply, base, tint, 600, 200), near, "A")
    link(base, near, "B")
    link(snow, near, "Alpha")
    rvt_output(mat, near, world_z(mat, wp, 1000, 1500))
    finish(mat)

    def instance(name, params, textures):
        path = "/Game/Materials/" + name
        mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, mat)
        for key, value in params.items():
            if isinstance(value, unreal.LinearColor):
                mel.set_material_instance_vector_parameter_value(mi, key, value)
            else:
                mel.set_material_instance_scalar_parameter_value(mi, key, value)
        for key, asset_id in textures.items():
            for suffix, kind in (("Color", "diff"), ("Normal", "nor_gl"), ("ARM", "arm")):
                mel.set_material_instance_texture_parameter_value(mi, key + suffix, unreal.load_asset(ph(asset_id, kind)))
        assets.save_loaded_asset(mi)

    # Jungle: leaf litter and grass, richer and darker; the distance stays green instead of fading grey
    instance("MI_Ground_Jungle",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "BAmount": 0.55, "RockSlope": 0.72, "FarAmount": 1.0,
              "ATint": unreal.LinearColor(0.34, 0.78, 0.24, 1), "BTint": unreal.LinearColor(0.6, 0.74, 0.44, 1),
              "RTint": unreal.LinearColor(0.5, 0.58, 0.4, 1), "FarColor": unreal.LinearColor(0.05, 0.13, 0.03, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02"})
    # Alps: alpine meadow and conifer floor, grey rock, snow from 1400 m, conifer green in the distance
    instance("MI_Ground_Alps",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "STileM": 6.0, "BAmount": 0.45, "RockSlope": 0.78, "FarAmount": 0.8,
              "SnowStartM": 1400.0, "SnowBlendM": 250.0,
              "ATint": unreal.LinearColor(0.55, 0.8, 0.36, 1), "BTint": unreal.LinearColor(0.6, 0.7, 0.5, 1),
              "RTint": unreal.LinearColor(0.75, 0.75, 0.75, 1), "FarColor": unreal.LinearColor(0.02, 0.045, 0.03, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02", "S": "snow_02"})
    # Stelvio (60.6): the Alps ground with the snow line at 2 100 m instead of 1 400 m — the pass climbs from
    # 910 m to 2 751 m, so the Alps line painted a third of the way up and everything above it white. Only the
    # snow line differs: any other value here would mix a second change into the comparison
    instance("MI_Ground_Stelvio",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "STileM": 6.0, "BAmount": 0.45, "RockSlope": 0.78, "FarAmount": 0.8,
              "SnowStartM": 2100.0, "SnowBlendM": 300.0,
              "ATint": unreal.LinearColor(0.55, 0.8, 0.36, 1), "BTint": unreal.LinearColor(0.6, 0.7, 0.5, 1),
              "RTint": unreal.LinearColor(0.75, 0.75, 0.75, 1), "FarColor": unreal.LinearColor(0.02, 0.045, 0.03, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02", "S": "snow_02"})
    # Sella (71.1): the ring's passes sit at 1 850 m (Campolongo), 2 088 m (Gardena), 2 197 m (Pordoi) and
    # 2 205 m (Sella). With the snow line at 2 000 m the Campolongo keeps its meadow, the three higher passes
    # carry snow on their tops and everything above them is white — the Dolomite look the passes have in
    # summer. As with Stelvio only the line differs, so the two worlds stay comparable
    instance("MI_Ground_Sella",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "STileM": 6.0, "BAmount": 0.45, "RockSlope": 0.78, "FarAmount": 0.8,
              "SnowStartM": 2000.0, "SnowBlendM": 300.0,
              "ATint": unreal.LinearColor(0.55, 0.8, 0.36, 1), "BTint": unreal.LinearColor(0.6, 0.7, 0.5, 1),
              "RTint": unreal.LinearColor(0.75, 0.75, 0.75, 1), "FarColor": unreal.LinearColor(0.02, 0.045, 0.03, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02", "S": "snow_02"})
    # Coast: dry grass and rock, pale limestone on the cliffs, sand up to 1.5 m above sea level (Z = 0)
    instance("MI_Ground_Coast",
             {"ATileM": 3.0, "BTileM": 6.0, "RTileM": 8.0, "STileM": 4.0, "BAmount": 0.45, "RockSlope": 0.8, "FarAmount": 0.5,
              "SnowStartM": 1.5, "SnowBlendM": 1.0, "SnowSign": -1.0,
              "ATint": unreal.LinearColor(0.54, 0.66, 0.34, 1), "BTint": unreal.LinearColor(0.85, 0.82, 0.72, 1),
              "RTint": unreal.LinearColor(1.15, 1.1, 1.0, 1), "FarColor": unreal.LinearColor(0.05, 0.06, 0.03, 1)},
             {"A": "leafy_grass", "B": "aerial_grass_rock", "R": "rocky_terrain_02", "S": "coast_sand_01"})
    # Desert: pale yellow sand, orange sandstone slabs between, red rock on the slopes, the distance in
    # dusty sand (23.3) so it merges into the haze at the horizon
    instance("MI_Ground_Desert",
             {"ATileM": 5.0, "BTileM": 8.0, "RTileM": 8.0, "BAmount": 0.5, "RockSlope": 0.72, "FarAmount": 0.6,
              "ATint": unreal.LinearColor(1.05, 0.94, 0.72, 1), "BTint": unreal.LinearColor(0.98, 0.72, 0.44, 1),
              "RTint": unreal.LinearColor(1.0, 0.82, 0.6, 1), "FarColor": unreal.LinearColor(0.22, 0.15, 0.08, 1)},
             {"A": "coast_sand_01", "B": "mossy_sandstone", "R": "rocky_terrain_02"})
    # City: pavement slabs, lawn patches between
    instance("MI_Ground_City",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "BAmount": 0.25, "RockSlope": 0.75},
             {"A": "concrete_pavement", "B": "leafy_grass", "R": "aerial_grass_rock"})
    # Ice: packed snow, blue-grey rock, snow cover everywhere (SnowStartM 0)
    instance("MI_Ground_Ice",
             {"ATileM": 4.0, "BTileM": 6.0, "RTileM": 8.0, "STileM": 5.0, "BAmount": 0.3, "RockSlope": 0.7, "FarAmount": 0.7,
              "SnowStartM": 0.0, "SnowBlendM": 200.0,
              "ATint": unreal.LinearColor(0.86, 0.93, 1.0, 1), "BTint": unreal.LinearColor(0.6, 0.7, 0.82, 1),
              "RTint": unreal.LinearColor(0.55, 0.62, 0.72, 1), "FarColor": unreal.LinearColor(0.35, 0.45, 0.6, 1)},
             {"A": "coast_sand_01", "B": "rocky_terrain_02", "R": "aerial_grass_rock", "S": "snow_02"})
    # Neon: dark wet asphalt and concrete with a violet cast
    instance("MI_Ground_Neon",
             {"ATileM": 3.0, "BTileM": 5.0, "RTileM": 8.0, "BAmount": 0.55, "RockSlope": 0.75, "FarAmount": 1.0,
              "ATint": unreal.LinearColor(0.55, 0.5, 0.7, 1), "BTint": unreal.LinearColor(0.14, 0.15, 0.22, 1),
              "RTint": unreal.LinearColor(0.35, 0.32, 0.45, 1), "FarColor": unreal.LinearColor(0.02, 0.01, 0.04, 1)},
             {"A": "concrete_pavement", "B": "asphalt_02", "R": "rocky_terrain_02"})
    # Villages: meadow green with ploughed red-brown fields between, pale rock on the slopes
    instance("MI_Ground_Villages",
             {"ATileM": 4.0, "BTileM": 9.0, "RTileM": 8.0, "BAmount": 0.55, "RockSlope": 0.75, "FarAmount": 0.6,
              "ATint": unreal.LinearColor(0.42, 0.74, 0.28, 1), "BTint": unreal.LinearColor(0.72, 0.5, 0.36, 1),
              "RTint": unreal.LinearColor(0.85, 0.82, 0.74, 1), "FarColor": unreal.LinearColor(0.06, 0.09, 0.04, 1)},
             {"A": "leafy_grass", "B": "red_laterite_soil_stones", "R": "rocky_terrain_02"})


def wet_lerp(mat, wet, dry, damp, x, y, dry_output=""):
    """dry -> wet: A is the dry share, B the wet one, alpha the wetness from MPC_Weather."""
    lerp = node(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    if isinstance(dry, float):
        dry = node(mat, unreal.MaterialExpressionConstant, x - 200, y, r=dry)
    link(dry, lerp, "A", dry_output)
    if isinstance(damp, float):
        damp = node(mat, unreal.MaterialExpressionConstant, x - 200, y + 100, r=damp)
    link(damp, lerp, "B")
    link(wet, lerp, "Alpha")
    return lerp


# 98.9: the outer edge of a shoulder ribbon (the cube's top face, UV 0..1 across its width). Edge is the distance
# to the nearer long side in metres; the outer Wobble·Noise metres are cut away and the next FadeM metres fade in,
# so the border to the landscape wanders and dissolves instead of running as a ruled line. The side faces go
# (Up < 0.5): they are the 7 cm step between the ribbon and the ground beside it, and its shadow line.
SHOULDER_EDGE = """
float edge = min(Across, 1.0 - Across) * WidthM;
float m = saturate((edge - Wobble * Noise) / max(FadeM, 0.01));
return Up < 0.5 ? 0.0 : m;
"""


def shoulder_edge(mat, x, y):
    """98.9: opacity 0..1 of a shoulder ribbon's top face, fading out over its outer metre (SHOULDER_EDGE).
    ShoulderWidthM is the ribbon's full width; C++ sets it (AWLRoad::ShoulderMaterial)."""
    custom = node(mat, unreal.MaterialExpressionCustom, x, y, code=SHOULDER_EDGE,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="ShoulderEdge")
    _custom_inputs(custom, ["Across", "WidthM", "Wobble", "FadeM", "Noise", "Up"])
    link(mask(mat, node(mat, unreal.MaterialExpressionTextureCoordinate, x - 400, y), "g", x - 250, y), custom, "Across")
    link(scalar(mat, "ShoulderWidthM", 11.0, x - 250, y + 100), custom, "WidthM")
    link(scalar(mat, "EdgeWobbleM", 0.6, x - 250, y + 200), custom, "Wobble")
    link(scalar(mat, "EdgeFadeM", 0.8, x - 250, y + 300), custom, "FadeM")
    # About 4 m from one bulge to the next along the road: shorter reads as fringe, longer as a wavy ruler line
    noise = node(mat, unreal.MaterialExpressionNoise, x - 250, y + 400, scale=0.0025, levels=2,
                 output_min=0.0, output_max=1.0, quality=1)
    link(node(mat, unreal.MaterialExpressionWorldPosition, x - 450, y + 400), noise, "Position")
    link(noise, custom, "Noise")
    link(mask(mat, node(mat, unreal.MaterialExpressionVertexNormalWS, x - 450, y + 550), "b", x - 250, y + 550),
         custom, "Up")
    return custom


def surface_material(name, asset_id, tile_m, tint_value, season=False, snow_tile_m=None, mesh_uv=False, triplanar=False,
                     blend=None, rvt=True, edge_fade=False):
    """Road surface from a Poly Haven texture, projected from above in world coordinates unless mesh_uv or triplanar
    say otherwise (below); Tint colors it (TintedRoadMaterial).
    Rain via MPC_Weather: darker color and smoother roughness so light reflects on the road.
    tint_value is a grey level or an (r, g, b) tuple, e.g. to give a grass texture its green.
    season=True snows it in with MPC_Season like the ground (ground_material): a verge that stays green while the
    field beside it is white looks broken. snow_tile_m is the STileM of that ground, so both snow patterns repeat
    at the same size; default is the material's own tile.
    mesh_uv=True keeps the mesh's own UV0 instead of projecting from above: for props whose unwrap already laid the
    texture out (wooden stacks, fences), where a projection from above smears the vertical faces. tile_m is then
    unused and may be passed as None — the plank size lives in the mesh's unwrap.
    triplanar=True projects along the face's own plane (triplanar_uv) instead of from above: for stone walls, whose
    faces stand vertical.
    blend=(asset_id, tile_m, (r, g, b)) mixes a second texture in by world-space noise patches of ~50 m, and
    a slower noise varies the brightness: one texture tiled over kilometres of road repeats visibly (91.1).
    Only for the projection from above.
    edge_fade=True makes it a shoulder: masked, its outer edge dissolves into the landscape (98.9, shoulder_edge)."""
    mat = new_material(name)
    edge = None
    if edge_fade:
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        edge = shoulder_edge(mat, -300, 1700)
        # DitherTemporalAA is an engine material function, not an expression: the temporal upscaler averages
        # the dithered pixels into a soft edge instead of a hard clip line
        dither = node(mat, unreal.MaterialExpressionMaterialFunctionCall, 0, 1700)
        dither.set_editor_property("material_function", unreal.load_asset(
            "/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA"))
        if not mel.connect_material_expressions(edge, "", dither, "Alpha Threshold"):
            raise RuntimeError("WL %s: DitherTemporalAA has no input 'Alpha Threshold'" % name)
        if not mel.connect_material_property(dither, "Result", MP.MP_OPACITY_MASK):
            raise RuntimeError("WL %s: DitherTemporalAA has no output 'Result'" % name)
    if mesh_uv:
        uv = None
    elif triplanar:
        uv = triplanar_uv(mat, "TileM", tile_m, -600, 0)
    else:
        uv = world_uv(mat, "TileM", tile_m, -600, 0)
    color = texture(mat, "Color", ph(asset_id, "diff"), uv, -300, 0)
    normal = texture(mat, "Normal", ph(asset_id, "nor_gl"), uv, -300, 400, "normal")
    arm = texture(mat, "ARM", ph(asset_id, "arm"), uv, -300, 700, "linear")
    if blend:
        color, normal, arm = blend_layer(mat, color, normal, arm, *blend)
    tint_rgb = tint_value if isinstance(tint_value, (tuple, list)) else (tint_value,) * 3
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -300, 250, parameter_name="Tint",
                default_value=unreal.LinearColor(*tint_rgb, 1))
    wet = node(mat, unreal.MaterialExpressionCollectionParameter, -600, 950,
               parameter_name="Wet", collection=weather_collection())
    lit = op(mat, unreal.MaterialExpressionMultiply, color, tint, 0, 0)
    if season:
        snow = node(mat, unreal.MaterialExpressionCollectionParameter, -600, 1200,
                    parameter_name="Snow", collection=season_collection())
        snow_uv = uv if snow_tile_m is None else world_uv(mat, "SnowTileM", snow_tile_m, -600, 1300)
        snowy = op(mat, unreal.MaterialExpressionLinearInterpolate, lit,
                   texture(mat, "Snow", ph("snow_02", "diff"), snow_uv, -300, 1200), 200, 200)
        link(snow, snowy, "Alpha")
        lit = snowy
    lit_wet = op(mat, unreal.MaterialExpressionMultiply, lit, wet_lerp(mat, wet, 1.0, 0.7, 200, 100), 200, 0)
    mel.connect_material_property(lit_wet, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(normal, "", MP.MP_NORMAL)
    # dry roughness is the G channel of the ARM texture, wet it becomes smooth. Masked, not taken as the "G"
    # output: after a blend (91.1) arm is a Lerp, which has no named channel outputs
    rough = wet_lerp(mat, wet, mask(mat, arm, "g", -200, 750), 0.15, -100, 750)
    if season:
        # packed snow is not glossy: keep it rough even in the rain
        rough = op(mat, unreal.MaterialExpressionLinearInterpolate, rough,
                   node(mat, unreal.MaterialExpressionConstant, 0, 850, r=0.85), 300, 850)
        link(snow, rough, "Alpha")
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    mel.connect_material_property(mask(mat, arm, "r", -200, 900), "", MP.MP_AMBIENT_OCCLUSION)
    # 94.3: kerb and road edge for the props beside them (the verge stones, the kerb row, benches on the slabs).
    # Walls and fence planks do not write: their top surface would end up in the texture instead of the ground
    # under them. They read it themselves, so their lowest band melts into the verge they stand on.
    if rvt:
        rvt_output(mat, lit_wet,
                   world_z(mat, node(mat, unreal.MaterialExpressionWorldPosition, 600, 1400), 800, 1400),
                   opacity=edge)
    else:
        prop_ground_blend(mat)
    finish(mat)


def blend_layer(mat, color, normal, arm, asset_id, tile_m, gain):
    """91.1: second texture B over the first in world-space patches, plus large-scale brightness variation.
    Same mask recipe as ground_material: noise 0..1 minus (1 - BlendAmount), sharpened by 6 around 0.5, so the
    patches have a soft but short edge instead of a 50 m gradient. B gets its own tile size, so the two repeats
    never line up. gain (r, g, b) matches B's color to A before the shared tint."""
    uv = world_uv(mat, "BlendTileM", tile_m, -1600, 1500)
    b_color = op(mat, unreal.MaterialExpressionMultiply,
                 texture(mat, "BlendColor", ph(asset_id, "diff"), uv, -1300, 1500),
                 node(mat, unreal.MaterialExpressionVectorParameter, -1300, 1750, parameter_name="BlendGain",
                      default_value=unreal.LinearColor(*gain, 1)), -1100, 1500)
    b_normal = texture(mat, "BlendNormal", ph(asset_id, "nor_gl"), uv, -1300, 1900, "normal")
    b_arm = texture(mat, "BlendARM", ph(asset_id, "arm"), uv, -1300, 2200, "linear")

    wp = node(mat, unreal.MaterialExpressionWorldPosition, -1600, 2500)
    noise = node(mat, unreal.MaterialExpressionNoise, -1400, 2500, scale=0.0002, levels=3,
                 output_min=0.0, output_max=1.0, quality=1)
    link(wp, noise, "Position")
    inv = node(mat, unreal.MaterialExpressionOneMinus, -1400, 2700)
    link(scalar(mat, "BlendAmount", 0.4, -1600, 2700), inv)
    sharp = node(mat, unreal.MaterialExpressionMultiply, -1100, 2500, const_b=6.0)
    link(op(mat, unreal.MaterialExpressionSubtract, noise, inv, -1250, 2500), sharp, "A")
    biased = node(mat, unreal.MaterialExpressionAdd, -950, 2500, const_b=0.5)
    link(sharp, biased, "A")
    mix = node(mat, unreal.MaterialExpressionSaturate, -800, 2500)
    link(biased, mix)

    def lerp(a, b, y):
        n = op(mat, unreal.MaterialExpressionLinearInterpolate, a, b, -700, y)
        link(mix, n, "Alpha")
        return n

    # Brightness over a few hundred metres, the same range as the ground's macro noise
    macro = node(mat, unreal.MaterialExpressionNoise, -1400, 2900, scale=0.00006, levels=3,
                 output_min=0.85, output_max=1.12, quality=1)
    link(wp, macro, "Position")
    return (op(mat, unreal.MaterialExpressionMultiply, lerp(color, b_color, 1500), macro, -550, 1500),
            lerp(normal, b_normal, 1900), lerp(arm, b_arm, 2200))


# 91.4 road paint drawn in the UV square of the cube's top face (0..1): Shape 0 is a give-way triangle (apex at
# V = 0, base along V = 1), Shape 1 a bicycle pictogram (wheels, frame, saddle, bar) from line distances
ROAD_PAINT = """
float2 p = UV;
if (Up < 0.5)
{
    return 0.0; // only the top face: the 4 mm sides would show the pattern smeared into thin dashes
}
if (Shape < 0.5)
{
    return p.y >= abs(p.x * 2.0 - 1.0) ? 1.0 : 0.0;
}
float2 rear = float2(0.22, 0.62), front = float2(0.78, 0.62), crank = float2(0.47, 0.62);
float2 seat = float2(0.40, 0.33), head = float2(0.70, 0.35);
float d = min(abs(length(p - rear) - 0.18), abs(length(p - front) - 0.18));
float2 a[8] = { rear, crank, seat, rear, head, crank, float2(0.33, 0.30), head };
float2 b[8] = { crank, seat, head, seat, front, head, float2(0.47, 0.30), float2(0.65, 0.24) };
for (int i = 0; i < 8; i++)
{
    float2 ab = b[i] - a[i];
    float t = saturate(dot(p - a[i], ab) / dot(ab, ab));
    d = min(d, length(p - a[i] - ab * t));
}
return d < 0.028 ? 1.0 : 0.0;
"""


def road_paint_material():
    """91.4 white road paint for markings laid on the asphalt as thin cubes: masked, the shape comes from the
    cube's UV (ROAD_PAINT), so one material with a Shape parameter covers give-way teeth and bike pictograms.
    Colour and roughness like the painted lines (ColorMaterial 0.8, 0.6)."""
    mat = new_material("M_RoadPaint", fresh=True)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("opacity_mask_clip_value", 0.5)
    custom = node(mat, unreal.MaterialExpressionCustom, -400, 200, code=ROAD_PAINT,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="RoadPaint")
    _custom_inputs(custom, ["UV", "Shape", "Up"])
    link(node(mat, unreal.MaterialExpressionTextureCoordinate, -700, 200), custom, "UV")
    link(scalar(mat, "Shape", 0.0, -700, 350), custom, "Shape")
    link(mask(mat, node(mat, unreal.MaterialExpressionVertexNormalWS, -900, 500), "b", -700, 500), custom, "Up")
    mel.connect_material_property(custom, "", MP.MP_OPACITY_MASK)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant3Vector, -400, 0,
                                       constant=unreal.LinearColor(0.8, 0.8, 0.8, 1)), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -400, 100, r=0.6), "", MP.MP_ROUGHNESS)
    finish(mat)


# 16 deep-water waves (3 m down to 0.15 m, directions at the golden angle), normals analytically from the slope.
# Fewer waves in octave steps produced visible bands from the largest wave.
# Waves smaller than a pixel are faded out by fwidth, otherwise the surface shimmers in the distance.
# Foam: in shallow spots (depth to the bottom from SceneDepthWithoutWater), broken up by the wave pattern.
WATER_WAVES = """
float2 p = World / 100.0 - Flow * Time;
float2 fw = fwidth(p);
float footprint = max(fw.x, fw.y);
float2 slope = 0;
float crest = 0;
for (int i = 0; i < 16; i++)
{
    float angle = i * 2.39996;
    float2 dir = float2(cos(angle), sin(angle));
    float k = 6.2832 / (Scale * exp2(1.6 - i * 0.29));
    float fade = saturate(1.0 - footprint * k * 0.6);
    float phase = k * dot(dir, p) - sqrt(9.81 * k) * Time + i * 1.7;
    slope += 0.05 * cos(phase) * dir * fade;
    crest += sin(phase) * fade;
}
float3 n = normalize(float3(-slope * Strength, 1.0));
float shore = saturate(1.0 - Depth / (FoamDepthM * 100.0));
return float4(n, saturate(shore * (0.7 + 0.15 * crest)));
"""


def track_material():
    """23.9 tire tracks on soft ground: one dark translucent band. Its opacity comes from per-instance
    custom data 0, which AWLBike writes every frame from WLTracks::Fade, so a whole trail of segments is
    a single instanced draw call."""
    mat = new_material("M_Track", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="Tint",
                                       default_value=unreal.LinearColor(0.09, 0.075, 0.06, 1)), "", MP.MP_EMISSIVE_COLOR)
    fade = node(mat, unreal.MaterialExpressionPerInstanceCustomData, -500, 200, data_index=0, const_default_value=1.0)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, fade,
                                     scalar(mat, "Opacity", 0.6, -500, 350), -300, 250), "", MP.MP_OPACITY)
    return finish(mat)


def water_material():
    mat = new_material("M_Water", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    mat.set_editor_property("tangent_space_normal", False)  # the wave normal is computed in world coordinates
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -1400, 0)
    xy = mask(mat, wp, "rg", -1250, 0)
    time = node(mat, unreal.MaterialExpressionTime, -1250, 100)
    flow = node(mat, unreal.MaterialExpressionVectorParameter, -1400, 200, parameter_name="Flow",
                default_value=unreal.LinearColor(0, 0, 0, 0))  # m/s, drift in a fixed world direction (wind on lake/sea)
    flow_xy = mask(mat, flow, "rg", -1250, 200)
    under = node(mat, unreal.MaterialExpressionSceneDepthWithoutWater, -1400, 350)
    surface = node(mat, unreal.MaterialExpressionPixelDepth, -1400, 450)
    depth = op(mat, unreal.MaterialExpressionSubtract, under, surface, -1250, 350)

    custom = node(mat, unreal.MaterialExpressionCustom, -900, 0, code=WATER_WAVES,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT4, description="WaterWaves")
    names = ("World", "Time", "Flow", "Depth", "Scale", "Strength", "FoamDepthM")
    inputs = []
    for name in names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(xy, custom, "World")
    link(time, custom, "Time")
    link(flow_xy, custom, "Flow")
    link(depth, custom, "Depth")
    link(scalar(mat, "WaveScale", 1.0, -1250, 550), custom, "Scale")       # wavelength x
    link(scalar(mat, "WaveStrength", 1.0, -1250, 650), custom, "Strength")  # steepness x
    link(scalar(mat, "FoamDepthM", 0.5, -1250, 750), custom, "FoamDepthM")

    mel.connect_material_property(mask(mat, custom, "rgb", -600, 0), "", MP.MP_NORMAL)
    foam = mask(mat, custom, "a", -600, 200)
    foam_color = node(mat, unreal.MaterialExpressionVectorParameter, -600, 300, parameter_name="FoamColor",
                      default_value=unreal.LinearColor(0.75, 0.78, 0.78, 1))
    # With Single Layer Water, opacity is the share of the surface above the water: 0 = clear water, 1 = foam
    mel.connect_material_property(foam_color, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(foam, "", MP.MP_OPACITY)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -400, 500, r=1.33), "", MP.MP_REFRACTION)
    rough = node(mat, unreal.MaterialExpressionLinearInterpolate, -400, 400, const_a=0.04, const_b=0.7)
    link(foam, rough, "Alpha")
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)

    # Color and turbidity per meter of water depth: scattering tints, absorption swallows red first
    out = node(mat, unreal.MaterialExpressionSingleLayerWaterMaterialOutput, -200, 600)
    link(node(mat, unreal.MaterialExpressionVectorParameter, -400, 600, parameter_name="Scattering",
              default_value=unreal.LinearColor(0.02, 0.06, 0.06, 1)), out, "ScatteringCoefficients")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -400, 750, parameter_name="Absorption",
              default_value=unreal.LinearColor(0.6, 0.15, 0.1, 1)), out, "AbsorptionCoefficients")
    finish(mat, (unreal.MaterialUsage.MATUSAGE_SPLINE_MESH,))


def ice_material(name="M_Ice", tile_m=14.0, tint=(0.55, 0.75, 1.0), roughness=0.08, fresh=True):
    """Frozen lake surface for the Ice world: pale blue, glossy, snow texture for cracks and drift.
    23.4: the same look covers the roadway as M_Trail_Ice — finer tiling, since the rider sees it up close;
    its cracks come as geometry (WLRoad.cpp) and stay crisp on the flat ice."""
    mat = new_material(name, fresh=fresh)
    uv = world_uv(mat, "TileM", tile_m, -600, 0)
    color = texture(mat, "Color", ph("snow_02", "diff"), uv, -300, 0)
    tint_node = node(mat, unreal.MaterialExpressionVectorParameter, -300, 250, parameter_name="Tint",
                     default_value=unreal.LinearColor(*tint, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color, tint_node, 0, 0), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(texture(mat, "Normal", ph("snow_02", "nor_gl"), uv, -300, 400, "normal"), "", MP.MP_NORMAL)
    mel.connect_material_property(scalar(mat, "Roughness", roughness, -300, 650), "", MP.MP_ROUGHNESS)
    return finish(mat)


def trail_ice_material():
    return ice_material("M_Trail_Ice", 5.0, (0.62, 0.8, 1.0), 0.12, fresh=False)


def ad_material():
    """Wattlands board: one shared texture on base colour and as a weak emissive so it reads at night."""
    if not assets.does_asset_exist("/Game/Ads/wattlands_ad"):
        unreal.log_error("WL M_Ad needs /Game/Ads/wattlands_ad: run Scripts/make_ads.py, then import_assets.py")
        return None
    mat = new_material("M_Ad", fresh=True)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -700, 0)
    tex = texture(mat, "Ad", "/Game/Ads/wattlands_ad", uv, -500, 0)
    mel.connect_material_property(tex, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tex,
        scalar(mat, "Glow", 0.45, -500, 220), -250, 120), "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.55, -500, 330), "", MP.MP_ROUGHNESS)
    return finish(mat)


# 96.3: the card is the engine cube scaled to 0.02 x 0.62 x 0.44 m (AWLRoad::AddBox), its thin axis X towards the
# road. The UV comes from the local position, not the cube's own UVs, so which face shows the tile and which
# way up is fixed here: on either broad face (x = +-50) u runs to the viewer's right (UE: -Y seen from +X, +Y
# seen from -X) and v downwards, so the print reads upright and unmirrored from the road and from behind.
# The thin edges smear the border colour
PLACARD_UV = """
float2 uv = float2(0.5 - sign(Local.x + 1e-3) * Local.y / 100.0, 0.5 - Local.z / 100.0);
return (saturate(uv) + float2(TileX, TileY)) * 0.25;
"""


def placard_material():
    """96.3: the spectators' cards, one 4 x 4 atlas (make_placards.py); the game makes one instance per tile and
    picks the tile with TileX/TileY (0..3)."""
    if not assets.does_asset_exist("/Game/Ads/placards"):
        unreal.log_error("WL M_Placard needs /Game/Ads/placards: run Scripts/make_placards.py, then import_assets.py")
        return None
    mat = new_material("M_Placard", fresh=True)
    local = node(mat, unreal.MaterialExpressionLocalPosition, -1100, 0)
    custom = node(mat, unreal.MaterialExpressionCustom, -800, 0, code=PLACARD_UV,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT2, description="PlacardUV")
    inputs = []
    for name in ("Local", "TileX", "TileY"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(local, custom, "Local")
    link(scalar(mat, "TileX", 0.0, -1100, 150), custom, "TileX")
    link(scalar(mat, "TileY", 0.0, -1100, 250), custom, "TileY")
    tex = texture(mat, "Placards", "/Game/Ads/placards", custom, -500, 0)
    mel.connect_material_property(tex, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tex,
        scalar(mat, "Glow", 0.25, -500, 220), -250, 120), "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.7, -500, 330), "", MP.MP_ROUGHNESS)
    return finish(mat)


def neon_material():
    """Signs and arches in the Neon world: unlit colour with a glow multiplier, tint per material instance."""
    mat = new_material("M_Neon", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="Tint",
                default_value=unreal.LinearColor(0.1, 0.9, 1.0, 1))
    lit = op(mat, unreal.MaterialExpressionMultiply, tint, scalar(mat, "Glow", 6.0, -500, 200), -300, 100)
    mel.connect_material_property(tint, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


# Windows per 3 x 3 m wall tile, 1 x 1.5 m in size, not on roof and floor (for plaster houses without a facade photo)
WINDOWS = """
float3 p = (Local / 100.0 + 0.5) * Size;
float2 uv = abs(Normal.x) > 0.5 ? p.yz : p.xz;
float2 cell = abs(frac(uv / 3.0) - 0.5);
return step(cell.x, 0.17) * step(cell.y, 0.25) * step(abs(Normal.z), 0.5);
"""

FACADE_UV = """
float3 p = (Local / 100.0 + 0.5) * Size;
float2 uv = abs(Normal.z) > 0.5 ? p.xy : (abs(Normal.x) > 0.5 ? p.yz : p.xz);
return float2(uv.x, -uv.y) / TileM;
"""

# Storeys per texture tile (counted) x 3.2 m: otherwise glass facades turn into stripes.
# The texture is square, TileM applies to both axes.
# Rows per tile from the texture's brightness profile: 10, 24, 8, 6, 6, 6.
FACADE_TILE_M = {"Facade001": 32.0, "Facade005": 76.8, "Facade006": 25.6}


def scalar_collection(name, params):
    """Parameter collection from scalars. C++ writes it every frame, materials read it."""
    path = "/Game/Materials/" + name
    if assets.does_asset_exist(path):
        return unreal.load_asset(path)
    mpc = tools.create_asset(name, "/Game/Materials", unreal.MaterialParameterCollection,
                             unreal.MaterialParameterCollectionFactoryNew())
    entries = []
    for key, value in params.items():
        param = unreal.CollectionScalarParameter()
        param.set_editor_property("parameter_name", key)
        param.set_editor_property("default_value", value)
        entries.append(param)
    mpc.set_editor_property("scalar_parameters", entries)
    assets.save_loaded_asset(mpc)
    return mpc


def rvt_collection():
    """94.3: Blend 0/1 switches the ground blend of all props. A map without landscape (the station deck) has
    no runtime virtual texture volumes, the samples fall back to black and a height of 0 — C++ turns it off
    there in AWLRoad::Build."""
    return scalar_collection("MPC_RVT", {"Blend": 1.0})


def night_collection():
    """Night level 0 (day) to 1 (night): window light and street lamps."""
    return scalar_collection("MPC_Night", {"Night": 0.0})


def weather_collection():
    """Wetness 0 (dry) to 1 (rain): roughness and color of the road surface."""
    return scalar_collection("MPC_Weather", {"Wet": 0.0})


def season_collection():
    """Season: `Leaf` 0..1 tints foliage autumnal, `Snow` 0..1 lays snow over everything."""
    return scalar_collection("MPC_Season", {"Leaf": 0.0, "Snow": 0.0})


def season_tint(mat, x, y):
    """Color factor for foliage and ground: first autumnal, then desaturated for winter."""
    leaf = node(mat, unreal.MaterialExpressionCollectionParameter, x - 400, y,
                parameter_name="Leaf", collection=season_collection())
    snow = node(mat, unreal.MaterialExpressionCollectionParameter, x - 400, y + 150,
                parameter_name="Snow", collection=season_collection())
    autumn = node(mat, unreal.MaterialExpressionLinearInterpolate, x - 150, y)
    link(node(mat, unreal.MaterialExpressionConstant3Vector, x - 350, y,
              constant=unreal.LinearColor(1, 1, 1, 1)), autumn, "A")
    link(node(mat, unreal.MaterialExpressionConstant3Vector, x - 350, y + 100,
              constant=unreal.LinearColor(1.0, 0.58, 0.24, 1)), autumn, "B")
    link(leaf, autumn, "Alpha")
    winter = node(mat, unreal.MaterialExpressionLinearInterpolate, x, y + 75)
    link(autumn, winter, "A")
    link(node(mat, unreal.MaterialExpressionConstant3Vector, x - 200, y + 200,
              constant=unreal.LinearColor(0.62, 0.63, 0.66, 1)), winter, "B")
    link(snow, winter, "Alpha")
    return winter


def lamp_material():
    """Lamp bulb: glows at night (MPC_Night); base color comes from the texture as with the glTF materials."""
    mat = new_material("M_BulbGlow", fresh=True)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    color = texture(mat, "BaseColorTexture", "/Engine/EngineResources/WhiteSquareTexture", uv, -700, 0)
    mel.connect_material_property(color, "", MP.MP_BASE_COLOR)
    night = node(mat, unreal.MaterialExpressionCollectionParameter, -700, 300,
                 parameter_name="Night", collection=night_collection())
    glow = scalar(mat, "EmissiveGlow", 25.0, -700, 450)
    lit = op(mat, unreal.MaterialExpressionMultiply, color, glow, -450, 350)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, night, -300, 350)
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 600, r=0.4), "", MP.MP_ROUGHNESS)
    return finish(mat)


def facade_material():
    """Cube (1 m) as a building: UV from local position times instance size (custom data 0..2 from AWLRoad)."""
    mat = new_material("M_Facade")
    local = node(mat, unreal.MaterialExpressionLocalPosition, -1300, 0)
    normal = node(mat, unreal.MaterialExpressionVertexNormalWS, -1300, 150)
    scaled = node(mat, unreal.MaterialExpressionTransform, -1100, 150,
                  transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                  transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    link(normal, scaled)
    # Into instance space like LocalPosition (Local would be the whole component: houses rotated by 90° would get
    # stretched walls). The transform divides by the instance scale; without normalizing, the normal of a
    # 20 m house is 0.05 long and the wall and roof test (> 0.5) fails.
    to_local = node(mat, unreal.MaterialExpressionNormalize, -950, 150)
    link(scaled, to_local)
    size = [node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1300, 300 + i * 120,
                 data_index=i, const_default_value=10.0) for i in range(3)]
    xy = op(mat, unreal.MaterialExpressionAppendVector, size[0], size[1], -1100, 300)
    xyz = op(mat, unreal.MaterialExpressionAppendVector, xy, size[2], -950, 300)
    tile = scalar(mat, "TileM", 13.0, -1100, 600)

    custom = node(mat, unreal.MaterialExpressionCustom, -800, 0, code=FACADE_UV,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT2, description="FacadeUV")
    inputs = []
    for name in ("Local", "Normal", "Size", "TileM"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(local, custom, "Local")
    link(to_local, custom, "Normal")
    link(xyz, custom, "Size")
    link(tile, custom, "TileM")
    windows = node(mat, unreal.MaterialExpressionCustom, -800, 1400, code=WINDOWS,
                   output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Windows")
    windows.set_editor_property("inputs", inputs[:3])
    link(local, windows, "Local")
    link(to_local, windows, "Normal")
    link(xyz, windows, "Size")

    white = "/Engine/EngineResources/WhiteSquareTexture"
    color = op(mat, unreal.MaterialExpressionMultiply, texture(mat, "Color", white, custom, -500, 0),
               node(mat, unreal.MaterialExpressionVectorParameter, -500, 150, parameter_name="Tint",
                    default_value=unreal.LinearColor(1, 1, 1, 1)), -350, 0)
    nrm = texture(mat, "Normal", "/Engine/EngineMaterials/FlatNormal", custom, -500, 300, "normal")
    rough = texture(mat, "Roughness", WHITE_LINEAR, custom, -500, 600, "linear")
    metal = texture(mat, "Metalness", WHITE_LINEAR, custom, -500, 900, "linear")

    # Roof: normal points up -> plain roof surface; RoofAmount 0 = texture on top too (stone blocks)
    up = mask(mat, to_local, "b", -800, 500)
    roof_mask = node(mat, unreal.MaterialExpressionSaturate, -650, 500)
    link(op(mat, unreal.MaterialExpressionMultiply, up, scalar(mat, "RoofAmount", 1.0, -950, 600), -750, 550), roof_mask)
    roof = node(mat, unreal.MaterialExpressionVectorParameter, -500, 1200, parameter_name="RoofColor",
                default_value=unreal.LinearColor(0.12, 0.12, 0.12, 1))
    base = node(mat, unreal.MaterialExpressionLinearInterpolate, -200, 0)
    link(color, base, "A")
    link(roof, base, "B")
    link(roof_mask, base, "Alpha")
    # WindowAmount 0 = facade photo with its own windows, 1 = shutters in WindowColor
    shutters = node(mat, unreal.MaterialExpressionLinearInterpolate, -50, 0)
    link(base, shutters, "A")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -300, 1500, parameter_name="WindowColor",
              default_value=unreal.LinearColor(0.04, 0.09, 0.16, 1)), shutters, "B")
    link(op(mat, unreal.MaterialExpressionMultiply, windows, scalar(mat, "WindowAmount", 0.0, -650, 1550), -500, 1400), shutters, "Alpha")
    mel.connect_material_property(shutters, "", MP.MP_BASE_COLOR)

    # Roof plain elsewhere too: flat, matte, non-metallic (otherwise the facade would tile there in normal/metal)
    def roofed(value, roof, y):
        n = node(mat, unreal.MaterialExpressionLinearInterpolate, -200, y)
        link(value, n, "A")
        link(roof, n, "B")
        link(roof_mask, n, "Alpha")
        return n
    flat = node(mat, unreal.MaterialExpressionConstant3Vector, -350, 400, constant=unreal.LinearColor(0, 0, 1, 1))
    mel.connect_material_property(roofed(nrm, flat, 300), "", MP.MP_NORMAL)
    rough_r = mask(mat, rough, "r", -350, 600)
    mel.connect_material_property(roofed(rough_r, node(mat, unreal.MaterialExpressionConstant, -350, 700, r=0.9), 600), "", MP.MP_ROUGHNESS)
    metal_scaled = node(mat, unreal.MaterialExpressionMultiply, -350, 900)
    link(metal, metal_scaled, "A", "R")
    link(scalar(mat, "MetalScale", 1.0, -500, 1000), metal_scaled, "B")
    mel.connect_material_property(roofed(metal_scaled, node(mat, unreal.MaterialExpressionConstant, -350, 1000, r=0.0), 900), "", MP.MP_METALLIC)
    # At night the windows glow warm: geometric window test times WindowGlow times MPC_Night
    night = node(mat, unreal.MaterialExpressionCollectionParameter, -500, 1700,
                 parameter_name="Night", collection=night_collection())
    glow = scalar(mat, "WindowGlow", 0.0, -650, 1800)
    warm = node(mat, unreal.MaterialExpressionConstant3Vector, -450, 1900, constant=unreal.LinearColor(1.0, 0.78, 0.45, 1))
    lit = op(mat, unreal.MaterialExpressionMultiply, windows, glow, -450, 1750)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, night, -300, 1750)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, warm, -150, 1750)
    dim = node(mat, unreal.MaterialExpressionMultiply, 0, 1750, const_b=0.5)
    link(lit, dim, "A")
    mel.connect_material_property(dim, "", MP.MP_EMISSIVE_COLOR)
    finish(mat)

    def building(name, params, textures):
        """Instance MI_<name> and cube mesh SM_<name>; the route distributes the meshes."""
        mi_path = "/Game/City/MI_" + name
        mi = unreal.load_asset(mi_path) if assets.does_asset_exist(mi_path) else tools.create_asset(
            "MI_" + name, "/Game/City", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, mat)
        mel.clear_all_material_instance_parameters(mi)  # existing instance: do not leave old values in place
        for key, value in params.items():
            if isinstance(value, unreal.LinearColor):
                mel.set_material_instance_vector_parameter_value(mi, key, value)
            else:
                mel.set_material_instance_scalar_parameter_value(mi, key, value)
        for param, tex_path in textures.items():
            mel.set_material_instance_texture_parameter_value(mi, param, unreal.load_asset(tex_path))
        assets.save_loaded_asset(mi)

        mesh_path = "/Game/City/SM_" + name
        if not assets.does_asset_exist(mesh_path):
            assets.duplicate_asset("/Engine/BasicShapes/Cube", mesh_path)
        mesh = unreal.load_asset(mesh_path)
        mesh.set_material(0, mi)
        assets.save_loaded_asset(mesh)

    # One instance and one cube mesh per facade
    for folder in sorted(registry.get_sub_paths("/Game/AmbientCG", False)):
        name = folder.rsplit("/", 1)[-1]
        textures = {}
        for param, suffix in (("Color", "Color"), ("Normal", "NormalGL"), ("Roughness", "Roughness"), ("Metalness", "Metalness")):
            tex_path = "%s/%s_2K-JPG_%s" % (folder, name, suffix)
            if assets.does_asset_exist(tex_path):
                textures[param] = tex_path
        params = {"TileM": FACADE_TILE_M[name]} if name in FACADE_TILE_M else {}
        params["WindowGlow"] = 1.0
        building(name, params, textures)

    # Coastal village: one light plaster, tinted white or ochre, blue shutters, flat terracotta roof.
    # Roughness stays at the white default (1, matte).
    plaster = "painted_plaster_wall"
    for name, tint in (("Plaster_White", unreal.LinearColor(1.3, 1.27, 1.2, 1)), ("Plaster_Yellow", unreal.LinearColor(1.3, 0.95, 0.55, 1))):
        building(name, {"TileM": 3.0, "WindowAmount": 1.0, "MetalScale": 0.0, "WindowGlow": 1.0, "Tint": tint,
                        "RoofColor": unreal.LinearColor(0.55, 0.3, 0.18, 1)},
                 {"Color": ph(plaster, "diff"), "Normal": ph(plaster, "nor_gl")})
    # 71.1 Dolomites: the plastered houses of the Sella villages — rough white plaster, brown shutters and a
    # grey slate roof instead of the coast's flat terracotta
    building("Plaster_Sella", {"TileM": 3.0, "WindowAmount": 1.0, "MetalScale": 0.0, "WindowGlow": 1.0,
                               "Tint": unreal.LinearColor(1.1, 1.04, 0.94, 1),
                               "WindowColor": unreal.LinearColor(0.24, 0.15, 0.09, 1),
                               "RoofColor": unreal.LinearColor(0.26, 0.25, 0.24, 1)},
             {"Color": ph("plastered_wall_03", "diff"), "Normal": ph("plastered_wall_03", "nor_gl")})
    # Temple ruin in the jungle: mossy sandstone blocks all around, on top too
    building("Stone_Temple", {"TileM": 2.5, "RoofAmount": 0.0, "MetalScale": 0.0, "WindowGlow": 0.0},
             {"Color": ph("mossy_sandstone", "diff"), "Normal": ph("mossy_sandstone", "nor_gl")})


# Vertical streaks on the cube (local ±50, SizeM = width/height in m from AWLRoad): columns of 25 cm, each with
# its own length and fall speed (3-5 m/s), at most 65 % opaque, 6 % between; edges fade out over 1 m and 0.5 m.
WATERFALL = """
float2 p = float2(Local.y / 100.0 + 0.5, Local.z / 100.0 + 0.5) * SizeM;
float col = floor(p.x * 4.0);
float h = frac(sin(col * 12.9898) * 43758.5453);
float v = frac((p.y + Time * (3.0 + 2.0 * h)) / (1.5 + 2.0 * h) + h);
float streak = smoothstep(0.0, 0.3, v) * (1.0 - smoothstep(0.5, 1.0, v));
return 0.65 * (0.1 + 0.9 * streak) * saturate(SizeM.y - p.y) * saturate(min(p.x, SizeM.x - p.x) / 0.5);
"""


def waterfall_material():
    """Falling water on a thin box: translucent, white streaks run downward."""
    mat = new_material("M_Waterfall")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)  # closed box: not two-sided
    custom = node(mat, unreal.MaterialExpressionCustom, -500, 0, code=WATERFALL,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Waterfall")
    inputs = []
    for name in ("Local", "SizeM", "Time"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(node(mat, unreal.MaterialExpressionLocalPosition, -800, 0), custom, "Local")
    link(op(mat, unreal.MaterialExpressionAppendVector, scalar(mat, "WidthM", 7.0, -1000, 100), scalar(mat, "HeightM", 10.0, -1000, 200),
            -800, 100), custom, "SizeM")
    link(node(mat, unreal.MaterialExpressionTime, -800, 250), custom, "Time")
    mel.connect_material_property(custom, "", MP.MP_OPACITY)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant3Vector, -350, 200,
                                       constant=unreal.LinearColor(0.65, 0.72, 0.75, 1)), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 350, r=0.3), "", MP.MP_ROUGHNESS)
    finish(mat)


def rain_material():
    """Raindrops as thin streaks (cube 6 mm x 6 mm x 1 m): unlit, translucent.
    Tint and Opacity are parameters so dust, leaves, insects and spray can share the same base (MIs)."""
    mat = new_material("M_Rain", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="Tint",
                                       default_value=unreal.LinearColor(0.6, 0.66, 0.75, 1)), "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(scalar(mat, "Opacity", 0.45, -500, 200), "", MP.MP_OPACITY)
    return finish(mat)


# 43.6: snow falls in the ice world and glowing stars in neon; the leaf tint (green) belongs to the jungle
# leaf model, which the game no longer drops (82.4). The star tint is above 1 on purpose: M_Rain writes Tint
# into the emissive colour, so it blooms like a light. The snow is a touch blue so that it still reads in
# front of the white ice landscape.
PARTICLES = (("MI_Particle_Dust", (0.55, 0.45, 0.32, 1), 0.35),
             ("MI_Particle_Leaf", (0.3, 0.55, 0.18, 1), 0.95),  # 82.4: kept with the leaf model, unused
             ("MI_Particle_Insect", (0.05, 0.05, 0.05, 1), 0.8),
             ("MI_Particle_Spray", (0.8, 0.85, 0.9, 1), 0.3),
             ("MI_Particle_Snow", (0.78, 0.88, 1.0, 1), 1.0),
             ("MI_Particle_Star", (1.5, 1.9, 2.4, 1), 1.0))


def particle_instances():
    """Color variants of M_Rain for the particles from WLParticles.cpp (dust, insects, spray, snow and
    neon stars); the leaf tint stays with the leaf model that no longer falls."""
    parent = unreal.load_asset("/Game/Materials/M_Rain")
    for name, tint, opacity in PARTICLES:
        path = "/Game/Materials/" + name
        mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, parent)
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*tint))
        mel.set_material_instance_scalar_parameter_value(mi, "Opacity", opacity)
        assets.save_loaded_asset(mi)


# 46.4: the cap, the beanie and the long hair are three shapes in one figure mesh. Each face carries its
# shape's code in the colour attribute (0.25, 0.5, 0.75; everything else 0), and the figure's own code
# arrives as custom data 3 — per instance for the crowd meshes, from the material instance for a skeletal
# twin. A face of a shape the figure does not wear is pushed 10 m below the ground, where it is culled. The
# code is rounded to quarters first so a colour stored as 8 bit still matches. A mesh without a colour
# attribute reads white: 1.0 is no shape's code, and the head code defaults to 1.0 too, so such a mesh
# stays visible whatever the instance says.
SPECTATOR = (
    "float wear = floor(Wear * 4.0 + 0.5) * 0.25;\n"
    "float hide = (wear > 0.01 && abs(wear - HeadWear) > 0.05) ? 1.0 : 0.0;\n"
    "return float3(0, 0, Jump * max(0, sin(Time * 9.0 + Phase * 6.2832)) - 1000.0 * hide);")


def jump_offset(mat):
    """World Position Offset of the spectators: each instance hops to its own phase and height, both from
    its custom data (WLRoadLife.cpp), and hides the head shapes it does not wear. Shared by M_Spectator and
    the street figures' two materials, so a figure dressed in them hops as a whole."""
    custom = node(mat, unreal.MaterialExpressionCustom, -500, 300, code=SPECTATOR,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Jump")
    inputs = []
    for name in ("Phase", "Jump", "Time", "Wear", "HeadWear"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(node(mat, unreal.MaterialExpressionPerInstanceCustomData, -800, 250, data_index=0), custom, "Phase")
    link(node(mat, unreal.MaterialExpressionPerInstanceCustomData, -800, 350, data_index=1), custom, "Jump")
    link(node(mat, unreal.MaterialExpressionTime, -800, 450), custom, "Time")
    link(mask(mat, node(mat, unreal.MaterialExpressionVertexColor, -800, 550), "r", -650, 550), custom, "Wear")
    # A HISM instance reads its own shape from custom data 3; a skeletal twin has no instance payload, and
    # the node falls back to its default input, which the twin sets per material instance (WLRoadLife.cpp)
    per_instance = node(mat, unreal.MaterialExpressionPerInstanceCustomData, -800, 650, data_index=3)
    link(scalar(mat, "HeadWear", 1.0, -1000, 650), per_instance)
    link(per_instance, custom, "HeadWear")
    mel.connect_material_property(custom, "", MP.MP_WORLD_POSITION_OFFSET)


def instance_variation(mat, color, x, y):
    """Brightness jitter per instance (0.85..1.15). A HISM wears one material per slot, so every figure of
    the same figure and pose would otherwise be an exact clone — three identical cheerers in a row in City
    (42.2 review). Custom data 2, not PerInstanceRandom: the animated twin near the rider is a skeletal mesh
    and would read 0 there, i.e. a constant 0.85 and a brightness pop at every swap (46.2 review). The
    default 0.5 gives it exactly 1.0."""
    rand = node(mat, unreal.MaterialExpressionPerInstanceCustomData, x + 200, y + 150, data_index=2,
                const_default_value=0.5)
    lo = node(mat, unreal.MaterialExpressionConstant, x + 200, y + 250, r=0.85)
    hi = node(mat, unreal.MaterialExpressionConstant, x + 380, y + 250, r=1.15)
    mix = node(mat, unreal.MaterialExpressionLinearInterpolate, x + 300, y + 150)
    link(lo, mix, "A")
    link(hi, mix, "B")
    link(rand, mix, "Alpha")
    return op(mat, unreal.MaterialExpressionMultiply, color, mix, x + 480, y)


def spectator_material():
    """Spectators and passers-by: color as a parameter, jump via World Position Offset. Phase and jump height (cm)
    come from each instance's custom data (WLRoadLife.cpp). The baked poses and, if the figure materials are
    missing, the animated twin wear it, so it has to work on skeletal meshes too."""
    mat = new_material("M_Spectator")
    jump_offset(mat)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionVectorParameter, -350, 0, parameter_name="BaseColorFactor",
                                       default_value=unreal.LinearColor(1, 1, 1, 1)), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 150, r=0.8), "", MP.MP_ROUGHNESS)
    # Skeletal usage as well: without it the engine draws the animated twin with its grey default material
    # when M_PersonSkin/M_PersonCloth are missing (46.2, same flag as the figure materials below)
    return finish(mat, USAGES + (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def person_cloth_material():
    """M_PersonCloth: shirt, trousers, shoes, hair and eyes of the street figures — the rider's knit weave
    (normal map and roughness tile on the cylindrical UV0 the figures share with him) on the spectators'
    jump. The colour comes per slot and figure from BaseColorFactor; the rider's dots and print stay out,
    they belong to his kit. Every slot wears one of the two hop materials (skin: M_PersonSkin), because a
    slot on a material without the jump would stay on the ground while the rest hops."""
    mat = new_material("M_PersonCloth")
    jump_offset(mat)
    color = node(mat, unreal.MaterialExpressionVectorParameter, -700, 200, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(0.55, 0.55, 0.55, 1))
    mel.connect_material_property(instance_variation(mat, color, -700, 200), "", MP.MP_BASE_COLOR)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -800, 600)
    tiled = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "WeaveTile", 24.0, -800, 700), -600, 600)
    normal_path, rough_path = rider_tex("T_RiderCloth_N"), rider_tex("T_RiderCloth_R")
    if normal_path:
        mel.connect_material_property(texture(mat, "ClothNormal", normal_path, tiled, -400, 600, "normal"),
                                      "RGB", MP.MP_NORMAL)
    rough = scalar(mat, "RoughnessFactor", 0.7, -200, 900)
    if rough_path:
        rough = op(mat, unreal.MaterialExpressionMultiply,
                   mask(mat, texture(mat, "ClothRoughness", rough_path, tiled, -400, 800, "linear"), "r", -200, 800),
                   rough, 50, 850)
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    # 46.2: the animated twin near the rider is a skeletal mesh; without the flag it falls back to the
    # grey default material while its baked pose shows the cloth
    return finish(mat, USAGES + (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def person_skin_material():
    """M_PersonSkin: skin of the street figures, the rider's pores on the spectators' jump (same rule: every
    slot of a figure carries one of the two hop materials, so the figure hops as a whole)."""
    mat = new_material("M_PersonSkin")
    jump_offset(mat)
    color = node(mat, unreal.MaterialExpressionVectorParameter, -700, 200, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(0.62, 0.38, 0.27, 1))
    mel.connect_material_property(instance_variation(mat, color, -700, 200), "", MP.MP_BASE_COLOR)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -800, 400)
    tiled = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "PoreTile", 60.0, -800, 500), -600, 400)
    pore_path = rider_tex("T_RiderSkin_N")
    if pore_path:
        mel.connect_material_property(texture(mat, "PoreNormal", pore_path, tiled, -400, 400, "normal"),
                                      "RGB", MP.MP_NORMAL)
    mel.connect_material_property(scalar(mat, "RoughnessFactor", 0.55, -400, 650), "", MP.MP_ROUGHNESS)
    # 46.2: same as M_PersonCloth, the animated twin is a skeletal mesh
    return finish(mat, USAGES + (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def person_atlas_material():
    """M_PersonAtlas (87.10): the Sketchfab street figures (make_sketchfab_people.py) keep their own look, a
    texture per slot (BaseColorTexture) or a plain colour (BaseColorFactor), on the same hop and brightness jitter
    as the own figures, so they jump and vary like them. AWLRoad sets both per slot name."""
    mat = new_material("M_PersonAtlas")
    jump_offset(mat)
    tex = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1000, 0, parameter_name="BaseColorTexture",
               texture=unreal.load_asset(WHITE_SQUARE))
    color = node(mat, unreal.MaterialExpressionVectorParameter, -1000, 300, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = op(mat, unreal.MaterialExpressionMultiply, tex, color, -800, 150)
    mel.connect_material_property(instance_variation(mat, mul, -700, 150), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "RoughnessFactor", 0.75, -400, 650), "", MP.MP_ROUGHNESS)
    # The animated twin near the rider is a skeletal mesh, as for M_PersonCloth
    return finish(mat, USAGES + (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def gltf_material():
    """Interchange glTF material as a copy in the project so instancing and Nanite are allowed."""
    path = "/Game/Materials/M_Gltf"
    if not assets.does_asset_exist(path):
        assets.duplicate_asset("/InterchangeAssets/gltf/M_Default", path)
    mat = finish(unreal.load_asset(path))
    prop_ground_blend(mat)
    return mat


def prop_ground_blend(mat):
    """94.3: props blend their lowest band into the surface they stand on. The colour comes from RVT_Ground
    (ground, kerb or asphalt, whichever is on top there), the reference height from RVT_Height: the distance
    between this pixel and the terrain under it drives the mask, so it works per instance of an instanced
    mesh and does not need the object's bounds. Two samples in the main pass only, paid by every user of this
    material. RVTBlendStrength = 0 switches the blend off, and MPC_RVT.Blend turns it off wholesale for maps
    without landscape (C++: AWLRoad::Build). Built once and then only kept in shape: M_Gltf is not rebuilt, so
    a change to this function needs /Game/Materials/M_Gltf deleted first."""
    defaults = {"RVTBlendCm": 25.0, "RVTBlendStrength": 0.6, "RVTFadeM": 250.0}
    found = {}
    for e in mel.get_material_expressions(mat):
        if e.get_class().get_name() == "MaterialExpressionScalarParameter":
            name = str(e.get_editor_property("parameter_name"))
            if name in defaults:
                found[name] = e
    if len(found) == len(defaults):
        # already built: only keep the values this script intends (the material itself is not rebuilt)
        changed = False
        for name, e in found.items():
            if abs(e.get_editor_property("default_value") - defaults[name]) > 1e-4:
                e.set_editor_property("default_value", defaults[name])
                changed = True
        if changed:
            mel.recompile_material(mat)
            assets.save_loaded_asset(mat)
        return
    # Before any node is added: without a base colour there is nothing to blend into, and half-added parameters
    # would make the guard above believe the blend exists on every later run
    base = mel.get_material_property_input_node(mat, MP.MP_BASE_COLOR)
    if base is None:
        unreal.log_error("WL ground blend: %s has no base colour node, skipped" % mat.get_name())
        return
    color = node(mat, unreal.MaterialExpressionRuntimeVirtualTextureSample, -2600, 2400,
                 virtual_texture=RVT_GROUND,
                 material_type=unreal.RuntimeVirtualTextureMaterialType.BASE_COLOR,
                 single_physical_space=True,
                 texture_address_mode=unreal.RuntimeVirtualTextureTextureAddressMode.RVTTA_CLAMP,
                 mip_value_mode=unreal.RuntimeVirtualTextureMipValueMode.RVTMVM_NONE)
    height = node(mat, unreal.MaterialExpressionRuntimeVirtualTextureSample, -2600, 2650,
                  virtual_texture=RVT_HEIGHT,
                  material_type=unreal.RuntimeVirtualTextureMaterialType.WORLD_HEIGHT,
                  single_physical_space=True,
                  texture_address_mode=unreal.RuntimeVirtualTextureTextureAddressMode.RVTTA_CLAMP,
                  mip_value_mode=unreal.RuntimeVirtualTextureMipValueMode.RVTMVM_NONE)
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -2600, 2850)
    # Height of this pixel over the terrain under it, over the band width. Max(.., 1): a band of 0 would divide
    # by zero; RVTBlendStrength = 0 is the switch, not this parameter
    above = node(mat, unreal.MaterialExpressionSubtract, -2300, 2500)
    link(world_z(mat, wp, -2450, 2500), above, "A")
    link(height, above, "B", "WorldHeight")
    band_m = node(mat, unreal.MaterialExpressionMax, -2300, 2700, const_b=1.0)
    link(scalar(mat, "RVTBlendCm", 25.0, -2450, 2700), band_m, "A")
    rel = op(mat, unreal.MaterialExpressionDivide, above, band_m, -2100, 2550)
    inv = node(mat, unreal.MaterialExpressionOneMinus, -1950, 2550)
    link(rel, inv)
    band = node(mat, unreal.MaterialExpressionSaturate, -1800, 2550)
    link(inv, band)
    alpha = op(mat, unreal.MaterialExpressionMultiply, band, scalar(mat, "RVTBlendStrength", 0.6, -2100, 2750), -1650, 2600)
    # Far away the pages are not resident: fade the blend out over RVTFadeM
    dist = op(mat, unreal.MaterialExpressionDistance, wp,
              node(mat, unreal.MaterialExpressionCameraPositionWS, -2450, 2900), -2250, 2900)
    fade_m = node(mat, unreal.MaterialExpressionMax, -2200, 3100, const_b=1.0)
    link(scalar(mat, "RVTFadeM", 250.0, -2400, 3100), fade_m, "A")
    fade_cm = node(mat, unreal.MaterialExpressionMultiply, -2200, 3000, const_b=100.0)
    link(fade_m, fade_cm, "A")
    fade_near = node(mat, unreal.MaterialExpressionOneMinus, -2000, 2900)
    link(op(mat, unreal.MaterialExpressionDivide, dist, fade_cm, -2150, 2900), fade_near)
    fade = node(mat, unreal.MaterialExpressionSaturate, -1850, 2900)
    link(fade_near, fade)
    alpha = op(mat, unreal.MaterialExpressionMultiply, alpha, fade, -1650, 2650)
    # Maps without a landscape have no volumes, the RVT falls back to black and a height of 0: C++ switches
    # the whole blend off there (MPC_RVT.Blend = 0, the station deck)
    alpha = op(mat, unreal.MaterialExpressionMultiply, alpha,
               node(mat, unreal.MaterialExpressionCollectionParameter, -1650, 3000,
                    parameter_name="Blend", collection=rvt_collection()), -1450, 2700)
    mix = node(mat, unreal.MaterialExpressionLinearInterpolate, -1200, 2200)
    link(base, mix, "A")
    link(color, mix, "B", "BaseColor")
    link(alpha, mix, "Alpha")
    mel.connect_material_property(mix, "", MP.MP_BASE_COLOR)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    unreal.log("WL ground blend: %s" % mat.get_name())


def backdrop_material():
    """76.4: the real ground around the Sella (make_sella_models.build_backdrop) is two meshes up to 29 km across
    whose points carry the colour of their cover (wood, pasture, scree, rock, snow) as vertex colour, blended
    across the faces. Flat, a wall two kilometres off reads as a grey blob, so the colour is broken by a
    rock scan projected along each face's own plane twice — 50 m for the grain of a wall, 700 m against the
    repeat — and the scan's normal map gives the faces their gullies."""
    mat = new_material("M_Backdrop")
    near = triplanar_uv(mat, "TileM", 50.0, -900, 0)
    far = triplanar_uv(mat, "MacroTileM", 700.0, -900, 500)
    grain = texture(mat, "Color", ph("rocky_terrain_02", "diff"), near, -400, 0)
    macro = texture(mat, "Macro", ph("rocky_terrain_02", "diff"), far, -400, 500)
    # the cover's colour per point, blended across the faces (COLOR_0 of the glTF)
    # The mesh build stores the linear glTF colours as sRGB bytes and the node reads those raw, so the
    # palette read back as gamma: the pasture glowed lime. The power undoes that
    gamma = node(mat, unreal.MaterialExpressionPower, -250, -300, const_exponent=2.2)
    link(mask(mat, node(mat, unreal.MaterialExpressionVertexColor, -550, -300), "rgb", -400, -300), gamma, "Base")
    base = gamma
    # The scan averages 0.057 in linear light (measured on the 2k diffuse): divided by that, each sample is
    # 1 on average, and only part of it is mixed in — the grain at 60 %, the macro at 40 % — or the dark
    # cracks of two samples multiplied would turn the walls black
    def normalised(sample, share, x, y):
        # grey first: the scan is a mossy ground, and its own hue turned the pale rock and the snow green
        grey = node(mat, unreal.MaterialExpressionDesaturation, x - 150, y)  # Fraction unconnected: fully grey
        link(sample, grey)
        unit = node(mat, unreal.MaterialExpressionMultiply, x, y, const_b=1.0 / 0.057)
        link(grey, unit, "A")
        mix = node(mat, unreal.MaterialExpressionLinearInterpolate, x + 150, y, const_a=1.0, const_alpha=share)
        link(unit, mix, "B")
        return mix
    detail = op(mat, unreal.MaterialExpressionMultiply, normalised(grain, 0.6, -250, 150),
                normalised(macro, 0.4, -250, 400), -50, 250)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, base, detail, 100, 0), "",
                                  MP.MP_BASE_COLOR)
    mel.connect_material_property(texture(mat, "Normal", ph("rocky_terrain_02", "nor_gl"), near, -400, 800,
                                          "normal"), "", MP.MP_NORMAL)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, 100, 900, r=0.92), "",
                                  MP.MP_ROUGHNESS)
    return finish(mat)


def house_materials(parent, backdrop):
    """79.4: the material instances the glTF import made for the self-built houses hang off
    /InterchangeAssets/gltf. Its material carries neither the usage flags of instanced static meshes, Nanite and
    spline meshes that the world scatters need, nor our parameter defaults. Reparent them to M_Gltf — the same
    copy setup_polyhaven_models uses. Two-sided, because roof sheets and fence boards are single faces; opaque,
    as the import made them. The whole Sella set goes along, not only the fence: plants, rocks and village
    houses, village houses and the city street clutter (95.4) come from the same import, and Sella,
    Stelvio and the city were sighted after the run."""
    count = 0
    for root in ("/Game/Villages/Houses", "/Game/Sella/Houses", "/Game/City/Clutter"):
        for path in asset_list(root, "MaterialInstanceConstant"):
            mic = unreal.load_asset(path)
            assert mic, "missing material instance " + path
            # 76.4: the far ground takes its colours from the vertices and the rock grain on top
            ground = "/sella_backdrop" in path
            mel.set_material_instance_parent(mic, backdrop if ground else parent)
            overrides = mic.get_editor_property("base_property_overrides")
            # one-sided: the backdrop's million triangles are only ever seen from above
            overrides.set_editor_property("override_two_sided", True)
            overrides.set_editor_property("two_sided", not ground)
            overrides.set_editor_property("override_blend_mode", True)
            overrides.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
            mic.set_editor_property("base_property_overrides", overrides)
            mel.update_material_instance(mic)
            assets.save_asset(path, only_if_is_dirty=False)
            count += 1
    unreal.log("WL house materials %d" % count)


def foliage_material():
    """Leaf cards and grass: the Poly Haven jpgs have no alpha channel, the background is black.
    The mask therefore comes from the brightness of the base color. Same parameter names as the glTF materials."""
    mat = new_material("M_Foliage")
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("opacity_mask_clip_value", 0.5)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    color = texture(mat, "BaseColorTexture", "/Engine/EngineResources/WhiteSquareTexture", uv, -700, 0)
    factor = node(mat, unreal.MaterialExpressionVectorParameter, -700, 250, parameter_name="BaseColorFactor",
                  default_value=unreal.LinearColor(1, 1, 1, 1))
    # Mask: brightest channel above ~2 % -> leaf (from the untinted texture, autumn leaves must not cut anything out)
    rg = node(mat, unreal.MaterialExpressionMax, -450, 400)
    link(color, rg, "A", "R")
    link(color, rg, "B", "G")
    rgb = node(mat, unreal.MaterialExpressionMax, -300, 400)
    link(rg, rgb, "A")
    link(color, rgb, "B", "B")
    alpha = node(mat, unreal.MaterialExpressionMultiply, -150, 400, const_b=25.0)
    link(rgb, alpha, "A")
    # 94.5: the Megascans plants carry their mask in the base colour's alpha and fill the background with leaf
    # colour, so the brightness test would keep every card whole. A static switch, no cost for the others
    from_alpha = node(mat, unreal.MaterialExpressionStaticSwitchParameter, 0, 400, parameter_name="MaskFromAlpha",
                      default_value=False)
    link(color, from_alpha, "True", "A")
    link(alpha, from_alpha, "False")
    alpha = from_alpha
    # Season (MPC_Season) only tints the visible color
    tinted = op(mat, unreal.MaterialExpressionMultiply, color, season_tint(mat, -500, 1000), -400, -100)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tinted, factor, -250, -100), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(alpha, "", MP.MP_OPACITY_MASK)
    mel.connect_material_property(texture(mat, "NormalTexture", "/Engine/EngineMaterials/FlatNormal", uv, -700, 600, "normal"), "", MP.MP_NORMAL)
    rough = texture(mat, "MetallicRoughnessTexture", WHITE_LINEAR, uv, -700, 900, "linear")
    mel.connect_material_property(rough, "G", MP.MP_ROUGHNESS)
    # Light shines through the leaves
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    sss = op(mat, unreal.MaterialExpressionMultiply, tinted, factor, -400, 1200)
    sss_dim = node(mat, unreal.MaterialExpressionMultiply, -250, 1200, const_b=0.5)
    link(sss, sss_dim, "A")
    mel.connect_material_property(sss_dim, "", MP.MP_SUBSURFACE_COLOR)
    finish(mat)
    prop_ground_blend(mat)
    return mat


# Materials with leaf cards (black background in the base color)
# Pine branches have a black background; fir branches are fully filled and stay opaque
# 70.7: the meadow scans are leaf cards too (alphaMode BLEND/MASK in the glTF)
FOLIAGE = ("_leaves", "pine_tree_01_twig", "pine_sapling_medium_twig", "grass_medium_02", "grass_medium_01",
           "weed_plant_02", "dandelion_01", "shrub_03", "shrub_04",
           # 87.3 the Karoo plants of the desert: their leaf cards
           "quiver_tree_01_leaf", "wild_rooibos_bush_twigs", "cheiridopsis_succulent_flower")
# Needles are real geometry (millions of triangles), smaller than a pixel from a few meters away: Nanite should
# preserve the area when simplifying, otherwise the trees stand bare (VOXELIZE did not help).
# ponytail: PRESERVE_AREA also inflates thin branches into single light-brown slabs; clean would be trees with leaf cards
# 87.3: the quiver trees' crowns are thin succulent leaves; without it Nanite left the bare trunks standing
NEEDLE_TREES = ("fir_tree_01", "pine_tree_01", "fir_sapling", "pine_sapling_medium", "quiver_tree_01", "quiver_tree_02")


# 87.1: night glow of the city block windows on M_BulbGlow (a bulb glows 25), tinted by the grey glass texture.
# ponytail: every window lit alike and not warm; per-instance variation and a warm tint need a material of their own
WINDOW_GLOW = 3.0


def setup_polyhaven_models(parent, foliage, lamp):
    """Reparent materials (two-sided; foliage masked, otherwise opaque) and enable Nanite."""
    count = 0
    for path in asset_list("/Game/PolyHaven/Models", "MaterialInstanceConstant"):
        mic = unreal.load_asset(path)
        is_foliage = any(key in path.rsplit("/", 1)[-1] for key in FOLIAGE)
        # 87.1: the window glass of the city blocks lights up at night like the old facade cubes did
        is_window = "/city_" in path and "_glass" in path.rsplit("/", 1)[-1]
        target = lamp if "street_lamp_01_bulb" in path or is_window else (foliage if is_foliage else parent)
        mel.set_material_instance_parent(mic, target)
        if is_window:
            mel.set_material_instance_scalar_parameter_value(mic, "EmissiveGlow", WINDOW_GLOW)
        overrides = mic.get_editor_property("base_property_overrides")
        overrides.set_editor_property("override_two_sided", True)
        overrides.set_editor_property("two_sided", True)
        overrides.set_editor_property("override_blend_mode", True)
        overrides.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED if is_foliage else unreal.BlendMode.BLEND_OPAQUE)
        mic.set_editor_property("base_property_overrides", overrides)
        mel.update_material_instance(mic)
        assets.save_asset(path, only_if_is_dirty=False)
        count += 1
    for path in asset_list("/Game/PolyHaven/Models", "StaticMesh"):
        mesh = unreal.load_asset(path)
        nanite = mesh.get_editor_property("nanite_settings")
        shape = (unreal.NaniteShapePreservation.PRESERVE_AREA if any("/%s/" % t in path for t in NEEDLE_TREES)
                 else unreal.NaniteShapePreservation.NONE)
        if not nanite.enabled or nanite.shape_preservation != shape:
            nanite.enabled = True
            nanite.shape_preservation = shape
            mesh.set_editor_property("nanite_settings", nanite)
            assets.save_asset(path, only_if_is_dirty=False)
    unreal.log("WL polyhaven materials %d" % count)


def setup_fab_plants(foliage):
    """94.5: the Megascans plants (/Game/Fab/Plants, import_assets.py) on M_Foliage with the mask from the alpha,
    two-sided and masked; Nanite like the Poly Haven plants."""
    count = 0
    for path in asset_list("/Game/Fab/Plants", "MaterialInstanceConstant"):
        mic = unreal.load_asset(path)
        mel.set_material_instance_parent(mic, foliage)
        mel.set_material_instance_static_switch_parameter_value(mic, "MaskFromAlpha", True)
        # No blend into the ground: its 25 cm band dyes the blade feet like the grass photo they stand on
        mel.set_material_instance_scalar_parameter_value(mic, "RVTBlendStrength", 0.0)
        overrides = mic.get_editor_property("base_property_overrides")
        overrides.set_editor_property("override_two_sided", True)
        overrides.set_editor_property("two_sided", True)
        overrides.set_editor_property("override_blend_mode", True)
        overrides.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        mic.set_editor_property("base_property_overrides", overrides)
        mel.update_material_instance(mic)
        assets.save_asset(path, only_if_is_dirty=False)
        count += 1
    # Thin blades cover 6-14 % of a grass texture; averaged down the mip chain their alpha falls under the clip
    # value a few metres from the camera and the clump vanishes (poppies at 40 % survived). Scaling each mip to
    # keep the coverage of the top level is Unreal's own remedy
    for path in asset_list("/Game/Fab/Plants", "Texture2D"):
        if path.endswith("_B-O"):
            tex = unreal.load_asset(path)
            # 0.5 = the clip value of M_Foliage (Megascans ship 0.333 for their own material)
            if (not tex.get_editor_property("do_scale_mips_for_alpha_coverage")
                    or abs(tex.get_editor_property("alpha_coverage_thresholds").w - 0.5) > 1e-3):
                tex.set_editor_property("do_scale_mips_for_alpha_coverage", True)
                tex.set_editor_property("alpha_coverage_thresholds", unreal.Vector4(0, 0, 0, 0.5))
                assets.save_asset(path, only_if_is_dirty=False)
    for path in asset_list("/Game/Fab/Plants", "StaticMesh"):
        if re.search(r"_LOD[0-9]$", path):
            continue          # the packs' own LOD meshes are never scattered (build_maps.fab_plant)
        mesh = unreal.load_asset(path)
        nanite = mesh.get_editor_property("nanite_settings")
        if not nanite.enabled:
            nanite.enabled = True
            mesh.set_editor_property("nanite_settings", nanite)
            assets.save_asset(path, only_if_is_dirty=False)
    unreal.log("WL fab plant materials %d" % count)


def decal_materials():
    """M_Decal (94.2): one Megascans/Fab decal. Four texture parameters and one material instance per
    download, the names come from RawAssets/Fab/fab.json (Scripts/prepare_fab_assets.py)."""
    mat = new_material("M_Decal", fresh=True)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    # A decal material only compiles as translucent (or alpha composite / modulate); opaque falls back to the
    # default material and nothing is drawn
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    base = texture(mat, "BaseColorTexture", "/Engine/EngineResources/WhiteSquareTexture", None, -700, 0)
    mel.connect_material_property(base, "", MP.MP_BASE_COLOR)
    norm = texture(mat, "NormalTexture", "/Engine/EngineMaterials/FlatNormal", None, -700, 300, "normal")
    mel.connect_material_property(norm, "", MP.MP_NORMAL)
    rough = texture(mat, "RoughnessTexture", WHITE_LINEAR, None, -700, 600, "linear")
    mel.connect_material_property(mask(mat, rough, "r", -450, 600), "", MP.MP_ROUGHNESS)
    # What the decal covers: the alpha of the downloaded decal, times DecalOpacity. That factor starts at 0 and
    # only an instance raises it to 1 — so a texture that fails to load leaves nothing painted instead of a
    # covering white rectangle
    opaque = texture(mat, "OpacityTexture", WHITE_LINEAR, None, -700, 900, "linear")
    covered = op(mat, unreal.MaterialExpressionMultiply, mask(mat, opaque, "r", -450, 900),
                 scalar(mat, "DecalOpacity", 0.0, -450, 1050), -250, 900)
    mel.connect_material_property(covered, "", MP.MP_OPACITY)
    finish(mat)   # decal materials carry no usage flag; /Game/Materials is cooked anyway

    manifest = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                            "RawAssets", "Fab", "fab.json")
    if not os.path.isfile(manifest):
        return 0
    with open(manifest) as f:
        decals = json.load(f)
    # Downloads removed from the folder must not keep painting: drop the instances that are no longer listed
    for path in asset_list("/Game/Materials", "MaterialInstanceConstant"):
        name = path.rsplit("/", 1)[-1]
        if name.startswith("MI_Decal_") and name[len("MI_Decal_"):] not in decals:
            assets.delete_asset(path)
    made = 0
    for decal, maps in sorted(decals.items()):
        folder = "/Game/Fab/Decals/" + decal
        # Case-insensitive: an import over an existing file keeps the old asset name's casing on macOS
        textures = ({p.rsplit("/", 1)[-1].lower(): p for p in asset_list(folder, "Texture2D")}
                    if assets.does_directory_exist(folder) else {})
        params = {}
        for param, kind in (("BaseColorTexture", "base"), ("NormalTexture", "normal"),
                            ("RoughnessTexture", "rough"), ("OpacityTexture", "opacity")):
            if kind not in maps:
                continue          # normal and roughness are optional; base and opacity are not
            stem = os.path.splitext(os.path.basename(maps[kind]))[0]   # 94.4: manifest paths are relative
            path = textures.get(stem.lower())
            if path is None:
                unreal.log_error("WL decal %s: texture %s missing in %s" % (decal, stem, folder))
                params = {}
                break
            params[param] = unreal.load_asset(path)
        if "BaseColorTexture" not in params or "OpacityTexture" not in params:
            unreal.log_warning("WL decal %s skipped: base colour and opacity are required" % decal)
            continue
        path = "/Game/Materials/MI_Decal_" + decal
        mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            "MI_Decal_" + decal, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, mat)
        for param, tex in params.items():
            mel.set_material_instance_texture_parameter_value(mi, param, tex)
        mel.set_material_instance_scalar_parameter_value(mi, "DecalOpacity", 1.0)
        assets.save_loaded_asset(mi)
        made += 1
    unreal.log("WL decal materials %d" % made)
    return made


def sign_material():
    """M_Sign (87.8): a Sketchfab sign board. The board's UVs point into one atlas, the atlas is the only
    parameter; AWLRoad makes one material instance per atlas and puts it on the sign's instance component."""
    mat = new_material("M_Sign", fresh=True)
    mat.set_editor_property("two_sided", True)   # the boards are thin planes, the back would be invisible
    atlas = texture(mat, "Atlas", "/Game/Sketchfab/Textures/CommandSign_A.CommandSign_A", None, -600, 0)
    mel.connect_material_property(atlas, "", MP.MP_BASE_COLOR)
    # Aluminium board with a print: matte, a little rough; the pack ships no roughness map for the boards
    mel.connect_material_property(scalar(mat, "Roughness", 0.55, -600, 250), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(scalar(mat, "Metallic", 0.25, -600, 400), "", MP.MP_METALLIC)
    finish(mat)


# 94.3: the two runtime virtual textures of the worlds, before the materials that write into and sample them
RVT_GROUND = rvt_asset("RVT_Ground", unreal.RuntimeVirtualTextureMaterialType.BASE_COLOR)
RVT_HEIGHT = rvt_asset("RVT_Height", unreal.RuntimeVirtualTextureMaterialType.WORLD_HEIGHT)

fix_textures()
color_material()
bike_material()
jersey_material()
rider_skin_material()
rider_hair_material()
ground_material()
sign_material()
decal_materials()
# 91.1 fresh dark asphalt in patches over the worn grey one. asphalt_track's mean linear color is
# (0.016, 0.013, 0.012), asphalt_02's (0.105, 0.103, 0.091): the gain lifts it to ~65 % of asphalt_02 and takes out
# its red cast, so the patches read as a darker resurfaced stretch rather than holes or brown earth
surface_material("M_Road", "asphalt_02", 4.0, 0.42, blend=("asphalt_track", 5.3, (4.2, 5.2, 5.0)))
surface_material("M_Trail", "red_laterite_soil_stones", 3.0, 0.9)
# 23.9 soft ground over the road, one texture per kind; the zones live in WLSoftGround.h
surface_material("M_Trail_Sand", "coast_sand_01", 3.0, 1.0)
surface_material("M_Trail_Snow", "snow_02", 3.0, 1.0)
surface_material("M_Trail_Grass", "leafy_grass", 2.0, 0.9)
# 43.4 shoulder beside the asphalt, one texture per world (WLRoad.cpp picks it by map name). Tile size and tint
# follow the ground layer of that world (MI_Ground_*), snow_tile_m its STileM, so the two don't visibly differ in
# scale or color. The city's shoulder lies under its sidewalk and the station keeps the deck plating, so both
# stay with the plain color. The coast has no season: its ground turns sandy in winter, so the verge stays grass.
surface_material("M_Shoulder_Sand", "coast_sand_01", 5.0, (1.05, 0.94, 0.72), season=True, snow_tile_m=4.0, edge_fade=True)  # Desert
surface_material("M_Shoulder_Snow", "snow_02", 5.0, (0.86, 0.93, 1.0), season=True, snow_tile_m=5.0, edge_fade=True)  # Ice
surface_material("M_Shoulder_Grass", "leafy_grass", 4.0, (0.45, 0.6, 0.35), season=True, snow_tile_m=4.0, edge_fade=True)  # Villages
surface_material("M_Shoulder_Coast", "aerial_grass_rock", 6.0, (0.8, 0.78, 0.66), edge_fade=True)  # Coast: dry grass, winter is sand there
surface_material("M_Shoulder_Alps", "mossy_sandstone", 2.0, (0.7, 0.7, 0.72), season=True, snow_tile_m=6.0, edge_fade=True)  # Alps
surface_material("M_Shoulder_Jungle", "forrest_ground_01", 4.0, (0.45, 0.62, 0.32), season=True, snow_tile_m=4.0, edge_fade=True)  # Jungle: leaf litter under the canopy, not bare laterite
# 71.1 Dolomites: porphyry gravel on the verge (the grey-red chippings of the Dolomite roads, not the mossy
# sandstone of the Alps), stone slabs for the pass squares, larch planks for the props. The planks keep their
# own unwrap: a wooden stack or a fence is unwrapped when it is built, and a projection from above would smear
# every vertical face
surface_material("M_Shoulder_Sella", "gravel_road", 3.0, (0.6, 0.57, 0.55), season=True, snow_tile_m=6.0, edge_fade=True)  # Sella
surface_material("M_Stone_Slabs", "cobblestone_pavement", 2.5, (0.85, 0.84, 0.82))                              # Pordoi, Gardena
surface_material("M_Wood_Larch", "brown_planks_04", None, (0.78, 0.62, 0.46), mesh_uv=True, rvt=False)
# 71.2 Dolomites: the stone walls of the roadside. Triplanar, because their faces stand vertical, where a
# projection from above would smear them. Ashlar for the retaining walls and the parapets, dry stone (mossy,
# greyer) for the low borders along the meadows
surface_material("M_Stone_Wall", "cobblestone_pavement", 1.6, (0.74, 0.71, 0.66), triplanar=True, rvt=False)
surface_material("M_Stone_Wall_Dry", "mossy_sandstone", 1.3, (0.62, 0.63, 0.56), triplanar=True, rvt=False)
trail_ice_material()
road_paint_material()
track_material()
water_material()
ice_material()
ad_material()
placard_material()
neon_material()
facade_material()
waterfall_material()
rain_material()
particle_instances()
spectator_material()
person_cloth_material()
person_skin_material()
person_atlas_material()
gltf = gltf_material()
foliage = foliage_material()
setup_polyhaven_models(gltf, foliage, lamp_material())
setup_fab_plants(foliage)
house_materials(gltf, backdrop_material())
unreal.WLPipeline.finish_all_compilation()  # Wait for mesh builds, otherwise the game rebuilds them on startup
unreal.log("WL materials done")
unreal.SystemLibrary.quit_editor()
