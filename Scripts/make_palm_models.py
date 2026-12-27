"""Builds the palms of the island coast.

Two sources: the CC0 pack "Free Palm Treez V3" (Nobiax, OpenGameArt) holds five OBJ files in centimetres (a
2.1 m young palm up to a 2.1 m three-trunk clump at ~2.4 m spread) with a 2 048 TGA map; and since 94.9 two
palms from Fab under CC BY ("Realistic Palm Model", "Livistona Chinensis") that come as FBX with loose
atlases. Both are written as GLB into RawAssets/Models/Palms, which import_assets.py imports into /Game/Palms
— the coast layer in build_maps.py takes every static mesh it finds there. The CC0 pack is downloaded by
fetch_assets.py (7z, unpacked with bsdtar), the Fab packs by hand into RawAssets/FabModels/; this script only
converts.

Usage (headless):
  blender -b --python Scripts/make_palm_models.py -- [--src RawAssets/Palms/pack] [--tex RawAssets/Palms/diffuse.png] [--out RawAssets/Models/Palms] [--selftest]
"""
import argparse
import os
import sys

import bpy

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PALMS = ["palm_straight", "palm_bend", "palm_dual", "palm_dual_bend", "palm_trio"]
CENTIMETRES = 0.01  # the pack is modelled in cm


def convert(src_obj, tex, out_glb):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.wm.obj_import(filepath=src_obj)
    mat = bpy.data.materials.new("palm")
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    bsdf = nodes.get("Principled BSDF")
    image = bpy.data.images.load(tex)
    image.pack()
    node = nodes.new("ShaderNodeTexImage")
    node.image = image
    mat.node_tree.links.new(bsdf.inputs["Base Color"], node.outputs["Color"])
    # The leaves are cut by the map's alpha (the map is brightened by fetch_assets.py); two-sided, or a frond
    # vanishes seen from behind. The exporter ignores blend_method and reads the graph, so the threshold sits
    # on the alpha input as GreaterThan 0.5 — that becomes alphaMode MASK, which UE imports as masked foliage
    mat.use_backface_culling = False
    mat.node_tree.links.new(node.outputs["Color"], bsdf.inputs["Base Color"])
    cut = nodes.new("ShaderNodeMath")
    cut.operation = "GREATER_THAN"
    cut.inputs[1].default_value = 0.5
    mat.node_tree.links.new(node.outputs["Alpha"], cut.inputs[0])
    mat.node_tree.links.new(cut.outputs["Value"], bsdf.inputs["Alpha"])
    for obj in bpy.context.selected_objects:
        obj.scale = (CENTIMETRES,) * 3
        obj.data.materials.clear()
        obj.data.materials.append(mat)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bpy.ops.export_scene.gltf(filepath=out_glb, export_format="GLB")


def selftest(out):
    """The converted GLBs exist and carry more than a bare mesh (the 1K texture alone is ~1 MB)."""
    missing = [n for n in PALMS if not os.path.exists(os.path.join(out, n + ".glb"))]
    assert not missing, missing
    small = [n for n in PALMS if os.path.getsize(os.path.join(out, n + ".glb")) < 200000]
    assert not small, small
    print("WL palms selftest ok")


# 5b: the two Fab palms (CC BY): "Realistic Palm Model" (Next Spring) and "Livistona Chinensis" (AllQuad).
# They come as FBX with the atlases loose beside them and no material the exporter can use, so the materials
# are built here and baked into the GLB. import_assets.py imports them into /Game/Palms like the CC0 palms,
# so the coast layer in build_maps.py picks them up without a change; they are scaled to the CC0 pack's 2.1 m
# because that layer multiplies by 1.8-3.4.
FAB_HEIGHT = 2.1
FAB_PALMS = [
    ("palm_fab_cluster", "RawAssets/FabModels/realistic_palm_model/Palm_4_1.fbx", (), {
        "Trunk_Atlas": ("Trunk_Atlas.png", None, "Trunk_Atlas_Normal.png", False),
        "Leaf_Atlas": ("Leaf_Atlas.tga", None, None, True),
    }),
    ("palm_fab_fan", "RawAssets/FabModels/fan_palm_livistona/source/LIVISTONA_CHINENSIS.fbx", ("PLANTER",), {
        "LIVISTONA_CHINENSIS_Mat": ("LIVISTONA_CHINENSIS_DIFFUSE_.jpeg",
                                    "LIVISTONA_CHINENSIS_ALPHA_.jpeg", None, True),
    }),
]


def packed(path):
    image = bpy.data.images.load(path)
    image.pack()
    return image


