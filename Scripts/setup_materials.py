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
  worlds (43.4, 71.1), textured like its ground; all but the coast snow in with MPC_Season in winter (Ice is snow anyway)
- M_Sign: traffic sign board from the Sketchfab pack, its atlas as parameter (87.8)
- M_Decal (+ MI_Decal_*): road decals from Megascans/Fab, one instance per download (94.2)
- M_Stone_Slabs, M_Wood_Larch: Dolomite paving of the pass squares and the larch planks of the props (71.1)
- M_Stone_Wall, M_Stone_Wall_Dry: ashlar and dry stone of the roadside walls, triplanar (71.2); M_Stone_Wall_Coast
  the whitewashed coastal parapet (105.11, white_stucco since 105.13); M_Stone_Slabs_Coast the lido promenade (105.13);
  M_City_Slabs the sidewalk of the City (113.2)
- M_Facade (+ MI_Facade*, MI_Plaster_Sella): glass towers and the Sella temple cube, windows stay the same size for every building size
- M_Water: single layer water with computed waves and shore foam (river, pond and sea)
- M_Waterfall: translucent streaks for waterfalls
- M_Aurora: northern lights and stars on a dome around the camera, Ice at night (118.3, WLAurora.h)
- M_Bike: textured bike at detail level 3 (47.1): paint peel, carbon weave, rim and tyre print, saddle seam
- M_Jersey: rider's jersey (base color, red dots for the climbing jersey, knit weave, printed chevron)
- M_RiderSkin: rider's skin (subsurface, tone from BaseColorFactor, pores, face mask, baked SkinShade vertex colour)
- M_RiderHair: rider's hair (strand normal and shade, tinted by BaseColorFactor)
- M_PersonCloth, M_PersonSkin: street figures (42.2): the rider's weave resp. pores plus the spectators' hop
- M_PersonAtlas: the Sketchfab (87.10) and Rocketbox (110.1) street figures: their texture or colour and normal map per
  slot plus the same hop; M_PersonHair the masked variant for the hair cards
- MPC_Night + M_BulbGlow: night level 0..1 for window light (M_Facade) and street lamps; M_WindowGlow (113.1): the
  windows of the city blocks, some dark, some warm, some cool
- MPC_Weather: wetness 0..1 for road and forest trail (darker, smoother), M_Rain: raindrops
- MPC_Season: season 0..1 for autumn leaves (`Leaf`) and snow (`Snow`) in ground and foliage
- MPC_RVT: Blend 0..1 switches the ground blend of the props (94.3, off where there is no landscape)
Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/setup_materials.py -unattended -RenderOffScreen
"""
import json
import os
import re
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_city_buildings as city_kit  # noqa: E402  113.1: the module grid of the city blocks
import ground_fields  # noqa: E402  121.2: the field pattern of the Villages
import make_transit_models as transit  # noqa: E402  113.4: which texture lies on which material of the railway
import make_coast_models as coast_models  # noqa: E402  125.3: the same for houses and props of the Coast
import make_coast_props as coast_props  # noqa: E402
import make_village_models as village_models  # noqa: E402  121.3: the same for the houses of the Villages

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
    """ComponentMask with exactly these channels ("b", "rg"). New masks since UE 5.8 already have R and G enabled."""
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

# 107.2: like TRIPLANAR_UV, but for the landscape: ground flatter than about 37 degrees keeps the projection from
# above, steeper ground takes the side it faces, and in between single pixels pick one of the two at random; the
# temporal upscaler averages them into a soft seam. One projection per pixel, so no texture is sampled twice. The
# picked UV jumps from pixel to pixel, which would throw the sampler into its smallest mip: the gradients are taken
# from the world position before the choice and handed to the sampler (TMVM_DERIVATIVE).
SLOPE_UV = """
float3 P = World * 0.01 / max(Tile, 0.01);
float3 N = abs(Normal);
float2 px = Parameters.SvPosition.xy + 5.588238 * View.StateFrameIndexMod8;
// Dither 0 while a page of the runtime virtual texture is drawn: the props sample it without a history to blend the grain
float d1 = lerp(0.5, frac(52.9829189 * frac(dot(px, float2(0.06711056, 0.00583715)))), Dither);
float d2 = lerp(0.5, frac(d1 * 7.137 + 0.379), Dither);
bool side = d1 > smoothstep(0.62, 0.80, N.z);
float xx = N.x * N.x * N.x * N.x, yy = N.y * N.y * N.y * N.y;
bool alongY = d2 < xx / max(xx + yy, 1e-5);
float3 dx = ddx(P), dy = ddy(P);
Dx = side ? (alongY ? dx.yz : dx.xz) : dx.xy;
Dy = side ? (alongY ? dy.yz : dy.xz) : dy.xy;
return side ? (alongY ? P.yz : P.xz) : P.xy;
"""

# 94.1: macro noise as variation of the normal strength — k scales the tangent-space XY before renormalising,
# so a mountainside has patches of shallow and of pronounced relief instead of one even bump.
NORMAL_MACRO = """
// 107.2: the relief of the close-up texture fades with the distance effect (Far), where its repeat drew cells
// over the whole opposite slope
float k = (1.0 + Amount * (Macro - 1.0)) * (1.0 - 0.85 * Far);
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


# 118.1: the snow of the Ice world. snow_010a averages linear (0.74, 0.86, 0.97); this takes it to about (0.75, 0.83, 0.89),
# the white of fresh snow with a little blue left. Not for snow_02, which is half as bright
ICE_SNOW_TINT = (1.02, 0.96, 0.91)


def color_material(name="M_Color", instance_roughness=None):
    """M_Color: color (BaseColorFactor) times optional texture, roughness. AWLRoad and AWLBike set the color via MID.
    instance_roughness (113.4, M_CarPaint): the color comes from the instance data 0-2 instead, so all parked cars of a
    model share one component."""
    # Rebuilt every run: the material is already in use (MIDs of the loaded start map), and deleting its
    # expressions in place trips an assertion, so the asset is deleted and created again like M_Jersey
    mat = new_material(name, fresh=True)
    mat.set_editor_property("two_sided", True)
    tex = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -700, 0, parameter_name="BaseColorTexture",
               texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    if instance_roughness is None:
        color = node(mat, unreal.MaterialExpressionVectorParameter, -700, 300, parameter_name="BaseColorFactor",
                     default_value=unreal.LinearColor(1, 1, 1, 1))
    else:
        color = node(mat, unreal.MaterialExpressionPerInstanceCustomData3Vector, -700, 300, data_index=0,
                     const_default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = op(mat, unreal.MaterialExpressionMultiply, tex, color, -300, 100)
    mel.connect_material_property(mul, "", MP.MP_BASE_COLOR)
    # Neon world (23.2): parts glow in GlowTint, which AWLBike sets to their own colour or, for a part
    # that is almost black, to a neon accent. Glow stays 0 in every other world.
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -700, 500, parameter_name="GlowTint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tint,
                                     scalar(mat, "Glow", 0.0, -450, 400), -100, 250),
                                  "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(scalar(mat, "RoughnessFactor", instance_roughness or 0.9, -300, 400), "", MP.MP_ROUGHNESS)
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


# 117.2 Neon: the glow of bike and kit sits on the outline, so the moon and the lights of the street model the form.
# GlowEdge 0 = all over (AWLBike::ApplyGlow sets that for the rims)
EDGE_GLOW = "return Tint * Glow * lerp(1.0, 4.0 * pow(1.0 - saturate(dot(Normal, View)), 3.0), Edge);"


def edge_glow(mat, tint, glow, x, y):
    return custom_node(mat, EDGE_GLOW, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "EdgeGlow", x, y, Tint=tint, Glow=glow,
                       Normal=node(mat, unreal.MaterialExpressionPixelNormalWS, x - 300, y + 200),
                       View=node(mat, unreal.MaterialExpressionCameraVectorWS, x - 300, y + 300),
                       Edge=scalar(mat, "GlowEdge", 1.0, x - 300, y + 400))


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
    mel.connect_material_property(edge_glow(mat, tint, scalar(mat, "Glow", 0.0, -900, -500), -600, -600), "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


JERSEY = ("float2 cell = frac(UV / Spacing) - 0.5;\n"
          "float dots = (1.0 - step(Radius, length(cell))) * Dots;\n"
          "float3 cloth = lerp(Tint.rgb, DotColor.rgb, dots);\n"
          # 129.5: the print in its own colour (alpha 1) or a darker shade of the cloth; v above 0.6 are the sleeves
          # (make_rider_model.py cylindrical_uv lays them half a tile further down)
          "float3 ink = lerp(cloth * 0.25, PrintTint.rgb, PrintTint.a);\n"
          "return lerp(cloth, ink, max((1.0 - Print) * PrintAmount, Sleeves * step(0.6, UV.y)));")

def slope_uv(mat, tile_param, tile_default, x, y):
    """SLOPE_UV as a node: main output the UV, plus the outputs Dx and Dy for slope_texture()."""
    custom = node(mat, unreal.MaterialExpressionCustom, x, y, code=SLOPE_UV,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT2, description="SlopeUV")
    outs = []
    for name in ("Dx", "Dy"):
        co = unreal.CustomOutput()
        co.set_editor_property("output_name", name)
        co.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT2)
        outs.append(co)
    custom.set_editor_property("additional_outputs", outs)
    _custom_inputs(custom, ("World", "Normal", "Tile", "Dither"))
    link(node(mat, unreal.MaterialExpressionWorldPosition, x - 300, y), custom, "World")
    link(node(mat, unreal.MaterialExpressionVertexNormalWS, x - 300, y + 120), custom, "Normal")
    link(scalar(mat, tile_param, tile_default, x - 300, y + 240), custom, "Tile")
    dither = node(mat, unreal.MaterialExpressionRuntimeVirtualTextureReplace, x - 300, y + 360)
    for value, pin in ((1.0, "Default"), (0.0, "VirtualTextureOutput")):
        if not mel.connect_material_expressions(node(mat, unreal.MaterialExpressionConstant, x - 450, y + 360, r=value), "", dither, pin):
            raise RuntimeError("WL slope_uv: no input %s" % pin)
    link(dither, custom, "Dither")
    return custom


def slope_texture(mat, name, path, uv, x, y, kind="color"):
    """texture() on a slope_uv node, with the gradients that belong to it."""
    tex = texture(mat, name, path, uv, x, y, kind)
    tex.set_editor_property("mip_value_mode", unreal.TextureMipValueMode.TMVM_DERIVATIVE)
    for output, pin in (("Dx", "DDX(UVs)"), ("Dy", "DDY(UVs)")):
        if not mel.connect_material_expressions(uv, output, tex, pin):
            raise RuntimeError("WL %s: no texture input %s" % (name, pin))
    return tex


# Own rider maps (make_rider_textures.py, imported with the right settings by import_assets.py). Normals
# and the print mask are data, not color, so they are linear; the normal map needs the normal
# compression, otherwise the sampler type does not match and the game falls back to the grey default
# material. A tile that is missing leaves its input unconnected instead of a sampler without texture.
RIDER_TEX = "/Game/Rider/Textures/"


def rider_tex(name):
    path = RIDER_TEX + name
    return path if assets.does_asset_exist(path) else None


FOLDS = "return normalize(float3(Weave.xy + Folds.xy * Amount, Weave.z * Folds.z));"


