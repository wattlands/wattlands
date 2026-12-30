"""Textures and materials of the Space Station world, a separate editor run after import_assets.py.

Kept out of setup_materials.py on purpose: that file holds parked rider-texture work.

- Textures from RawAssets/Space (drawn by make_space_textures.py) go to /Game/Space/Textures
- M_Deck: plating of deck, hull and parapets. Box projection from world position, so a 1 m cube
  stretched to a deck plate still shows square panels; TileM is the size of one texture tile in m.
- M_SpaceRoad (27.2): the road itself, perforated steel grating, same box projection at 8 m per tile.
- M_Sky: unlit star sky for the dome (Milky Way, nebulae, spiral galaxy; 124: stars and the planet from the shader).
- 124: M_StationHull (hull walls with lit windows), M_TubeGlass, M_Chevron, the collection MPC_Station that C++ writes
  every frame, and the station models of make_station_models.py in /Game/Space/Models.
WL_SPACE_REIMPORT=1 imports redrawn textures and rebuilt models again.
Invocation (headless):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/setup_space.py -unattended -RenderOffScreen
"""
import math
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
    for task in tasks:  # 106.26: a failed import raises nothing; the logged error fails the stage in build_all.sh
        if not task.imported_object_paths:
            unreal.log_error("WL import failed: %s" % task.filename)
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


FLOAT2 = unreal.CustomMaterialOutputType.CMOT_FLOAT2
FLOAT3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3


def custom(mat, code, out, x, y, description, **inputs):
    """A Custom expression with its named inputs connected."""
    c = node(mat, unreal.MaterialExpressionCustom, x, y, code=code, output_type=out, description=description)
    entries = []
    for name in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        entries.append(ci)
    c.set_editor_property("inputs", entries)
    for name, src in inputs.items():
        link(src, c, name)
    return c


def sample(mat, name, asset, uv, x, y, linear=False):
    t = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y, parameter_name=name,
             texture=unreal.load_asset(TEX + "/" + asset),
             sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS if linear else unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
             sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    link(uv, t, "UVs")
    return t


def vector(mat, name, value, x, y):
    return node(mat, unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name,
                default_value=unreal.LinearColor(*value, 1))


def direction(azimuth, elevation):
    """Unit vector from degrees."""
    a, e = math.radians(azimuth), math.radians(elevation)
    return math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e)


# 124: where the star stands at the station's fixed hour 10: the sun of the map (yaw 25) turned by -20 degrees,
# WLDayNight::Apply. C++ writes the real direction every frame
STAR = direction(185, 60)


def station_collection():
    """124: MPC_Station: Run (m), how far the light of the chevrons has run, and StarDir, towards the star."""
    path = "/Game/Materials/MPC_Station"
    if assets.does_asset_exist(path):
        return unreal.load_asset(path)
    mpc = tools.create_asset("MPC_Station", "/Game/Materials", unreal.MaterialParameterCollection,
                             unreal.MaterialParameterCollectionFactoryNew())
    run = unreal.CollectionScalarParameter()
    run.set_editor_property("parameter_name", "Run")
    run.set_editor_property("default_value", 0.0)
    star = unreal.CollectionVectorParameter()
    star.set_editor_property("parameter_name", "StarDir")
    star.set_editor_property("default_value", unreal.LinearColor(*STAR, 0))
    mpc.set_editor_property("scalar_parameters", [run])
    mpc.set_editor_property("vector_parameters", [star])
    assets.save_loaded_asset(mpc)
    return mpc


def collected(mat, name, x, y):
    return node(mat, unreal.MaterialExpressionCollectionParameter, x, y, parameter_name=name, collection=MPC)


