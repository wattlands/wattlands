"""Builds the smart trainer of the devices page — a direct-drive trainer that reads like a Wahoo Kickr Core
without carrying any brand mark: dark body, one big flywheel on the non-drive side, two legs with rubber feet and a
clamp that takes the bike's rear axle where the rear wheel would be.

The model is built from primitives in Blender (no pack, no licence attached) and written as GLB to
RawAssets/Models/Trainer, which import_assets.py imports into /Game/Trainer. Sizes are metres, the axle sits at
TRAINER_AXLE_HEIGHT so the bike's rear dropouts land on it.

Usage (headless):
  blender -b --python Scripts/make_trainer_model.py -- [--out RawAssets/Models/Trainer] [--selftest]
"""
import argparse
import os
import sys

import bpy

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = "smart_trainer"
AXLE_Z = 0.34          # rear axle height above the floor, metres


def box(name, size, location, material):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=location)  # a 1 m cube, so scale = size in metres
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = (size[0], size[1], size[2])
    obj.data.materials.append(material)
    return obj


def cylinder(name, radius, depth, location, rotation, material, vertices=48):
    bpy.ops.mesh.primitive_cylinder_add(radius=radius, depth=depth, location=location,
                                        rotation=rotation, vertices=vertices)
    obj = bpy.context.active_object
    obj.name = name
    obj.data.materials.append(material)
    return obj


def material(name, color, roughness, metallic):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    mat.use_backface_culling = True
    return mat


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    body = material("trainer_body", (0.045, 0.048, 0.052), 0.45, 0.55)
    dark = material("trainer_dark", (0.012, 0.013, 0.015), 0.35, 0.20)
    metal = material("trainer_metal", (0.55, 0.56, 0.58), 0.30, 0.95)
    rubber = material("trainer_rubber", (0.02, 0.02, 0.022), 0.85, 0.0)

    parts = [
        # base plate with two rubber feet, the whole thing 50 cm wide across the bike
        box("base", (0.30, 0.50, 0.04), (-0.10, 0.0, 0.03), body),
        box("foot_left", (0.12, 0.10, 0.05), (-0.10, -0.26, 0.025), rubber),
        box("foot_right", (0.12, 0.10, 0.05), (-0.10, 0.26, 0.025), rubber),
        # body behind the axle, its top reaching the clamp
        box("body", (0.26, 0.20, 0.22), (-0.10, 0.0, 0.20), body),
        # clamp that takes the rear axle at 34 cm
        box("clamp", (0.10, 0.12, 0.12), (0.0, 0.0, AXLE_Z - 0.07), metal),
        cylinder("axle_bolt", 0.012, 0.18, (0.0, 0.0, AXLE_Z), (1.5708, 0.0, 0.0), metal, 24),
        # flywheel on the non-drive side, 34 cm across, its face showing from the side. Lateral signs are
        # mirrored on the way into the game (the glTF import turns +y into -y), so the left side of the bike is +y here
        cylinder("flywheel", 0.17, 0.05, (-0.06, 0.14, 0.22), (1.5708, 0.0, 0.0), dark, 64),
        cylinder("flywheel_hub", 0.05, 0.07, (-0.06, 0.13, 0.22), (1.5708, 0.0, 0.0), metal, 32),
        # cassette on the drive side where the chain runs (the bike's right, -y after the mirror)
        cylinder("cassette", 0.055, 0.05, (-0.02, -0.10, AXLE_Z - 0.02), (1.5708, 0.0, 0.0), metal, 32),
        cylinder("freewheel", 0.035, 0.08, (-0.08, -0.08, AXLE_Z - 0.02), (1.5708, 0.0, 0.0), dark, 24),
    ]
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    trainer = bpy.context.active_object
    # The join keeps the per-part scales as the node's scale; baked into the mesh, the game places it at 1:1
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    trainer.name = NAME
    trainer.data.name = NAME
    return trainer


def selftest(out):
    path = os.path.join(out, NAME + ".glb")
    assert os.path.exists(path), path
    assert os.path.getsize(path) > 20000, path
    print("WL trainer selftest ok")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(PROJECT, "RawAssets", "Models", "Trainer"))
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv)
    os.makedirs(args.out, exist_ok=True)
    build()
    out = os.path.join(args.out, NAME + ".glb")
    bpy.ops.export_scene.gltf(filepath=out, export_format="GLB")
    print("WL trainer: %s (%d kB)" % (out, os.path.getsize(out) // 1024))
    if args.selftest:
        selftest(args.out)


if __name__ == "__main__":
    main()