def jersey_material():
    """M_Jersey: the rider's kit. Base color and optional dots (climbing jersey) from the mesh UVs,
    so the dots stick to the fabric instead of floating in space. The own tiles add the knit weave as
    normal map and roughness variation and print a chevron across the chest and two stripes at the hem."""
    mat = new_material("M_Jersey", fresh=True)
    custom = node(mat, unreal.MaterialExpressionCustom, -200, 200, code=JERSEY,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Jersey")
    inputs = []
    for name in ("UV", "Tint", "DotColor", "Dots", "Spacing", "Radius", "Print", "PrintTint", "PrintAmount", "Sleeves"):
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
    link(node(mat, unreal.MaterialExpressionVectorParameter, -1000, 900, parameter_name="PrintTint",
              default_value=unreal.LinearColor(0, 0, 0, 0)), custom, "PrintTint", "RGBA")
    link(scalar(mat, "PrintAmount", 1.0, -1000, 1050), custom, "PrintAmount")
    link(scalar(mat, "Sleeves", 0.0, -1000, 1150), custom, "Sleeves")
    mel.connect_material_property(custom, "", MP.MP_BASE_COLOR)
    # Neon world (23.2): the kit glows in GlowTint, which AWLBike sets to the kit colour or, for a
    # near-black kit, to a neon accent. Dots and print stay in the base colour; Glow stays 0 elsewhere.
    glow_tint = node(mat, unreal.MaterialExpressionVectorParameter, -450, 1050, parameter_name="GlowTint",
                     default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(edge_glow(mat, glow_tint, scalar(mat, "Glow", 0.0, -600, 1000), -150, 900), "", MP.MP_EMISSIVE_COLOR)
    # Weave: normal map and roughness on the same tiling, UV0 is one turn around the body per unit.
    # Without the roughness tile the factor alone keeps the kit as dull as before this step; a bare pin
    # would fall back to the engine default of 0.5
    tiled = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "WeaveTile", 24.0, -800, 1100), -600, 1100)
    normal_path, rough_path = rider_tex("T_RiderCloth_N"), rider_tex("T_RiderCloth_R")
    if normal_path:
        weave = texture(mat, "ClothNormal", normal_path, tiled, -400, 1100, "normal")
        # 107.2: the folds of the cloth, drawn once over the whole body (UV0) and laid under the weave
        folds_path = rider_tex("T_RiderFolds_N")
        if folds_path:
            both = node(mat, unreal.MaterialExpressionCustom, -100, 1100, code=FOLDS,
                        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Folds")
            _custom_inputs(both, ("Weave", "Folds", "Amount"))
            link(weave, both, "Weave")
            link(texture(mat, "FoldNormal", folds_path, uv, -400, 1600, "normal"), both, "Folds")
            link(scalar(mat, "FoldAmount", 1.0, -400, 1850), both, "Amount")
            weave = both
        mel.connect_material_property(weave, "", MP.MP_NORMAL)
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
    # 129.4: B one minus the pale strip under sleeve and shorts; Tone.r the blood in patches (T_RiderSkin_M, 0.5 neutral)
    shaded = node(mat, unreal.MaterialExpressionCustom, -350, 250,
                  code="float3 c = Base.rgb * lerp(1.0, Shade.r, AOStrength);\n"
                       "c = lerp(c, c * Flush.rgb, saturate(1.0 - Shade.g));\n"
                       "c *= lerp(float3(1.14, 1.20, 1.24), 1.0, saturate(Shade.b));\n"
                       "return c * (1.0 + Mottling * (Tone.r - 0.5) * float3(-0.5, -1.3, -1.1));",
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="SkinShade")
    _custom_inputs(shaded, ["Base", "Shade", "AOStrength", "Flush", "Tone", "Mottling"])
    tone_path = rider_tex("T_RiderSkin_M")
    if tone_path:
        # about 20 cm a tile, so the patches are 1 to 5 cm; a whole number of turns round the body
        tone_uv = op(mat, unreal.MaterialExpressionMultiply, uv, scalar(mat, "ToneTile", 9.0, -1000, 1500), -800, 1500)
        tone = texture(mat, "SkinTone", tone_path, tone_uv, -600, 1500, "linear")
        gloss = node(mat, unreal.MaterialExpressionCustom, -350, 1300, code="return saturate(Rough + 0.16 * (Tone.g - 0.5));",
                     output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Gloss")
        _custom_inputs(gloss, ["Rough", "Tone"])
        link(rough, gloss, "Rough")
        link(tone, gloss, "Tone")
        rough = gloss
    else:
        tone = node(mat, unreal.MaterialExpressionConstant3Vector, -600, 1500, constant=unreal.LinearColor(0.5, 0.5, 0.5, 1))
    link(tone, shaded, "Tone")
    link(scalar(mat, "Mottling", 0.16, -600, 1700), shaded, "Mottling")
    link(base, shaded, "Base")
    link(shade, shaded, "Shade")
    link(scalar(mat, "AOStrength", 0.75, -900, 150), shaded, "AOStrength")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -900, 100, parameter_name="FlushTint",
              default_value=unreal.LinearColor(1.0, 0.82, 0.80, 1)), shaded, "Flush")  # 129.1: 0.72 lit the elbows orange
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
        # scatter turned the face orange-red. 129.1: half of it still made elbows and knees glow in hard sun with a red
        # rim at every shadow edge; 0.15 only softens the terminator
        scatter = node(mat, unreal.MaterialExpressionCustom, -350, 900,
                       code="return Amount * (1.0 - saturate(max(Mask.b, MaskA)));",
                       output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Scatter")
        _custom_inputs(scatter, ["Mask", "MaskA", "Amount"])
        link(face, scatter, "Mask")
        link(face, scatter, "MaskA", "A")
        link(scalar(mat, "ScatterAmount", 0.15, -600, 1000), scatter, "Amount")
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


# 109.2: one clock for the surf on the water (SURF) and the wash on the sand (BEACH_WASH). beat counts the waves that
# have arrived at this spot of the shore, one in 9 s; the delay makes a front arrive in pieces and not as a ruled line.
# size() is how big wave number n is here, 0..1: some break white, some hardly show. p in metres, Time in seconds.
# The struct is the usual way to have functions inside a Custom node.
SURF_CLOCK = """
struct FSurf
{
    float hash(float2 id)
    {
        float3 h = frac(float3(id.xyx) * 0.1031);
        h += dot(h, h.yzx + 33.33);
        return frac((h.x + h.y) * h.z);
    }
    float noise(float2 q)
    {
        float2 id = floor(q), f = frac(q);
        f = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(hash(id), hash(id + float2(1, 0)), f.x), lerp(hash(id + float2(0, 1)), hash(id + 1.0), f.x), f.y);
    }
    float size(float n, float2 p) { return smoothstep(0.2, 0.75, noise(p / 38.0 + frac(n * 0.137) * 91.0)); }
    float lace(float2 p) { return 0.6 * noise(p / 0.9) + 0.4 * noise(p / 0.31 + 7.0); }
};
FSurf surf;
float beat = Time / 9.0 + 1.3 * surf.noise(p / 70.0 + 5.0);
"""

# 109.2: what the sea does to the beach. Z is the height above the sea in cm, the sand rises 2 cm per metre. Each wave
# runs up to 1 to 7 cm (0.5 to 3.5 m of beach) and drains slowly; its rim of foam stays behind as a thin line that
# fades. Returns x = wet sand, y = film of water, z = foam.
BEACH_WASH = """
float2 p = World / 100.0;
float2 fw = fwidth(p); // before the way out: derivatives need all four pixels
if (Z > 24.0 || Z < -60.0) return 0;
float far = saturate(max(fw.x, fw.y) / 1.5 - 0.2); // foam finer than a pixel fades to its average, or it shimmers
""" + SURF_CLOCK + """
float n = floor(beat), f = frac(beat);
float top = 1.0 + 6.0 * surf.size(n, p);
float before = 1.0 + 6.0 * surf.size(n - 1.0, p);
float level = top * (f < 0.3 ? smoothstep(0.0, 0.3, f) : 1.0 - pow((f - 0.3) / 0.7, 2.0));
float lace = lerp(surf.lace(p), 0.5, far);
float fresh = smoothstep(0.0, 0.1, f); // the new wave takes over from the old one without a jump
// the edge wanders by a metre: along the exact contour it ran in dashes over the steps of the height map
float dry = Z;
Z += 2.6 * (surf.noise(p / 3.4) - 0.5) + 1.2 * (surf.noise(p / 1.1 + 3.0) - 0.5);
float film = smoothstep(0.25, -0.25, Z - level);
float rim = smoothstep(0.9, 0.0, abs(Z - level + 0.5)) * (f < 0.3 ? 0.25 + 0.75 * fresh : 1.0 - 0.75 * (f - 0.3) / 0.7);
float bubbles = film * smoothstep(-6.0, 0.5, Z - level) * (1.0 - f) * fresh * smoothstep(0.45, 0.65, lace) * 0.7;
float left = smoothstep(0.9, 0.0, abs(Z - top)) * smoothstep(0.3, 0.45, f) * (1.0 - 0.4 * f)
    + smoothstep(0.9, 0.0, abs(Z - before)) * step(level, Z) * 0.6 * (1.0 - f);
left *= smoothstep(0.45, 0.7, lace) * surf.noise(p / 5.0 + 11.0);
Z = dry;
float wet = smoothstep(15.0 + 6.0 * (surf.noise(p / 6.0) - 0.5), 7.0, Z);
// the sand under the sea keeps its bright colour, the blue above it lives on that
wet *= smoothstep(-20.0, -1.0, Z);
return float3(wet, film * step(-1.0, Z), saturate(rim * (0.55 + 0.45 * lace) + bubbles + left) * (1.0 - 0.5 * far));
"""


def ground_material():
    """Landscape: layers A and B mixed by large-scale noise, rock R on steep slopes, snow S above SnowStartM height."""
    mat = new_material("M_Ground")
    layers = {}
    for i, (key, default) in enumerate((("A", "leafy_grass"), ("B", "forrest_ground_01"), ("R", "rocky_terrain_02"), ("S", "snow_02"))):
        y = i * 900
        uv = slope_uv(mat, key + "TileM", 4.0, -1400, y)  # 107.2: no streaks down a steep slope
        color = slope_texture(mat, key + "Color", ph(default, "diff"), uv, -1100, y)
        tint = node(mat, unreal.MaterialExpressionVectorParameter, -1100, y + 260, parameter_name=key + "Tint",
                    default_value=unreal.LinearColor(1, 1, 1, 1))
        if key == "R":
            rock_scan, rock_tint = color, tint  # 120.1
        layers[key] = (op(mat, unreal.MaterialExpressionMultiply, color, tint, -850, y),
                       slope_texture(mat, key + "Normal", ph(default, "nor_gl"), uv, -1100, y + 400, "normal"),
                       slope_texture(mat, key + "ARM", ph(default, "arm"), uv, -1100, y + 650, "linear"))

    # Blend mask A/B: noise over ~40 m, BAmount = share of B
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -1400, 2800)
    noise = node(mat, unreal.MaterialExpressionNoise, -1200, 2800, scale=0.00025, levels=4,
                 output_min=0.0, output_max=1.0, quality=1)
    link(wp, noise, "Position")
    # 113.2: with the static switch LawnLayer on (City) the baked layer "Lawn" is the share of B instead (WLMeadow::LawnWeight).
    # Stretched a little past 0..1, so 0 is paving without a patch and 1 closed lawn, and between them the patches grow
    # together: that is the soft border of the park. The switch is off elsewhere, their shader has no such layer
    lawn = node(mat, unreal.MaterialExpressionLandscapeLayerSample, -1600, 3100, parameter_name="Lawn", preview_weight=0.25)
    amount = node(mat, unreal.MaterialExpressionStaticSwitchParameter, -1100, 3000, parameter_name="LawnLayer", default_value=False)
    share = node(mat, unreal.MaterialExpressionLinearInterpolate, -1350, 3100, const_a=-0.1, const_b=1.2)
    link(lawn, share, "Alpha")
    # The noise is a sum of octaves and exceeds 1 on about a tenth of the ground: without this gate those spots stay green
    # on paving of weight 0
    gate = node(mat, unreal.MaterialExpressionSaturate, -1350, 3250)
    link(op(mat, unreal.MaterialExpressionMultiply, lawn, node(mat, unreal.MaterialExpressionConstant, -1600, 3350, r=8.0),
            -1450, 3250), gate)
    gated = node(mat, unreal.MaterialExpressionLinearInterpolate, -1220, 3150, const_a=-10.0)
    link(share, gated, "B")
    link(gate, gated, "Alpha")
    link(gated, amount, "True")
    link(scalar(mat, "BAmount", 0.5, -1200, 3000), amount, "False")
    inv = node(mat, unreal.MaterialExpressionOneMinus, -1000, 3000)
    link(amount, inv)
    diff = op(mat, unreal.MaterialExpressionSubtract, noise, inv, -850, 2800)
    sharp = node(mat, unreal.MaterialExpressionMultiply, -700, 2800, const_b=6.0)
    link(diff, sharp, "A")
    biased = node(mat, unreal.MaterialExpressionAdd, -550, 2800, const_b=0.5)
    link(sharp, biased, "A")
    mix_noise = node(mat, unreal.MaterialExpressionSaturate, -400, 2800)
    link(biased, mix_noise)
    # 121.2: with the static switch Fields on (Villages) the share of B comes from the plots of ground_fields.FIELDS, with
    # factors for both colours and the wet soil of the rice. The other worlds carry nothing of it
    fields = node(mat, unreal.MaterialExpressionCustom, -700, 2500, code=ground_fields.FIELDS,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Fields")
    outs = []
    for name, kind in (("Green", unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                       ("Soil", unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                       ("Wet", unreal.CustomMaterialOutputType.CMOT_FLOAT1)):
        co = unreal.CustomOutput()
        co.set_editor_property("output_name", name)
        co.set_editor_property("output_type", kind)
        outs.append(co)
    fields.set_editor_property("additional_outputs", outs)
    _custom_inputs(fields, ("World", "Lawn", "Leaf", "Paddy"))
    link(wp, fields, "World")
    link(node(mat, unreal.MaterialExpressionLandscapeLayerSample, -950, 2550, parameter_name="Lawn", preview_weight=0.25),
         fields, "Lawn")
    link(node(mat, unreal.MaterialExpressionCollectionParameter, -950, 2650, parameter_name="Leaf",
              collection=season_collection()), fields, "Leaf")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -950, 2400, parameter_name="PaddyCentre",
              default_value=unreal.LinearColor(1e9, 1e9, 0, 0)), fields, "Paddy")

    def with_fields(on, off, x, y, output=""):
        switch = node(mat, unreal.MaterialExpressionStaticSwitchParameter, x, y, parameter_name="Fields", default_value=False)
        link(on, switch, "True", output)
        link(off, switch, "False")
        return switch

    mix_b = with_fields(fields, mix_noise, -350, 2700)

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
    # 122: static switch HighGround (Stelvio, Sella): above HighStartM the ground turns to scree, the R layer that is sampled
    # anyway, by a share of HighRock; the noise frays the border. Off, the other worlds keep their shader
    def high_ground(on, off, x, y):
        switch = node(mat, unreal.MaterialExpressionStaticSwitchParameter, x, y, parameter_name="HighGround", default_value=False)
        link(on, switch, "True")
        link(off, switch, "False")
        return switch
    float1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
    rock = high_ground(custom_node(
        mat, "return max(Rock, HighRock * saturate((Z / 100.0 - Start) / max(Blend, 1.0) + Jitter));", float1, "HighGround", -700, 3150,
        Rock=rock, Z=wz, Jitter=jitter, Start=scalar(mat, "HighStartM", 100000.0, -950, 3150),
        Blend=scalar(mat, "HighBlendM", 300.0, -950, 3200), HighRock=scalar(mat, "HighRock", 0.75, -950, 3250)), rock, -550, 3200)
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
    # 105.10: the sand island ("Sand" layer, baked by WLRoad.cpp from the land outline marked sand) is S at any
    # height and on any slope, so its dunes stay sand above the beach line and against the far canopy green.
    # Other worlds carry no such layer; their weight is 0 and the S alpha stays as it is
    sand_land = node(mat, unreal.MaterialExpressionLandscapeLayerSample, -400, 3650, parameter_name="Sand",
                     preview_weight=0.0)
    snow = op(mat, unreal.MaterialExpressionMax, snow, sand_land, -250, 3550)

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

    # 120.1: static switch BareRock (Alps). Off, the other worlds keep their shader. On, layer R is grey rock: the scan is
    # olive and no tint makes it grey, so its hue goes first; streaks stretched along Z run down the steep faces
    def bare_rock(on, off, x, y):
        switch = node(mat, unreal.MaterialExpressionStaticSwitchParameter, x, y, parameter_name="BareRock", default_value=False)
        link(on, switch, "True")
        link(off, switch, "False")
        return switch
    streaks = node(mat, unreal.MaterialExpressionNoise, -650, 2250, scale=0.0012, levels=3,
                   output_min=0.72, output_max=1.2, quality=1)
    link(op(mat, unreal.MaterialExpressionMultiply, wp,
            node(mat, unreal.MaterialExpressionConstant3Vector, -950, 2350, constant=unreal.LinearColor(1, 1, 0.15, 1)),
            -800, 2250), streaks, "Position")
    grey = node(mat, unreal.MaterialExpressionDesaturation, -950, 1700)  # Fraction unconnected: fully grey
    link(rock_scan, grey)
    grey = op(mat, unreal.MaterialExpressionMultiply, op(mat, unreal.MaterialExpressionMultiply, grey, rock_tint, -800, 1700),
              streaks, -650, 1700)
    R = (bare_rock(grey, R[0], -500, 1700), R[1], R[2])

    def factored(color, output, y):  # 121.2
        times = node(mat, unreal.MaterialExpressionMultiply, -700, y)
        link(color, times, "A")
        link(fields, times, "B", output)
        return with_fields(times, color, -550, y)
    A = (factored(A[0], "Green", 100),) + A[1:]
    B = (factored(B[0], "Soil", 1000),) + B[1:]

    # 125.3: with the static switch Beach on (Coast) the green of the hills is drier than that of the shore: up to DryAmount of
    # the way from 25 to 90 m above the sea. The factors turn ATint and BTint of MI_Ground_Coast into (0.38, 0.50, 0.29) and
    # (0.46, 0.52, 0.38): paler, green still the strongest channel, never straw
    dry_amount = scalar(mat, "DryAmount", 0.6, -900, 150)

    def drier(color, factor, y):
        code = "return Color * lerp(1.0, float3(%.3f, %.3f, %.3f), Amount * smoothstep(2500.0, 9000.0, Z));" % factor
        switch = node(mat, unreal.MaterialExpressionStaticSwitchParameter, -450, y, parameter_name="Beach", default_value=False)
        link(custom_node(mat, code, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "DryHills", -600, y, Color=color, Amount=dry_amount, Z=wz), switch, "True")
        link(color, switch, "False")
        return switch
    A = (drier(A[0], (0.38 / 0.30, 0.50 / 0.56, 0.29 / 0.27), 150),) + A[1:]
    B = (drier(B[0], (0.46 / 0.42, 0.52 / 0.54, 0.38 / 0.40), 1050),) + B[1:]

    # 104.14b: shingle and lava are landscape layers ("Shingle", "Lava"); BakeLandscape writes their weightmaps
    # from the shore sections of Scripts/coast_network.json. Other worlds carry no such layers, their weight is
    # 0 and the sand stays as it is. Only the base colour changes; ponytail: no BeachNormal/BeachARM — pebbles
    # keep the sand normal and roughness; blend clean_pebbles / coast_sand_02 normal and ARM too if the
    # close-up has to carry the relief.
    # A sharp edge: the weights fade over the last metres of their band, and a faint mix of the kind texture
    # would show its own tiling through the sand. Saturate((weight - 0.25) * 4) keeps the band, drops the haze.
    def kind_alpha(layer, y):
        a = node(mat, unreal.MaterialExpressionLandscapeLayerSample, -350, y, parameter_name=layer,
                 preview_weight=0.0)
        a = op(mat, unreal.MaterialExpressionSubtract, a, node(mat, unreal.MaterialExpressionConstant, -200, y + 60, r=0.25), 40, y)
        a = op(mat, unreal.MaterialExpressionMultiply, a, node(mat, unreal.MaterialExpressionConstant, 40, y + 60, r=4.0), 140, y)
        sat = node(mat, unreal.MaterialExpressionSaturate, 220, y)
        link(a, sat)
        return sat
    shingle = kind_alpha("Shingle", 640)
    lava = kind_alpha("Lava", 760)
    shingle_color = op(mat, unreal.MaterialExpressionMultiply,
                       texture(mat, "ShingleColor", ph("clean_pebbles", "diff"),
                               world_uv(mat, "ShingleTileM", 2.0, -350, 880), 0, 880),
                       node(mat, unreal.MaterialExpressionConstant3Vector, 200, 940,
                            constant=unreal.LinearColor(1.05, 1.02, 0.96, 1)), 150, 880)
    lava_color = op(mat, unreal.MaterialExpressionMultiply,
                    texture(mat, "LavaColor", ph("coast_sand_02", "diff"),
                            world_uv(mat, "LavaTileM", 4.0, -350, 1000), 0, 1000),
                    node(mat, unreal.MaterialExpressionConstant3Vector, 200, 1060,
                         constant=unreal.LinearColor(0.22, 0.21, 0.2, 1)), 150, 1000)
    shingled = op(mat, unreal.MaterialExpressionLinearInterpolate, S[0], shingle_color, 300, 880)
    link(shingle, shingled, "Alpha")
    S = (op(mat, unreal.MaterialExpressionLinearInterpolate, shingled, lava_color, 450, 880), S[1], S[2])
    link(lava, S[0], "Alpha")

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
    # 120.1: no wood on a rock face, or the far wall is one blue-green sheet
    no_rock = node(mat, unreal.MaterialExpressionOneMinus, -550, 4150)
    link(rock, no_rock)
    far = bare_rock(op(mat, unreal.MaterialExpressionMultiply, far, no_rock, -400, 4100), far, -250, 4000)
    # 122: and none above the tree line
    far = high_ground(custom_node(mat, "return Far * (1.0 - saturate((Z / 100.0 - Top) / 200.0));", float1, "FarTop", -200, 4150,
                                  Far=far, Z=wz, Top=scalar(mat, "FarTopM", 100000.0, -400, 4250)), far, -100, 4000)
    # Crowns about 12 m across, plus the large-scale variation
    crowns = node(mat, unreal.MaterialExpressionNoise, -1200, 4600, scale=0.0008, levels=3,
                  output_min=0.7, output_max=1.2, quality=1)
    link(wp, crowns, "Position")
    # 107.2: stands of wood and clearings, 100-200 m across, so a far slope is no single tone
    stands = node(mat, unreal.MaterialExpressionNoise, -1200, 4700, scale=0.00007, levels=4,
                  output_min=0.35, output_max=1.75, quality=1)
    link(wp, stands, "Position")
    canopy = op(mat, unreal.MaterialExpressionMultiply,
                node(mat, unreal.MaterialExpressionVectorParameter, -1200, 4800, parameter_name="FarColor",
                     default_value=unreal.LinearColor(0.035, 0.07, 0.025, 1)),
                op(mat, unreal.MaterialExpressionMultiply, op(mat, unreal.MaterialExpressionMultiply, crowns, stands, -1000, 4700),
                   macro, -1000, 4600), -850, 4600)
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
    # 113.2: in the City the paving is not tinted either ("Automatic" is autumn there, the slabs turned to orange sand).
    # mix_b is the share of lawn, so only lawn and slopes take the tint
    paved = node(mat, unreal.MaterialExpressionStaticSwitchParameter, 350, 450, parameter_name="LawnLayer", default_value=False)
    bare = node(mat, unreal.MaterialExpressionOneMinus, 200, 450)
    link(op(mat, unreal.MaterialExpressionMax, mix_b, rock, 50, 450), bare)
    link(bare, paved, "True")
    # 121.2: nor does the bare soil of the fields
    link(with_fields(fields, node(mat, unreal.MaterialExpressionConstant, 50, 550, r=0.0), 200, 550), paved, "False")
    keep = op(mat, unreal.MaterialExpressionMax, snow, paved, 450, 350)
    # 120.1: grey rock takes no season tint, autumn turned it orange
    keep = bare_rock(op(mat, unreal.MaterialExpressionMax, keep, rock, 500, 450), keep, 600, 350)
    link(keep, base_far, "Alpha")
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
    rice = node(mat, unreal.MaterialExpressionLinearInterpolate, 950, 700, const_b=0.2)  # 121.2: water between the rows
    link(rough_out, rice, "A")
    link(fields, rice, "Alpha", "Wet")
    rough_out = with_fields(rice, rough_out, 1050, 800)

    normal_out = node(mat, unreal.MaterialExpressionCustom, 900, 400, code=NORMAL_MACRO,
                      output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="MacroNormal")
    _custom_inputs(normal_out, ("Normal", "Macro", "Amount", "Far"))
    link(far, normal_out, "Far")
    link(blend(A[1], B[1], R[1], S[1], 400), normal_out, "Normal")
    link(macro, normal_out, "Macro")
    link(scalar(mat, "MacroNormal", 1.0, 700, 550), normal_out, "Amount")

    # 109.2: wet sand and the wash of the waves, only where the static switch Beach is on (Coast); the others pay nothing.
    # It stays out of the virtual texture below: its pages follow late and would show an old wave
    wash = custom_node(mat, BEACH_WASH, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "BeachWash", 700, -500,
                       World=mask(mat, wp, "rg", 500, -500), Z=wz, Time=node(mat, unreal.MaterialExpressionTime, 500, -400))
    float3, float1 = unreal.CustomMaterialOutputType.CMOT_FLOAT3, unreal.CustomMaterialOutputType.CMOT_FLOAT1
    washed = (
        (base_far, MP.MP_BASE_COLOR, float3, "return lerp(Dry * lerp(1.0, float3(0.5, 0.48, 0.47), Wash.x), 0.85, Wash.z);"),
        (normal_out, MP.MP_NORMAL, float3, "return normalize(lerp(Dry, float3(0, 0, 1), saturate(0.5 * Wash.x + Wash.y)));"),
        (rough_out, MP.MP_ROUGHNESS, float1, "return lerp(lerp(lerp(Dry, 0.35, Wash.x), 0.08, Wash.y), 0.8, Wash.z);"))
    for i, (dry, prop, kind, code) in enumerate(washed):
        beach = node(mat, unreal.MaterialExpressionStaticSwitchParameter, 1200, i * 250, parameter_name="Beach",
                     default_value=False)
        link(custom_node(mat, code, kind, "Washed", 1000, i * 250, Dry=dry, Wash=wash), beach, "True")
        link(dry, beach, "False")
        mel.connect_material_property(beach, "", prop)
    mel.connect_material_property(blend(channel(A[2], "r", 1100), channel(B[2], "r", 1150), channel(R[2], "r", 1200), channel(S[2], "r", 1250), 1100), "", MP.MP_AMBIENT_OCCLUSION)
    # 94.3: what props standing on this ground blend into — the near colour with season tint and snow cover,
    # but built from `base` and not from base_far: the far effect is camera dependent (a synthetic camera per
    # page) and would paint every page a different colour
    near = node(mat, unreal.MaterialExpressionLinearInterpolate, 700, 300)
    link(op(mat, unreal.MaterialExpressionMultiply, base, tint, 600, 200), near, "A")
    link(base, near, "B")
    link(keep, near, "Alpha")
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
        return mi

    # Jungle, 119.1: earth with moss under dark leaf litter instead of lime green grass, S is the river mud (baked layer
    # "Sand"; no snow here, WLSeason::Snow). Tint = wanted mean linear colour / mean of the photo: A (0.030, 0.044, 0.025),
    # B (0.034, 0.044, 0.030): less red than green, or the forest floor reads yellow; S (0.040, 0.030, 0.018)
    instance("MI_Ground_Jungle",
             {"ATileM": 2.5, "BTileM": 2.5, "RTileM": 8.0, "STileM": 2.0, "BAmount": 0.65, "RockSlope": 0.72, "FarAmount": 1.0,
              "ATint": unreal.LinearColor(0.216, 0.44, 0.66, 1), "BTint": unreal.LinearColor(0.48, 0.95, 1.6, 1),
              "STint": unreal.LinearColor(0.295, 0.311, 0.508, 1),
              "RTint": unreal.LinearColor(0.55, 0.58, 0.9, 1), "FarColor": unreal.LinearColor(0.05, 0.13, 0.03, 1)},
             {"A": "brown_mud_leaves_01", "B": "forest_leaves_03", "R": "rocky_terrain_02", "S": "brown_mud_leaves_01"})
    # Alps: alpine meadow and conifer floor, grey rock, snow from 1400 m, conifer green in the distance
    # 120.1: rock grey about 0.18 linear, scan mean (0.082, 0.078, 0.013)
    alps = instance("MI_Ground_Alps",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "STileM": 6.0, "BAmount": 0.45, "RockSlope": 0.78, "FarAmount": 0.8,
              "SnowStartM": 1400.0, "SnowBlendM": 250.0,
              "ATint": unreal.LinearColor(0.22, 0.52, 0.40, 1), "BTint": unreal.LinearColor(0.45, 0.62, 0.55, 1),
              "RTint": unreal.LinearColor(2.5, 2.5, 2.55, 1), "FarColor": unreal.LinearColor(0.03, 0.05, 0.02, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02", "S": "snow_02"})
    mel.set_material_instance_static_switch_parameter_value(alps, "BareRock", True)
    mel.update_material_instance(alps)
    assets.save_loaded_asset(alps)
    # Stelvio (60.6, 122): the pass climbs from 910 m to 2 751 m in summer, so only a thin old snow lies on its last
    # kilometre; meadow up to 2 300 m, then pale scree, no far wood above 2 200 m. Winter comes from MPC_Season
    stelvio = instance("MI_Ground_Stelvio",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "STileM": 6.0, "BAmount": 0.45, "RockSlope": 0.78, "FarAmount": 0.8,
              "SnowStartM": 2650.0, "SnowBlendM": 300.0, "HighStartM": 2300.0, "HighBlendM": 350.0, "HighRock": 0.75, "FarTopM": 2200.0,
              "ATint": unreal.LinearColor(0.24, 0.52, 0.40, 1), "BTint": unreal.LinearColor(0.45, 0.62, 0.55, 1),  # red below green, or the meadow reads yellow
              "RTint": unreal.LinearColor(3.0, 3.0, 3.1, 1), "FarColor": unreal.LinearColor(0.03, 0.05, 0.02, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02", "S": "snow_02"})
    # Sella (71.1, 122): the passes lie between 1 850 and 2 205 m and are green in summer; snow only on the summits (2 900 m,
    # BACKDROP_SNOW), pale dolomite scree from 2 250 m on, no far wood above the tree line of 1 950 m
    dolomites = instance("MI_Ground_Sella",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "STileM": 6.0, "BAmount": 0.45, "RockSlope": 0.78, "FarAmount": 0.8,
              "SnowStartM": 2900.0, "SnowBlendM": 300.0, "HighStartM": 2250.0, "HighBlendM": 300.0, "HighRock": 0.5, "FarTopM": 1950.0,
              "ATint": unreal.LinearColor(0.24, 0.52, 0.40, 1), "BTint": unreal.LinearColor(0.45, 0.62, 0.55, 1),  # red below green, or the meadow reads yellow
              "RTint": unreal.LinearColor(3.5, 3.45, 3.4, 1), "FarColor": unreal.LinearColor(0.03, 0.05, 0.02, 1)},
             {"A": "leafy_grass", "B": "forrest_ground_01", "R": "rocky_terrain_02", "S": "snow_02"})
    for mi in (stelvio, dolomites):  # 122: the grey rock of the Alps (120.1) and the scree
        for switch in ("BareRock", "HighGround"):
            mel.set_material_instance_static_switch_parameter_value(mi, switch, True)
        mel.update_material_instance(mi)
        assets.save_loaded_asset(mi)
    # Coast: green meadow, pale limestone on the cliffs, sand up to 2.1 m above sea level (Z = 0, 105.2).
    # 104.25: RockSlope stays 0.8 — rock appears where the normal's Z drops below it, so 0.8 already paints
    # every wall steeper than 37 degrees as rock; the 56-degree cliff faces carry it
    sand, sand_tint = coast_sand()
    coast = instance("MI_Ground_Coast",
             {"ATileM": 3.0, "BTileM": 6.0, "RTileM": 8.0, "STileM": 3.0, "BAmount": 0.25, "RockSlope": 0.8, "FarAmount": 0.45,
              # 105.2: the 90 m beaches rise to 1.8 m (WLShoreProfileCm); the sand reaches their top
              "SnowStartM": 2.1, "SnowBlendM": 0.6, "SnowSign": -1.0,
              "ShingleTileM": 4.0, "LavaTileM": 4.0,
              # 105.4: a holiday island instead of a steppe — lush green grass, the dry grass-and-rock photo
              # only in patches (B 0.45 -> 0.15), and a green distance instead of dark olive. 104.27 rejected
              # a blue FarColor (it bleached the slopes); a deep green keeps them dark and reads as vegetation
              # 105.11: a deeper, bluer green instead of lime, and a grey-green macchia in patches (B 0.15 -> 0.25)
              "ATint": unreal.LinearColor(0.30, 0.56, 0.27, 1), "BTint": unreal.LinearColor(0.42, 0.54, 0.40, 1),
              "RTint": unreal.LinearColor(1.15, 1.1, 1.0, 1), "FarColor": unreal.LinearColor(0.03, 0.075, 0.025, 1),
              "STint": unreal.LinearColor(*sand_tint, 1)},
             {"A": "leafy_grass", "B": "aerial_grass_rock", "R": "rocky_terrain_02", "S": sand})
    mel.set_material_instance_static_switch_parameter_value(coast, "Beach", True)  # 109.2
    mel.update_material_instance(coast)
    assets.save_loaded_asset(coast)
    # Desert, 123.2: warm beige sand (nothing yellow), brick brown soil where the baked layer "Lawn" says so (AWLRoad::SoilAt),
    # layered sandstone on the slopes. FarAmount low: its canopy noise drew leopard spots on the far slopes
    sand, tint = desert_sand()
    desert = instance("MI_Ground_Desert",
             {"ATileM": 4.0, "BTileM": 8.0, "RTileM": 7.0, "BAmount": 0.25, "RockSlope": 0.72, "FarAmount": 0.25,
              "ATint": unreal.LinearColor(*tint, 1), "BTint": unreal.LinearColor(1.5, 1.9, 2.4, 1),
              "RTint": unreal.LinearColor(1.1, 1.5, 2.4, 1), "FarColor": unreal.LinearColor(0.30, 0.215, 0.155, 1)},
             {"A": sand, "B": "red_laterite_soil_stones", "R": "cliff_side"})
    mel.set_material_instance_static_switch_parameter_value(desert, "LawnLayer", True)
    mel.update_material_instance(desert)
    assets.save_loaded_asset(desert)
    # City: pavement slabs, lawn patches between. 113.1: tinted; without it all three photos are straw or beige and
    # the ground read as sand. Mean linear colour of the texture times the tint, as sRGB: paving (128,117,104) -> (118,118,118),
    # lawn (154,134,93) -> (79,104,59), slopes (115,99,48) -> (84,98,62). 113.2: the baked layer replaces BAmount
    city = instance("MI_Ground_City",
             {"ATileM": 3.0, "BTileM": 4.0, "RTileM": 8.0, "BAmount": 0.25, "RockSlope": 0.75,
              "ATint": unreal.LinearColor(0.835, 1.01, 1.32, 1), "BTint": unreal.LinearColor(0.24, 0.58, 0.4, 1),
              "RTint": unreal.LinearColor(0.52, 0.98, 1.63, 1)},
             {"A": "concrete_pavement", "B": "leafy_grass", "R": "aerial_grass_rock"})
    mel.set_material_instance_static_switch_parameter_value(city, "LawnLayer", True)
    mel.update_material_instance(city)
    assets.save_loaded_asset(city)
    # Ice: packed snow, blue-grey rock, snow cover everywhere (the snow line lies below the lake)
    instance("MI_Ground_Ice",
             {"ATileM": 4.0, "BTileM": 6.0, "RTileM": 8.0, "STileM": 7.0, "BAmount": 0.3, "RockSlope": 0.7, "FarAmount": 0.7,
              "SnowStartM": -300.0, "SnowBlendM": 200.0,  # 107.2: at 0 the snow was only half there at road level, beige sand showed
              "ATint": unreal.LinearColor(0.86, 0.93, 1.0, 1), "BTint": unreal.LinearColor(0.6, 0.7, 0.82, 1),
              "RTint": unreal.LinearColor(0.55, 0.62, 0.72, 1), "FarColor": unreal.LinearColor(0.35, 0.45, 0.6, 1),
              "STint": unreal.LinearColor(*ICE_SNOW_TINT, 1)},
             # 118.1: snow_02 is grey and full of scratches that read as worms
             {"A": "coast_sand_01", "B": "rocky_terrain_02", "R": "aerial_grass_rock", "S": "snow_010a"})
    # Neon: dark wet asphalt and concrete with a violet cast
    neon = instance("MI_Ground_Neon",
             {"ATileM": 3.0, "BTileM": 5.0, "RTileM": 8.0, "BAmount": 0.55, "RockSlope": 0.75, "FarAmount": 1.0,
              "ATint": unreal.LinearColor(0.55, 0.5, 0.7, 1), "BTint": unreal.LinearColor(0.14, 0.15, 0.22, 1),
              "RTint": unreal.LinearColor(0.35, 0.32, 0.45, 1), "FarColor": unreal.LinearColor(0.02, 0.01, 0.04, 1)},
             {"A": "concrete_pavement", "B": "asphalt_02", "R": "rocky_terrain_02"})
    # 117.3: no lawn is baked in Neon, so B counts nothing and the autumn of the menu no longer turns the ground orange
    mel.set_material_instance_static_switch_parameter_value(neon, "LawnLayer", True)
    mel.update_material_instance(neon)
    assets.save_loaded_asset(neon)
    # Villages, 121.2: straight plots (ground_fields.py) of dark brown soil and calm green instead of blots. The tints are
    # the wanted colour divided by the mean of the texture: grass linear (0.085, 0.115, 0.045), soil (0.107, 0.068, 0.045)
    villages = instance("MI_Ground_Villages",
             {"ATileM": 4.0, "BTileM": 4.0, "RTileM": 8.0, "BAmount": 0.25, "RockSlope": 0.75, "FarAmount": 0.35,
              "ATint": unreal.LinearColor(0.27, 0.50, 0.44, 1), "BTint": unreal.LinearColor(1.09, 1.33, 2.10, 1),
              "RTint": unreal.LinearColor(0.85, 0.82, 0.74, 1), "FarColor": unreal.LinearColor(0.05, 0.08, 0.035, 1),
              # the middle of Longshan (lap 0.851), rice within 500 m of it
              "PaddyCentre": unreal.LinearColor(103100.0, -150700.0, 0, 0)},
             {"A": "leafy_grass", "B": "farm_soil", "R": "rocky_terrain_02"})
    mel.set_material_instance_static_switch_parameter_value(villages, "Fields", True)
    mel.update_material_instance(villages)
    assets.save_loaded_asset(villages)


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
# 106.3: Side makes the fade one-sided (-1: only the edge at Across 0, +1: only the one at Across 1, 0: both).
# The fringe over the tarmac needs it: solid at the asphalt edge, dissolving inward, no band across the road.
SHOULDER_EDGE = """
float e0 = Across * WidthM;
float e1 = (1.0 - Across) * WidthM;
float edge = Side < -0.5 ? e0 : Side > 0.5 ? e1 : min(e0, e1);
float m = saturate((edge - Wobble * Noise) / max(FadeM, 0.01));
return Up < 0.5 ? 0.0 : m;
"""


def shoulder_edge(mat, x, y):
    """98.9: opacity 0..1 of a shoulder ribbon's top face, fading out over its outer metre (SHOULDER_EDGE).
    ShoulderWidthM is the ribbon's full width; C++ sets it (AWLRoad::ShoulderMaterial)."""
    custom = node(mat, unreal.MaterialExpressionCustom, x, y, code=SHOULDER_EDGE,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="ShoulderEdge")
    _custom_inputs(custom, ["Across", "WidthM", "Wobble", "FadeM", "Noise", "Up", "Side"])
    link(mask(mat, node(mat, unreal.MaterialExpressionTextureCoordinate, x - 400, y), "g", x - 250, y), custom, "Across")
    link(scalar(mat, "ShoulderWidthM", 11.0, x - 250, y + 100), custom, "WidthM")
    link(scalar(mat, "EdgeWobbleM", 0.6, x - 250, y + 200), custom, "Wobble")
    link(scalar(mat, "EdgeFadeM", 0.8, x - 250, y + 300), custom, "FadeM")
    link(scalar(mat, "EdgeSide", 0.0, x - 250, y + 600), custom, "Side")
    # About 4 m from one bulge to the next along the road: shorter reads as fringe, longer as a wavy ruler line
    noise = node(mat, unreal.MaterialExpressionNoise, x - 250, y + 400, scale=0.0025, levels=2,
                 output_min=0.0, output_max=1.0, quality=1)
    link(node(mat, unreal.MaterialExpressionWorldPosition, x - 450, y + 400), noise, "Position")
    link(noise, custom, "Noise")
    link(mask(mat, node(mat, unreal.MaterialExpressionVertexNormalWS, x - 450, y + 550), "b", x - 250, y + 550),
         custom, "Up")
    return custom


def coast_sand():
    """105.4: the sand of the Coast beaches, texture and gain. The fine Thai beach sand (Megascans) bleached to the
    white of a Caribbean beach: the scan averages a grey beige (linear 0.18, 0.15, 0.11); the bluish gain lifts it
    to a near-white warm sand (about sRGB 0.73, 0.68, 0.63) — the first rebuild read grey at (1.55, 1.5, 1.38).
    Without the Fab download the light Poly Haven sand keeps its 104.23 gain, which already bleaches it white."""
    if assets.does_directory_exist("/Game/PolyHaven/Textures/fab_thai_beach_sand"):
        return "fab_thai_beach_sand", (2.7, 2.8, 3.3)
    return "coast_sand_01", (1.32, 1.3, 1.24)


def desert_sand():
    """123.2: the sand of the Desert, texture and gain: about linear 0.45, 0.30, 0.25, rose beige: under the warm sun 0.33 green read as straw."""
    if assets.does_directory_exist("/Game/PolyHaven/Textures/fab_thai_beach_sand"):
        return "fab_thai_beach_sand", (2.5, 2.0, 2.3)
    return "coast_sand_01", (2.0, 1.73, 2.32)


# 123.2: a round sheet that frays at its rim (salt pan), from the UV of the engine plane
DISC_EDGE = """
float r = length(UV * 2.0 - 1.0) * 1.06;
return 1.0 - smoothstep(0.86, 1.0, r + 0.1 * (Noise - 0.5));
"""
# 123.2: hot air over the road: from 120 m on, seen at less than about 2 degrees, trembling patches that mirror the sky
MIRAGE = """
float3 to = World - Camera;
float away = length(to);
float graze = abs(dot(to / away, Normal));
float2 fwd = normalize(to.xy + 0.0001);
float2 p = float2(dot(World.xy, float2(-fwd.y, fwd.x)) / 250.0, dot(World.xy, fwd) / 1500.0);
float t = Time * 0.35;
float n = 0.5 + 0.22 * sin(p.x * 1.7 + 2.0 * sin(p.y * 1.3 + t)) + 0.18 * sin(p.y * 4.1 - 2.3 * t + sin(p.x * 3.0)) + 0.1 * sin(p.y * 11.0 + 5.0 * t);
return smoothstep(12000.0, 22000.0, away) * (1.0 - smoothstep(0.012, 0.030, graze)) * smoothstep(0.42, 0.62, n) * (1.0 - Night) * (1.0 - Wet);
"""


# 113.2: slabs whose joints run along the kerb. AWLRoad::AddRibbon gives each piece of the sidewalk its two ends, their
# directions and its stretch of the road in metres (as for RIVER); boxes without them (cross streets) are projected from above.
PAVING_UV = """
float2 p = World / 100.0;
if (dot(Dirs, Dirs) < 0.5) return p / Tile;
float d0 = dot(p - Ends.xy, Dirs.xy), d1 = dot(Ends.zw - p, Dirs.zw);
float u = saturate(d0 / max(d0 + d1, 0.001));
float2 t = normalize(lerp(Dirs.xy, Dirs.zw, u));
float across = dot(p - lerp(Ends.xy, Ends.zw, u), float2(-t.y, t.x));
return float2(frac(Span.x / Tile) + u * (Span.y - Span.x) / Tile, across / Tile);
"""


def paving_uv(mat, tile_m, x, y):
    def piece(name, index, at):
        vector = node(mat, unreal.MaterialExpressionVectorParameter, x - 500, at, parameter_name=name,
                      default_value=unreal.LinearColor(0, 0, 0, 0), use_custom_primitive_data=True,
                      primitive_data_index=index)
        all4 = node(mat, unreal.MaterialExpressionAppendVector, x - 300, at)
        link(vector, all4, "A")
        link(vector, all4, "B", "A")
        return all4
    return custom_node(mat, PAVING_UV, unreal.CustomMaterialOutputType.CMOT_FLOAT2, "PavingUV", x, y,
                       World=mask(mat, node(mat, unreal.MaterialExpressionWorldPosition, x - 500, y), "rg", x - 300, y),
                       Tile=scalar(mat, "TileM", tile_m, x - 300, y + 120), Ends=piece("PavingEnds", 0, y + 250),
                       Dirs=piece("PavingDirs", 4, y + 450), Span=piece("PavingSpan", 8, y + 650))


# 119.2: a trail 4 m wide, Across 0..1: x ruts at 0.75 m to each side, 45 cm wide, y leaf litter in the middle and on the outer 60 cm
TRAIL = """
float x = (Across - 0.5) * 4.0 + 0.12 * Noise;
float rut = 1.0 - smoothstep(0.13, 0.32, abs(abs(x) - 0.75));
float litter = max(1.0 - smoothstep(0.12, 0.38, abs(x)), smoothstep(1.25, 1.55, abs(x)));
return float2(rut, litter * (1.0 - rut));
"""


# 125.1: the painted part of M_Road_Coast on a ribbon WidthM wide, Across 0..1 over its top. Returns x the edge line (12 cm,
# 50 cm inside the edge as in 112.1; far away it thins out instead of growing with the pixel), y the two wheel tracks of each
# lane, z the side face of the slab: 8 cm of it stand open over the shoulder, in the shade a dark line along the verge
ROAD_LINES = """
float d = abs(Across - 0.5) * WidthM;
float up = step(0.5, Up);
float px = max(fwidth(d), 0.001);
float off = abs(d - (WidthM * 0.5 - 0.5));
float edge = (1.0 - smoothstep(max(0.06 - px, 0.0), 0.06 + px, off)) * min(1.0, 0.12 / px);
edge *= 1.0 - 0.7 * smoothstep(0.55, 0.75, Noise);
float track = 1.0 - smoothstep(0.12, 0.38, min(abs(d - 0.9), abs(d - 2.4)));
return float3(edge * up, track * up, (1.0 - up) * SideAsVerge);
"""
COAST_VERGE = (0.091, 0.111, 0.027)  # mean of leafy_grass (linear) times the tint of M_Shoulder_Coast


def node_saturate(mat, src, x, y):
    out = node(mat, unreal.MaterialExpressionSaturate, x, y)
    link(src, out)
    return out


def surface_material(name, asset_id, tile_m, tint_value, season=False, snow_tile_m=None, mesh_uv=False, triplanar=False,
                     blend=None, rvt=True, edge_fade=False, along_kerb=False, spots=(0.62, 1.3), trail=None,
                     disc_fade=False, mirage=False, grey=False, lines=None):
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
    edge_fade=True makes it a shoulder: masked, its outer edge dissolves into the landscape (98.9, shoulder_edge).
    spots is the darkest and brightest factor of the patches on such a shoulder (118.1: fresh snow has hardly any).
    trail=(asset_id, (r, g, b)) makes it a forest trail on a ribbon 4 m wide (119.2, TRAIL): two darker, smoother ruts, the
    second texture between them and at the edges. AWLRoad::Build sets the width of the fade for it.
    disc_fade=True makes a round sheet of a plane (123.2, DISC_EDGE). mirage=True lets the far road shimmer (MIRAGE).
    grey=True takes the hue out of the photo before the tint (122: the rock scan is olive, no tint makes it grey).
    lines=(width in m, (r, g, b)) paints edge lines and wheel tracks on a road ribbon of that width and its side faces in the
    colour of the verge (125.1, ROAD_LINES); knobs: LineWhite, TrackDark (0 = no tracks), SideAsVerge (0 = asphalt)."""
    mat = new_material(name)
    edge = None
    if edge_fade or disc_fade:
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        if disc_fade:
            fray = node(mat, unreal.MaterialExpressionNoise, -500, 1800, scale=0.0007, levels=3, output_min=0.0, output_max=1.0, quality=1)
            link(node(mat, unreal.MaterialExpressionWorldPosition, -700, 1800), fray, "Position")
            edge = custom_node(mat, DISC_EDGE, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "DiscEdge", -300, 1700,
                               UV=node(mat, unreal.MaterialExpressionTextureCoordinate, -500, 1700), Noise=fray)
        else:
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
    elif along_kerb:
        uv = paving_uv(mat, tile_m, -600, 0)  # 113.2
    else:
        uv = world_uv(mat, "TileM", tile_m, -600, 0)
    color = texture(mat, "Color", ph(asset_id, "diff"), uv, -300, 0)
    normal = texture(mat, "Normal", ph(asset_id, "nor_gl"), uv, -300, 400, "normal")
    arm = texture(mat, "ARM", ph(asset_id, "arm"), uv, -300, 700, "linear")
    if blend:
        color, normal, arm = blend_layer(mat, color, normal, arm, *blend)
    if grey:
        hue = color
        color = node(mat, unreal.MaterialExpressionDesaturation, -150, 0)  # Fraction unconnected: fully grey
        link(hue, color)
    tint_rgb = tint_value if isinstance(tint_value, (tuple, list)) else (tint_value,) * 3
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -300, 250, parameter_name="Tint",
                default_value=unreal.LinearColor(*tint_rgb, 1))
    wet = node(mat, unreal.MaterialExpressionCollectionParameter, -600, 950,
               parameter_name="Wet", collection=weather_collection())
    lit = op(mat, unreal.MaterialExpressionMultiply, color, tint, 0, 0)
    rut = None
    if trail:
        wobble = node(mat, unreal.MaterialExpressionNoise, -900, 2300, scale=0.003, levels=2, output_min=-1.0, output_max=1.0, quality=1)
        link(node(mat, unreal.MaterialExpressionWorldPosition, -1100, 2300), wobble, "Position")
        across = mask(mat, node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 2200), "g", -900, 2200)
        zones = custom_node(mat, TRAIL, unreal.CustomMaterialOutputType.CMOT_FLOAT2, "Trail", -700, 2200, Across=across, Noise=wobble)
        rut, litter = mask(mat, zones, "r", -550, 2200), mask(mat, zones, "g", -550, 2300)
        leaves = op(mat, unreal.MaterialExpressionMultiply, texture(mat, "LitterColor", ph(trail[0], "diff"), uv, -900, 2450),
                    node(mat, unreal.MaterialExpressionConstant3Vector, -700, 2600, constant=unreal.LinearColor(*trail[1], 1)), -550, 2450)
        dark = node(mat, unreal.MaterialExpressionLinearInterpolate, -400, 2200, const_a=1.0, const_b=0.7)
        link(rut, dark, "Alpha")
        lit = op(mat, unreal.MaterialExpressionLinearInterpolate, op(mat, unreal.MaterialExpressionMultiply, lit, dark, -250, 2200), leaves, -100, 2300)
        link(litter, lit, "Alpha")
        normal = op(mat, unreal.MaterialExpressionLinearInterpolate, normal,
                    texture(mat, "LitterNormal", ph(trail[0], "nor_gl"), uv, -900, 2800, "normal"), -400, 2700)
        link(litter, normal, "Alpha")
    paint = None
    if lines:
        worn = node(mat, unreal.MaterialExpressionNoise, -900, 3300, scale=0.02, levels=3, output_min=0.0, output_max=1.0, quality=1)
        link(node(mat, unreal.MaterialExpressionWorldPosition, -1100, 3300), worn, "Position")
        zones = custom_node(mat, ROAD_LINES, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "RoadLines", -650, 3200,
                            Across=mask(mat, node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 3200), "g", -900, 3200),
                            Up=mask(mat, node(mat, unreal.MaterialExpressionVertexNormalWS, -1100, 3450), "b", -900, 3450),
                            WidthM=scalar(mat, "RoadWidthM", lines[0], -900, 3550), Noise=worn,
                            SideAsVerge=scalar(mat, "SideAsVerge", 1.0, -900, 3650))
        paint, track, side = (mask(mat, zones, c, -450, 3200 + 100 * i) for i, c in enumerate("rgb"))
        track = op(mat, unreal.MaterialExpressionMultiply, track, scalar(mat, "TrackDark", 0.06, -450, 3550), -300, 3400)
        light = node(mat, unreal.MaterialExpressionOneMinus, -150, 3400)
        link(track, light)
        lit = op(mat, unreal.MaterialExpressionMultiply, lit, light, 0, 3300)
        white = node(mat, unreal.MaterialExpressionVectorParameter, -150, 3500, parameter_name="LineWhite",
                     default_value=unreal.LinearColor(0.72, 0.72, 0.72, 1))
        lit = op(mat, unreal.MaterialExpressionLinearInterpolate, lit, white, 150, 3300)
        link(paint, lit, "Alpha")
        lit = op(mat, unreal.MaterialExpressionLinearInterpolate, lit, node(mat, unreal.MaterialExpressionConstant3Vector, 150, 3500,
                 constant=unreal.LinearColor(*lines[1], 1)), 300, 3300)
        link(side, lit, "Alpha")
    if edge_fade:
        # 107.2 (43.3 KANN): the verge ran past in one even brightness. Patches of about 3 m and, on them, of 30 cm
        # break it up like gravel, dust and worn spots do
        patches = node(mat, unreal.MaterialExpressionNoise, -300, 1450, scale=0.0035, levels=4,
                       output_min=spots[0], output_max=spots[1], quality=1)
        link(node(mat, unreal.MaterialExpressionWorldPosition, -500, 1450), patches, "Position")
        lit = op(mat, unreal.MaterialExpressionMultiply, lit, patches, 100, -100)
    if season:
        snow = node(mat, unreal.MaterialExpressionCollectionParameter, -600, 1200,
                    parameter_name="Snow", collection=season_collection())
        snow_uv = uv if snow_tile_m is None else world_uv(mat, "SnowTileM", snow_tile_m, -600, 1300)
        snowy = op(mat, unreal.MaterialExpressionLinearInterpolate, lit,
                   texture(mat, "Snow", ph("snow_02", "diff"), snow_uv, -300, 1200), 200, 200)
        link(snow, snowy, "Alpha")
        lit = snowy
    lit_wet = op(mat, unreal.MaterialExpressionMultiply, lit, wet_lerp(mat, wet, 1.0, 0.7, 200, 100), 200, 0)
    puddle = None
    if blend:
        # 107.2: rain stands in puddles instead of wetting the whole road alike. A share of about a quarter of the
        # road, patches of a metre or two: smooth water over the asphalt's own relief, and darker
        spots = node(mat, unreal.MaterialExpressionNoise, -900, 1900, scale=0.004, levels=3,
                     output_min=0.0, output_max=1.0, quality=1)
        link(node(mat, unreal.MaterialExpressionWorldPosition, -1100, 1900), spots, "Position")
        level = node(mat, unreal.MaterialExpressionSmoothStep, -700, 1900, const_min=0.56, const_max=0.66)
        link(spots, level, "Value")
        puddle = op(mat, unreal.MaterialExpressionMultiply, level, wet, -550, 1900)
        flat = node(mat, unreal.MaterialExpressionLinearInterpolate, -100, 500)
        link(normal, flat, "A")
        link(node(mat, unreal.MaterialExpressionConstant3Vector, -300, 600, constant=unreal.LinearColor(0, 0, 1, 1)), flat, "B")
        link(puddle, flat, "Alpha")
        normal = flat
        dark = node(mat, unreal.MaterialExpressionLinearInterpolate, 300, -150, const_a=1.0, const_b=0.6)
        link(puddle, dark, "Alpha")
        lit_wet = op(mat, unreal.MaterialExpressionMultiply, lit_wet, dark, 400, 0)
    shown, heat = lit_wet, None  # lit_wet goes on into the RVT, which must not know the camera
    if mirage:
        heat = custom_node(mat, MIRAGE, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "Mirage", 300, 2000,
                           World=node(mat, unreal.MaterialExpressionWorldPosition, 0, 2000),
                           Camera=node(mat, unreal.MaterialExpressionCameraPositionWS, 0, 2100),
                           Normal=node(mat, unreal.MaterialExpressionVertexNormalWS, 0, 2200),
                           Time=node(mat, unreal.MaterialExpressionTime, 0, 2300),
                           Night=node(mat, unreal.MaterialExpressionCollectionParameter, 0, 2400, parameter_name="Night",
                                      collection=night_collection()), Wet=wet)
        shown = op(mat, unreal.MaterialExpressionLinearInterpolate, lit_wet,
                   node(mat, unreal.MaterialExpressionConstant3Vector, 300, 2200, constant=unreal.LinearColor(0.50, 0.62, 0.78, 1)), 600, 2000)
        link(op(mat, unreal.MaterialExpressionMultiply, heat, node(mat, unreal.MaterialExpressionConstant, 300, 2300, r=0.8), 450, 2200), shown, "Alpha")
        smooth = op(mat, unreal.MaterialExpressionLinearInterpolate, normal,
                    node(mat, unreal.MaterialExpressionConstant3Vector, 300, 2400, constant=unreal.LinearColor(0, 0, 1, 1)), 600, 2300)
        link(heat, smooth, "Alpha")
        normal = smooth
    mel.connect_material_property(shown, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(normal, "", MP.MP_NORMAL)
    # dry roughness is the G channel of the ARM texture, wet it becomes smooth. Masked, not taken as the "G"
    # output: after a blend (91.1) arm is a Lerp, which has no named channel outputs
    dry = mask(mat, arm, "g", -200, 750)
    if lines:  # 125.1: the tracks are driven smooth: 6 % darker means 0.09 less roughness
        dry = node_saturate(mat, op(mat, unreal.MaterialExpressionSubtract, dry, op(mat, unreal.MaterialExpressionMultiply, track,
                            node(mat, unreal.MaterialExpressionConstant, -300, 3700, r=1.5), -150, 3650), 0, 3650), 150, 3650)
    rough = wet_lerp(mat, wet, dry, 0.15, -100, 750)
    if puddle:
        water = node(mat, unreal.MaterialExpressionLinearInterpolate, 100, 700, const_b=0.03)
        link(rough, water, "A")
        link(puddle, water, "Alpha")
        rough = water
    if rut:  # wet earth in the ruts
        rough = node_saturate(mat, op(mat, unreal.MaterialExpressionSubtract, rough, op(mat, unreal.MaterialExpressionMultiply, rut,
                              node(mat, unreal.MaterialExpressionConstant, 0, 1000, r=0.2), 100, 1000), 200, 950), 300, 950)
    if season:
        # packed snow is not glossy: keep it rough even in the rain
        rough = op(mat, unreal.MaterialExpressionLinearInterpolate, rough,
                   node(mat, unreal.MaterialExpressionConstant, 0, 850, r=0.85), 300, 850)
        link(snow, rough, "Alpha")
    if mirage:
        mirror = node(mat, unreal.MaterialExpressionLinearInterpolate, 600, 850, const_b=0.04)
        link(rough, mirror, "A")
        link(heat, mirror, "Alpha")
        rough = mirror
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
# 109.1: from the road the sea is 50 m to kilometres away, where all 16 waves are smaller than a pixel: it was one flat
# colour. Three things stay visible there (all scaled by Swell, 0 on rivers): a swell of 14 to 70 m in the wind's
# direction, patches of wind (WATER_PATCHES) that ruffle or calm the surface, and a ripple whose cells keep the same
# area in pixels at any distance, so the sun breaks into glitter instead of averaging out.
WATER_WAVES = """
float2 p = World / 100.0 - Flow * Time;
float2 fw = fwidth(p);
float footprint = max(fw.x, fw.y);
float2 slope = 0;
float crest = 0;
float still = Current > 0.0 ? 0.35 : 1.0; // 109.3: on a river the current makes the pattern, not the wind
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
slope *= still * lerp(1.0, 0.45 + 1.1 * Patch.x, saturate(Swell));
if (Swell > 0.0)
{
    float2 wind = normalize(float2(-0.97, 0.24));
    for (int j = 0; j < 5; j++)
    {
        float a = (j - 2) * 0.33;
        float2 dir = float2(wind.x * cos(a) - wind.y * sin(a), wind.x * sin(a) + wind.y * cos(a));
        float k = 6.2832 / (14.0 * exp2(j * 0.58));
        float fade = saturate(1.0 - footprint * k * 0.6);
        slope += Swell * 0.035 * cos(k * dot(dir, p) - sqrt(9.81 * k) * Time + j * 2.3) * dir * fade;
    }
    // ripple cells of about 16 pixels in area, blended between two octaves so they do not pop while riding. The area of
    // the pixel on the water does not depend on the compass direction (fwidth does). Clamped against huge pixels at the horizon
    float2 dx = ddx(p), dy = ddy(p);
    float octave = log2(clamp(sqrt(abs(dx.x * dy.y - dx.y * dy.x)) * 4.0, 0.15, 4096.0));
    float2 ripple = 0;
    for (int o = 0; o < 2; o++)
    {
        float cell = exp2(floor(octave) + o);
        float2 q = p / cell + Time * float2(0.9, -0.6) / sqrt(cell);
        float2 id = floor(q), f = frac(q);
        f = f * f * (3.0 - 2.0 * f);
        float2 c[4];
        for (int m = 0; m < 4; m++)
        {
            float3 h = frac(float3((id + float2(m & 1, m >> 1)).xyx) * float3(0.1031, 0.1030, 0.0973));
            h += dot(h, h.yzx + 33.33);
            c[m] = frac((h.xx + h.yz) * h.zy) - 0.5;
        }
        ripple += lerp(lerp(c[0], c[1], f.x), lerp(c[2], c[3], f.x), f.y) * (o == 0 ? 1.0 - frac(octave) : frac(octave));
    }
    slope += ripple * Swell * 0.35 * (0.25 + 0.75 * Patch.x);
}
slope += River.xy;
float3 n = normalize(float3(-slope * Strength, 1.0));
float shore = saturate(1.0 - Depth / (FoamDepthM * 100.0));
// 105.11: a solid surf line right at the waterline (cubic) and broken lace behind it, instead of one faint ramp
float lace = saturate(shore * (0.5 + 0.25 * crest)) * 0.35;
float foam = saturate(shore * shore * shore * 1.4 + lace);
if (Current > 0.0) foam = max(foam * River.w, River.z); // 109.3: flecks at bank and stone, not a white line
return float4(n, max(foam * (1.0 - 0.6 * saturate(Swell)), Surf));
"""

# 109.3: river. Every piece of the ribbon carries its two ends in custom primitive data (AWLRoad::AddRibbon): Ends = both
# points, Dirs = both directions, Span = way along the road at both ends and the stone's place (along, across), Rock =
# its radius, all in metres. From them each pixel gets its place in the river (s along, v across), so the pattern drifts
# with the current through every bend without shear. The water runs towards smaller s, away from the waterfall.
# Returns the slope in the world, foam (white water at the stone, drifting flecks) and the breakup of the bank's foam.
RIVER = """
float2 p = World / 100.0;
float2 fw = fwidth(p); // before the way out: derivatives need all four pixels
if (Current <= 0.0) return float4(0, 0, 0, 1);
struct Noise
{
    float3 hash(float2 id)
    {
        float3 h = frac(float3(id.xyx) * float3(0.1031, 0.1030, 0.0973));
        h += dot(h, h.yzx + 33.33);
        return frac((h.xxy + h.yzz) * h.zyx) - 0.5;
    }
    float3 at(float2 q)
    {
        float2 id = floor(q), f = frac(q);
        f = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(hash(id), hash(id + float2(1, 0)), f.x),
                    lerp(hash(id + float2(0, 1)), hash(id + float2(1, 1)), f.x), f.y);
    }
} noise;
float pixel = max(fw.x, fw.y);
float d0 = dot(p - Ends.xy, Dirs.xy), d1 = dot(Ends.zw - p, Dirs.zw);
float u = saturate(d0 / max(d0 + d1, 0.001));
float2 t = normalize(lerp(Dirs.xy, Dirs.zw, u));
float2 across = float2(-t.y, t.x);
float s = lerp(Span.x, Span.y, u);
float v = dot(p - lerp(Ends.xy, Ends.zw, u), across);
float2 q = float2(s + Current * Time, v);

// white water: x downstream of the stone, y beside it; a bow wave in front, two arms and churned water between them
float white = 0;
float x = Span.z - s, y = v - Span.w;
if (Rock > 0.0 && x > -2.0 && x < 12.0)
{
    float arm = Rock * 0.95 + max(x, 0.0) * 0.28;
    float wide = 0.18 + 0.07 * max(x, 0.0);
    float edge = (abs(y) - arm) / wide;
    float arms = exp(-edge * edge) * smoothstep(-0.3 * Rock, 0.3 * Rock, x) * smoothstep(11.0, 1.0, x);
    float ring = (length(float2(x, y)) - Rock * 1.12) / 0.22;
    float bow = exp(-ring * ring) * smoothstep(0.3 * Rock, -0.4 * Rock, x);
    float churn = smoothstep(arm, arm * 0.4, abs(y)) * smoothstep(0.0, Rock, x) * smoothstep(7.0, 1.0, x);
    white = saturate(arms + bow + 0.7 * churn);
}
// four sizes of ripples drawn out along the current, the big ones slower; each fades before it is smaller than a pixel
float2 slope = 0;
slope += 0.05 * noise.at(float2(s + 0.6 * Current * Time, v) / float2(5.0, 1.7)).xy * saturate(1.5 - pixel / 1.0);
slope += 0.12 * noise.at(q / float2(1.5, 0.55) + 7.0).xy * saturate(1.5 - pixel / 0.35);
slope += 0.22 * (1.0 + 2.0 * white) * noise.at(q / float2(0.5, 0.21) + 31.0).xy * saturate(1.5 - pixel / 0.13);
slope += 0.25 * (1.0 + 2.0 * white) * noise.at(q / float2(0.17, 0.09) + 57.0).xy * saturate(1.5 - pixel / 0.05);

float fine = 0.7 * noise.at(q / float2(0.6, 0.25) + 3.0).z + 0.7 * noise.at(q / float2(0.2, 0.11) + 11.0).z
    + 0.5 * noise.at(q / float2(0.07, 0.05) + 23.0).z;
fine = lerp(fine, 0.0, saturate(pixel / 0.4));
float streak = noise.at(q / float2(7.0, 0.9) + 50.0).z;
float lace = smoothstep(-0.12, 0.28, fine);
float foam = white * smoothstep(0.55 - 0.75 * white, 0.75, 0.5 + fine);
foam = max(foam, 0.3 * smoothstep(0.25, 0.45, streak) * lace * lace);
return float4(slope.x * t + slope.y * across, foam, lace);
"""

# 109.2: surf. Bed is where the view through the water hits the ground, Top the water surface, both from the camera in
# cm. The bed falls 1.2 cm per metre (WLShoreProfileCm): the depth / 1.2 is the way to the waterline. Fronts of foam 16 m
# apart walk in with SURF_CLOCK: sharp towards the beach, a torn trail behind. Smaller than a pixel they fade to their
# average. Steep ground (quay, hull, cliff) gets none.
# ponytail: the depth is that of the hit point, not below the pixel, so from low and far away the fronts lie twice as
# close or more (3 m up: 2x at 125 m); the bed's slope would correct it, but the height map steps are too coarse.
SURF = """
float2 p = World / 100.0;
float2 fw = fwidth(p); // before the way out: derivatives need all four pixels
float3 bed = normalize(cross(ddx(Bed), ddy(Bed)));
float Drop = Top.z - Bed.z;
if (Swell <= 0.0 || Drop > 110.0) return 0;
""" + SURF_CLOCK + """
float s = max(Drop, 0.0) / 1.2;
float phase = s / 16.0 + beat;
float n = floor(phase), f = frac(phase);
float size = surf.size(n, p);
float lace = surf.lace(p + float2(0.0, Time * 0.15));
// 109.4: the front rises over 1.5 pixels or more and the lace fades to its average below a pixel, or whole pixel rows
// switched on in one frame and then stood still until the front reached the next row
float pixel = max(fw.x, fw.y);
float rise = smoothstep(0.0, clamp(pixel * 1.5 / 16.0, 0.02, 0.12), f);
float fine = saturate(pixel - 0.3);
float gate = lerp(smoothstep(0.42, 0.68, lace), 0.38, fine);
lace = lerp(lace, 0.5, fine);
float head = rise * smoothstep(0.17, 0.05, f);
float trail = rise * smoothstep(0.75, 0.08, f) * gate * 0.55;
float zone = smoothstep(75.0, 35.0, s);
float foam = size * (head * (0.6 + 0.4 * lace) + trail) * zone;
foam = lerp(foam, size * 0.2 * zone, saturate(pixel / 14.0 - 0.3));
float edge = smoothstep(2.5, 0.0, s) * (0.35 + 0.5 * lace);
return saturate(max(foam, edge)) * saturate(Swell) * smoothstep(0.9, 0.97, abs(bed.z));
"""


# 109.1: x = wind on the surface (0 calm .. 1 ruffled), streaks of some 100 m along the wind; y = the ground below, sand
# or weed, in patches of about 200 m. Two octaves of value noise each
WATER_PATCHES = """
if (Swell <= 0.0) return 0;
float2 p = World / 100.0;
float2 wind = normalize(float2(-0.97, 0.24));
float2 along = float2(dot(p, wind), dot(p, float2(-wind.y, wind.x)));
float2 result = 0;
for (int i = 0; i < 4; i++)
{
    float2 q = i < 2 ? (along + float2(-3.0 * Time, 0.0)) / (i == 0 ? float2(420.0, 90.0) : float2(130.0, 28.0))
                     : p / (i == 2 ? 230.0 : 74.0) + 17.0;
    float2 id = floor(q), f = frac(q);
    f = f * f * (3.0 - 2.0 * f);
    float4 c;
    for (int m = 0; m < 4; m++)
    {
        float3 h = frac(float3((id + float2(m & 1, m >> 1)).xyx) * 0.1031);
        h += dot(h, h.yzx + 33.33);
        c[m] = frac((h.x + h.y) * h.z);
    }
    float v = lerp(lerp(c.x, c.y, f.x), lerp(c.z, c.w, f.x), f.y) * (i % 2 == 0 ? 0.65 : 0.35);
    result += i < 2 ? float2(v, 0.0) : float2(0.0, v);
}
return smoothstep(0.25, 0.75, result);
"""


def custom_node(mat, code, out, desc, x, y, **inputs):
    """A Custom expression with named inputs."""
    c = node(mat, unreal.MaterialExpressionCustom, x, y, code=code, output_type=out, description=desc)
    slots = []
    for name in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        slots.append(ci)
    c.set_editor_property("inputs", slots)
    for name, src in inputs.items():
        link(src, c, name)
    return c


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

    swell = scalar(mat, "Swell", 0.0, -1250, 850)  # 109.1: 1 = open sea, 0 = river, pond
    patches = custom_node(mat, WATER_PATCHES, unreal.CustomMaterialOutputType.CMOT_FLOAT2, "WaterPatches", -1100, 900,
                          World=xy, Time=time, Swell=swell)
    top = op(mat, unreal.MaterialExpressionSubtract, wp,
             node(mat, unreal.MaterialExpressionCameraPositionWS, -1700, 1100), -1550, 1100)
    bed = op(mat, unreal.MaterialExpressionMultiply, top,
             op(mat, unreal.MaterialExpressionDivide, under, surface, -1550, 1250), -1400, 1100)
    surf = custom_node(mat, SURF, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "Surf", -1000, 1100,
                       World=xy, Time=time, Top=top, Bed=bed, Swell=swell)
    def piece(name, index, y):
        """Per ribbon piece, set by AWLRoad::AddRibbon."""
        return node(mat, unreal.MaterialExpressionVectorParameter, -1700, y, parameter_name=name,
                    default_value=unreal.LinearColor(0, 0, 0, 0), use_custom_primitive_data=True,
                    primitive_data_index=index)

    def all4(vector, y):
        append = node(mat, unreal.MaterialExpressionAppendVector, -1500, y)
        link(vector, append, "A")
        link(vector, append, "B", "A")
        return append

    current = scalar(mat, "Current", 0.0, -1250, 1350)  # 109.3: m/s along the ribbon, 0 = no river
    river = custom_node(mat, RIVER, unreal.CustomMaterialOutputType.CMOT_FLOAT4, "River", -1000, 1400,
                        World=xy, Time=time, Current=current, Ends=all4(piece("RiverEnds", 0, 1400), 1400),
                        Dirs=all4(piece("RiverDirs", 4, 1550), 1550), Span=all4(piece("RiverSpan", 8, 1700), 1700),
                        Rock=mask(mat, piece("RiverRock", 12, 1850), "r", -1500, 1850))
    custom = custom_node(mat, WATER_WAVES, unreal.CustomMaterialOutputType.CMOT_FLOAT4, "WaterWaves", -900, 0,
                         World=xy, Time=time, Flow=flow_xy, Depth=depth,
                         Scale=scalar(mat, "WaveScale", 1.0, -1250, 550),         # wavelength x
                         Strength=scalar(mat, "WaveStrength", 1.0, -1250, 650),   # steepness x
                         FoamDepthM=scalar(mat, "FoamDepthM", 0.5, -1250, 750), Swell=swell, Patch=patches, Surf=surf,
                         Current=current, River=river)

    mel.connect_material_property(mask(mat, custom, "rgb", -600, 0), "", MP.MP_NORMAL)
    foam = mask(mat, custom, "a", -600, 200)
    foam_color = node(mat, unreal.MaterialExpressionVectorParameter, -600, 300, parameter_name="FoamColor",
                      default_value=unreal.LinearColor(0.75, 0.78, 0.78, 1))
    # With Single Layer Water, opacity is the share of the surface above the water: 0 = clear water, 1 = foam
    mel.connect_material_property(foam_color, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(foam, "", MP.MP_OPACITY)
    mel.connect_material_property(scalar(mat, "Specular", 0.5, -400, 420), "", MP.MP_SPECULAR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -400, 500, r=1.33), "", MP.MP_REFRACTION)
    # 104.22: a mirror-sharp sea reflects the scene through Lumen's screen traces as a hard blocky image (a
    # rider or a house mirrored on the water); the sea raises the base roughness to blur it, rivers and ponds a little (109.3)
    rough = node(mat, unreal.MaterialExpressionLinearInterpolate, -400, 400,
                 const_b=0.7)
    link(scalar(mat, "BaseRoughness", 0.04, -700, 400), rough, "A")
    link(foam, rough, "Alpha")
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)

    # Color and turbidity per CENTIMETRE of water depth: scattering tints, absorption swallows red first
    out = node(mat, unreal.MaterialExpressionSingleLayerWaterMaterialOutput, 100, 600)
    # weed instead of sand on the ground: less light comes back, so the sea has darker, bluer fields
    weed = node(mat, unreal.MaterialExpressionLinearInterpolate, -300, 1000, const_a=1.0, const_b=0.45)
    link(op(mat, unreal.MaterialExpressionMultiply, mask(mat, patches, "g", -600, 1000), swell, -450, 1000), weed, "Alpha")
    scatter = node(mat, unreal.MaterialExpressionVectorParameter, -400, 600, parameter_name="Scattering",
                   default_value=unreal.LinearColor(0.02, 0.06, 0.06, 1))
    link(op(mat, unreal.MaterialExpressionMultiply, scatter, weed, -50, 600), out, "ScatteringCoefficients")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -400, 750, parameter_name="Absorption",
              default_value=unreal.LinearColor(0.6, 0.15, 0.1, 1)), out, "AbsorptionCoefficients")
    finish(mat, (unreal.MaterialUsage.MATUSAGE_SPLINE_MESH,))


# 118.1: wind-blown snow on the lake: patches some 30 m across, three times as long along X (the wind of WLParticles::Snowfall
# blows mostly along X). Far = 1 beyond 300 m, where the cracks are smaller than a pixel and would shimmer
LAKE_FAR = "return saturate((distance(World, Camera) - 15000.0) / 15000.0);"


def lake_ice_material():
    """M_Ice, the frozen lake of the Ice world (118.1): dark plates with white cracks, about half of it under drifted snow.
    Until then it was the snow texture tinted blue, which read as a blue floor."""
    mat = new_material("M_Ice", fresh=True)
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -1600, 1000)
    ice_uv = world_uv(mat, "TileM", 22.0, -900, 0)
    snow_uv = world_uv(mat, "SnowTileM", 9.0, -900, 500)

    def mix(a, b, alpha, x, y):
        n = op(mat, unreal.MaterialExpressionLinearInterpolate, a, b, x, y)
        link(alpha, n, "Alpha")
        return n

    def const3(rgb, x, y):
        return node(mat, unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(*rgb, 1))

    stretched = op(mat, unreal.MaterialExpressionMultiply, wp, const3((1.0, 3.0, 1.0), -1600, 1150), -1400, 1000)
    noise = node(mat, unreal.MaterialExpressionNoise, -1200, 1000, scale=0.00035, levels=4,
                 output_min=0.0, output_max=1.0, quality=1)
    link(stretched, noise, "Position")
    drift = node(mat, unreal.MaterialExpressionSmoothStep, -1000, 1000, const_min=0.42, const_max=0.62)
    link(noise, drift, "Value")
    far = custom_node(mat, LAKE_FAR, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "LakeFar", -1000, 1250,
                      World=wp, Camera=node(mat, unreal.MaterialExpressionCameraPositionWS, -1600, 1250))

    # the mean of the photo in linear light (measured), so the lake keeps its colour where the cracks fade out
    plates = mix(texture(mat, "Color", ph("ice_003", "diff"), ice_uv, -600, 0), const3((0.078, 0.109, 0.111), -600, 200), far, -350, 0)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -600, 300, parameter_name="Tint",
                default_value=unreal.LinearColor(0.9, 1.25, 1.9, 1))
    ice = op(mat, unreal.MaterialExpressionMultiply, plates, tint, -200, 0)
    snow = op(mat, unreal.MaterialExpressionMultiply, texture(mat, "SnowColor", ph("snow_010a", "diff"), snow_uv, -600, 450),
              const3(ICE_SNOW_TINT, -600, 650), -350, 450)
    mel.connect_material_property(mix(ice, snow, drift, 0, 0), "", MP.MP_BASE_COLOR)
    relief = mix(texture(mat, "Normal", ph("ice_003", "nor_gl"), ice_uv, -600, 800, "normal"), const3((0, 0, 1), -600, 1000), far, -350, 800)
    mel.connect_material_property(mix(relief, texture(mat, "SnowNormal", ph("snow_010a", "nor_gl"), snow_uv, -600, 1100, "normal"),
                                      drift, 0, 800), "", MP.MP_NORMAL)
    mel.connect_material_property(mix(scalar(mat, "Roughness", 0.12, -350, 1200), scalar(mat, "SnowRoughness", 0.8, -350, 1300),
                                      drift, 0, 1200), "", MP.MP_ROUGHNESS)
    return finish(mat)


def trail_ice_material():
    """23.4: the ice sheet on the road, pale blue and glossy. 118.1: its white hairlines come from the photo, a few dark
    cracks as geometry (WLRoad.cpp)."""
    mat = new_material("M_Trail_Ice")
    uv = world_uv(mat, "TileM", 6.0, -600, 0)
    color = texture(mat, "Color", ph("ice_003", "diff"), uv, -300, 0)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -300, 250, parameter_name="Tint",
                default_value=unreal.LinearColor(1.6, 2.2, 3.0, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color, tint, 0, 0), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(texture(mat, "Normal", ph("ice_003", "nor_gl"), uv, -300, 400, "normal"), "", MP.MP_NORMAL)
    mel.connect_material_property(scalar(mat, "Roughness", 0.15, -300, 650), "", MP.MP_ROUGHNESS)
    return finish(mat)


# 118.2: old ice lies in level layers, some of them darker, and carries snow on what looks upwards
GLACIER_LAYERS = "return 1.0 - 0.25 * smoothstep(0.55, 0.75, Noise);"
GLACIER_SNOW = "return smoothstep(0.5, 0.7, Normal.z);"


def glacier_material():
    """107.2: glacier ice on rock scans, whose walls stand vertical: projected along the face, less glossy than the lake and
    with the blue of old ice. 118.2: the cracks of ice_003 instead of tinted snow, layers and snow on top."""
    mat = new_material("M_Ice_Glacier", fresh=True)
    uv = triplanar_uv(mat, "TileM", 9.0, -700, 0)
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -1100, 800)
    # squeezed along X and Y, so the noise changes with the height and hardly along the wall
    flat = op(mat, unreal.MaterialExpressionMultiply, wp,
              node(mat, unreal.MaterialExpressionConstant3Vector, -1100, 950, constant=unreal.LinearColor(0.06, 0.06, 1.0, 1)), -900, 800)
    noise = node(mat, unreal.MaterialExpressionNoise, -750, 800, scale=0.004, levels=2, output_min=0.0, output_max=1.0, quality=1)
    link(flat, noise, "Position")
    layers = custom_node(mat, GLACIER_LAYERS, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "GlacierLayers", -550, 800, Noise=noise)
    snow = custom_node(mat, GLACIER_SNOW, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "GlacierSnow", -550, 1000,
                       Normal=node(mat, unreal.MaterialExpressionVertexNormalWS, -750, 1000))
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -300, 250, parameter_name="Tint",
                default_value=unreal.LinearColor(3.2, 3.6, 4.4, 1))
    ice = op(mat, unreal.MaterialExpressionMultiply, texture(mat, "Color", ph("ice_003", "diff"), uv, -300, 0), tint, -100, 0)
    ice = op(mat, unreal.MaterialExpressionMultiply, ice, layers, 0, 100)
    color = op(mat, unreal.MaterialExpressionLinearInterpolate, ice,
               node(mat, unreal.MaterialExpressionConstant3Vector, 0, 250, constant=unreal.LinearColor(0.78, 0.84, 0.90, 1)), 150, 0)
    link(snow, color, "Alpha")
    mel.connect_material_property(color, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(texture(mat, "Normal", ph("ice_003", "nor_gl"), uv, -300, 400, "normal"), "", MP.MP_NORMAL)
    rough = op(mat, unreal.MaterialExpressionLinearInterpolate, scalar(mat, "Roughness", 0.3, -300, 650),
               node(mat, unreal.MaterialExpressionConstant, -300, 750, r=0.8), 150, 650)
    link(snow, rough, "Alpha")
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    return finish(mat)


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


# 113.1: the race board is the cube scaled to 5 x 0.12 x 0.9 m, its thin axis Y across the road; like PLACARD_UV u runs
# to the viewer's right on both broad faces (+X seen from +Y, -X seen from -Y), so the print is upright and
# unmirrored from the road on either side. The inset keeps the filter off the neighbouring tile
RACE_BOARD_UV = """
float2 uv = float2(0.5 + sign(Local.y + 1e-3) * Local.x / 100.0, 0.5 - Local.z / 100.0);
return (clamp(uv, 0.002, 0.998) + float2(TileX, TileY)) * float2(0.5, 0.25);
"""


def race_board_material():
    """113.1: boards and barrier cloth of the race course, one 2 x 4 atlas (make_race_boards.py); the game makes one
    instance per tile and picks it with TileX (0..1) and TileY (0..3)."""
    if not assets.does_asset_exist("/Game/Ads/race_boards"):
        unreal.log_error("WL M_RaceBoard needs /Game/Ads/race_boards: run Scripts/make_race_boards.py, then import_assets.py")
        return None
    mat = new_material("M_RaceBoard", fresh=True)
    uv = custom_node(mat, RACE_BOARD_UV, unreal.CustomMaterialOutputType.CMOT_FLOAT2, "RaceBoardUV", -800, 0,
                     Local=node(mat, unreal.MaterialExpressionLocalPosition, -1100, 0),
                     TileX=scalar(mat, "TileX", 0.0, -1100, 150), TileY=scalar(mat, "TileY", 0.0, -1100, 250))
    tex = texture(mat, "Boards", "/Game/Ads/race_boards", uv, -500, 0)
    mel.connect_material_property(tex, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, tex,
        scalar(mat, "Glow", 0.04, -500, 220), -250, 120), "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.6, -500, 330), "", MP.MP_ROUGHNESS)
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


# 117.2: a sign is the cube scaled to 0.18 x 1.6 x 4.2 m, its thin axis X along the road; as with PLACARD_UV the tile
# reads upright and unmirrored on both broad faces. Motif 0..23, 8 columns and 3 rows (make_neon_signs.py)
NEON_SIGN_UV = """
float2 uv = float2(0.5 - sign(Local.x + 1e-3) * Local.y / 100.0, 0.5 - Local.z / 100.0);
float m = floor(Motif + 0.5);
return (saturate(uv) + float2(fmod(m, 8.0), floor(m / 8.0))) / float2(8.0, 3.0);
"""
# Main tube in the colour of the sign, second tube nearly white, a trace of colour on the panel; dark on the narrow
# faces. Flicker is the seed of a loose contact, 0 = steady
NEON_SIGN = """
float on = Flicker > 0.0 ? step(0.12, frac(sin(floor(Time * 12.0 + Flicker * 97.0)) * 43758.5)) : 1.0;
return (Mask.r * Colour + Mask.g * float3(0.9, 0.95, 1.0) + Mask.b * Colour * 0.05) * Glow * on * step(49.9, abs(Local.x));
"""
# Kerb line: a pulse with a tail every wave, faster on a sprint segment; Threshold lights the rings of the tower one after
# the other over the lap (0 for the kerb). 117.2, WLNeon.h
NEON_LINE = """
float u = frac(Place - lerp(Phase, PhaseFast, Sprint));
return Colour * Glow * (0.35 + 1.6 * pow(u, 8.0)) * (Threshold <= Lap ? 1.0 : 0.05);
"""


def instance_data(mat, index, x, y):
    return node(mat, unreal.MaterialExpressionPerInstanceCustomData, x, y, data_index=index, const_default_value=0.0)


def instance_color(mat, index, x, y):
    return node(mat, unreal.MaterialExpressionPerInstanceCustomData3Vector, x, y, data_index=index,
                const_default_value=unreal.LinearColor(1, 1, 1, 1))


def neon_sign_material():
    """117.2: the signs of Neon, unlit, one HISM for all: motif, colour (1..3) and flicker (4) per instance."""
    if not assets.does_asset_exist("/Game/Ads/neon_signs"):
        unreal.log_error("WL M_NeonSign needs /Game/Ads/neon_signs: run Scripts/make_neon_signs.py, then import_assets.py")
        return None
    mat = new_material("M_NeonSign", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    local = node(mat, unreal.MaterialExpressionLocalPosition, -1100, 0)
    uv = custom_node(mat, NEON_SIGN_UV, unreal.CustomMaterialOutputType.CMOT_FLOAT2, "NeonSignUV", -800, 0,
                     Local=local, Motif=instance_data(mat, 0, -1100, 150))
    lit = custom_node(mat, NEON_SIGN, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "NeonSign", -200, 0,
                      Local=local, Mask=texture(mat, "Signs", "/Game/Ads/neon_signs", uv, -550, 0, "linear"),
                      Colour=instance_color(mat, 1, -550, 300), Flicker=instance_data(mat, 4, -550, 450),
                      Time=node(mat, unreal.MaterialExpressionTime, -550, 550), Glow=scalar(mat, "Glow", 2.5, -550, 650))
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def neon_line_material():
    """117.2: the light along the kerbs of Neon; per instance: place in waves, sprint, threshold, colour (3..5)."""
    mpc = scalar_collection("MPC_Neon", {"Phase": 0.0, "PhaseFast": 0.0, "Lap": 0.0})  # AWLRoad::TickNeon
    mat = new_material("M_NeonLine", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    clock = {name: node(mat, unreal.MaterialExpressionCollectionParameter, -600, 500 + i * 100, parameter_name=name, collection=mpc)
             for i, name in enumerate(("Phase", "PhaseFast", "Lap"))}
    lit = custom_node(mat, NEON_LINE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "NeonLine", -200, 0,
                      Place=instance_data(mat, 0, -600, 0), Sprint=instance_data(mat, 1, -600, 100),
                      Threshold=instance_data(mat, 2, -600, 200), Colour=instance_color(mat, 3, -600, 300),
                      Glow=scalar(mat, "Glow", 3.0, -600, 400), **clock)
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


# Windows per 3 x 3 m wall tile, 1 x 1.5 m in size, not on roof and floor (for plaster houses without a facade photo).
# 105.6: on every facade cube a row that would cut into the roof edge is left out (it showed on the low coast
# houses), and Doors 1 turns the ground-floor window of the grid column nearest the wall centre into a door down
# to the ground, in the shutter colour; DOOR alone keeps the doors out of the night glow
DOOR_MASK = """
float3 p = (Local / 100.0 + 0.5) * Size;
bool side_x = abs(Normal.x) > 0.5;
float2 uv = side_x ? p.yz : p.xz;
float2 cell = abs(frac(uv / 3.0) - 0.5);
float col = floor((side_x ? Size.y : Size.x) * 0.5 / 3.0);
float door = Doors * step(abs(floor(uv.x / 3.0) - col), 0.0) * step(cell.x, 0.17) * step(uv.y, 2.25);
"""
WINDOWS = DOOR_MASK + """
float win = step(cell.x, PaneW) * step(cell.y, PaneH) * step(floor(uv.y / 3.0) * 3.0 + 2.5, Size.z);
return max(win, door) * step(abs(Normal.z), 0.5);
"""
DOOR = DOOR_MASK + """
return door * step(abs(Normal.z), 0.5);
"""

FACADE_UV = """
float3 p = (Local / 100.0 + 0.5) * Size;
float2 uv = abs(Normal.z) > 0.5 ? p.xy : (abs(Normal.x) > 0.5 ? p.yz : p.xz);
return float2(uv.x + Shift, -uv.y - Shift) / TileM;
"""

# 113.4: the color of a lit window. Mix 0 = every window the same (the Sella keeps that), 1 = one light per window
# of the 3 m grid like the city blocks (WINDOW_LIGHT): 40 % dark, 40 % Warm, 20 % Cool
PANE_LIGHT = """
float3 p = (Local / 100.0 + 0.5) * Size;
float3 wall = round(Normal);
float2 cell = floor((abs(wall.x) > 0.5 ? p.yz : p.xz) / 3.0);
float h = frac(sin(dot(float3(cell, dot(wall, float3(3.0, 7.0, 0.0))), float3(12.9898, 78.233, 37.719)) + House * 43.7) * 43758.5453);
float3 light = h < 0.4 ? float3(0, 0, 0) : (h < 0.8 ? Warm : Cool);
return lerp(float3(1.0, 0.78, 0.45), light * (0.6 + 0.8 * frac(h * 91.3)), Mix);
"""

# Storeys per texture tile (counted) x 3.2 m: otherwise glass facades turn into stripes.
# The texture is square, TileM applies to both axes.
# Rows per tile from the texture's brightness profile: 10, 24, 8, 6, 6, 6; 017 and 025B 12 each.
FACADE_TILE_M = {"Facade001": 32.0, "Facade005": 76.8, "Facade006": 25.6, "Facade017": 38.4, "Facade025B": 38.4}
# 117.2 Neon: windows of the three glass cubes, which only this world uses (the City has City_*): pink and cyan, none straw
NEON_PANES = {"LightMix": 1.0, "WindowGlow": 0.6, "WarmLight": unreal.LinearColor(1.0, 0.42, 0.55, 1),
              "CoolLight": unreal.LinearColor(0.45, 0.8, 1.0, 1)}
# The facades with a photo of their lit rooms (LightMap). 017 is all yellow light, so most of its colour goes first
NEON_ROOMS = {"Facade017": {"LightGrey": 0.75, "LightTint": unreal.LinearColor(1.0, 0.72, 0.8, 1)},
              "Facade025B": {"LightGrey": 0.4, "LightTint": unreal.LinearColor(0.8, 0.9, 1.0, 1)}}

# 113.4: the brick photos show 6 x 6 windows. 18 m a tile puts one into every 3 m cell of the window glow, Shift moves it
# from the cell's corner to its middle, PaneW and PaneH (half, in cells) are the glass in the photo
BRICK_PHOTO = {"TileM": 18.0, "Shift": 1.5, "PaneW": 0.33, "PaneH": 0.3}
# 113.4: tower types of the City: photo, parameters. City_* are cubes, the others shapes of make_landmarks.py in
# /Game/City/Landmarks; the materials are the knob for new types. tower_crown is the landmark tower in pale stone
CITY_TOWERS = {
    "City_001": ("Facade001", {"TileM": 32.0}),
    "City_005": ("Facade005", {"TileM": 76.8}),
    "City_006": ("Facade006", {"TileM": 25.6}),
    "tower_step_brick": ("Facade018A", BRICK_PHOTO),
    "tower_step_grey": ("Facade019A", dict(BRICK_PHOTO, Tint=unreal.LinearColor(1.5, 1.5, 1.55, 1))),
    "tower_shift_glass": ("Facade001", {"TileM": 32.0}),
    "tower_shift_dark": ("Facade020A", BRICK_PHOTO),
    "tower_crown": ("Facade018A", dict(BRICK_PHOTO, Tint=unreal.LinearColor(1.15, 1.35, 1.5, 1))),
}


def scalar_collection(name, params):
    """Parameter collection from scalars. C++ writes it every frame, materials read it."""
    path = "/Game/Materials/" + name
    mpc = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
        name, "/Game/Materials", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    entries = list(mpc.get_editor_property("scalar_parameters"))
    known = {str(e.get_editor_property("parameter_name")) for e in entries}
    if known.issuperset(params):
        return mpc
    for key, value in params.items():
        if key in known:  # 122: a parameter that came later joins the ones an old content folder has
            continue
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
    """Night level 0 (day) to 1 (night): window light and street lamps. Glow (122): a low sun on the rock of the passes."""
    return scalar_collection("MPC_Night", {"Night": 0.0, "Glow": 0.0})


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


# 113.1: one light per window. A window is one module of the kit's grid wide and one storey high, counted from the
# corner of the house (Half = half the footprint in m); no pane crosses a cell, so none is half lit. House
# (PerInstanceRandom, its seed comes from the component's name) keeps two copies of a block from lighting alike.
# 40 % dark, 40 % warm (peach, not yellow), 20 % cool, each lit one 0.6 to 1.4 times as bright.
WINDOW_LIGHT = """
float3 cell = floor(float3(Local.xy + Half.xy * 100.0, Local.z - %.1f) / float3(%.1f, %.1f, %.1f));
float h = frac(sin(dot(cell, float3(12.9898, 78.233, 37.719)) + House * 43.7) * 43758.5453);
float3 light = h < 0.4 ? float3(0, 0, 0) : (h < 0.8 ? float3(1.0, 0.6, 0.42) : float3(0.72, 0.86, 1.0));
return light * (0.6 + 0.8 * frac(h * 91.3));
""" % (city_kit.PLINTH * 100, city_kit.MODULE * 100, city_kit.MODULE * 100, city_kit.STOREY * 100)


def lamp_material(name="M_BulbGlow", windows=False):
    """Lamp bulb: glows at night (MPC_Night); base color comes from the texture as with the glTF materials.
    windows (113.1): the same glow, but every window of a city block with a light of its own."""
    mat = new_material(name, fresh=True)
    uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    color = texture(mat, "BaseColorTexture", "/Engine/EngineResources/WhiteSquareTexture", uv, -700, 0)
    mel.connect_material_property(color, "", MP.MP_BASE_COLOR)
    night = node(mat, unreal.MaterialExpressionCollectionParameter, -700, 300,
                 parameter_name="Night", collection=night_collection())
    glow = scalar(mat, "EmissiveGlow", 25.0, -700, 450)
    source = color
    if not windows:  # 113.4: MI_LampPane glows in GlowTint alone, the bulbs keep the defaults: their texture
        source = node(mat, unreal.MaterialExpressionLinearInterpolate, -550, 500)
        link(node(mat, unreal.MaterialExpressionVectorParameter, -700, 600, parameter_name="GlowTint",
                  default_value=unreal.LinearColor(1, 1, 1, 1)), source, "A")
        link(color, source, "B")
        link(scalar(mat, "GlowTexture", 1.0, -700, 800), source, "Alpha")
    lit = op(mat, unreal.MaterialExpressionMultiply, source, glow, -450, 350)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, night, -300, 350)
    if windows:
        half = node(mat, unreal.MaterialExpressionVectorParameter, -700, 750, parameter_name="Half",
                    default_value=unreal.LinearColor(0, 0, 0, 0))
        light = custom_node(mat, WINDOW_LIGHT, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "WindowLight", -450, 700,
                            Local=node(mat, unreal.MaterialExpressionLocalPosition, -700, 600), Half=half,
                            House=node(mat, unreal.MaterialExpressionPerInstanceRandom, -700, 950))
        lit = op(mat, unreal.MaterialExpressionMultiply, lit, light, -150, 350)
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 600, r=0.4), "", MP.MP_ROUGHNESS)
    return finish(mat)


# 113.4: the light of the street lamps, that of the warm windows (WINDOW_LIGHT) and of WLStreetLights::Color
LAMP_TINT = (1.0, 0.6, 0.42)
# Brighter than the windows. The knob
LAMP_PANE_GLOW = 4.0


def lamp_pane(lamp):
    """113.4 MI_LampPane: the lantern panes of the City's street lamps, lit at night. The imported panes are opaque and
    hide the bulb; their texture is black in the middle, so it cannot carry the glow.
    AWLRoad puts it on where bLampLights is set; the lamps of the other worlds stay as they are."""
    glass = "/Game/PolyHaven/Models/street_lamp_01/Materials/street_lamp_01_glass"
    if not assets.does_asset_exist(glass):
        unreal.log_warning("WL lamp panes: %s missing" % glass)
        return
    path = "/Game/Materials/MI_LampPane"
    mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
        "MI_LampPane", "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, lamp)
    # The texture the imported pane wears, wherever it lies
    mel.set_material_instance_texture_parameter_value(
        mi, "BaseColorTexture", mel.get_material_instance_texture_parameter_value(unreal.load_asset(glass), "BaseColorTexture"))
    mel.set_material_instance_scalar_parameter_value(mi, "GlowTexture", 0.0)
    mel.set_material_instance_scalar_parameter_value(mi, "EmissiveGlow", LAMP_PANE_GLOW)
    mel.set_material_instance_vector_parameter_value(mi, "GlowTint", unreal.LinearColor(*LAMP_TINT, 1))
    mel.update_material_instance(mi)
    assets.save_asset(path, only_if_is_dirty=False)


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
    for name in ("Local", "Normal", "Size", "TileM", "Shift"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(local, custom, "Local")
    link(to_local, custom, "Normal")
    link(xyz, custom, "Size")
    link(tile, custom, "TileM")
    link(scalar(mat, "Shift", 0.0, -1100, 700), custom, "Shift")
    windows = node(mat, unreal.MaterialExpressionCustom, -800, 1400, code=WINDOWS,
                   output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Windows")
    doors_in = unreal.CustomInput()
    doors_in.set_editor_property("input_name", "Doors")
    panes = []
    for name in ("PaneW", "PaneH"):  # 113.4
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        panes.append(ci)
    windows.set_editor_property("inputs", inputs[:3] + [doors_in] + panes)
    link(scalar(mat, "PaneW", 0.17, -950, 1600), windows, "PaneW")
    link(scalar(mat, "PaneH", 0.25, -950, 1700), windows, "PaneH")
    link(local, windows, "Local")
    link(to_local, windows, "Normal")
    link(xyz, windows, "Size")
    doors = scalar(mat, "Doors", 0.0, -950, 1500)
    link(doors, windows, "Doors")
    door = node(mat, unreal.MaterialExpressionCustom, -800, 2000, code=DOOR,
                output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Door")
    door.set_editor_property("inputs", inputs[:3] + [doors_in])
    link(local, door, "Local")
    link(to_local, door, "Normal")
    link(xyz, door, "Size")
    link(doors, door, "Doors")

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
    warm = custom_node(mat, PANE_LIGHT, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "PaneLight", -450, 1900,
                       Local=local, Normal=to_local, Size=xyz, Mix=scalar(mat, "LightMix", 0.0, -650, 2150),
                       Warm=node(mat, unreal.MaterialExpressionVectorParameter, -650, 2350, parameter_name="WarmLight",
                                 default_value=unreal.LinearColor(1.0, 0.6, 0.42, 1)),
                       Cool=node(mat, unreal.MaterialExpressionVectorParameter, -650, 2550, parameter_name="CoolLight",
                                 default_value=unreal.LinearColor(0.72, 0.86, 1.0, 1)),
                       House=node(mat, unreal.MaterialExpressionPerInstanceRandom, -650, 2250))
    unlit_door = node(mat, unreal.MaterialExpressionOneMinus, -650, 2000)
    link(door, unlit_door)
    lit = op(mat, unreal.MaterialExpressionMultiply, windows, unlit_door, -550, 1750)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, glow, -450, 1750)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, night, -300, 1750)
    lit = op(mat, unreal.MaterialExpressionMultiply, lit, warm, -150, 1750)
    dim = node(mat, unreal.MaterialExpressionMultiply, 0, 1750, const_b=0.5)
    link(lit, dim, "A")
    # 117.2: LightMap True = the lit rooms of the photo instead of the geometric windows. Off everywhere but in NEON_ROOMS
    rooms = custom_node(mat, "return lerp(Rooms, dot(Rooms, float3(0.3, 0.59, 0.11)).xxx, Grey) * Tint * Glow * Night * Wall;",
                        unreal.CustomMaterialOutputType.CMOT_FLOAT3, "Rooms", 0, 2300,
                        Rooms=texture(mat, "Emission", white, custom, -300, 2300),
                        Grey=scalar(mat, "LightGrey", 0.0, -300, 2550),
                        Tint=node(mat, unreal.MaterialExpressionVectorParameter, -300, 2650, parameter_name="LightTint",
                                  default_value=unreal.LinearColor(1, 1, 1, 1)),
                        Glow=scalar(mat, "LightGlow", 1.5, -300, 2850), Night=night,
                        Wall=op(mat, unreal.MaterialExpressionSubtract, node(mat, unreal.MaterialExpressionConstant, -450, 2950, r=1.0),
                                roof_mask, -300, 2950))
    light_map = node(mat, unreal.MaterialExpressionStaticSwitchParameter, 200, 1750, parameter_name="LightMap", default_value=False)
    link(rooms, light_map, "True")
    link(dim, light_map, "False")
    mel.connect_material_property(light_map, "", MP.MP_EMISSIVE_COLOR)
    finish(mat)

    def building(name, params, textures, shape=None):
        """Instance MI_<name> and cube mesh SM_<name>; the route distributes the meshes.
        shape (113.4): path of an imported mesh in the cube's bounds that wears the instance instead."""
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
        if "Emission" in textures:  # 117.2
            mel.set_material_instance_static_switch_parameter_value(mi, "LightMap", True)
            mel.update_material_instance(mi)
        assets.save_loaded_asset(mi)

        mesh_path = shape or "/Game/City/SM_" + name
        if not assets.does_asset_exist(mesh_path):
            assets.duplicate_asset("/Engine/BasicShapes/Cube", mesh_path)
        mesh = unreal.load_asset(mesh_path)
        if shape:  # drawn like the cubes beside it; Nanite gains nothing on 36 triangles
            nanite = mesh.get_editor_property("nanite_settings")
            nanite.enabled = False
            mesh.set_editor_property("nanite_settings", nanite)
        mesh.set_material(0, mi)
        assets.save_loaded_asset(mesh)

    def photo_maps(name):
        textures = {}
        for param, suffix in (("Color", "Color"), ("Normal", "NormalGL"), ("Roughness", "Roughness"), ("Metalness", "Metalness"),
                              ) + ((("Emission", "Emission"),) if name in NEON_ROOMS else ()):
            for size in ("2K", "1K"):  # 117.2: the night facades of Neon come in 1K
                tex_path = "/Game/AmbientCG/%s/%s_%s-JPG_%s" % (name, name, size, suffix)
                if assets.does_asset_exist(tex_path):
                    textures[param] = tex_path
                    break
        return textures

    # One instance and one cube mesh per facade
    for folder in sorted(registry.get_sub_paths("/Game/AmbientCG", False)):
        name = folder.rsplit("/", 1)[-1]
        textures = photo_maps(name)
        params = {"TileM": FACADE_TILE_M[name]} if name in FACADE_TILE_M else {}
        params["WindowGlow"] = 1.0
        if name in ("Facade001", "Facade005", "Facade006"):  # 117.2
            params.update(NEON_PANES)
        params.update(NEON_ROOMS.get(name, {}))
        building(name, params, textures)
    for name, (photo, params) in CITY_TOWERS.items():  # 113.4
        shape = None if name.startswith("City_") else "/Game/City/Landmarks/%s/StaticMeshes/%s" % (name, name)
        textures = photo_maps(photo)
        if not textures or (shape and not assets.does_asset_exist(shape)):
            unreal.log_warning("WL city tower %s: photo %s or its shape missing (make_landmarks.py, import_assets.py)" % (name, photo))
            continue
        building(name, dict(params, WindowGlow=1.0, LightMix=1.0), textures, shape)

    # 106.18: the coast cubes of Plaster_White, _Blue, _Pink and Plaster_Pink are gone; the towns of the coast
    # use the real houses of make_coast_models.py (glTF, /Game/Coast/Houses), like the Sella and villages sets
    # 71.1 Dolomites: the plastered houses of the Sella villages — rough white plaster, brown shutters and a
    # grey slate roof instead of the coast's flat terracotta
    building("Plaster_Sella", {"TileM": 3.0, "WindowAmount": 1.0, "MetalScale": 0.0, "WindowGlow": 1.0,
                               "Tint": unreal.LinearColor(1.1, 1.04, 0.94, 1),
                               "WindowColor": unreal.LinearColor(0.24, 0.15, 0.09, 1),
                               "RoofColor": unreal.LinearColor(0.26, 0.25, 0.24, 1)},
             {"Color": ph("plastered_wall_03", "diff"), "Normal": ph("plastered_wall_03", "nor_gl")})


# 119.2: falling water on the UVs of waterfall_sheet (make_jungle_models.py), metres, V grows downwards: three octaves of noise
# stretched along the fall and running down at 5 to 7 m/s; Edge is 0 at the sides of a ribbon.
WATERFALL = """
float sum = 0.0, weight = 0.55;
for (int i = 0; i < 3; ++i)
{
    float2 q = float2(UV.x * (3.0 + 4.0 * i), (UV.y - Time * (5.0 + i)) * (0.55 + 0.5 * i)) + 13.7 * i;
    float2 c = floor(q), f = frac(q);
    f = f * f * (3.0 - 2.0 * f);
    float4 h = frac(sin(float4(dot(c, float2(12.9898, 78.233)), dot(c + float2(1, 0), float2(12.9898, 78.233)),
        dot(c + float2(0, 1), float2(12.9898, 78.233)), dot(c + 1.0, float2(12.9898, 78.233)))) * 43758.5453);
    sum += weight * lerp(lerp(h.x, h.y, f.x), lerp(h.z, h.w, f.x), f.y);
    weight *= 0.5;
}
return lerp(0.35, 0.92, smoothstep(0.25, 0.7, sum)) * smoothstep(0.0, 0.5, Edge);
"""


def waterfall_material():
    """Falling water: translucent, two-sided, lit like a surface, so it is no brighter than its surroundings at night."""
    mat = new_material("M_Waterfall")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    opacity = custom_node(mat, WATERFALL, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "Waterfall", -500, 0,
                          UV=node(mat, unreal.MaterialExpressionTextureCoordinate, -800, 0),
                          Time=node(mat, unreal.MaterialExpressionTime, -800, 150),
                          Edge=mask(mat, node(mat, unreal.MaterialExpressionVertexColor, -900, 300), "r", -700, 300))
    mel.connect_material_property(opacity, "", MP.MP_OPACITY)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant3Vector, -350, 200,
                                       constant=unreal.LinearColor(0.8, 0.85, 0.88, 1)), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 350, r=0.3), "", MP.MP_ROUGHNESS)
    finish(mat)


