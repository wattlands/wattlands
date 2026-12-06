"""Textures and materials of the Space Station world, a separate editor run after import_assets.py.

Kept out of setup_materials.py on purpose: that file holds parked rider-texture work.

- Textures from RawAssets/Space (drawn by make_space_textures.py) go to /Game/Space/Textures
- M_Deck: plating of deck, hull and parapets. Box projection from world position, so a 1 m cube
  stretched to a deck plate still shows square panels; TileM is the size of one texture tile in m.
- M_SpaceRoad (27.2): the road itself, perforated steel grating, same box projection at 8 m per tile.
- M_Sky: unlit star sky for the dome (Milky Way, nebulae, spiral galaxy, planet).
Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/setup_space.py -unattended -nullrhi
"""
import os

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, "RawAssets", "Space")
TEX = "/Game/Space/Textures"
# A redrawn texture keeps its asset name, so it is only reimported on request
FORCE = os.environ.get("WL_SPACE_REIMPORT") == "1"

registry = unreal.AssetRegistryHelpers.get_asset_registry()
mel = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
USAGES = (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,
          unreal.MaterialUsage.MATUSAGE_NANITE,
          unreal.MaterialUsage.MATUSAGE_SPLINE_MESH)

if os.path.isdir(RAW):
    # Per file, not per directory: a texture drawn after the first run would otherwise never be imported
    tasks = []
    for name in sorted(os.listdir(RAW)):
        if name.endswith(".png") and (FORCE or not assets.does_asset_exist(TEX + "/" + name[:-4])):
            task = unreal.AssetImportTask()
            task.filename = os.path.join(RAW, name)
            task.destination_path = TEX
            task.automated = True
            task.replace_existing = True
            task.save = True
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    unreal.log("WL imported %d space textures" % len(tasks))