def fab_material(name, color, alpha, normal, masked):
    """Trunk opaque, leaves masked and two-sided (the exporter reads the graph and writes alphaMode MASK, which
    UE imports as masked foliage), so a frond neither vanishes seen from behind nor draws as a solid card."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    bsdf = nodes.get("Principled BSDF")
    tex = nodes.new("ShaderNodeTexImage")
    tex.image = packed(color)
    links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    if masked:
        source = tex.outputs["Alpha"]
        if alpha:
            atex = nodes.new("ShaderNodeTexImage")
            atex.image = packed(alpha)
            source = atex.outputs["Color"]
        cut = nodes.new("ShaderNodeMath")
        cut.operation = "GREATER_THAN"
        cut.inputs[1].default_value = 0.5
        links.new(source, cut.inputs[0])
        links.new(cut.outputs["Value"], bsdf.inputs["Alpha"])
        mat.use_backface_culling = False
    else:
        mat.use_backface_culling = True
    if normal:
        ntex = nodes.new("ShaderNodeTexImage")
        ntex.image = packed(normal)
        nmap = nodes.new("ShaderNodeNormalMap")
        links.new(ntex.outputs["Color"], nmap.inputs["Color"])
        links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def find_texture(folder, name):
    """Fab packs keep the atlases either beside the FBX or one level up in `textures/`."""
    for candidate in (os.path.join(folder, name), os.path.join(folder, "textures", name),
                      os.path.join(os.path.dirname(folder), "textures", name)):
        if os.path.exists(candidate):
            return candidate
    raise FileNotFoundError(name)


def convert_fab(name, src, drop, slots, out_glb):
    folder = os.path.dirname(src)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=src)
    for ob in list(bpy.context.scene.objects):
        if ob.type == "MESH" and any(d in ob.name.upper() for d in drop):
            bpy.data.objects.remove(ob, do_unlink=True)
    materials = {slot: fab_material("%s_%s" % (name, slot.lower()),
                                    find_texture(folder, paths[0]),
                                    find_texture(folder, paths[1]) if paths[1] else None,
                                    find_texture(folder, paths[2]) if paths[2] else None,
                                    paths[3])
                 for slot, paths in slots.items()}
    meshes = [ob for ob in bpy.context.scene.objects if ob.type == "MESH"]
    if not meshes:
        raise RuntimeError("%s: no mesh left after the drop %s" % (name, drop))
    for ob in meshes:
        for i, slot in enumerate(ob.material_slots):
            if slot.name in materials:
                slot.material = materials[slot.name]
    lo = min((ob.matrix_world @ v.co).z for ob in meshes for v in ob.data.vertices)
    hi = max((ob.matrix_world @ v.co).z for ob in meshes for v in ob.data.vertices)
    factor = FAB_HEIGHT / (hi - lo) if hi > lo else 1.0
    # The FBX importer already puts 0.01 on the objects (the packs are modelled in centimetres), so the factor
    # multiplies that scale instead of replacing it — replacing it made the cluster palm 210 m tall.
    for ob in meshes:
        ob.scale = tuple(s * factor for s in ob.scale)
        ob.location = tuple(c * factor for c in ob.location)
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=True)
    # Sit on the ground: the fan palm loses its planter, so its lowest vertex moves to z = 0 for the scatter
    low = min((ob.matrix_world @ v.co).z for ob in meshes for v in ob.data.vertices)
    for ob in meshes:
        ob.location.z -= low
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=True)
    bpy.ops.export_scene.gltf(filepath=out_glb, export_format="GLB")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default="RawAssets/Palms/pack")
    ap.add_argument("--tex", default="RawAssets/Palms/diffuse.png")
    ap.add_argument("--out", default="RawAssets/Models/Palms")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv)
    os.makedirs(args.out, exist_ok=True)
    if not os.path.exists(args.tex):
        print("WL palms: no %s, run Scripts/fetch_assets.py" % args.tex)
    else:
        for name in PALMS:
            src = os.path.join(args.src, name + ".obj")
            if not os.path.exists(src):
                print("WL palms: missing %s" % src)
                continue
            out = os.path.join(args.out, name + ".glb")
            convert(src, args.tex, out)
            print("WL palms: %s -> %s (%d kB)" % (name, out, os.path.getsize(out) // 1024))
    for name, src, drop, slots in FAB_PALMS:
        src = os.path.join(PROJECT, src)      # the Fab sources are project-relative, the call may come from anywhere
        if not os.path.exists(src):
            print("WL palms: no Fab palm %s (%s missing)" % (name, src))
            continue
        out = os.path.join(args.out, name + ".glb")
        convert_fab(name, src, drop, slots, out)
        print("WL palms: %s -> %s (%d kB)" % (name, out, os.path.getsize(out) // 1024))
    if args.selftest:
        selftest(args.out)


if __name__ == "__main__":
    main()