# 119.2: the spray at the foot of the waterfall on upright quads: soft clouds that drift up, gone at the rim of the quad
WATER_MIST = """
float2 p = UV * 2.0 - 1.0;
float rim = saturate(1.0 - dot(p, p));
float2 q = float2(World.x + World.y, World.z) / 100.0;
q.y -= Time * 0.7;
float n = sin(q.x * 1.7 + 1.3 * sin(q.y * 1.1)) * sin(q.y * 1.9 + 1.1 * sin(q.x * 1.3 + 2.0));
n += 0.5 * sin(q.x * 4.1 + 1.7 * sin(q.y * 2.7 + Time * 0.3)) * sin(q.y * 4.3 + q.x);
return 0.25 * rim * rim * saturate(0.6 + 0.45 * n);
"""


def water_mist_material():
    mat = new_material("M_WaterMist")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    # Lit as a volume without direction: as bright as the air around it, by day and at night
    mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    opacity = custom_node(mat, WATER_MIST, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "WaterMist", -600, 0,
                          UV=node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0),
                          World=node(mat, unreal.MaterialExpressionWorldPosition, -900, 150),
                          Time=node(mat, unreal.MaterialExpressionTime, -900, 300))
    fade = node(mat, unreal.MaterialExpressionDepthFade, -400, 0, fade_distance_default=80.0)
    link(opacity, fade, "Opacity")
    mel.connect_material_property(fade, "", MP.MP_OPACITY)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant3Vector, -350, 200,
                                       constant=unreal.LinearColor(0.85, 0.88, 0.9, 1)), "", MP.MP_BASE_COLOR)
    finish(mat)


