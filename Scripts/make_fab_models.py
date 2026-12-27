"""Converts the loose Fab scans of Docs/assets-quellen.md 5b into GLB with their materials baked in.

The packs ship OBJ/FBX beside loose 8K maps and no material an importer can use, so the materials are built
here and written into the GLB; import_assets.py then imports them from RawAssets/Models/Fab like the Poly
Haven models. Maps are scaled down to 4K on the way (the scans come as 8K, 46-59 MB each). Sizes are
normalised once and the lowest vertex moved to z = 0, so the scatter layers place them on the ground (a boat
instead carries its waterline at z 0, 105.8).

Usage (headless):
  blender -b --python Scripts/make_fab_models.py -- [--out RawAssets/Models/Fab] [--selftest]
"""
import argparse
import json
import os
import re
import shutil
import struct
import sys
import tempfile

import bpy

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.join(PROJECT, "RawAssets", "FabModels")
MAX_TEXTURE = 4096

# name, source, target size in metres (None keeps the scanned size), material rule, meshes to drop
#   ("all",  color, normal, roughness[, opacity])   one material for every mesh, opaque unless an opacity map is given
#   ("slots", {slot-substring: (color, normal, roughness, masked)})   per material slot name
#   ("objects", {object name: (color, normal, roughness, opacity)})   per object, for FBX without materials
#   ("keep",)   the FBX's own materials (105.8)
# options: yup (stand a Y-up model up), join (one mesh), flip (turn 180 degrees about Z), waterline (m above the
#   lowest point that ends up at z 0; also centres the footprint on the origin), texture (largest map size, default 4096)
# 105.5: the holiday coast. The Sketchfab palms (evolveduk, CC BY) are ASCII FBX from TreeIt, Y up, no materials;
# the Megascans scans (Fab Standard) come as FBX beside their 4K maps, at their real size
def coconut(tex):
    return ROOT + "/coconut_palm/textures/" + tex


def date(tex):
    return ROOT + "/date_palm/textures/" + tex


def mega(folder, stem, kind):
    return "%s/%s/%s_4K_%s.jpg" % (ROOT, folder, stem, kind)


def yacht(slot, kind):
    """The Omega's maps: textures/ spells the names with underscores, the roughness of most slots only exists
    beside the FBX with spaces."""
    for path in ("%s/yacht/textures/%s_%s.png" % (ROOT, slot.replace(" ", "_"), kind),
                 "%s/yacht/textures/%s_%s.png" % (ROOT, slot, kind),
                 "%s/yacht/source/inner/%s_%s.png" % (ROOT, slot, kind)):
        if os.path.exists(path):
            return path
    return None


def lighthouse(tex):
    return ROOT + "/lighthouse/textures/" + tex


def mega_job(name, folder, stem, var, opacity):
    """One variant of a Megascans plant or rock: its LOD0 with the shared 4K maps."""
    return (name, "%s/%s/%s_%s_LOD0.fbx" % (ROOT, folder, stem, var) if var else "%s/%s/%s.fbx" % (ROOT, folder, stem),
            # 125.3: the plants without their roughness map: it was exported with an empty G channel, so palm fronds and marram
            # were mirrors and took the blue of the sky. Fixed 0.75 instead (build_material)
            None, ("all", mega(folder, stem, "BaseColor"), mega(folder, stem, "Normal"), None if opacity else mega(folder, stem, "Roughness"),
                   mega(folder, stem, "Opacity") if opacity else None), ())


