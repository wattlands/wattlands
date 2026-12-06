"""Builds the station droid from Quaternius' "Animated Robot" (CC0): the pack ships the body as rigid parts
parented to bones (only the hands are skinned), which Unreal imports as loose static meshes beside a skeleton.
The script gives every rigid part a vertex group on its bone and an Armature modifier, joins all parts into one
skinned mesh and writes RobotJoined.glb for import_scifi_kit.py. The raw GLB is downloaded if missing.

Usage (headless, Blender 4+/5):
  blender -b --python-exit-code 1 --python Scripts/make_robot_model.py
"""
import os
import urllib.request

import bpy

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(PROJECT, "RawAssets", "Quaternius", "SciFiKit")
RAW = os.path.join(SRC, "Robot.glb")
OUT = os.path.join(SRC, "RobotJoined.glb")
URL = "https://static.poly.pizza/7d95dbce-8c73-489b-8298-f430b1f0dbdf.glb"  # poly.pizza "Animated Robot"


def fetch():
    if os.path.exists(RAW):
        return
    os.makedirs(SRC, exist_ok=True)
    req = urllib.request.Request(URL, headers={"User-Agent": "Wattlands-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=300) as response:
        data = response.read()
    with open(RAW + ".tmp", "wb") as target:
        target.write(data)
    os.replace(RAW + ".tmp", RAW)
    print("WL robot: downloaded %d bytes" % len(data))


def main():
    fetch()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=RAW)
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    parts = [o for o in bpy.data.objects if o.type == "MESH"]
    for o in parts:
        if o.parent == arm and o.parent_type == "BONE":
            group = o.vertex_groups.new(name=o.parent_bone)
            group.add(list(range(len(o.data.vertices))), 1.0, "REPLACE")
            o.modifiers.new(name="Armature", type="ARMATURE").object = arm
            # joining needs the parts in object space: keep the bone-parented placement as the transform
            matrix = o.matrix_world.copy()
            o.parent_type = "OBJECT"
            o.parent_bone = ""
            o.matrix_world = matrix
    bpy.ops.object.select_all(action="DESELECT")
    for o in parts:
        o.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    joined = bpy.context.view_layer.objects.active
    joined.name = "Robot"
    assert joined.modifiers and joined.modifiers[0].type == "ARMATURE", "the armature modifier was lost"
    bpy.ops.object.select_all(action="DESELECT")
    joined.select_set(True)
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.gltf(filepath=OUT, export_format="GLB", use_selection=True,
                              export_animations=True, export_skins=True)
    print("WL robot joined: %d vertices, %d groups -> %s" % (len(joined.data.vertices),
                                                             len(joined.vertex_groups), OUT))


main()