# 107.2: a soft spot on a camera-facing quad (UV 0..1): solid in the middle, gone at the rim. Lump breaks the disc up
# into a puff (dust, spray), Ring keeps only the rim (the splash of a raindrop). On a long quad the disc becomes a
# streak that thins out at both ends.
SOFT = """
float2 p = UV * 2.0 - 1.0;
float r = length(p);
float a = pow(saturate(1.0 - r), Soft);
float2 q = p * 2.3 + Seed * 17.0;
float n = sin(q.x * 2.1 + 1.3 * sin(q.y * 1.7)) * sin(q.y * 2.6 + 1.1 * sin(q.x * 2.3 + 2.0));
a *= lerp(1.0, saturate(0.65 + 0.6 * n), Lump);
float ring = saturate(1.0 - abs(r - 0.75) * 6.0);
return lerp(a, ring, Ring);
"""


def rain_material():
    """Raindrops, dust, spray, snow, insects and stars on camera-facing quads (107.2; cubes before): unlit,
    translucent, soft at the rim (SOFT) and where they cut into a surface (DepthFade).
    Per-instance custom data: 0 the fade over the particle's life, 1 a seed for its shape."""
    mat = new_material("M_Rain", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="Tint",
                                       default_value=unreal.LinearColor(0.6, 0.66, 0.75, 1)), "", MP.MP_EMISSIVE_COLOR)
    soft = node(mat, unreal.MaterialExpressionCustom, -500, 350, code=SOFT,
                output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="Soft")
    _custom_inputs(soft, ("UV", "Seed", "Soft", "Lump", "Ring"))
    link(node(mat, unreal.MaterialExpressionTextureCoordinate, -750, 350), soft, "UV")
    link(node(mat, unreal.MaterialExpressionPerInstanceCustomData, -750, 450, data_index=1, const_default_value=0.0),
         soft, "Seed")
    link(scalar(mat, "Soft", 1.0, -750, 550), soft, "Soft")
    link(scalar(mat, "Lump", 0.0, -750, 650), soft, "Lump")
    link(scalar(mat, "Ring", 0.0, -750, 750), soft, "Ring")
    life = node(mat, unreal.MaterialExpressionPerInstanceCustomData, -500, 600, data_index=0, const_default_value=1.0)
    opacity = op(mat, unreal.MaterialExpressionMultiply, soft,
                 op(mat, unreal.MaterialExpressionMultiply, life, scalar(mat, "Opacity", 0.45, -500, 200), -300, 500),
                 -200, 350)
    fade = node(mat, unreal.MaterialExpressionDepthFade, -50, 350)
    link(scalar(mat, "FadeCm", 12.0, -250, 600), fade, "FadeDistance")
    link(opacity, fade, "Opacity")
    mel.connect_material_property(fade, "", MP.MP_OPACITY)
    return finish(mat)