JOBS = [
    ("fab_cliff_rock", ROOT + "/cliff_rock/source/rock_field.obj", 40.0,
     ("all", ROOT + "/cliff_rock/textures/albedo1jpg.jpeg",
      ROOT + "/cliff_rock/textures/normal.jpeg", ROOT + "/cliff_rock/textures/roughness@channels=G.png"),
     ("FINALBASEMESH",)),
    ("fab_tree", ROOT + "/highpoly_tree/HighPoly Tree Model/Model/SM_HP_Tree.FBX", 12.0,
     ("slots", {"leaf": (ROOT + "/highpoly_tree/HighPoly Tree Model/Textures/T_HP_Tree_Leaf.PNG",
                         None, None, True),
                "trunk": (ROOT + "/highpoly_tree/HighPoly Tree Model/Textures/T_HP_Tree_Trunk.PNG",
                          ROOT + "/highpoly_tree/HighPoly Tree Model/Textures/T_HP_Tree_Trunk_normal.PNG",
                          None, False)}),
     ()),
    # Real heights: a coconut palm 14 m, a date palm 11 m (the models are 6.3 and 7.3 m)
    ("palm_coconut", ROOT + "/coconut_palm/source/inner/coconut palm/coconut palm.fbx", 14.0,
     ("objects", {"Tree_0": (coconut("palm02.png"), coconut("palm02_normal.png"), coconut("palm02_roughness.png"), None),
                  "Tree_1": (coconut("coconut_2.png"), coconut("coconut_2_normal.png"), coconut("coconut_2_roughness.png"), None),
                  "Tree_2": (coconut("coconut_palm_leaf.png"), coconut("coconut_palm_leaf_Normal.png"),
                             coconut("coconut_palm_leaf_Roughness.png"), coconut("coconut_palm_leaf_alpha.png")),
                  "Tree_3": (coconut("frond_stem.png"), coconut("frond_stem_Normal.png"), coconut("frond_stem_Roughness.png"), None),
                  "Tree_4": (coconut("palm_top.png"), coconut("palm_top_normal.png"), coconut("palm_top_roughness.png"), None)}),
     (), {"yup": True, "join": True}),
    ("palm_date", ROOT + "/date_palm/source/inner/date palm/date palm.fbx", 11.0,
     ("objects", {"Tree_0": (date("barkpalm.png"), date("barkpalm_normal.png"), date("barkpalm_roughness.png"), None),
                  "Tree_1": (date("date_palm_leaf.png"), date("date_palm_leaf_Normal.png"),
                             date("date_palm_leaf_Roughness.png"), date("date_palm_leaf_alpha.png")),
                  "Tree_2": (date("palm01.png"), date("palm01_normal.png"), date("palm01_roughness.png"), None),
                  "Tree_3": (date("frond_stem.png"), date("frond_stem_Normal.png"), date("frond_stem_Roughness.png"), None)}),
     (), {"yup": True, "join": True}),
    *[mega_job("tropical_palm_" + v[-1].lower(), "tropical_palm_rkqjj_raw", "Tropical_Palm_rkqjj_Raw", "rkqjj_" + v, True)
      for v in ("VarA", "VarB", "VarC")],
    *[mega_job("marram_grass_" + v[-1].lower(), "marram_grass_ujbifdsja_raw", "Marram_Grass_ujbifdsja_Raw",
               "ujbifdsja_" + v, True) for v in ("VarA", "VarB", "VarD", "VarE")],
    mega_job("thai_beach_rock", "thai_beach_rocks_ueopcguga_high", "Thai_Beach_Rocks_ueopcguga_High", None, False),
    # 105.8: the boats (Sketchfab, CC BY). The "Speedboat" (vrpspu) is a 16 m motor cruiser from 3ds Max in inches,
    # with a sky dome, a ground and a water plane and a naval ensign beside it: dropped; its own materials resolve
    # from source/inner. 14 m long, the waterline 1.2 m above the keel. The "Yacht" (MesXwi) is an Omega
    # dinghy, bow at -X: turned to +X like the harbour code expects, scaled so the mast stands 10 m above the water
    # (9.2 m long with the rudder)
    ("boat_motor", ROOT + "/speedboat/source/inner/\u043a\u0430\u0442\u0435\u044031.fbx", 14.0, ("keep",),
     ("=11", "=PLANE001", "=SPHERE001", "FLAG"), {"join": True, "waterline": 1.2, "texture": 1024}),
    ("boat_sail", ROOT + "/yacht/source/inner/omega.fbx", 10.8,
     ("slots", {k: (yacht(k, "BaseColor"), yacht(k, "Normal"), yacht(k, "Roughness"), False)
                for k in ("bottom boat", "top boat", "canvas", "steel ropes", "ropes and boyas", "steer and addons",
                          "wooden inside", "mat")}),
     (), {"join": True, "flip": True, "waterline": 0.75, "texture": 1024}),
    # 105.6: a real lighthouse for both capes (Faro and Capo Sud) (dylanheyes, CC BY): 12.3 m in metres, scaled to 20 m
    ("lighthouse", ROOT + "/lighthouse/source/inner/Lighthouse/Ligthouse.fbx", 20.0,
     ("slots", {"red": (lighthouse("RedWall.png"), lighthouse("WallNormal.png"), None, False),
                "white": (lighthouse("WhiteWall.jpeg"), lighthouse("WallNormal.png"), None, False),
                "door": (lighthouse("DoorTexture.jpeg"), lighthouse("DoorNormal.png"), None, False),
                "slate": (lighthouse("Metal.png"), lighthouse("MetalNormal.png"), None, False),
                "outside": (lighthouse("OutsideWindows.jpeg"), lighthouse("OutsideWindowsNormal.png"), None, False)}),
     (), {"join": True, "texture": 2048}),
]


