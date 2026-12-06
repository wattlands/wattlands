"""Turns the vehicles of rgsdev's "Free Low Poly Vehicles Pack" (CC0, OpenGameArt, fetched by fetch_assets.py)
into one glTF/GLB per vehicle for the city traffic.

Each FBX holds a body and four wheels; they become one mesh (the wheels don't turn, cars pass at 32 km/h).
The pack is about 15 % too large (a sedan 5.2 m with mirrors), so everything is scaled by 0.85. The front is
turned to +X, the origin goes to the ground under the middle. Material slots get fixed names so the game can
set them by name: Paint (the body color, recolored per car), Trim, White, Window, Headlight, Taillight, Tire,
Rim, SirenBlue, SirenRed. In Unreal +X stays forward.

Usage (headless):
  blender -b --python Scripts/make_car_models.py -- --src "RawAssets/Vehicles/<pack folder>" \
      --out RawAssets/Models/Vehicles
Every vehicle is checked (longer than wide after the turn, all pack slots renamed); a failed check ends Blender
with an error, which stops build_all.sh before the import.
"""
import argparse
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

SCALE = 0.85
VEHICLES = ["Sedan", "Hatchback", "SUV", "Sports", "Pickup", "Muscle", "Taxi", "Police Sedan", "Van", "Bus"]
SLOTS = {"body black": "Trim", "body white": "White", "windows": "Window", "headlights": "Headlight",
         "rear lights": "Taillight", "tires": "Tire", "wheels": "Rim", "flashers siren blue": "SirenBlue",
         "flashers siren red": "SirenRed"}  # any other "body <color>" is the paint


def convert(src, name):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=os.path.join(src, name, name + ".fbx"))
    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    # Front by the wheels: from the rear axle to the front axle, turned onto +X
    front = [o.matrix_world.translation for o in meshes if "wheel front" in o.name]
    rear = [o.matrix_world.translation for o in meshes if "wheel rear" in o.name]
    assert front and rear, "no front/rear wheels in " + name
    ahead = sum(front, Vector()) / len(front) - sum(rear, Vector()) / len(rear)
    turn = Matrix.Rotation(-math.atan2(ahead.y, ahead.x), 4, "Z")
    for mat in list(bpy.data.materials):  # renaming reorders the ID list
        mat.name = SLOTS.get(mat.name, "Paint" if mat.name.startswith("body ") else mat.name)
    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    bpy.ops.object.join()
    car = bpy.context.view_layer.objects.active
    car.name = name
    car.data.transform(car.matrix_world)
    car.matrix_world = Matrix.Identity(4)
    car.data.transform(Matrix.Scale(SCALE, 4) @ turn)
    corners = [v.co for v in car.data.vertices]
    lo = Vector(tuple(min(c[i] for c in corners) for i in range(3)))
    hi = Vector(tuple(max(c[i] for c in corners) for i in range(3)))
    car.data.transform(Matrix.Translation(Vector(((lo.x + hi.x) * -0.5, (lo.y + hi.y) * -0.5, -lo.z))))
    for o in [o for o in bpy.data.objects if o != car]:
        bpy.data.objects.remove(o)
    return car, hi - lo


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--src", required=True)
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)
    os.makedirs(args.out, exist_ok=True)
    for name in VEHICLES:
        car, size = convert(args.src, name)
        slots = [s.material.name for s in car.material_slots]
        print("WL vehicle %-12s %.2f x %.2f x %.2f m, %d tris, slots %s"
              % (name, size.x, size.y, size.z, sum(len(p.vertices) - 2 for p in car.data.polygons), slots))
        # Longer than wide (front on X), every pack slot renamed (a second body color would be Paint.001)
        assert size.x > size.y > 1.5 and 1.3 < size.z < 4.0, size
        assert set(slots) <= set(SLOTS.values()) | {"Paint"}, slots
        assert ("Paint" in slots) == (name != "Police Sedan"), slots
        out = os.path.join(args.out, "vehicle_" + name.lower().replace(" ", "_") + ".glb")
        bpy.ops.export_scene.gltf(filepath=out, export_format="GLB", use_selection=False, export_apply=True)


main()