# 118.3: northern lights as a function of the view direction alone. Three curtains run all the way round the horizon, so there is
# one ahead whichever way the road turns: a folded lower edge, sharp below, fading upwards from green over teal to violet, with
# upright rays. Every wave takes a whole number of turns round the horizon, so nothing breaks where the angle jumps. Behind
# them stars, one cell of the direction in 300 holds one.
AURORA = """
float3 D = -normalize(ToCamera);
if (D.z < 0.05) return 0;
float a = atan2(D.y, D.x);
float3 col = 0;
for (int i = 0; i < 3; i++)
{
    float fold = 0.05 * sin(a * 3 + i * 2 + Time * 0.05) + 0.025 * sin(a * 8 + i * 4 - Time * 0.09) + 0.008 * sin(a * 21 + i + Time * 0.13);
    float d = D.z - (0.13 + 0.15 * i + fold);
    float body = exp(d > 0 ? -7.0 * d : 70.0 * d);
    float rays = 0.6 + 0.4 * sin(a * 44 + i * 3 + 3 * sin(a * 9 + i + Time * 0.2));
    float part = smoothstep(-0.7, 0.7, sin(a * 2 + i * 2.2 + Time * 0.03)) * (1 - 0.25 * i);
    float h = saturate(d / 0.3) * 2;
    float3 tone = lerp(lerp(float3(0.10, 0.90, 0.45), float3(0.05, 0.60, 0.70), saturate(h)), float3(0.45, 0.15, 0.80), saturate(h - 1));
    col += tone * body * rays * part;
}
// the rays would meet in a hub straight above
col *= smoothstep(0.05, 0.2, D.z) * (1 - smoothstep(0.75, 0.95, D.z)) * Gain;
float3 q = D * 180;
float3 c = floor(q) + 0.5;
float spark = frac(abs(sin(dot(c, float3(12.9898, 78.233, 37.719)))) * 43758.5453);
col += step(0.997, spark) * saturate(1 - length(q - normalize(c) * 180) / 0.25) * 0.4 * smoothstep(0.05, 0.2, D.z);
return col * Strength;
"""