def new_material(name):
    path = "/Game/Materials/" + name
    if assets.does_asset_exist(path):
        mat = unreal.load_asset(path)
        mel.delete_all_material_expressions(mat)
        return mat
    return tools.create_asset(name, "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())


def finish(mat):
    for usage in USAGES:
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


def op(mat, cls, a, b, x, y):
    n = node(mat, cls, x, y)
    link(a, n, "A")
    link(b, n, "B")
    return n


def scalar(mat, name, value, x, y):
    return node(mat, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def custom(mat, code, inputs, x, y, description):
    c = node(mat, unreal.MaterialExpressionCustom, x, y, code=code,
             output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT2, description=description)
    entries = []
    for name in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        entries.append(ci)
    c.set_editor_property("inputs", entries)
    return c


# Box projection: the dominant axis of the normal picks the plane, so vertical hull walls and the deck top
# both get square panels
BOX_UV = """
float3 p = WorldPos / 100.0;
float2 uv = abs(Normal.z) > 0.5 ? p.xy : (abs(Normal.x) > 0.5 ? p.yz : p.xz);
return uv / TileM;
"""


def deck_material():
    """Plating with panel seams and rivets (deck_panels.png, 8 x 8 panels per tile)."""
    mat = new_material("M_Deck")
    normal = node(mat, unreal.MaterialExpressionVertexNormalWS, -1200, 200)
    # World -> instance space divides by the instance scale; without it the normal of a 30 m plate points
    # sideways and the axis test would pick the wrong plane
    to_local = node(mat, unreal.MaterialExpressionTransform, -1000, 200,
                    transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                    transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    link(normal, to_local)
    unit = node(mat, unreal.MaterialExpressionNormalize, -850, 200)
    link(to_local, unit)

    uv = custom(mat, BOX_UV, ("WorldPos", "Normal", "TileM"), -650, 0, "DeckUV")
    link(node(mat, unreal.MaterialExpressionWorldPosition, -1000, 0), uv, "WorldPos")
    link(unit, uv, "Normal")
    link(scalar(mat, "TileM", 20.0, -1000, 400), uv, "TileM")  # 2.5 m panels at 8 panels per tile

    color = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -400, 0, parameter_name="Color",
                 texture=unreal.load_asset(TEX + "/deck_panels"),
                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
                 sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    link(uv, color, "UVs")
    tint = op(mat, unreal.MaterialExpressionMultiply, color,
              node(mat, unreal.MaterialExpressionVectorParameter, -400, 200, parameter_name="Tint",
                   default_value=unreal.LinearColor(1, 1, 1, 1)), -200, 50)
    mel.connect_material_property(tint, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.5, -400, 400), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(scalar(mat, "Metalness", 0.08, -400, 500), "", MP.MP_METALLIC)
    # Faint self-light so the hull does not vanish into black space on the shadow side
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color,
                                     scalar(mat, "AmbientGlow", 0.1, -400, 650), -200, 600), "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def road_material():
    """M_SpaceRoad (27.2): perforated steel grating instead of asphalt, so the lap on the station does not
    ride on a road surface from Earth. Box projection like the deck, 8 m per tile (2 m plates)."""
    mat = new_material("M_SpaceRoad")
    normal = node(mat, unreal.MaterialExpressionVertexNormalWS, -1200, 200)
    to_local = node(mat, unreal.MaterialExpressionTransform, -1000, 200,
                    transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                    transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    link(normal, to_local)
    unit = node(mat, unreal.MaterialExpressionNormalize, -850, 200)
    link(to_local, unit)
    uv = custom(mat, BOX_UV, ("WorldPos", "Normal", "TileM"), -650, 0, "RoadUV")
    link(node(mat, unreal.MaterialExpressionWorldPosition, -1000, 0), uv, "WorldPos")
    link(unit, uv, "Normal")
    link(scalar(mat, "TileM", 8.0, -1000, 400), uv, "TileM")
    color = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -400, 0, parameter_name="Color",
                 texture=unreal.load_asset(TEX + "/road_grating"),
                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
                 sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    link(uv, color, "UVs")
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color,
                                     node(mat, unreal.MaterialExpressionVectorParameter, -400, 200,
                                          parameter_name="Tint",
                                          default_value=unreal.LinearColor(1, 1, 1, 1)), -200, 50),
                                  "", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.34, -400, 400), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(scalar(mat, "Metalness", 0.25, -400, 500), "", MP.MP_METALLIC)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color,
                                     scalar(mat, "AmbientGlow", 0.06, -400, 650), -200, 600),
                                  "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def sky_material():
    """Unlit star sky for the dome (star_sky.png, equirectangular, the sphere's UVs already are)."""
    mat = new_material("M_Sky")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)  # the dome is seen from inside
    mat.set_editor_property("is_sky", True)  # the sky light's real time capture needs a sky material
    colour = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -600, 0, parameter_name="Color",
                  texture=unreal.load_asset(TEX + "/star_sky"),
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
                  sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    brightness = scalar(mat, "Brightness", 1.1, -600, 200)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, colour, brightness, -300, 50),
                                  "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def plasma_material():
    """Pulsing plasma core of the fusion reactors: unlit emissive, brightness follows Time."""
    mat = new_material("M_Plasma")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    pulse = node(mat, unreal.MaterialExpressionSine, -600, 200, period=1.5)
    link(node(mat, unreal.MaterialExpressionTime, -800, 200), pulse)
    # 0.6 + Pulse * sine: the core breathes but never goes dark
    level = op(mat, unreal.MaterialExpressionAdd,
               op(mat, unreal.MaterialExpressionMultiply, pulse, scalar(mat, "Pulse", 0.4, -800, 400), -400, 300),
               scalar(mat, "Base", 0.6, -400, 450), -200, 300)
    colour = node(mat, unreal.MaterialExpressionVectorParameter, -600, 0, parameter_name="Color",
                  default_value=unreal.LinearColor(0.25, 0.7, 1.0, 1.0))
    bright = op(mat, unreal.MaterialExpressionMultiply, colour, level, -100, 0)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, bright,
                                     scalar(mat, "Intensity", 5.0, -100, 200), 100, 100),
                                  "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def glass_material():
    """Translucent floor glass (26.2): the rider sees the star field through the deck."""
    mat = new_material("M_Glass")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)  # seen from above and from below
    colour = node(mat, unreal.MaterialExpressionVectorParameter, -600, 0, parameter_name="Color",
                  default_value=unreal.LinearColor(0.35, 0.6, 0.8, 1.0))
    tint = op(mat, unreal.MaterialExpressionMultiply, colour, scalar(mat, "Brightness", 0.8, -600, 200), -300, 50)
    mel.connect_material_property(tint, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "Opacity", 0.32, -300, 300), "", MP.MP_OPACITY)
    mel.connect_material_property(scalar(mat, "Roughness", 0.06, -300, 400), "", MP.MP_ROUGHNESS)
    # Self light, otherwise the panes vanish into black space on the shadow side
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, colour,
                                     scalar(mat, "Glow", 0.12, -300, 500), 0, 500), "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def hull_material():
    """Unlit hull of the ships on their orbits: in space the star only lights the side facing it, so a lit
    ship reads as a black blob. The kit's atlas straight to the screen keeps every ship visible."""
    mat = new_material("M_Hull")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    colour = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -600, 0, parameter_name="Color",
                  texture=unreal.load_asset("/Game/SpaceKit/Spaceship/Textures/base_color_texture"),
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
                  sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, colour,
                                     scalar(mat, "Brightness", 0.8, -600, 200), -300, 50),
                                  "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


deck_material()
road_material()
sky_material()
plasma_material()
glass_material()
hull_material()
unreal.log("WL space materials ready")
unreal.log("WL space done")  # 92.10: build_all.sh checks this marker
unreal.SystemLibrary.quit_editor()