# Box projection: the dominant axis of the normal picks the plane, so vertical hull walls and the deck top
# both get square panels. 124: the instance normal finds the top faces (a tilted plate keeps its top), but which
# side plane is meant follows from the world normal, as the uv is in world axes: walls along world Y were one
# stretched column of texels
BOX_UV = """
float3 p = WorldPos / 100.0;
float2 uv = abs(Normal.z) > 0.5 ? p.xy : (abs(WorldNormal.x) > abs(WorldNormal.y) ? p.yz : p.xz);
return uv / TileM;
"""
# 124: the slopes of deck_detail.png along the axes of BOX_UV
DECK_NORMAL = """
bool top = abs(Normal.z) > 0.5;
bool x_wall = abs(WorldNormal.x) > abs(WorldNormal.y);
float3 u = top || !x_wall ? float3(1, 0, 0) : float3(0, 1, 0);
float3 v = top ? float3(0, 1, 0) : float3(0, 0, 1);
float2 n = Detail.xy * 2.0 - 1.0;
return normalize(WorldNormal + (n.x * u + n.y * v) * Strength);
"""


def box_uv(mat, tile_m, description):
    """The uv node of BOX_UV with the two normals it needs: (uv, instance normal, world normal)."""
    world = node(mat, unreal.MaterialExpressionVertexNormalWS, -1200, 200)
    # World -> instance space divides by the instance scale; without it the normal of a 30 m plate points
    # sideways and the axis test would pick the wrong plane
    to_local = node(mat, unreal.MaterialExpressionTransform, -1000, 200,
                    transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                    transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    link(world, to_local)
    unit = node(mat, unreal.MaterialExpressionNormalize, -850, 200)
    link(to_local, unit)
    uv = custom(mat, BOX_UV, FLOAT2, -650, 0, description,
                WorldPos=node(mat, unreal.MaterialExpressionWorldPosition, -1000, 0), Normal=unit, WorldNormal=world,
                TileM=scalar(mat, "TileM", tile_m, -1000, 400))
    return uv, unit, world


def deck_material():
    """Plating with panel seams and rivets (deck_panels.png, 8 x 8 panels per tile). 124: relief and roughness from
    deck_detail.png, which is drawn from the same seams."""
    mat = new_material("M_Deck")
    mat.set_editor_property("tangent_space_normal", False)
    uv, unit, world = box_uv(mat, 20.0, "DeckUV")  # 2.5 m panels at 8 panels per tile
    color = sample(mat, "Color", "deck_panels", uv, -400, 0)
    detail = sample(mat, "Detail", "deck_detail", uv, -400, 800, linear=True)
    mel.connect_material_property(custom(mat, DECK_NORMAL, FLOAT3, -100, 800, "DeckNormal", Normal=unit, WorldNormal=world,
                                         Detail=detail, Strength=scalar(mat, "NormalStrength", 1.0, -400, 1000)),
                                  "", MP.MP_NORMAL)
    tint = op(mat, unreal.MaterialExpressionMultiply, color,
              node(mat, unreal.MaterialExpressionVectorParameter, -400, 200, parameter_name="Tint",
                   default_value=unreal.LinearColor(1, 1, 1, 1)), -200, 50)
    mel.connect_material_property(tint, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(detail, "B", MP.MP_ROUGHNESS)
    mel.connect_material_property(scalar(mat, "Metalness", 0.35, -400, 500), "", MP.MP_METALLIC)
    # Faint self-light so the hull does not vanish into black space on the shadow side
    mel.connect_material_property(op(mat, unreal.MaterialExpressionMultiply, color,
                                     scalar(mat, "AmbientGlow", 0.1, -400, 650), -200, 600), "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def road_material():
    """M_SpaceRoad (27.2): perforated steel grating instead of asphalt, so the lap on the station does not
    ride on a road surface from Earth. Box projection like the deck, 8 m per tile (2 m plates)."""
    mat = new_material("M_SpaceRoad")
    uv, _, _ = box_uv(mat, 8.0, "RoadUV")
    color = sample(mat, "Color", "road_grating", uv, -400, 0)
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


# 124: the whole sky from the view direction, with the layout of make_space_textures.sky_directions: the sphere's own UVs
# were mirrored and had a seam. Stars are drawn here, sharp at any resolution. The planet: seen from the station it is a
# disc of PlanetRadiusDeg around PlanetDir; r is 0 in its middle and 1 at the limb, N the surface normal there. Its pole
# lies level (the rider hangs over the 23rd parallel) and it turns once an hour.
SKY = """
struct Sky
{
    uint3 Hash(uint3 v)
    {
        v = v * 1664525u + 1013904223u;
        v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
        v ^= v >> 16u;
        v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
        return v;
    }
    // One star at most per cell of a cube face, its centre away from the cell edges, so no neighbour has to be asked
    float3 Stars(float3 D, float Cells, float Density, float Mag, float Px)
    {
        float3 a = abs(D);
        uint face = a.x > a.y && a.x > a.z ? (D.x > 0 ? 0u : 1u) : (a.y > a.z ? (D.y > 0 ? 2u : 3u) : (D.z > 0 ? 4u : 5u));
        float2 uv = face < 2u ? D.yz / a.x : (face < 4u ? D.xz / a.y : D.xy / a.z);
        float2 p = (uv * 0.5 + 0.5) * Cells;
        uint3 raw = Hash(uint3((uint2)p, face + (uint)Cells * 8u));
        float3 h = (raw & 0xffffu) / 65535.0;
        float d = length(frac(p) - lerp(0.2, 0.8, h.xy)) * 2.0 / Cells;
        float r = max(0.0007, 0.75 * Px);
        float bright = h.z < Density ? 0.12 + 0.88 * pow(1.0 - h.z / Density, 3.0) : 0.0;
        float warm = ((raw.x >> 16u) & 0xffu) / 255.0;
        // A star that spreads over a wide pixel gets fainter: keeps the small cube of the sky light calm
        return lerp(float3(0.85, 0.95, 1.15), float3(1.05, 1.0, 0.98), warm)
            * Mag * bright * (1.0 - smoothstep(0.0, r, d)) * min(1.0, 4.0 * 0.0007 * 0.0007 / (r * r));
    }
} sky;
float3 D = -normalize(View);
float px = length(fwidth(D));
float3 C = normalize(PlanetDir);
float A = radians(PlanetRadiusDeg);
float c = clamp(dot(D, C), -1.0, 1.0);
float th = acos(c);
float edge = max(fwidth(th), 1e-4);
float inside = saturate(0.5 - (th - A) / edge);
float3 T = normalize(D - C * c + 1e-5);
float r = saturate(sin(min(th, 1.5708)) / sin(A));
float3 N = r * T - sqrt(saturate(1.0 - r * r)) * C;
float light = saturate(dot(N, normalize(StarDir.xyz)) * 1.2 + 0.08);

float3 color = 0.0;
if (inside < 1.0)
{
    float2 uv = float2(frac(atan2(D.y, D.x) / 6.2831853), acos(clamp(D.z, -1.0, 1.0)) / 3.14159265);
    float3 deep = Milky.SampleLevel(MilkySampler, uv, 0).rgb;
    color = deep * Brightness + sky.Stars(D, 70.0, 0.20, 1.6, px)
        + sky.Stars(D, 190.0, 0.35 * (0.5 + 1.5 * dot(deep, 0.333)), 0.35, px);
    color += float3(0.12, 0.5, 0.75) * exp(-max(th - A, 0.0) / 0.02) * light * 0.5; // air above the limb
}
if (inside > 0.0)
{
    float3 pole = normalize(cross(C, float3(0, 0, 1)));
    pole = normalize(0.9205 * pole - 0.3907 * C);
    float3 x = normalize(-C - pole * dot(-C, pole));
    float3 y = cross(x, pole); // this way round in the left-handed axes of Unreal, or the Earth is its mirror image
    float2 uv = float2(frac((atan2(dot(N, y), dot(N, x)) + Time * 0.0017) / 6.2831853), acos(clamp(dot(N, pole), -1.0, 1.0)) / 3.14159265);
    float3 day = Planet.SampleLevel(PlanetSampler, uv, pow(r, 8.0) * 3.0).rgb;
    float3 ground = day * light * 0.45 + float3(0.15, 0.55, 0.8) * pow(r, 10.0) * light * 0.6;
    color = lerp(color, ground, inside);
}
return color;
"""


def sky_material():
    """Unlit star sky for the dome: star_sky.png behind, stars, and the planet the station hangs above (124)."""
    mat = new_material("M_Sky")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)  # the dome is seen from inside
    mat.set_editor_property("is_sky", True)  # the sky light's real time capture needs a sky material

    def picture(name, asset, y):
        return node(mat, unreal.MaterialExpressionTextureObjectParameter, -700, y, parameter_name=name,
                    texture=unreal.load_asset(TEX + "/" + asset), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    # The limb rises 6 degrees over the horizon at azimuth -85, straight ahead of the rider at km 5.1 to 5.9
    colour = custom(mat, SKY, FLOAT3, -300, 0, "StationSky",
                    View=node(mat, unreal.MaterialExpressionCameraVectorWS, -700, -100),
                    Milky=picture("Color", "star_sky", 0), Planet=picture("Planet", "planet_day", 200),
                    Brightness=scalar(mat, "Brightness", 1.1, -700, 400),
                    PlanetDir=vector(mat, "PlanetDir", direction(-85, -69), -700, 500),
                    PlanetRadiusDeg=scalar(mat, "PlanetRadiusDeg", 75.0, -700, 700),
                    StarDir=collected(mat, "StarDir", -700, 800),
                    Time=node(mat, unreal.MaterialExpressionTime, -700, 900))
    mel.connect_material_property(colour, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


# 124: a hull wall, 88 x 22 m per tile. AlongM runs on from piece to piece (custom data 0, the place on the lap in m); the
# length of an instance is the length of its axes in the world, so cubes stretched to walls and models in real size
# both come out in metres. RoundM > 0: a cylinder of that circumference, along its own UVs.
HULL_UV = """
bool cap = abs(Normal.z) > 0.5;
bool end = !cap && abs(Normal.x) > 0.5;
float along = (end ? Local.y * length(AxisY) : Local.x * length(AxisX)) / 100.0;
float down = cap ? Local.y * length(AxisY) / 100.0 : -World.z / 100.0 - 0.22;
return float2(RoundM > 0.0 ? UV0.x * RoundM : AlongM + along, down) / float2(88.0, 22.0);
"""
# 45 % of the windows are dark; the rest 70 % cool white, 30 % cyan. By window and tile, so the 88 m do not repeat
HULL_LIGHT = """
float2 tile = floor(UV);
float2 cell = float2(floor(frac(UV.x) * 29.0), frac(UV.y) > 0.45 ? 1.0 : 0.0);
float h = frac(sin(dot(float4(cell, tile), float4(12.9898, 78.233, 37.719, 9.151))) * 43758.5453);
float3 lamp = h < 0.45 ? float3(0, 0, 0) : (frac(h * 57.3) < 0.7 ? float3(0.75, 0.88, 1.0) : float3(0.2, 0.75, 1.0));
return lamp * (0.6 + 0.4 * frac(h * 91.7)) * Pane * Glow * (abs(Normal.z) > 0.5 ? 0.0 : 1.0);
"""


def station_hull_material():
    """124: M_StationHull, the outside of the station: panels, pipes and single lit windows (hull_wall.png)."""
    mat = new_material("M_StationHull")
    world = node(mat, unreal.MaterialExpressionVertexNormalWS, -1300, 200)
    to_local = node(mat, unreal.MaterialExpressionTransform, -1100, 200,
                    transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                    transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    link(world, to_local)
    unit = node(mat, unreal.MaterialExpressionNormalize, -950, 200)
    link(to_local, unit)

    def axis(x, y, at):
        n = node(mat, unreal.MaterialExpressionTransform, -1100, at,
                 transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                 transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        link(node(mat, unreal.MaterialExpressionConstant3Vector, -1300, at, constant=unreal.LinearColor(x, y, 0, 0)), n)
        return n

    uv = custom(mat, HULL_UV, FLOAT2, -750, 0, "HullUV", Normal=unit,
                Local=node(mat, unreal.MaterialExpressionLocalPosition, -1100, 0), AxisX=axis(1, 0, 350), AxisY=axis(0, 1, 500),
                World=node(mat, unreal.MaterialExpressionWorldPosition, -1100, 100),
                UV0=node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 650),
                RoundM=scalar(mat, "RoundM", 0.0, -1100, 750),
                AlongM=node(mat, unreal.MaterialExpressionPerInstanceCustomData, -1100, 850, data_index=0, const_default_value=0.0))
    wall = sample(mat, "Color", "hull_wall", uv, -500, 0)
    pane = node(mat, unreal.MaterialExpressionOneMinus, -300, 150)
    link(wall, pane, "", "A")
    light = custom(mat, HULL_LIGHT, FLOAT3, -100, 200, "HullLight", UV=uv, Normal=unit, Pane=pane,
                   Glow=scalar(mat, "Glow", 4.0, -300, 300))
    mel.connect_material_property(wall, "RGB", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.55, -300, 400), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(scalar(mat, "Metalness", 0.25, -300, 500), "", MP.MP_METALLIC)
    # Faint self-light like M_Deck: the shadow side does not vanish into black space
    own = node(mat, unreal.MaterialExpressionMultiply, -100, 400)
    link(wall, own, "A", "RGB")
    link(scalar(mat, "AmbientGlow", 0.1, -300, 600), own, "B")
    mel.connect_material_property(op(mat, unreal.MaterialExpressionAdd, light, own, 100, 300), "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


def tube_glass_material():
    """124: the glass tube of the second dive: unlit, one side only, so a camera outside looks through it."""
    mat = new_material("M_TubeGlass")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", False)
    rim = node(mat, unreal.MaterialExpressionFresnel, -600, 200, exponent=3.0, base_reflect_fraction=0.0)
    opacity = op(mat, unreal.MaterialExpressionAdd, scalar(mat, "Clear", 0.03, -400, 100),
                 op(mat, unreal.MaterialExpressionMultiply, rim, scalar(mat, "Rim", 0.22, -600, 350), -400, 250), -200, 200)
    mel.connect_material_property(vector(mat, "Color", (0.35, 0.65, 0.8), -400, -100), "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(opacity, "", MP.MP_OPACITY)
    return finish(mat)


def chevron_material():
    """124: arrows on the road before a dive; the light runs ahead at the rider's own speed (Run in MPC_Station)."""
    mat = new_material("M_Chevron")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    lit = custom(mat, "return Colour * (0.15 + 5.0 * pow(1.0 - frac((AlongM - Run) / 40.0), 4.0));", FLOAT3, -200, 0, "Chevron",
                 AlongM=node(mat, unreal.MaterialExpressionPerInstanceCustomData, -500, 0, data_index=0, const_default_value=0.0),
                 Run=collected(mat, "Run", -500, 150), Colour=vector(mat, "Color", (0.1, 0.75, 1.0), -500, 300))
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
    return finish(mat)


# 124: bright in the middle of the face, dark blue to its edge, with bands that wander down it
PLASMA = """
float x = abs(2.0 * UV.x - 1.0);
float core = pow(1.0 - x, 1.6);
float bands = 0.65 + 0.35 * sin(UV.y * 14.0 - Time * 5.0 + 3.0 * sin(UV.x * 6.0 + Time));
float rim = 1.0 - smoothstep(0.75, 1.0, x);
float level = Base + Pulse * sin(Time * 4.18879);
return lerp(float3(0.03, 0.12, 0.9), float3(0.75, 0.93, 1.0), core) * rim * bands * level * Intensity;
"""


def plasma_material():
    """Pulsing plasma core of the fusion reactors: unlit emissive, brightness follows Time."""
    mat = new_material("M_Plasma")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    # Base + Pulse * sine: the core breathes but never goes dark
    lit = custom(mat, PLASMA, FLOAT3, -200, 0, "Plasma", UV=node(mat, unreal.MaterialExpressionTextureCoordinate, -500, 0),
                 Time=node(mat, unreal.MaterialExpressionTime, -500, 100), Base=scalar(mat, "Base", 0.6, -500, 200),
                 Pulse=scalar(mat, "Pulse", 0.4, -500, 300), Intensity=scalar(mat, "Intensity", 6.0, -500, 400))
    mel.connect_material_property(lit, "", MP.MP_EMISSIVE_COLOR)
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


def dark_material():
    """124: tyres, cab windows and engine bells of the station models."""
    mat = new_material("M_StationDark")
    mel.connect_material_property(vector(mat, "Color", (0.012, 0.014, 0.018), -300, 0), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(scalar(mat, "Roughness", 0.3, -300, 200), "", MP.MP_ROUGHNESS)
    return finish(mat)


# 124: slots of make_station_models.py
MODEL_SLOTS = {"WL_deck": "M_Deck", "WL_hull": "M_StationHull", "WL_neon": "M_Neon", "WL_tubeglass": "M_TubeGlass",
               "WL_dark": "M_StationDark"}


def station_models():
    """124: imports RawAssets/Models/Station into /Game/Space/Models and dresses the slots."""
    folder = os.path.join(ROOT, "RawAssets", "Models", "Station")
    names = sorted(n[:-4] for n in os.listdir(folder) if n.endswith(".glb")) if os.path.isdir(folder) else []
    if not names:
        unreal.log_warning("WL station models missing: run Scripts/make_station_models.py")
    count = 0
    for name in names:
        target = "/Game/Space/Models/" + name
        if FORCE and assets.does_directory_exist(target):
            assets.delete_directory(target)
        path = "%s/StaticMeshes/%s" % (target, name)
        if not assets.does_asset_exist(path):
            task = unreal.AssetImportTask()
            task.filename = os.path.join(folder, name + ".glb")
            task.destination_path = "/Game/Space/Models"
            task.automated = True
            task.replace_existing = True
            task.save = True
            tools.import_asset_tasks([task])
        mesh = unreal.load_asset(path)
        if not mesh:
            unreal.log_error("WL import failed: %s" % path)
            continue
        for index, slot in enumerate(mesh.static_materials):
            wanted = MODEL_SLOTS.get(str(slot.material_slot_name))
            if wanted:
                mesh.set_material(index, unreal.load_asset("/Game/Materials/" + wanted))
            else:
                unreal.log_warning("WL station model %s: slot %s has no material" % (name, slot.material_slot_name))
        # Small meshes, and Nanite cannot draw the translucent glass
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.set_editor_property("enabled", False)
        mesh.set_editor_property("nanite_settings", nanite)
        assets.save_loaded_asset(mesh)
        count += 1
    unreal.log("WL station models %d" % count)


def texture_settings():
    """124: the relief is data, not colour; the sky is sampled at a fixed mip and must not stream."""
    detail = unreal.load_asset(TEX + "/deck_detail")
    if detail.get_editor_property("srgb"):
        detail.set_editor_property("srgb", False)
        detail.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        assets.save_loaded_asset(detail)
    for name in ("star_sky", "planet_day"):
        picture = unreal.load_asset(TEX + "/" + name)
        if not picture.get_editor_property("never_stream"):
            picture.set_editor_property("never_stream", True)
            assets.save_loaded_asset(picture)


texture_settings()
MPC = station_collection()
station_hull_material()
tube_glass_material()
chevron_material()
dark_material()
deck_material()
road_material()
sky_material()
plasma_material()
glass_material()
hull_material()
station_models()
unreal.log("WL space materials ready")
unreal.log("WL space done")  # 92.10: build_all.sh checks this marker
unreal.SystemLibrary.quit_editor()