def aurora_material():
    """M_Aurora (118.3): unlit light on top of the sky, on a sphere around the camera (WLDayNight.cpp sets Strength).
    Gain is the knob for its brightness against the exposure of the night."""
    mat = new_material("M_Aurora", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("use_translucency_vertex_fog", False)  # at 6 km the night haze would swallow it
    light = custom_node(mat, AURORA, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "Aurora", -400, 0,
                        ToCamera=node(mat, unreal.MaterialExpressionCameraVectorWS, -800, 0),
                        Time=node(mat, unreal.MaterialExpressionTime, -800, 150),
                        Strength=scalar(mat, "Strength", 0.0, -800, 300),
                        Gain=scalar(mat, "Gain", 0.6, -800, 450))
    mel.connect_material_property(light, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat, ())


# 123.4: stars and Milky Way as a function of the view direction D alone: two layers of cells on the faces of a cube, at most one
# star in each, kept away from the border of its cell so no neighbour has to be asked. A star is never smaller than three
# quarters of a pixel and gets dimmer instead, so it does not flicker. For other worlds: change the two layers only
NIGHT_SKY = """
float3 D = -normalize(ToCamera);
float low = smoothstep(0.035, 0.14, D.z);
float3 a = abs(D);
float2 uv; float face;
if (a.x >= a.y && a.x >= a.z) { uv = D.yz / a.x; face = D.x > 0 ? 1 : 2; }
else if (a.y >= a.z)          { uv = D.xz / a.y; face = D.y > 0 ? 3 : 4; }
else                          { uv = D.xy / a.z; face = D.z > 0 ? 5 : 6; }
float px = max(length(ddx(D)), length(ddy(D)));
float3 col = 0;
const float3 layers[2] = { float3(220, 0.05, 0.45), float3(90, 0.012, 1.3) };
for (int i = 0; i < 2; i++)
{
    float N = layers[i].x;
    float2 p = (uv * 0.5 + 0.5) * N;
    float2 c = floor(p);
    float3 h = frac(sin(float3(dot(c, float2(127.1, 311.7)), dot(c, float2(269.5, 183.3)), dot(c, float2(419.2, 371.9))) + face * 17.3) * 43758.5453);
    float d = length(p - c - lerp(0.2, 0.8, h.xy)) * 2.0 / N;
    float r = max(0.0007, 0.75 * px);
    float on = step(h.z, layers[i].y) * (0.25 + 0.75 * h.z / layers[i].y);
    float3 tone = lerp(float3(0.82, 0.9, 1.0), float3(1.0, 0.95, 0.93), h.x);
    col += tone * on * layers[i].z * (1.0 - smoothstep(0.0, r, d)) * min(1.0, 4.0 * (0.0007 / r) * (0.0007 / r));
}
float across = dot(D, normalize(float3(0.62, 0.55, 0.38))) / 0.22;
float cloud = 0.5 + 0.28 * sin(D.x * 9.0 + 2.0 * sin(D.y * 7.0 + D.z * 3.0)) + 0.22 * sin(D.z * 17.0 - D.y * 13.0 + 1.5 * sin(D.x * 21.0));
col += exp(-across * across) * saturate(cloud) * float3(0.05, 0.055, 0.075);
return col * low * Strength * Gain;
"""


def night_sky_material():
    """M_NightSky (123.4): the clear night over the Desert, on the same sphere as M_Aurora (WLDayNight.cpp sets Strength).
    Gain is the knob for its brightness."""
    mat = new_material("M_NightSky", fresh=True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("use_translucency_vertex_fog", False)
    light = custom_node(mat, NIGHT_SKY, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "NightSky", -400, 0,
                        ToCamera=node(mat, unreal.MaterialExpressionCameraVectorWS, -800, 0),
                        Strength=scalar(mat, "Strength", 0.0, -800, 300), Gain=scalar(mat, "Gain", 1.0, -800, 450))
    mel.connect_material_property(light, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat, ())


# 123.4: sand blown onto the asphalt: V = 1 at the verge, a tongue that reaches in furthest in the middle and frays (AddSandDrifts)
SAND_TONGUE = """
float t = abs(UV.x * 2.0 - 1.0);
float reach = (1.0 - t * t) * (0.55 + 0.6 * Coarse);
return smoothstep(0.0, 0.4, UV.y - (1.0 - reach) + 0.35 * (Fine - 0.5)) * (1.0 - smoothstep(0.75, 1.0, t)) * 0.92;
"""


def sand_drift_material():
    """M_SandDrift (123.4). Not named MI_Decal_*, or DecalMaterials() would lay it on every world."""
    mat = new_material("M_SandDrift", fresh=True)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    sand, gain = desert_sand()
    photo = texture(mat, "Color", ph(sand, "diff"), world_uv(mat, "TileM", 2.0, -900, 0), -600, 0)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -600, 250, parameter_name="Tint", default_value=unreal.LinearColor(*gain, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, photo, tint, -300, 0), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -300, 200, r=0.95), "", MP.MP_ROUGHNESS)
    noises = {}
    for name, scale, y in (("Coarse", 0.008, 500), ("Fine", 0.05, 700)):
        noises[name] = node(mat, unreal.MaterialExpressionNoise, -600, y, scale=scale, levels=3, output_min=0.0, output_max=1.0, quality=1)
        link(node(mat, unreal.MaterialExpressionWorldPosition, -800, y), noises[name], "Position")
    mel.connect_material_property(custom_node(mat, SAND_TONGUE, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "Tongue", -300, 500,
                                              UV=node(mat, unreal.MaterialExpressionTextureCoordinate, -600, 400), **noises), "", MP.MP_OPACITY)
    return finish(mat)


# 123.4: the camel of make_desert_models.py walks: a pacing gait, both legs of one side together, turned about hips 1.12 m up and
# 0.9 m before and behind the middle. The angle runs up and down at an even pace, so a hoof on the ground stays where it is
# (CamelStrideCm in WLRoadDesert.cpp); on its way forward it is lifted by 12 cm. Rate 0 = it stands
CREATURE = """
float side = Local.y > 0.0 ? 0.0 : 0.5;
float hind = Local.x < 0.0 ? 0.05 : 0.0;
float turn = 6.2832 * (Time * Rate + Phase + side + hind);
float leg = smoothstep(55.0, 72.0, abs(Local.x)) * saturate((Hip - Local.z) / 25.0) * step(0.001, Rate);
float angle = 0.4538 * 0.7 * asin(0.96 * sin(turn)) * leg;
float2 d = float2(Local.x - (Local.x < 0.0 ? -90.0 : 90.0), Local.z - Hip);
float2 to = float2(d.x * cos(angle) - d.y * sin(angle), d.x * sin(angle) + d.y * cos(angle));
float down = saturate(-d.y / Hip);
float lift = 12.0 * max(0.0, cos(turn)) * down * down * leg;
float nod = 0.05 * sin(2.0 * turn) * max(0.0, Local.x - 110.0) * step(0.001, Rate);
return float3(to.x - d.x, 0.0, to.y - d.y + lift + nod);
"""


def creature_material():
    """M_Creature (123.4): the camels, one instanced mesh. Custom data 3 = phase, 4 = swings per second (AddCaravans); a camel the
    scatter places has neither and stands still. Coat 1 = fur: darker on hump, knees and feet, in uneven patches."""
    mat = new_material("M_Creature", fresh=True)
    local = node(mat, unreal.MaterialExpressionLocalPosition, -1000, 600)
    walk = custom_node(mat, CREATURE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "Walk", -600, 600, Local=local,
                       Time=node(mat, unreal.MaterialExpressionTime, -1000, 700),
                       Phase=node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1000, 800, data_index=3, const_default_value=0.0),
                       Rate=node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1000, 900, data_index=4, const_default_value=0.0),
                       Hip=scalar(mat, "HipCm", 112.0, -1000, 1000))
    turned = node(mat, unreal.MaterialExpressionTransform, -350, 600,
                  transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                  transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    link(walk, turned)
    mel.connect_material_property(turned, "", MP.MP_WORLD_POSITION_OFFSET)
    color = node(mat, unreal.MaterialExpressionVectorParameter, -900, 0, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(0.36, 0.23, 0.13, 1))
    fur = node(mat, unreal.MaterialExpressionNoise, -900, 300, scale=0.03, levels=3, output_min=0.0, output_max=1.0, quality=1)
    link(local, fur, "Position")
    shade = custom_node(mat, "float dark = max(smoothstep(165.0, 215.0, Local.z), 0.7 * (1.0 - smoothstep(10.0, 60.0, Local.z)));\n"
                             "return lerp(1.0, (1.0 - 0.45 * dark) * (0.78 + 0.4 * Fur), Coat);",
                        unreal.CustomMaterialOutputType.CMOT_FLOAT1, "Fur", -600, 200, Local=local, Fur=fur,
                        Coat=scalar(mat, "Coat", 0.0, -900, 450))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color, shade, -300, 0), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "RoughnessFactor", 0.9, -300, 250), "", MP.MP_ROUGHNESS)
    return finish(mat)


# 123.2: slots of make_desert_models.py
DESERT_SMALL = ("camel", "vulture", "tumbleweed", "lizard_body", "lizard_tail", "camel_sign", "fireplace")
FORT_GLOW = 5.0


def desert_materials(bulb):
    """123.2: rock, clay and lights of the Desert models; cloth, wood, feathers and paint keep the plain colours of the import.
    After house_materials, which gives every instance its parent."""
    creature = unreal.load_asset("/Game/Materials/M_Creature")
    count = 0
    for path in asset_list("/Game/Desert/Models", "StaticMesh"):
        mesh = unreal.load_asset(path)
        stem = path.rsplit("/", 1)[-1].split(".")[0]
        for index, slot in enumerate(mesh.static_materials):
            name = str(slot.material_slot_name)
            count += 1
            if name == "WL_rock":
                mesh.set_material(index, unreal.load_asset("/Game/Materials/" + ("M_Desert_Rock" if stem.startswith(("mesa", "butte")) else "M_Desert_Rock_Near")))
            elif name == "WL_clay":
                mesh.set_material(index, unreal.load_asset("/Game/Materials/M_Desert_Clay"))
            elif name == "WL_bulb":
                mic = mesh.get_material(index)
                mel.set_material_instance_parent(mic, bulb)
                mel.clear_all_material_instance_parameters(mic)
                mel.set_material_instance_scalar_parameter_value(mic, "EmissiveGlow", FORT_GLOW)
                mel.update_material_instance(mic)
                assets.save_loaded_asset(mic)
            elif stem.startswith("camel") and stem != "camel_sign":
                mic = mesh.get_material(index)
                mel.set_material_instance_parent(mic, creature)
                mel.set_material_instance_scalar_parameter_value(mic, "Coat", 1.0 if name == "WL_coat" else 0.0)
                mel.update_material_instance(mic)
                assets.save_loaded_asset(mic)
        # Nanite would thin out twigs and feathers, and the camel moves its vertices
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.enabled = stem not in DESERT_SMALL
        mesh.set_editor_property("nanite_settings", nanite)
        assets.save_loaded_asset(mesh)
    if count == 0:
        unreal.log_warning("WL desert models missing: run Scripts/make_desert_models.py, then import_assets.py")
    unreal.log("WL desert materials %d" % count)


# 43.6: snow falls in the ice world and glowing stars in neon; the leaf tint (green) belongs to the jungle
# leaf model, which the game no longer drops (82.4). The star tint is above 1 on purpose: M_Rain writes Tint
# into the emissive colour, so it blooms like a light. The snow is a touch blue so that it still reads in
# front of the white ice landscape.
# 107.2: tint, opacity, softness of the rim, lumpiness, ring. The splash lies flat 1.5 cm over the road, so it fades
# over a single centimetre there (FadeCm) and over 12 cm everywhere else
PARTICLES = (("MI_Particle_Dust", (0.55, 0.45, 0.32, 1), 0.4, 1.3, 1.0, 0.0),
             ("MI_Particle_Leaf", (0.3, 0.55, 0.18, 1), 0.95, 0.2, 0.0, 0.0),  # 82.4: kept with the leaf model, unused
             ("MI_Particle_Insect", (0.05, 0.05, 0.05, 1), 0.9, 0.5, 0.0, 0.0),
             ("MI_Particle_Spray", (0.8, 0.85, 0.9, 1), 0.12, 1.4, 1.0, 0.0),
             ("MI_Particle_Snow", (0.78, 0.88, 1.0, 1), 1.0, 0.7, 0.0, 0.0),
             ("MI_Particle_Drift", (0.85, 0.92, 1.0, 1), 0.1, 1.4, 1.0, 0.0),  # 118.1: snow blowing over the road
             ("MI_Particle_SandStreak", (0.58, 0.45, 0.35, 1), 0.16, 1.0, 0.0, 0.0),  # 123.4: sandstorm
             ("MI_Particle_SandVeil", (0.58, 0.45, 0.35, 1), 0.14, 1.4, 1.0, 0.0),
             ("MI_Particle_Star", (1.8, 0.35, 1.1, 1), 0.8, 1.0, 0.0, 0.0),
             ("MI_Particle_Rain", (0.62, 0.68, 0.76, 1), 0.38, 0.8, 0.0, 0.0),
             ("MI_Particle_Splash", (0.75, 0.8, 0.86, 1), 0.35, 1.0, 0.0, 1.0))


def particle_instances():
    """Color variants of M_Rain for the particles from WLParticles.cpp (dust, insects, spray, snow and
    neon stars); the leaf tint stays with the leaf model that no longer falls."""
    parent = unreal.load_asset("/Game/Materials/M_Rain")
    for name, tint, opacity, soft, lump, ring in PARTICLES:
        path = "/Game/Materials/" + name
        mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, parent)
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*tint))
        for key, value in (("Opacity", opacity), ("Soft", soft), ("Lump", lump), ("Ring", ring), ("FadeCm", 1.0 if ring else 12.0)):
            mel.set_material_instance_scalar_parameter_value(mi, key, value)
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
    # 110.2: bounces for about half of every 7 s, faded in and out, each figure in its own time
    "float burst = smoothstep(0.0, 0.5, sin(Time * 0.9 + Phase * 43.0));\n"
    "float hop = Jump * burst * max(0, sin(Time * 9.0 + Phase * 6.2832));\n"
    # the weight shifts from leg to leg: 2.5 cm at head height, nothing at the feet
    "float lift = saturate(Local.z / 180.0);\n"
    "float2 lean = float2(cos(Phase * 6.2832), sin(Phase * 6.2832)) * sin(Time * 1.6 + Phase * 17.0);\n"
    "return float3(lean * 2.5 * lift * lift * Sway, hop - 1000.0 * hide);")


def jump_offset(mat):
    """World Position Offset of the spectators: each instance hops to its own phase and height and sways
    (110.2), all from its custom data (WLRoadLife.cpp), and hides the head shapes it does not wear. Shared by M_Spectator and
    the street figures' two materials, so a figure dressed in them hops as a whole."""
    custom = node(mat, unreal.MaterialExpressionCustom, -500, 300, code=SPECTATOR,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Jump")
    inputs = []
    for name in ("Phase", "Jump", "Time", "Wear", "HeadWear", "Local", "Sway"):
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
    link(node(mat, unreal.MaterialExpressionLocalPosition, -800, 750), custom, "Local")
    link(node(mat, unreal.MaterialExpressionPerInstanceCustomData, -800, 850, data_index=4), custom, "Sway")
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


def person_atlas_material(name="M_PersonAtlas", hair=False):
    """M_PersonAtlas: the Sketchfab (87.10) and Rocketbox (110.1) street figures keep their own look, a texture per
    slot (BaseColorTexture) or a plain colour (BaseColorFactor) and a normal map where they have one, on the same hop
    and brightness jitter as the own figures, so they jump and vary like them. AWLRoad sets them per slot name.
    hair: M_PersonHair for the Hair_ slots, cut out by the texture's alpha. One-sided on purpose: the hair cards of
    make_rocketbox_people.py exist once per side."""
    mat = new_material(name)
    if hair:
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        mat.set_editor_property("opacity_mask_clip_value", 0.4)
    jump_offset(mat)
    tex = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1000, 0, parameter_name="BaseColorTexture",
               texture=unreal.load_asset(WHITE_SQUARE))
    color = node(mat, unreal.MaterialExpressionVectorParameter, -1000, 300, parameter_name="BaseColorFactor",
                 default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = op(mat, unreal.MaterialExpressionMultiply, tex, color, -800, 150)
    mel.connect_material_property(instance_variation(mat, mul, -700, 150), "", MP.MP_BASE_COLOR)
    if hair:
        mel.connect_material_property(tex, "A", MP.MP_OPACITY_MASK)
    else:
        mel.connect_material_property(texture(mat, "NormalTexture", "/Engine/EngineMaterials/FlatNormal", None,
                                              -1000, 700, "normal"), "RGB", MP.MP_NORMAL)
    mel.connect_material_property(scalar(mat, "RoughnessFactor", 0.55 if hair else 0.75, -400, 650), "", MP.MP_ROUGHNESS)
    # The animated twin near the rider is a skeletal mesh, as for M_PersonCloth
    return finish(mat, USAGES + (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,))


def gltf_material():
    """Interchange glTF material as a copy in the project so instancing and Nanite are allowed."""
    path = "/Game/Materials/M_Gltf"
    if not assets.does_asset_exist(path):
        assets.duplicate_asset("/InterchangeAssets/gltf/M_Default", path)
    mat = finish(unreal.load_asset(path))
    prop_ground_blend(mat)
    prop_snow(mat)
    return mat


def lay_texture(mic, path, param="BaseColorTexture"):
    """113.3: a base colour texture on an imported glTF instance that came without one. The import switches the sampler
    off then, and the texture alone changes nothing: the shops stood there white. 119.2: param "NormalTexture" likewise."""
    mel.set_material_instance_texture_parameter_value(mic, param, unreal.load_asset(path))
    if "bHas" + param in [str(name) for name in mel.get_static_switch_parameter_names(mic)]:
        mel.set_material_instance_static_switch_parameter_value(mic, "bHas" + param, True)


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


# 118.1: how much snow lies on a pixel: what looks upwards carries it, noise frays the border, MPC_Season.Snow is the season
PROP_SNOW = "return Snow * smoothstep(0.35, 0.65, Normal.z + 0.25 * (Noise - 0.5));"
# Models that carry it, all slots on M_Gltf. The fir twigs belong to them: they are full geometry and not on M_Foliage
SNOW_CAPPED = ("boulder_01", "rock_moss_set_01", "dead_tree_trunk", "tree_stump_01", "mountainside",
               "fir_tree_01", "pine_tree_01", "fir_sapling", "pine_sapling_medium")


def prop_snow(mat):
    """118.1: a snow cap on the props of M_Gltf behind the static switch SnowCap, off by default, so only the instances of
    SNOW_CAPPED pay for it, and it shows only while MPC_Season.Snow is up. Built once in place like prop_ground_blend:
    M_Gltf must never be deleted, its instances would lose their parent."""
    if any(e.get_class().get_name() == "MaterialExpressionStaticSwitchParameter"
           and str(e.get_editor_property("parameter_name")) == "SnowCap" for e in mel.get_material_expressions(mat)):
        return
    inputs = {}
    for prop in (MP.MP_BASE_COLOR, MP.MP_ROUGHNESS):
        inputs[prop] = (mel.get_material_property_input_node(mat, prop), mel.get_material_property_input_node_output_name(mat, prop))
        if inputs[prop][0] is None:
            unreal.log_error("WL snow cap: %s has no %s node, skipped" % (mat.get_name(), prop))
            return
    noise = node(mat, unreal.MaterialExpressionNoise, -1600, 3500, scale=0.02, levels=2, output_min=0.0, output_max=1.0, quality=1)
    link(node(mat, unreal.MaterialExpressionWorldPosition, -1800, 3500), noise, "Position")
    cover = custom_node(mat, PROP_SNOW, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "PropSnow", -1300, 3300,
                        Snow=node(mat, unreal.MaterialExpressionCollectionParameter, -1600, 3300, parameter_name="Snow",
                                  collection=season_collection()),
                        Normal=node(mat, unreal.MaterialExpressionPixelNormalWS, -1600, 3400), Noise=noise)
    cap = node(mat, unreal.MaterialExpressionStaticSwitchParameter, -1100, 3300, parameter_name="SnowCap", default_value=False)
    link(cover, cap, "True")
    link(node(mat, unreal.MaterialExpressionConstant, -1300, 3500, r=0.0), cap, "False")
    for prop, white, y in ((MP.MP_BASE_COLOR, node(mat, unreal.MaterialExpressionConstant3Vector, -1100, 3500,
                                                   constant=unreal.LinearColor(0.78, 0.84, 0.90, 1)), 3300),
                           (MP.MP_ROUGHNESS, node(mat, unreal.MaterialExpressionConstant, -1100, 3650, r=0.8), 3600)):
        source, output = inputs[prop]
        mix = node(mat, unreal.MaterialExpressionLinearInterpolate, -800, y)
        link(source, mix, "A", output)
        link(white, mix, "B")
        link(cap, mix, "Alpha")
        mel.connect_material_property(mix, "", prop)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    unreal.log("WL snow cap: %s" % mat.get_name())


# 122: rgb = factor of the colour, a = how much of a wall it is (faces steeper than 50 degrees). Beds of 14 and 45 m, bent by
# a slow noise, cracks 9 m apart that run down
BACKDROP_BEDS = """
float wall = saturate((0.72 - Up) / 0.16);
float h = (Z + Warp) / 100.0;
float bed = 0.5 + 0.3 * sin(h * 6.2832 / 45.0) + 0.2 * sin(h * 6.2832 / 14.0 + 1.3 * sin(h * 0.05));
float f = lerp(1.0, lerp(0.75, 1.1, smoothstep(0.2, 0.7, bed)) * lerp(0.7, 1.0, smoothstep(0.25, 0.5, Crack)), wall);
return float4(f * lerp(float3(1, 1, 1), float3(1.25, 0.74, 0.70), Glow * wall), wall);
"""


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
    # 107.2: the pasture still stood out in lime against the real ground in front of it
    base = node(mat, unreal.MaterialExpressionDesaturation, -100, -300)
    link(gamma, base)
    link(node(mat, unreal.MaterialExpressionConstant, -250, -200, r=0.35), base, "Fraction")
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
    # 107.4: snowed in with the season like the landscape in front of it, or the hills stay summer green behind a
    # white verge. The walls (50 deg and steeper) hold no snow, the slopes below 37 deg are covered; a quarter of
    # the rock grain shows through the cover
    lit = op(mat, unreal.MaterialExpressionMultiply, base, detail, 100, 0)
    # 122: static switch Beds (Sella, Stelvio): beds and cracks on the walls, and rose light when the sun is low
    def beds(on, off, x, y):
        switch = node(mat, unreal.MaterialExpressionStaticSwitchParameter, x, y, parameter_name="Beds", default_value=False)
        link(on, switch, "True")
        link(off, switch, "False")
        return switch
    wp = node(mat, unreal.MaterialExpressionWorldPosition, -900, 1100)
    warp = node(mat, unreal.MaterialExpressionNoise, -700, 1200, scale=0.00006, levels=2, output_min=-600.0, output_max=600.0, quality=1)
    link(wp, warp, "Position")
    crack = node(mat, unreal.MaterialExpressionNoise, -500, 1350, levels=2, output_min=0.0, output_max=1.0, quality=1, scale=1.0)
    link(op(mat, unreal.MaterialExpressionMultiply, wp, node(mat, unreal.MaterialExpressionConstant3Vector, -900, 1350,
            constant=unreal.LinearColor(1.0 / 900.0, 1.0 / 900.0, 1.0 / 12000.0, 1)), -700, 1350), crack, "Position")
    wall = custom_node(mat, BACKDROP_BEDS, unreal.CustomMaterialOutputType.CMOT_FLOAT4, "Beds", -300, 1200,
                       Z=mask(mat, wp, "b", -700, 1100), Warp=warp, Crack=crack,
                       Up=mask(mat, node(mat, unreal.MaterialExpressionVertexNormalWS, -900, 1500), "b", -700, 1500),
                       Glow=node(mat, unreal.MaterialExpressionCollectionParameter, -500, 1600, parameter_name="Glow", collection=night_collection()))
    lit = beds(op(mat, unreal.MaterialExpressionMultiply, lit, mask(mat, wall, "rgb", -150, 1200), 50, 1100), lit, 200, 0)
    level = node(mat, unreal.MaterialExpressionSmoothStep, 0, -600, const_min=0.64, const_max=0.8)
    link(mask(mat, node(mat, unreal.MaterialExpressionVertexNormalWS, -300, -600), "b", -150, -600), level, "Value")
    cover = op(mat, unreal.MaterialExpressionMultiply, level,
               node(mat, unreal.MaterialExpressionCollectionParameter, 0, -450, parameter_name="Snow",
                    collection=season_collection()), 150, -600)
    relief = node(mat, unreal.MaterialExpressionLinearInterpolate, 100, 200, const_a=1.0, const_alpha=0.25)
    link(detail, relief, "B")
    snow = op(mat, unreal.MaterialExpressionMultiply, relief,
              node(mat, unreal.MaterialExpressionConstant3Vector, 100, 350,
                   constant=unreal.LinearColor(0.72, 0.75, 0.8, 1)), 250, 200)
    snowy = op(mat, unreal.MaterialExpressionLinearInterpolate, lit, snow, 400, 0)
    link(cover, snowy, "Alpha")
    mel.connect_material_property(snowy, "", MP.MP_BASE_COLOR)
    normal = texture(mat, "Normal", ph("rocky_terrain_02", "nor_gl"), near, -400, 800, "normal")
    rough_wall = custom_node(mat, "return normalize(float3(N.xy * lerp(1.0, 1.6, Wall.a), N.z));", unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                             "WallNormal", 0, 800, N=normal, Wall=wall)
    mel.connect_material_property(beds(rough_wall, normal, 200, 800), "", MP.MP_NORMAL)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, 100, 900, r=0.92), "",
                                  MP.MP_ROUGHNESS)
    return finish(mat)