def packed(path):
    """Load and pack a map. Blender cannot read names with @ or = (Fab ships "roughness@channels=G.png"),
    so such a file is copied to a sanitised name in the temp dir first; maps above 4K are scaled down."""
    if any(ch in os.path.basename(path) for ch in "@="):
        safe = os.path.join(tempfile.gettempdir(), re.sub(r"[^A-Za-z0-9_.-]", "_", os.path.basename(path)))
        shutil.copyfile(path, safe)
        path = safe
    image = bpy.data.images.load(path)
    if image.size[0] > MAX_TEXTURE:
        image.scale(MAX_TEXTURE, MAX_TEXTURE)
    image.pack()
    return image


def build_material(name, color, normal, roughness, masked, opacity=None):
    """Masked and two-sided for leaves (the exporter writes alphaMode MASK from the alpha input, which UE
    imports as masked foliage), opaque single-sided for everything else. 105.5: the mask comes from a separate
    opacity map when the pack ships one (Megascans, TreeIt), otherwise from the colour's alpha."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes.get("Principled BSDF")
    tex = nodes.new("ShaderNodeTexImage")
    tex.image = packed(color)
    links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    if masked:
        source = tex.outputs["Alpha"]
        if opacity:
            otex = nodes.new("ShaderNodeTexImage")
            otex.image = packed(opacity)
            source = otex.outputs["Color"]
        cut = nodes.new("ShaderNodeMath")
        cut.operation = "GREATER_THAN"
        cut.inputs[1].default_value = 0.5
        links.new(source, cut.inputs[0])
        links.new(cut.outputs["Value"], bsdf.inputs["Alpha"])
        mat.use_backface_culling = False
    else:
        mat.use_backface_culling = True
    if roughness:
        rtex = nodes.new("ShaderNodeTexImage")
        rtex.image = packed(roughness)
        links.new(rtex.outputs["Color"], bsdf.inputs["Roughness"])
    elif opacity:
        bsdf.inputs["Roughness"].default_value = 0.75
    if normal:
        ntex = nodes.new("ShaderNodeTexImage")
        ntex.image = packed(normal)
        nmap = nodes.new("ShaderNodeNormalMap")
        links.new(ntex.outputs["Color"], nmap.inputs["Color"])
        links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def convert(name, source, target, rule, drop, out_glb, options=None):
    global MAX_TEXTURE
    options = options or {}
    # 105.8: a boat seen from the road needs no 4K maps (the Omega's eight 4K sets made a 327 MB GLB)
    MAX_TEXTURE = options.get("texture", 4096)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    if source.lower().endswith(".obj"):
        bpy.ops.wm.obj_import(filepath=source)
    else:
        try:
            bpy.ops.import_scene.fbx(filepath=source)
        except RuntimeError:
            # 105.5: the Python importer refuses ASCII FBX (TreeIt exports); Blender's own importer reads it
            bpy.ops.wm.fbx_import(filepath=source)
    for ob in list(bpy.context.scene.objects):
        # "=NAME" drops exactly that object (the cruiser's water plane is "11", and "Object011" must stay)
        if ob.type == "MESH" and any(ob.name.upper() == d[1:] if d.startswith("=") else d in ob.name.upper()
                                     for d in drop):
            bpy.data.objects.remove(ob, do_unlink=True)
    meshes = [ob for ob in bpy.context.scene.objects if ob.type == "MESH"]
    if not meshes:
        raise RuntimeError("%s: no mesh left after the drop %s" % (name, drop))

    if options.get("yup"):
        # 105.5: TreeIt writes Y up and the ASCII importer keeps it; stand the model up about the world origin
        # (each object's own rotation would turn it about its own pivot and scatter the parts)
        import mathutils
        up = mathutils.Matrix.Rotation(1.5707963, 4, "X")
        for ob in [o for o in bpy.context.scene.objects if o.parent is None]:
            ob.matrix_world = up @ ob.matrix_world
        bpy.ops.object.select_all(action="SELECT")
        bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if options.get("join") or options.get("flip"):
        # 105.8: the cruiser's parts hang below a scaled root; free them before joining or turning
        bpy.ops.object.select_all(action="SELECT")
        bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        meshes = [ob for ob in bpy.context.scene.objects if ob.type == "MESH"]
    if options.get("flip"):
        import mathutils
        turn = mathutils.Matrix.Rotation(3.14159265, 4, "Z")
        for ob in meshes:
            ob.matrix_world = turn @ ob.matrix_world
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if rule[0] == "keep":
        # 105.8: the FBX's own materials, with their images resolved beside it, cut to the job's map size
        for image in bpy.data.images:
            if max(image.size) > MAX_TEXTURE:
                f = MAX_TEXTURE / max(image.size)
                image.scale(max(1, int(image.size[0] * f)), max(1, int(image.size[1] * f)))
    elif rule[0] == "all":
        opacity = rule[4] if len(rule) > 4 else None
        mat = build_material(name, rule[1], rule[2], rule[3], bool(opacity), opacity)
        for ob in meshes:
            ob.data.materials.clear()
            ob.data.materials.append(mat)
    elif rule[0] == "objects":
        for ob in meshes:
            maps = rule[1].get(ob.name)
            if maps is None:
                raise RuntimeError("%s: no maps for object %s" % (name, ob.name))
            mat = build_material("%s_%s" % (name, ob.name.lower()), maps[0], maps[1], maps[2], bool(maps[3]), maps[3])
            ob.data.materials.clear()
            ob.data.materials.append(mat)
    else:
        made = {}
        for ob in meshes:
            for index, slot in enumerate(ob.material_slots):
                key = next((k for k in rule[1] if k in slot.name.lower()), None)
                if key is None:
                    continue
                if key not in made:
                    made[key] = build_material("%s_%s" % (name, key), *rule[1][key][:3], masked=rule[1][key][3])
                slot.material = made[key]

    if len(meshes) > 1 and options.get("join"):
        # 105.5: one static mesh per model; the importer makes a mesh of every glTF node, and a scatter layer
        # places meshes, so a palm in five parts would stand as five unrelated pieces
        bpy.ops.object.select_all(action="DESELECT")
        for ob in meshes:
            ob.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.join()
        meshes = [meshes[0]]
        meshes[0].name = name
        meshes[0].data.name = name
    lo = [min((ob.matrix_world @ v.co)[i] for ob in meshes for v in ob.data.vertices) for i in range(3)]
    hi = [max((ob.matrix_world @ v.co)[i] for ob in meshes for v in ob.data.vertices) for i in range(3)]
    # The FBX importer already puts 0.01 on the objects, so the factor multiplies that scale instead of
    # replacing it (replacing it made the high-poly tree 1 179 m tall).
    factor = target / max(hi[i] - lo[i] for i in range(3)) if target else 1.0
    for ob in meshes:
        ob.scale = tuple(s * factor for s in ob.scale)
        ob.location = tuple(c * factor for c in ob.location)
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=True)
    low = min((ob.matrix_world @ v.co).z for ob in meshes for v in ob.data.vertices)
    # 105.8: a boat stands with its waterline at z 0 (the keel below), everything else on its lowest point; a
    # boat is also centred on its footprint, since the harbour and sea code place it by its origin
    mid = [0.0, 0.0]
    if "waterline" in options:
        mid = [(min((ob.matrix_world @ v.co)[i] for ob in meshes for v in ob.data.vertices)
                + max((ob.matrix_world @ v.co)[i] for ob in meshes for v in ob.data.vertices)) / 2 for i in range(2)]
    for ob in meshes:
        ob.location.x -= mid[0]
        ob.location.y -= mid[1]
        ob.location.z -= low + options.get("waterline", 0.0)
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=True)
    # 105.6: the lighthouse's lamp carries an FBX animation (its scale 0.46/0.009 keyed); after the join the
    # glTF exporter wrote that as the node transform and flattened the tower to a 19 cm disc. No animation,
    # and the lamps of the source scene go too
    for ob in list(bpy.context.scene.objects):
        if ob.type != "MESH":
            bpy.data.objects.remove(ob, do_unlink=True)
        else:
            ob.animation_data_clear()
    bpy.ops.export_scene.gltf(filepath=out_glb, export_format="GLB", export_animations=False)


def check_roughness(name, path):
    """125.3: the mean of the G channel (roughness) of every metallicRoughness map; 0 is a mirror."""
    with open(path, "rb") as f:
        data = f.read()
    size = struct.unpack_from("<I", data, 12)[0]
    doc, start = json.loads(data[20:20 + size]), 28 + size
    for mat in doc.get("materials", []):
        info = mat.get("pbrMetallicRoughness", {}).get("metallicRoughnessTexture")
        if not info:
            continue
        view = doc["bufferViews"][doc["images"][doc["textures"][info["index"]]["source"]]["bufferView"]]
        at = start + view.get("byteOffset", 0)
        temp = os.path.join(tempfile.mkdtemp(), "roughness.png")
        with open(temp, "wb") as f:
            f.write(data[at:at + view["byteLength"]])
        image = bpy.data.images.load(temp)
        image.colorspace_settings.name = "Non-Color"
        image.scale(64, 64)
        mean = 255.0 * sum(image.pixels[1::4]) / (64 * 64)
        assert mean > 40, "%s: %s has a mean roughness of %.0f of 255" % (name, mat["name"], mean)


def selftest(out):
    """Every converted GLB carries its maps — the tree once shipped without any texture."""
    for name, *_rest in JOBS:
        path = os.path.join(out, name + ".glb")
        if not os.path.exists(path):
            print("WL fab selftest: %s missing" % path)
            continue
        assert os.path.getsize(path) > 500000, path
        check_roughness(name, path)
    print("WL fab selftest ok")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(PROJECT, "RawAssets", "Models", "Fab"))
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--only", default="", help="comma list of job names to convert (default: all)")
    args = ap.parse_args(argv)
    os.makedirs(args.out, exist_ok=True)
    done = 0
    for name, source, target, rule, drop, *options in JOBS:
        if args.only and name not in args.only.split(","):
            continue
        if not os.path.exists(source):
            print("WL fab: %s missing (%s)" % (name, source))
            continue
        out = os.path.join(args.out, name + ".glb")
        convert(name, source, target, rule, drop, out, options[0] if options else None)
        print("WL fab: %s -> %s (%d kB)" % (name, out, os.path.getsize(out) // 1024))
        done += 1
    print("WL fab: %d scan(s)" % done)
    if args.selftest:
        selftest(args.out)


if __name__ == "__main__":
    main()