# 121: light behind the panes of the self-built houses: one storey of one house is lit or dark, so no pane is ever half lit.
# Peach like WINDOW_LIGHT, never yellow. The numbers are the knobs: share of dark storeys, height of a storey in cm.
# House is 0 on a house that stands as an actor of its own, so its place counts too
HOUSE_LIGHT = """
float h = frac(sin(floor(Local.z / 270.0) * 78.233 + House * 437.7 + dot(Place.xy, float2(0.0137, 0.0211))) * 43758.5453);
return h < 0.35 ? float3(0, 0, 0) : Tint * (0.6 + 0.8 * frac(h * 91.3));
"""
# slot -> (glow at night, colour of the light); the paper lanterns of Longshan glow in their own red
HOUSE_GLOW = {"WL_glass": ("M_House_Pane", 1.6, (1.0, 0.6, 0.42)), "WL_lantern_red": ("M_House_Lantern", 3.0, (1.0, 0.12, 0.06))}


def house_glow_materials():
    """121: M_House_Pane and M_House_Lantern: the plain colour of the import by day, light at night (MPC_Night)."""
    for slot, (name, glow, tint) in HOUSE_GLOW.items():
        mat = new_material(name, fresh=True)
        mel.connect_material_property(node(mat, unreal.MaterialExpressionVectorParameter, -700, 0, parameter_name="BaseColorFactor",
                                           default_value=unreal.LinearColor(0.03, 0.04, 0.05, 1)), "", MP.MP_BASE_COLOR)
        night = node(mat, unreal.MaterialExpressionCollectionParameter, -700, 300, parameter_name="Night", collection=night_collection())
        light = node(mat, unreal.MaterialExpressionConstant3Vector, -700, 500, constant=unreal.LinearColor(*tint, 1))
        if slot == "WL_glass":
            light = custom_node(mat, HOUSE_LIGHT, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "HouseLight", -450, 500, Tint=light,
                                Local=node(mat, unreal.MaterialExpressionLocalPosition, -700, 600),
                                House=node(mat, unreal.MaterialExpressionPerInstanceRandom, -700, 700),
                                Place=node(mat, unreal.MaterialExpressionObjectPositionWS, -700, 800))
        lit = op(mat, unreal.MaterialExpressionMultiply, light, scalar(mat, "PaneGlow", glow, -450, 700), -250, 500)
        mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, lit, night, -100, 350), "", MP.MP_EMISSIVE_COLOR)
        mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -350, 150, r=0.25), "", MP.MP_ROUGHNESS)
        finish(mat)


def house_materials(parent, backdrop):
    """79.4: the material instances the glTF import made for the self-built houses hang off
    /InterchangeAssets/gltf. Its material carries neither the usage flags of instanced static meshes, Nanite and
    spline meshes that the world scatters need, nor our parameter defaults. Reparent them to M_Gltf — the same
    copy setup_polyhaven_models uses. Two-sided, because roof sheets and fence boards are single faces; opaque,
    as the import made them. The whole Sella set goes along, not only the fence: plants, rocks and village
    houses, village houses and the city street clutter (95.4) come from the same import, and Sella,
    Stelvio and the city were sighted after the run."""
    count = 0
    house_glow_materials()
    glow = {slot: unreal.load_asset("/Game/Materials/" + name) for slot, (name, _, _) in HOUSE_GLOW.items()}
    for root in ("/Game/Villages/Houses", "/Game/Sella/Houses", "/Game/Coast/Houses", "/Game/City/Clutter",
                 "/Game/City/Landmarks", "/Game/Ice/Models", "/Game/Jungle", "/Game/Desert/Models", "/Game/Coast/Props"):
        for path in asset_list(root, "MaterialInstanceConstant"):
            mic = unreal.load_asset(path)
            assert mic, "missing material instance " + path
            # 76.4: the far ground takes its colours from the vertices and the rock grain on top
            ground = "_backdrop" in path  # Sella and Alps (120.1)
            # Not the panes of things that nobody lives in
            lit = glow.get(mic.get_name()) if "/Houses" in root and not any(
                "/" + name in path for name in ("motorbike", "helmet", "camper", "shrine")) else None
            mel.set_material_instance_parent(mic, backdrop if ground else lit or parent)
            overrides = mic.get_editor_property("base_property_overrides")
            # one-sided: the backdrop's million triangles are only ever seen from above
            overrides.set_editor_property("override_two_sided", True)
            overrides.set_editor_property("two_sided", not ground)
            overrides.set_editor_property("override_blend_mode", True)
            overrides.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
            mic.set_editor_property("base_property_overrides", overrides)
            if ground:  # 122: the walls of the recorded passes, not of the Alps
                mel.set_material_instance_static_switch_parameter_value(mic, "Beds", "alps_backdrop" not in path)
            mel.update_material_instance(mic)
            assets.save_asset(path, only_if_is_dirty=False)
            count += 1
    unreal.log("WL house materials %d" % count)


# 122: slot of make_sella_models.py -> (material, photo, tile in m, tint): tint = wanted linear colour / mean of the photo, about the
# plain colour the slot had. Not plastered_wall_03: its brown stains turned turquoise under the tint
HOUSE_SKIN = {
    "plaster_white": ("M_House_Plaster", "painted_plaster_wall", 2.5, (1.75, 1.7, 1.66)),
    "plaster_cream": ("M_House_Plaster_Cream", "painted_plaster_wall", 2.5, (1.6, 1.62, 1.5)),
    "wood_mid": ("M_House_Wood", "brown_planks_04", 1.8, (1.1, 0.9, 0.7)),
    "wood_dark": ("M_House_Wood_Dark", "brown_planks_04", 1.8, (0.7, 0.58, 0.45)),
    "tile": ("M_House_Tile", "clay_roof_tiles", 2.0, (1.7, 1.7, 2.6)),
    "slab": ("M_House_Slab", "roof_tiles", 2.0, (0.5, 0.78, 1.32)),
    "stone": ("M_Stone_Wall", None, None, None)}


def pass_house_materials(bulb):
    """122: plaster, boards, tiles and stone on the houses of /Game/Sella/Houses (Sella, Stelvio and the village of the Alps),
    projected along each face like the roadside walls. Glass, shutters, metal and paint keep the plain import."""
    count = 0
    for name, photo, tile, tint in HOUSE_SKIN.values():
        if photo and assets.does_asset_exist(ph(photo, "diff")):
            surface_material(name, photo, tile, tint, triplanar=True, rvt=False)
    for path in asset_list("/Game/Sella/Houses", "StaticMesh"):
        mesh, changed = unreal.load_asset(path), False
        for index, slot in enumerate(mesh.static_materials):
            name = str(slot.material_slot_name).removeprefix("WL_")
            if name == "bulb":
                mic = mesh.get_material(index)
                mel.set_material_instance_parent(mic, bulb)
                mel.clear_all_material_instance_parameters(mic)
                mel.set_material_instance_scalar_parameter_value(mic, "EmissiveGlow", LANDMARK_GLOW)
                mel.update_material_instance(mic)
                assets.save_loaded_asset(mic)
            elif name in HOUSE_SKIN:
                skin = "/Game/Materials/" + HOUSE_SKIN[name][0]
                if assets.does_asset_exist(skin):
                    mesh.set_material(index, unreal.load_asset(skin))
                    changed = True
                    count += 1
                else:
                    unreal.log_warning("WL pass houses: %s missing" % skin)
        if changed:
            assets.save_loaded_asset(mesh)
    unreal.log("WL pass houses: %d slots" % count)


# 122: tiles of pass_boards.png (make_race_boards.py)
PASS_BOARDS = {"MI_Pass_Stickers": (0, 0), "MI_Pass_Banner": (1, 0), "MI_Pass_Coppi": (0, 1), "MI_Pass_Start": (1, 1), "MI_Pass_Food": (0, 2)}


def pass_boards(parent):
    if not parent or not assets.does_asset_exist("/Game/Ads/pass_boards"):
        unreal.log_error("WL pass boards need /Game/Ads/pass_boards: run Scripts/make_race_boards.py, then import_assets.py")
        return
    for name, (x, y) in PASS_BOARDS.items():
        path = "/Game/Materials/" + name
        mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, parent)
        mel.set_material_instance_texture_parameter_value(mi, "Boards", unreal.load_asset("/Game/Ads/pass_boards"))
        mel.set_material_instance_scalar_parameter_value(mi, "TileX", x)
        mel.set_material_instance_scalar_parameter_value(mi, "TileY", y)
        assets.save_loaded_asset(mi)


# 119.2: how bright the fire bowls of the pyramid glow at night. The knob
FIRE_GLOW = 12.0
# Slots of the Jungle models whose texture lies on the mesh's own UV: photo, tint
JUNGLE_SKIN = {
    "Rock": ("/Game/PolyHaven/Models/rock_face_01/Textures/rock_face_01", (0.5, 0.52, 0.6), 0.5),
    "Bark": ("/Game/PolyHaven/Models/island_tree_01/Textures/island_tree_01", (0.75, 0.76, 0.72), 0.9),
    "WoodDark": (None, (0.30, 0.26, 0.22), 0.75),
    "WoodGrey": (None, (0.62, 0.68, 0.72), 0.85)}


def jungle_materials(bulb):
    """119.2: the models of make_jungle_models.py carry plain colours. Stone and moss get triplanar materials, rock, bark and
    wood a photo that is in the package already, the fire glows at night. After house_materials, which gives every instance its
    parent. Then wet copies of the rock scans for waterfall and cave (AWLRoad::AddWaterfall lays them on in this world only)."""
    for path in asset_list("/Game/Jungle", "StaticMesh"):
        mesh = unreal.load_asset(path)
        for index, slot in enumerate(mesh.static_materials):
            name = str(slot.material_slot_name)
            if name in ("Stone", "Moss"):
                mesh.set_material(index, unreal.load_asset("/Game/Materials/M_Jungle_" + name))
                continue
            if name == "Water":
                mesh.set_material(index, unreal.load_asset("/Game/Materials/M_Waterfall"))
                continue
            mic = mesh.get_material(index)
            if name == "Fire":
                mel.set_material_instance_parent(mic, bulb)
                mel.clear_all_material_instance_parameters(mic)
                for key, value in (("GlowTexture", 0.0), ("EmissiveGlow", FIRE_GLOW)):
                    mel.set_material_instance_scalar_parameter_value(mic, key, value)
                mel.set_material_instance_vector_parameter_value(mic, "GlowTint", unreal.LinearColor(1.0, 0.32, 0.08, 1))
            elif name in JUNGLE_SKIN:
                photo, tint, rough = JUNGLE_SKIN[name]
                lay_texture(mic, photo + "_diff" if photo else ph("brown_planks_04", "diff"))
                lay_texture(mic, photo + "_nor_gl" if photo else ph("brown_planks_04", "nor_gl"), "NormalTexture")
                mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor", unreal.LinearColor(*tint, 1))
                mel.set_material_instance_scalar_parameter_value(mic, "RoughnessFactor", rough)
            else:
                continue
            mel.update_material_instance(mic)
            assets.save_loaded_asset(mic)
        # Only the big solid ones: thin leaves would lose area, and Nanite draws no translucent water
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.enabled = path.rsplit("/", 1)[-1].split(".")[0] in ("pyramid", "stone_bridge", "giant_trunk", "cave_ring")
        mesh.set_editor_property("nanite_settings", nanite)
        assets.save_loaded_asset(mesh)
    for scan, name in (("rock_face_01", "MI_Rock_Wet_01"), ("rock_face_02", "MI_Rock_Wet_02"), ("mountainside", "MI_Mountainside_Wet")):
        source, path = "/Game/PolyHaven/Models/%s/Materials/%s" % (scan, scan), "/Game/Materials/" + name
        if not assets.does_asset_exist(source):
            unreal.log_warning("WL wet rock: %s missing" % source)
            continue
        wet = unreal.load_asset(path) if assets.does_asset_exist(path) else assets.duplicate_asset(source, path)
        mel.set_material_instance_vector_parameter_value(wet, "BaseColorFactor", unreal.LinearColor(0.5, 0.5, 0.5, 1))
        mel.set_material_instance_scalar_parameter_value(wet, "RoughnessFactor", 0.35)
        mel.update_material_instance(wet)
        assets.save_asset(path, only_if_is_dirty=False)
    unreal.log("WL jungle materials done")


# 113.4: train windows and the light strips of station and bus stops at night. The knobs
TRAIN_WINDOW_GLOW, TRANSIT_LAMP_GLOW = 2.5, 6.0


def village_materials():
    """121.3: lays the shared textures named in make_village_models.SKIN on the houses, squares and props of the Villages. The
    GLBs carry only UVs of one repeat per 2 m. After house_materials, which gives every instance its parent."""
    count = 0
    for path in asset_list("/Game/Villages/Houses", "MaterialInstanceConstant"):
        name = path.rsplit("/", 1)[-1].removeprefix("WL_")
        if name in village_models.SKIN:
            tex, tint = village_models.SKIN[name]
            mic = unreal.load_asset(path)
            lay_texture(mic, ph(tex, "diff"))
            mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor", unreal.LinearColor(*tint, 1))
            mel.update_material_instance(mic)
            assets.save_asset(path, only_if_is_dirty=False)
            count += 1
    unreal.log("WL village materials %d" % count)


def coast_materials():
    """125.3: roof tiles, dry stone and slabs of the Coast models get their photo, like the houses of the Villages. The trees and
    vines keep the area of their leaves in the distance (Nanite), or their crowns thin out from 60 m on. After house_materials."""
    count = 0
    for root, skin in (("/Game/Coast/Houses", coast_models.SKIN), ("/Game/Coast/Props", coast_props.SKIN)):
        for path in asset_list(root, "MaterialInstanceConstant"):
            name = path.rsplit("/", 1)[-1].removeprefix("WL_")
            if name in skin:
                tex, tint = skin[name]
                mic = unreal.load_asset(path)
                lay_texture(mic, ph(tex, "diff"))
                mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor", unreal.LinearColor(*tint, 1))
                mel.update_material_instance(mic)
                assets.save_asset(path, only_if_is_dirty=False)
                count += 1
    for path in asset_list("/Game/Coast/Props", "StaticMesh"):
        mesh = unreal.load_asset(path)
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.enabled = True
        if any(n in path for n in ("umbrella_pine", "cypress", "vine_row", "agave")):
            nanite.shape_preservation = unreal.NaniteShapePreservation.PRESERVE_AREA
        mesh.set_editor_property("nanite_settings", nanite)
        assets.save_asset(path, only_if_is_dirty=False)
    unreal.log("WL coast materials %d" % count)


def maize_nanite():
    """121.4: the leaves of the maize are thinner than a pixel from 30 m on; without it Nanite leaves the stalks standing."""
    mesh = unreal.load_asset("/Game/Villages/Houses/maize_block/StaticMeshes/maize_block")
    if mesh:
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.enabled = True
        nanite.shape_preservation = unreal.NaniteShapePreservation.PRESERVE_AREA
        mesh.set_editor_property("nanite_settings", nanite)
        assets.save_loaded_asset(mesh)


def transit_materials(bulb):
    """113.4: lays the shared Poly Haven textures named in make_transit_models.SKIN on railway and bus stop (their GLBs carry
    none) and lights windows and light strips at night. By day the windows are dark glass, the strips white. After
    house_materials, which gives every instance its parent."""
    for path in asset_list("/Game/City/Clutter", "MaterialInstanceConstant"):
        name = path.rsplit("/", 1)[-1].removeprefix("WL_")
        mic = unreal.load_asset(path)
        if name in transit.SKIN:
            tex, tint = transit.SKIN[name]
            lay_texture(mic, ph(tex, "diff"))
            mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor", unreal.LinearColor(*tint, 1))
        elif name in ("rail_window", "rail_lamp"):
            window = name == "rail_window"
            mel.set_material_instance_parent(mic, bulb)
            mel.clear_all_material_instance_parameters(mic)
            if window:
                mel.set_material_instance_texture_parameter_value(mic, "BaseColorTexture",
                                                                  unreal.load_asset("/Engine/EngineResources/Black"))
            mel.set_material_instance_scalar_parameter_value(mic, "GlowTexture", 0.0)
            mel.set_material_instance_vector_parameter_value(mic, "GlowTint", unreal.LinearColor(0.85, 0.93, 1.0, 1))
            mel.set_material_instance_scalar_parameter_value(mic, "EmissiveGlow", TRAIN_WINDOW_GLOW if window else TRANSIT_LAMP_GLOW)
        else:
            continue
        mel.update_material_instance(mic)
        assets.save_asset(path, only_if_is_dirty=False)


# 113.4: brightness of the bulbs on wheel, spire and cornices at night. The knob
LANDMARK_GLOW = 5.0


def landmark_materials(bulb):
    """113.4: the landmarks (make_landmarks.py) carry no textures. Brick and stone are the very instances the city blocks
    wear, so they add neither a texture nor a shader; the bulbs glow at night. Paint, glass and steel keep the plain
    colours of the import (house_materials)."""
    models = "/Game/PolyHaven/Models/"
    shared = {"WL_brick": models + "modular_factory_facade/Materials/modular_factory_facade_brick",
              "WL_lightstone": models + "city_apartments_g_merged/Materials/modular_urban_apartments_facade_plaster"}
    for path in asset_list("/Game/City/Landmarks", "StaticMesh"):
        mesh = unreal.load_asset(path)
        for index, slot in enumerate(mesh.static_materials):
            name = str(slot.material_slot_name)
            if name in shared:
                if assets.does_asset_exist(shared[name]):
                    mesh.set_material(index, unreal.load_asset(shared[name]))
                else:
                    unreal.log_warning("WL landmark %s: %s missing" % (path, shared[name]))
            elif name == "WL_bulb":
                mic = mesh.get_material(index)
                mel.set_material_instance_parent(mic, bulb)
                mel.clear_all_material_instance_parameters(mic)
                mel.set_material_instance_scalar_parameter_value(mic, "EmissiveGlow", LANDMARK_GLOW)
                mel.update_material_instance(mic)
                assets.save_loaded_asset(mic)
        assets.save_loaded_asset(mesh)


# 118.2: slots of make_ice_models.py that wear a material of the world; paint, iron and canvas keep the plain import
ICE_SLOTS = {"WL_snowbank": "M_Snow_Bank", "WL_ice": "M_Ice_Glacier", "WL_planks": "M_Wood_Larch", "WL_pane": "MI_LampPane"}


def ice_model_materials():
    """118.2: snow, ice, planks and the pane that lights up at night on the models of the Ice world."""
    count = 0
    for path in asset_list("/Game/Ice/Models", "StaticMesh"):
        mesh = unreal.load_asset(path)
        for index, slot in enumerate(mesh.static_materials):
            name = ICE_SLOTS.get(str(slot.material_slot_name))
            if name:
                mesh.set_material(index, unreal.load_asset("/Game/Materials/" + name))
                count += 1
        assets.save_loaded_asset(mesh)
    if count == 0:
        unreal.log_warning("WL ice models missing: run Scripts/make_ice_models.py, then import_assets.py")
    unreal.log("WL ice materials %d" % count)


# 107.3: wind. The foot stays, the tips sway: gusts of about 15 m roll over the meadow and every clump trembles a
# little on its own. Leaves high in a tree all get the full few centimetres. The components switch the offset off
# beyond 40 m (AWLRoad::Scatter), so only what stands near the camera pays for it.
WIND = """
float lift = saturate(Local.z / 60.0);
float gust = 0.5 + 0.5 * sin(dot(World.xy, float2(0.0032, 0.0021)) - Time * 1.3);
float sway = sin(Time * 2.1 + dot(World.xy, float2(0.011, 0.017)));
float tremble = sin(Time * 6.3 + dot(World.xy, float2(0.09, 0.07)));
float along = (3.5 * gust + 1.2 * sway * gust + 0.4 * tremble) * lift * lift * Wind;
return float3(along * 0.9, along * 0.43, -0.12 * abs(along));
"""


# 118.1: snow on needles and leaves that lie flat; the branches below and the blades that stand up keep their colour
LEAF_SNOW = "return 0.75 * Snow * smoothstep(0.15, 0.6, abs(Normal.z) + 0.3 * (Noise - 0.5));"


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
    # 118.1: and in winter snow lies on it. ponytail: always compiled in, arithmetic and one noise; behind a static
    # switch for the conifers if Jungle or Stelvio lose more than 0.3 ms
    noise = node(mat, unreal.MaterialExpressionNoise, -700, 2000, scale=0.01, levels=2, output_min=0.0, output_max=1.0, quality=1)
    link(node(mat, unreal.MaterialExpressionWorldPosition, -900, 2000), noise, "Position")
    cover = custom_node(mat, LEAF_SNOW, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "LeafSnow", -400, 1900,
                        Snow=node(mat, unreal.MaterialExpressionCollectionParameter, -700, 1800, parameter_name="Snow",
                                  collection=season_collection()),
                        Normal=node(mat, unreal.MaterialExpressionVertexNormalWS, -700, 1900), Noise=noise)
    snowy = op(mat, unreal.MaterialExpressionLinearInterpolate,
               op(mat, unreal.MaterialExpressionMultiply, tinted, factor, -250, -100),
               node(mat, unreal.MaterialExpressionConstant3Vector, -250, 50, constant=unreal.LinearColor(0.80, 0.86, 0.92, 1)), -100, -100)
    link(cover, snowy, "Alpha")
    mel.connect_material_property(snowy, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(alpha, "", MP.MP_OPACITY_MASK)
    mel.connect_material_property(texture(mat, "NormalTexture", "/Engine/EngineMaterials/FlatNormal", uv, -700, 600, "normal"), "", MP.MP_NORMAL)
    rough = texture(mat, "MetallicRoughnessTexture", WHITE_LINEAR, uv, -700, 900, "linear")
    mel.connect_material_property(rough, "G", MP.MP_ROUGHNESS)
    # Light shines through the leaves
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    sss = op(mat, unreal.MaterialExpressionMultiply, tinted, factor, -400, 1200)
    sss_dim = node(mat, unreal.MaterialExpressionMultiply, -250, 1200, const_b=0.5)
    link(sss, sss_dim, "A")
    bare = node(mat, unreal.MaterialExpressionOneMinus, -250, 1350)  # 118.1: no light comes through the snow
    link(cover, bare)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, sss_dim, bare, -100, 1200), "", MP.MP_SUBSURFACE_COLOR)
    wind = node(mat, unreal.MaterialExpressionCustom, -250, 1450, code=WIND,
                output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="Wind")
    _custom_inputs(wind, ("Local", "World", "Time", "Wind"))
    link(node(mat, unreal.MaterialExpressionLocalPosition, -550, 1450), wind, "Local")
    link(node(mat, unreal.MaterialExpressionWorldPosition, -550, 1550,
              world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS), wind, "World")
    link(node(mat, unreal.MaterialExpressionTime, -550, 1650), wind, "Time")
    link(scalar(mat, "Wind", 1.0, -550, 1750), wind, "Wind")
    mel.connect_material_property(wind, "", MP.MP_WORLD_POSITION_OFFSET)
    finish(mat)
    prop_ground_blend(mat)
    return mat


# 107.3: the grass ring around the camera (WLRoadMeadow.cpp). Opaque blades, the colour from the tint of the world's
# ground, darker at the foot. The offset sways them, lets them sink into the ground towards the edge of the ring, so that
# nothing pops up, and under the snow of the winter.
MEADOW_COLOR = """
float3 c = Ground * float3(0.225, 0.24, 0.095) * lerp(0.75, 1.25, Blade.y);
c = lerp(c, c * float3(1.2, 1.05, 0.95), step(0.8, Blade.y));
return c * lerp(0.45, 1.2, Blade.x);
"""
MEADOW_OFFSET = """
float gust = 0.5 + 0.5 * sin(dot(World.xy, float2(0.0032, 0.0021)) - Time * 1.3);
float tremble = sin(Time * 5.0 + dot(World.xy, float2(0.05, 0.037)));
float along = (7.0 * gust + 1.5 * tremble) * Blade.x * Blade.x;
float gone = saturate(max((distance(World.xy, Centre.xy) - 0.6 * RadiusCm) / (0.35 * RadiusCm), Snow));
return float3(along * 0.9, along * 0.43, -0.1 * along) * (1 - gone) - Up * gone * 1.1;
"""


def meadow_material():
    mat = new_material("M_Meadow")
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    mat.set_editor_property("tangent_space_normal", False)
    blade = mask(mat, node(mat, unreal.MaterialExpressionVertexColor, -900, 0), "rg", -700, 0)
    ground = node(mat, unreal.MaterialExpressionVectorParameter, -900, 200, parameter_name="Ground",
                  default_value=unreal.LinearColor(0.5, 0.64, 0.34, 1))
    color = node(mat, unreal.MaterialExpressionCustom, -500, 0, code=MEADOW_COLOR,
                 output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="MeadowColor")
    _custom_inputs(color, ("Blade", "Ground"))
    link(blade, color, "Blade")
    link(ground, color, "Ground")
    tinted = op(mat, unreal.MaterialExpressionMultiply, color, season_tint(mat, -500, 1000), -250, 0)
    mel.connect_material_property(tinted, "", MP.MP_BASE_COLOR)
    through = node(mat, unreal.MaterialExpressionMultiply, -100, 150, const_b=0.5)
    link(tinted, through, "A")
    mel.connect_material_property(through, "", MP.MP_SUBSURFACE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -250, 300, r=0.8), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -250, 380, r=0.2), "", MP.MP_SPECULAR)
    # World space: the engine does not turn this normal round on back faces, so both sides are lit from above
    mel.connect_material_property(node(mat, unreal.MaterialExpressionVertexNormalWS, -250, 450), "", MP.MP_NORMAL)
    offset = node(mat, unreal.MaterialExpressionCustom, -250, 700, code=MEADOW_OFFSET,
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="MeadowOffset")
    _custom_inputs(offset, ("Blade", "World", "Centre", "Time", "Up", "Snow", "RadiusCm"))
    link(blade, offset, "Blade")
    link(node(mat, unreal.MaterialExpressionWorldPosition, -700, 650,
              world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS), offset, "World")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -700, 750, parameter_name="Centre"), offset, "Centre")
    link(node(mat, unreal.MaterialExpressionTime, -700, 850), offset, "Time")
    # The way from the vertex to the foot in world units, with the size of the instance
    height = node(mat, unreal.MaterialExpressionMultiply, -900, 950)
    link(node(mat, unreal.MaterialExpressionLocalPosition, -1100, 950), height, "A")
    link(node(mat, unreal.MaterialExpressionConstant3Vector, -1100, 1050, constant=unreal.LinearColor(0, 0, 1, 0)), height, "B")
    world_up = node(mat, unreal.MaterialExpressionTransform, -700, 950,
                    transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                    transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    link(height, world_up)
    link(world_up, offset, "Up")
    link(node(mat, unreal.MaterialExpressionCollectionParameter, -700, 1150, parameter_name="Snow",
              collection=season_collection()), offset, "Snow")
    link(scalar(mat, "RadiusCm", 3200.0, -700, 1250), offset, "RadiusCm")
    mel.connect_material_property(offset, "", MP.MP_WORLD_POSITION_OFFSET)
    return finish(mat)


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
# 107.4: on the pine those slabs grew metres wide and stood on the far slopes of the Stelvio like pyramid rocks.
# EDGE_LIMIT keeps every edge of the tree under so many pixels (the landscapes' own default)
# 87.3: the quiver trees' crowns are thin succulent leaves; without it Nanite left the bare trunks standing
# 119: the leaves of the canopy tree and the island trees are single triangles too; a coarser Nanite level took them off the
# crowns. The canopy tree also stands in City, Villages and the orchards of the Stelvio
NEEDLE_TREES = ("fir_tree_01", "pine_tree_01", "fir_sapling", "pine_sapling_medium", "quiver_tree_01", "quiver_tree_02",
                "tree_small_02", "island_tree_01", "island_tree_02", "island_tree_03")
# 125.3: the island trees of Coast and Jungle too, their thin crowns looked bare from 60 m on. Drop them if the Jungle loses
# more than 0.3 fps
EDGE_LIMIT = {"pine_tree_01": 16.0, "island_tree_01": 16.0, "island_tree_02": 16.0, "island_tree_03": 16.0}


# 87.1: night glow of the city block windows on M_WindowGlow (a bulb glows 25), tinted by the grey glass texture.
# 113.1: 3 -> 5, because four in ten windows are dark now
WINDOW_GLOW = 5.0

# 113.1: the apartment kit has one orange plaster, so every house looked the same. Its walls are unwrapped at an even
# 3 m per repeat, so any tiling plaster fits: the nearly neutral painted_plaster_wall (mean linear 0.408, 0.367, 0.352)
# takes its place, tinted per block; the kit's relief and roughness stay. The numbers behind each are the mean in sRGB.
# The brick works keep their brick. Every copy of one block has the same colour
CITY_PLASTER = {
    "city_apartments_a_merged": (1.51, 1.49, 1.36),   # cream (206,195,184)
    "city_apartments_b_merged": (0.7, 0.89, 0.72),    # sage (146,155,138)
    "city_apartments_c_merged": (0.31, 0.44, 0.59),   # slate blue (100,112,126)
    "city_apartments_d_merged": (1.07, 1.2, 1.24),    # light grey (176,177,176)
    "city_apartments_e_merged": (0.75, 0.24, 0.175),  # brick red (150,84,70)
    "city_apartments_f_merged": (0.75, 0.24, 0.175),  # brick red
    "city_apartments_g_merged": (1.07, 1.2, 1.24),    # light grey
    "city_podium_a_merged": (0.25, 0.3, 0.4),         # 117.3 Neon: dark slate
    "city_podium_b_merged": (0.25, 0.3, 0.4),
}
# 113.3: the shops' windows are pictures as bright as the room behind them, the kit's panes a dark grey: less glow
SHOP_GLOW = 1.5
# 113.3: the roofing of the city blocks: grey concrete slabs with dark joints, a texture the project already has
CITY_ROOF = ("asphalt_02", (1.4, 1.4, 1.42))
# The kit's trim sheet: the cornice band in the same orange, the plinth grey. Frames, doors and crown have sheets of
# their own and stay as they are. This takes the orange out on every block: band stone grey (111,96,86), plinth slate
CITY_TRIM = (0.8, 1.1, 1.35)


def share_kit_textures():
    """113.1: every city block is imported with its own copy of the kit's textures (ten copies, 245 MB). Points the
    blocks' materials at the textures of the kit's own import and deletes the copies. import_assets.py imports a block
    afresh with its textures and this script runs after it, so the order stays as it was.
    The kits come first: share_textures.py (69.8) keeps the first copy by path, which may be the one in city_apartments_a,
    and that folder goes with every import. Afterwards the kits hold the only copy and share_textures.py has nothing to move."""
    blocks = {}
    for path in asset_list("/Game/PolyHaven/Models", "MaterialInstanceConstant"):
        if "/city_" in path or "_facade/Materials/" in path:
            blocks.setdefault(path.split("/Materials/")[0], []).append(path)
    copies = []
    for block, paths in sorted(blocks.items(), key=lambda item: "/city_" in item[0]):
        own = block + "/Textures"
        shared = True
        for path in paths:
            kit = path.rsplit("/", 1)[-1].split("_facade")[0] + "_facade"
            mic = unreal.load_asset(path)
            values = []
            # Not through the parameter names of the parent: the glass keeps normal and roughness its parent never reads
            for value in mic.get_editor_property("texture_parameter_values"):
                tex = value.get_editor_property("parameter_value")
                if tex is not None and "_merged/Textures/" in tex.get_path_name():  # not the shop atlas
                    to = "/Game/PolyHaven/Models/%s/Textures/%s" % (kit, tex.get_name())
                    if assets.does_asset_exist(to):
                        value.set_editor_property("parameter_value", unreal.load_asset(to))
                    else:
                        unreal.log_warning("WL city textures: %s missing, %s keeps its copies" % (to, block))
                        shared = False
                elif tex is None:
                    unreal.log_error("WL city textures: %s has lost %s, import the blocks again"
                                     % (path, value.get_editor_property("parameter_info").get_editor_property("name")))
                values.append(value)
            mic.set_editor_property("texture_parameter_values", values)
            mel.update_material_instance(mic)
            assets.save_asset(path, only_if_is_dirty=False)
        if shared and "/city_" in block and assets.does_directory_exist(own):
            copies.append(own)
    # Only now: after share_textures.py a block may use the textures in the folder of another block
    for own in copies:
        assets.delete_directory(own)
        unreal.log("WL city textures: %s deleted, the kit's are used" % own)


def setup_polyhaven_models(parent, foliage, lamp, window):
    """Reparent materials (two-sided; foliage masked, otherwise opaque) and enable Nanite."""
    count = 0
    for path in asset_list("/Game/PolyHaven/Models", "MaterialInstanceConstant"):
        mic = unreal.load_asset(path)
        is_foliage = any(key in path.rsplit("/", 1)[-1] for key in FOLIAGE)
        # 87.1: the window glass of the city blocks lights up at night like the old facade cubes did
        is_window = "/city_" in path and "_glass" in path.rsplit("/", 1)[-1]
        target = (window if is_window else lamp if "street_lamp_01_bulb" in path
                  else foliage if is_foliage else parent)
        mel.set_material_instance_parent(mic, target)
        folder = path.split("/Materials/")[0]
        block = folder.rsplit("/", 1)[-1].replace("_shops_merged", "_merged")  # 113.3: the version with shops looks alike
        slot = path.rsplit("/", 1)[-1]
        if slot.startswith("city_shop_"):  # 113.3: one atlas for all blocks, not imported with them
            if not unreal.EditorAssetLibrary.does_asset_exist("/Game/Ads/city_shops"):
                unreal.log_error("WL city shops need /Game/Ads/city_shops: run Scripts/make_shop_signs.py, then import_assets.py")
            lay_texture(mic, "/Game/Ads/city_shops")
        elif block in SNOW_CAPPED and not is_foliage:  # 118.1
            mel.set_material_instance_static_switch_parameter_value(mic, "SnowCap", True)
        elif slot == "city_roof":
            lay_texture(mic, ph(CITY_ROOF[0], "diff"))
            mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor", unreal.LinearColor(*CITY_ROOF[1], 1))
        if is_window:
            mel.set_material_instance_scalar_parameter_value(mic, "EmissiveGlow",
                                                             SHOP_GLOW if slot == "city_shop_glass" else WINDOW_GLOW)
            # 113.1: half the footprint for the window grid. 113.3: from the plan, awnings and fire escapes widen the bounds
            size = city_kit.BLOCKS[block[:-len("_merged")]]["size"]
            mel.set_material_instance_vector_parameter_value(mic, "Half", unreal.LinearColor(
                size[0] * city_kit.MODULE / 2, size[1] * city_kit.MODULE / 2, 0, 0))
        if block in CITY_PLASTER and path.endswith("_plaster"):  # 113.1
            mel.set_material_instance_texture_parameter_value(mic, "BaseColorTexture",
                                                              unreal.load_asset(ph("painted_plaster_wall", "diff")))
            mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor",
                                                             unreal.LinearColor(*CITY_PLASTER[block], 1))
        elif block in CITY_PLASTER and path.endswith("_trim_01"):
            mel.set_material_instance_vector_parameter_value(mic, "BaseColorFactor", unreal.LinearColor(*CITY_TRIM, 1))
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
        edge = next((v for k, v in EDGE_LIMIT.items() if "/%s/" % k in path), 0.0)
        if not nanite.enabled or nanite.shape_preservation != shape or nanite.max_edge_length_factor != edge:
            nanite.enabled = True
            nanite.shape_preservation = shape
            nanite.max_edge_length_factor = edge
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


def setup_fab_trees():
    """5b: the German Forest kit (Content/German_Forest — it must stay at /Game/German_Forest, its materials
    look up their textures there). The pack ships its meshes with empty material slots, so every slot named
    Trunk, Leaves, Grass, Rocks or Road gets the kit's own material; without it the trees draw in the engine
    default material. The tree meshes also get Nanite like the Poly Haven trees, with the area preservation the
    masked leaves need against the sky; grass tufts and the 14 x 7 m road plate are a few hundred vertices and
    gain nothing from it."""
    materials = {
        "Trunk": "/Game/German_Forest/Material/Material/M_Trunk",
        "Leaves": "/Game/German_Forest/Material/Material/M_Leaves",
        "Grass": "/Game/German_Forest/Material/Material/M_Grass",
        "Rocks": "/Game/German_Forest/Material/Material/M_Rocks",
        "Road": "/Game/German_Forest/Material/Material/M_Road",
    }
    loaded = {name: unreal.load_asset(path) for name, path in materials.items()}
    trees = 0
    for path in asset_list("/Game/German_Forest", "StaticMesh"):
        mesh = unreal.load_asset(path)
        if mesh is None:
            unreal.log_warning("WL fab tree not loadable: %s" % path)
            continue
        for index, slot in enumerate(mesh.static_materials):
            want = loaded.get(str(slot.material_slot_name))
            if want is not None and slot.material_interface != want:
                mesh.set_material(index, want)
                assets.save_asset(path, only_if_is_dirty=False)
        if "Tree" not in path:
            continue
        nanite = mesh.get_editor_property("nanite_settings")
        if not nanite.enabled or nanite.shape_preservation != unreal.NaniteShapePreservation.PRESERVE_AREA:
            nanite.enabled = True
            nanite.shape_preservation = unreal.NaniteShapePreservation.PRESERVE_AREA
            mesh.set_editor_property("nanite_settings", nanite)
            assets.save_asset(path, only_if_is_dirty=False)
        trees += 1
    unreal.log("WL fab trees %d" % trees)


# 113.1: tint per decal, the others stay white. The road damage shows tan sand (mean sRGB 125,105,84) and read as a
# brown stain; now worn asphalt (70,70,68), a shade lighter than the road around it. Holds in every world with decals
DECAL_TINT = {"road_damage_sfkmasg_2k_ue_mid": (0.3, 0.43, 0.66)}


def decal_materials():
    """M_Decal (94.2): one Megascans/Fab decal. Four texture parameters and one material instance per
    download, the names come from RawAssets/Fab/fab.json (Scripts/prepare_fab_assets.py)."""
    mat = new_material("M_Decal", fresh=True)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    # A decal material only compiles as translucent (or alpha composite / modulate); opaque falls back to the
    # default material and nothing is drawn
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    base = texture(mat, "BaseColorTexture", "/Engine/EngineResources/WhiteSquareTexture", None, -700, 0)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -700, 150, parameter_name="Tint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, base, tint, -450, 0), "", MP.MP_BASE_COLOR)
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
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*DECAL_TINT.get(decal, (1, 1, 1)), 1))
        assets.save_loaded_asset(mi)
        made += 1
    # 118.1 Ice: patches of trodden snow in the outline of the asphalt patch. Not named MI_Decal_*, so neither the
    # clean-up above nor DecalMaterials() in WLRoadLife.cpp takes it
    outline = "/Game/Fab/Decals/asphalt_patch_sdeleti_2k_ue_mid/asphalt_patch_sdeleti_2k_ue_mid_opacity"
    if assets.does_asset_exist(outline):
        path = "/Game/Materials/MI_SnowPatch"
        mi = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            "MI_SnowPatch", "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, mat)
        for param, tex in (("BaseColorTexture", ph("snow_010a", "diff")), ("NormalTexture", ph("snow_010a", "nor_gl")),
                           ("OpacityTexture", outline)):
            mel.set_material_instance_texture_parameter_value(mi, param, unreal.load_asset(tex))
        mel.set_material_instance_scalar_parameter_value(mi, "DecalOpacity", 0.85)
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*ICE_SNOW_TINT, 1))
        assets.save_loaded_asset(mi)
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
color_material("M_CarPaint", instance_roughness=0.3)  # 113.4: ReadyVehicles paints with 0.3 too
bike_material()
jersey_material()
rider_skin_material()
rider_hair_material()
# 121.2: the textures only the Villages use stay at 1K (package size)
for asset_id in ("farm_soil", "clay_plaster", "thatch_roof_angled"):
    for kind in ("diff", "nor_gl", "arm"):
        tex = unreal.load_asset(ph(asset_id, kind))
        if tex and tex.get_editor_property("max_texture_size") != 1024:
            tex.set_editor_property("max_texture_size", 1024)
            assets.save_loaded_asset(tex)
ground_material()
sign_material()
decal_materials()
# 91.1 fresh dark asphalt in patches over the worn grey one. asphalt_track's mean linear color is
# (0.016, 0.013, 0.012), asphalt_02's (0.105, 0.103, 0.091): the gain lifts it to ~65 % of asphalt_02 and takes out
# its red cast, so the patches read as a darker resurfaced stretch rather than holes or brown earth
surface_material("M_Road", "asphalt_02", 4.0, 0.42, blend=("asphalt_track", 5.3, (4.2, 5.2, 5.0)))
# 123.2: the road of the Desert: the same asphalt, and heat over it
surface_material("M_Road_Desert", "asphalt_02", 4.0, 0.42, blend=("asphalt_track", 5.3, (4.2, 5.2, 5.0)), mirage=True)
# 125.1: the same asphalt for the roads of the Coast, with edge lines, wheel tracks and the verge colour on the sides of the slab
surface_material("M_Road_Coast", "asphalt_02", 4.0, 0.42, blend=("asphalt_track", 5.3, (4.2, 5.2, 5.0)), lines=(7.0, COAST_VERGE))
# 119.2: the forest trails of the Jungle: two ruts in wet earth, leaf litter between and beside them
surface_material("M_Trail", "brown_mud_leaves_01", 2.5, (0.553, 0.571, 0.989), edge_fade=True,
                 trail=("forest_leaves_03", (0.48, 0.95, 1.6)))
# 23.9 soft ground over the road, one texture per kind; the zones live in WLSoftGround.h
_sand, _tint = desert_sand()  # 123.2
surface_material("M_Trail_Sand", _sand, 3.0, tuple(round(c * 0.94, 3) for c in _tint))
surface_material("M_Trail_Snow", "snow_010a", 4.0, (0.92, 0.88, 0.85))  # 118.1: a little darker than the verge, it is packed
surface_material("M_Trail_Grass", "leafy_grass", 2.0, 0.9)
# 105.10: the tracks of the sand island in the beach's own sand, a shade darker where the wheels pack it
_sand, _tint = coast_sand()
surface_material("M_Track_Sand_Coast", _sand, 2.0, tuple(round(c * 0.94, 3) for c in _tint))  # 105.11: packed, a shade darker than the beach
# 43.4 shoulder beside the asphalt, one texture per world (WLRoad.cpp picks it by map name). Tile size and tint
# follow the ground layer of that world (MI_Ground_*), snow_tile_m its STileM, so the two don't visibly differ in
# scale or color. The city's shoulder lies under its sidewalk and the station keeps the deck plating, so both
# stay with the plain color. The coast has no season: its ground turns sandy in winter, so the verge stays grass.
_sand, _tint = desert_sand()
surface_material("M_Shoulder_Sand", _sand, 4.0, _tint, season=True, snow_tile_m=4.0, edge_fade=True)  # Desert
# 118.1 Ice: the snow of its ground. No season: Ice always has winter, which would lay the grey snow_02 over it
surface_material("M_Shoulder_Snow", "snow_010a", 7.0, ICE_SNOW_TINT, edge_fade=True, spots=(0.88, 1.08))
# 118.2: the ploughed banks beside the road (make_ice_models.py)
surface_material("M_Snow_Bank", "snow_010a", 3.0, ICE_SNOW_TINT, triplanar=True, rvt=False)
surface_material("M_Shoulder_Grass", "leafy_grass", 4.0, (0.28, 0.51, 0.45), season=True, snow_tile_m=4.0, edge_fade=True)  # Villages
# Coast, 105.4: a green verge like the meadow beside it instead of the dry grass of the old steppe
surface_material("M_Shoulder_Coast", "leafy_grass", 4.0, (0.30, 0.50, 0.27), edge_fade=True)  # 105.11: follows the deeper ATint
# 107.2: gravel; the mossy_sandstone before is a brick wall
surface_material("M_Shoulder_Alps", "gravel_road", 3.0, (0.55, 0.95, 1.6), season=True, snow_tile_m=6.0, edge_fade=True)  # Alps; the tint takes the orange out
surface_material("M_Shoulder_Jungle", "forest_leaves_03", 2.5, (0.43, 0.86, 1.44), edge_fade=True)  # Jungle, 119.1: layer B of its ground, a shade darker; no snow there
# 71.1 Dolomites (122: grey pebbles, the tinted gravel_road read violet in the shade): gravel on the verge (not the mossy
# sandstone of the Alps), stone slabs for the pass squares, larch planks for the props. The planks keep their
# own unwrap: a wooden stack or a fence is unwrapped when it is built, and a projection from above would smear
# every vertical face
surface_material("M_Shoulder_Sella", "clean_pebbles", 2.0, (0.5, 0.6, 0.7), season=True, snow_tile_m=6.0, edge_fade=True)  # Sella
surface_material("M_Stone_Slabs", "cobblestone_pavement", 2.5, (0.85, 0.84, 0.82))                              # Pordoi, Gardena
# 121.4: streets and yards of the Villages: grey cobbles, trodden earth, gravel as on the Alps verge
surface_material("M_Village_Cobble", "cobblestone_floor_05", 2.0, (0.80, 0.97, 1.45), season=True, snow_tile_m=4.0)
surface_material("M_Village_Earth", "farm_soil", 4.0, (2.0, 2.8, 4.7), season=True, snow_tile_m=4.0)
surface_material("M_Village_Yard", "gravel_road", 3.0, (0.55, 0.95, 1.6), season=True, snow_tile_m=4.0, edge_fade=True)
# 113.2 City sidewalk: the slabs of the ground behind it (MI_Ground_City, 1 x 0.5 m), a shade lighter
surface_material("M_City_Slabs", "concrete_pavement", 3.0, (0.8, 0.97, 1.26), season=True, snow_tile_m=4.0, along_kerb=True)
surface_material("M_Wood_Larch", "brown_planks_04", None, (0.78, 0.62, 0.46), mesh_uv=True, rvt=False)
# 71.2 Dolomites: the stone walls of the roadside. Triplanar, because their faces stand vertical, where a
# projection from above would smear them. Ashlar for the retaining walls and the parapets, dry stone (mossy,
# greyer) for the low borders along the meadows
surface_material("M_Stone_Wall", "cobblestone_pavement", 1.6, (0.74, 0.71, 0.66), triplanar=True, rvt=False)
# 122: the pale rock of scree and boulders on the passes, about 0.24 linear; the grey of the photo averages 0.07
surface_material("M_Rock_Pale", "rocky_terrain_02", 3.0, (3.4, 3.35, 3.3), triplanar=True, rvt=False, grey=True)
surface_material("M_Stone_Wall_Dry", "mossy_sandstone", 1.3, (0.62, 0.63, 0.56), triplanar=True, rvt=False)
# 105.13: whitewashed parapet. mossy_sandstone averages linear (0.17, 0.13, 0.06), brown however it is tinted;
# white_stucco (about 0.67) with a neutral off-white tint reads as the limed low wall of a Mediterranean coast road
surface_material("M_Stone_Wall_Coast", "white_stucco", 2.0, (0.9, 0.89, 0.86), triplanar=True, rvt=False)
# 105.13: pale promenade paving on the Coast lido; M_Stone_Slabs (cobblestone, about 0.12) stays for the Dolomites
surface_material("M_Stone_Slabs_Coast", "seaworn_stone_tiles", 2.0, (1.25, 1.22, 1.2))
# 125.3: the paving of the towns, light grey (albedo about 0.42), its joints along the road
surface_material("M_Town_Paving_Coast", "seaworn_stone_tiles", 2.0, (1.7, 2.08, 2.75), along_kerb=True)
trail_ice_material()
road_paint_material()
track_material()
water_material()
lake_ice_material()
glacier_material()
ad_material()
placard_material()
pass_boards(race_board_material())  # 122
neon_material()
neon_sign_material()
neon_line_material()
facade_material()
waterfall_material()
water_mist_material()
rain_material()
aurora_material()
night_sky_material()
sand_drift_material()
creature_material()
particle_instances()
spectator_material()
person_cloth_material()
person_skin_material()
person_atlas_material()
person_atlas_material("M_PersonHair", hair=True)
gltf = gltf_material()
foliage = foliage_material()
meadow_material()
share_kit_textures()
bulb = lamp_material()
setup_polyhaven_models(gltf, foliage, bulb, lamp_material("M_WindowGlow", windows=True))
lamp_pane(bulb)
setup_fab_plants(foliage)
setup_fab_trees()
# 5b: the Fab palms of /Game/Palms (188 000 triangles for the cluster palm) as Nanite, like the Fab trees;
# the CC0 palms beside them are low-poly and lose nothing from it. 105.5: the same for the scans and palms of
# make_fab_models.py in /Game/Fab/Models (Megascans palms and marram grass at 17-19 000 triangles a clump)
# 113.4: the elevated railway too: 150 supports and spans of 3 000 and 5 500 triangles
for path in (asset_list("/Game/Palms", "StaticMesh") + asset_list("/Game/Fab/Models", "StaticMesh")
             + asset_list("/Game/City/Clutter", "StaticMesh")):
    mesh = unreal.load_asset(path)
    if mesh is None:
        continue
    nanite = mesh.get_editor_property("nanite_settings")
    if not nanite.enabled:
        nanite.enabled = True
        mesh.set_editor_property("nanite_settings", nanite)
        assets.save_asset(path, only_if_is_dirty=False)
house_materials(gltf, backdrop_material())
transit_materials(bulb)
village_materials()
coast_materials()
maize_nanite()
landmark_materials(bulb)
pass_house_materials(bulb)  # 122
ice_model_materials()
# 119.2: pyramid and stone bridges: the mossy sandstone without its ochre (mean 0.10, 0.10, 0.08), moss on all that lies flat
surface_material("M_Jungle_Stone", "mossy_sandstone", 2.2, (0.58, 0.78, 1.26), triplanar=True, rvt=False)
surface_material("M_Jungle_Moss", "brown_mud_leaves_01", 2.0, (0.258, 0.571, 0.565), triplanar=True, rvt=False)
jungle_materials(bulb)
# 123.2: sandstone of mesas, canyon and arch (lighter than one would pick: the rider mostly sees the shaded side), clay, salt
surface_material("M_Desert_Rock", "cliff_side", 22.0, (1.25, 1.6, 2.8), triplanar=True, rvt=False)
surface_material("M_Desert_Rock_Near", "cliff_side", 9.0, (1.25, 1.6, 2.8), triplanar=True, rvt=False)
surface_material("M_Desert_Clay", "painted_plaster_wall", 3.0, (0.62, 0.42, 0.29), triplanar=True, rvt=False)
surface_material("M_Salt_Pan", "mud_cracked_dry_03", 4.5, (1.0, 1.35, 2.0), season=True, snow_tile_m=4.0, disc_fade=True)
desert_materials(bulb)
unreal.WLPipeline.finish_all_compilation()  # Wait for mesh builds, otherwise the game rebuilds them on startup
unreal.log("WL materials done")
unreal.SystemLibrary.quit_editor()
