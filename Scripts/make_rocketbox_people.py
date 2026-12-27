"""Turns Microsoft Rocketbox avatars (MIT licence, github.com/microsoft/Microsoft-Rocketbox) into street figures for
the crowd, with the same file set make_people_models.py writes for its own two figures:
people_<name>_<pose>_<lod>.glb (six baked poses, near and far) and people_<name>_anim.glb (rig and loops).

As in make_sketchfab_people.py no foreign skeleton is animated: the avatar is posed into the rest posture of the base
mesh the street figures' rig was built for, the rig is built on its joints and the skin weights are renamed onto the
rig's bones. Unlike the Sketchfab packs the avatars have real hands: their finger bones become the rig's, so curl()
and the grips close them. The library exports one detail level only, so the baked levels are decimated from it.
Material slots, at most three per figure, on the textures in <out>/Textures:
  Atlas_<texture>  opaque part (body, head); the normal map lies beside it as <texture>_N
  Hair_<texture>   alpha-cut hair cards and lashes, each card present once per side; no normal map

Usage (headless, from the project folder):
  blender -b --python-exit-code 1 --python Scripts/make_rocketbox_people.py -- [--src RawAssets/Rocketbox]
      [--out RawAssets/Models/People] [--only NAME]... [--render DIR] [--render-only]
Missing avatars are downloaded (15 MB per texture, shrunk to PNG/JPG at once); exit code 3 = only a download failed.
--render writes preview sheets from the exported GLBs and textures, dressed by slot name as the game does it.
"""
import argparse
import importlib.util
import math
import os
import re
import shutil
import sys
import tempfile

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def sketchfab_script():
    spec = importlib.util.spec_from_file_location("make_sketchfab_people",
                                                  os.path.join(HERE, "make_sketchfab_people.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


S = sketchfab_script()
P, R = S.P, S.R

URL = "https://raw.githubusercontent.com/microsoft/Microsoft-Rocketbox/master/Assets/Avatars/"
# Game name -> (avatar, texture prefix, has an opacity texture, height in m)
PEOPLE = {
    "rb_polo": ("Adults/Male_Adult_01", "m002", True, 1.80),
    "rb_pink": ("Adults/Female_Adult_01", "f001", True, 1.68),
    "rb_afro": ("Adults/Male_Adult_04", "m006", True, 1.85),
    "rb_tee": ("Adults/Female_Adult_08", "f008", True, 1.71),
    "rb_red": ("Adults/Male_Adult_06", "m011", True, 1.77),
    "rb_green": ("Adults/Female_Adult_17", "f006", True, 1.74),
    "rb_boy": ("Children/Male_Child_01", "cm001", False, 1.42),
    "rb_denim": ("Adults/Male_Adult_12", "m007", False, 1.83),
    "rb_hoodie": ("Adults/Female_Adult_12", "f012", True, 1.63),
    "rb_senior": ("Adults/Male_Adult_03", "m004", True, 1.75),
    "rb_top": ("Adults/Female_Adult_03", "f003", True, 1.66),
    "rb_plaid": ("Professions/Delivery_Male_01", "m112", False, 1.81),
    "rb_girl": ("Children/Female_Child_01", "cf001", False, 1.35),
    "rb_track": ("Adults/Male_Adult_17", "m022", False, 1.78),
}
SIZES = {"body_color": 1024, "head_color": 1024, "opacity_color": 1024, "body_normal": 1024, "head_normal": 512}
# Triangle budgets of the baked levels (opaque body, opaque head, hair); the skinned figure keeps the full mesh
BUDGET = {"near": (2100, 1500, 700), "far": (560, 440, 300)}

# Biped bone -> rig bone, sides stripped; the fingers count from the thumb
BIPED = {"Pelvis": "pelvis", "Spine": "spine_01", "Spine1": "spine_02", "Spine2": "spine_03", "Neck": "neck_01",
         "Head": "head", "Clavicle": "clavicle", "UpperArm": "upperarm", "Forearm": "lowerarm", "Hand": "hand",
         "Thigh": "thigh", "Calf": "calf", "Foot": "foot", "Toe0": "ball"}
for _i, _f in enumerate(R.FINGERS):
    BIPED.update({"Finger%d%s" % (_i, k): "%s_%02d" % (_f, n) for n, k in enumerate(("", "1", "2"), 1)})


def fetch(name, src):
    """The avatar's FBX and its shrunk textures in <src>/<Avatar>/; whatever is already there is kept."""
    avatar, prefix, opacity, _ = PEOPLE[name]
    folder = os.path.join(src, os.path.basename(avatar))
    os.makedirs(folder, exist_ok=True)

    url = URL + avatar + "/"
    fbx = os.path.join(folder, os.path.basename(avatar) + ".fbx")
    if not os.path.exists(fbx):
        P.MOCAP.download(url + "Export/" + os.path.basename(fbx), fbx)
    maps = {}
    for kind, size in SIZES.items():
        if kind == "opacity_color" and not opacity:
            continue
        # Colour as JPG; the normal maps and the cut-out alpha must stay free of its blocks
        ext = ".jpg" if kind in ("body_color", "head_color") else ".png"
        dst = os.path.join(folder, texture_name(prefix, kind) + ext)
        maps[kind] = dst
        if os.path.exists(dst):
            continue
        with tempfile.TemporaryDirectory() as tmp:
            tga = os.path.join(tmp, "in.tga")
            P.MOCAP.download(url + "Textures/%s_%s.tga" % (prefix, kind), tga)
            image = bpy.data.images.load(tga)
            image.scale(size, size)
            image.file_format = "JPEG" if ext == ".jpg" else "PNG"
            image.filepath_raw = os.path.join(tmp, "out" + ext)
            image.save(quality=92)
            bpy.data.images.remove(image)
            shutil.move(os.path.join(tmp, "out" + ext), dst + ".part")   # an interrupted run leaves no half texture
            os.replace(dst + ".part", dst)
    return fbx, maps


def texture_name(prefix, kind):
    """f008, body_normal -> T_RB_f008_body_N."""
    part, what = kind.split("_")
    return "T_RB_%s_%s%s" % (prefix, part, "_N" if what == "normal" else "")


def reference():
    """Joints of the base mesh the rig's poses were made for (figure facing +Y, right side at +X)."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    R.joint_rings()
    return R.landmarks(*R.load_body(P.BODIES["male"]))


def hand_frame(forward, across):
    """The hand's own axes: towards the middle knuckle, along the knuckles, out of the palm's plane."""
    x = forward.normalized()
    y = (across - x * across.dot(x)).normalized()
    return Matrix((x, y, x.cross(y))).transposed()


# The right hand of the rest posture: nearly in line with the forearm, the palm towards the thigh and the index in
# front, which is what P.palm_normal takes for granted and how the base mesh's fingers hang. Not measured on the base
# mesh: its wrist and knuckle landmarks do not lie on one line of the hand
HAND = (Vector((0.12, 0.36, -0.92)), Vector((0.0, 0.93, 0.36)))


def align(arm, ref):
    """Arms and hands into the base mesh's rest posture, parent first. The legs keep the avatar's own stance: it is
    narrower than the base mesh's, the soles are flat in it, and the poses only turn the legs from there."""
    pb = arm.pose.bones
    mw = arm.matrix_world
    head = lambda bone: mw @ pb[bone].head

    def rotate(bone, rot):
        pivot = head(bone)
        world = Matrix.Translation(pivot) @ rot.to_4x4() @ Matrix.Translation(-pivot)
        pb[bone].matrix = mw.inverted() @ world @ mw @ pb[bone].matrix
        bpy.context.view_layer.update()

    for s, sx in (("r", 1.0), ("l", -1.0)):
        m = lambda p: Vector((sx * p.x, p.y, p.z))
        for bone, child, a, b in (("upperarm", "lowerarm", "shoulder", "elbow"),
                                  ("lowerarm", "hand", "elbow", "wrist")):
            now = head("%s_%s" % (child, s)) - head("%s_%s" % (bone, s))
            rotate("%s_%s" % (bone, s), now.rotation_difference(m(ref[b] - ref[a])).to_matrix())
        want = hand_frame(*map(m, HAND))
        frame = lambda: hand_frame(head("middle_01_" + s) - head("hand_" + s),
                                   head("index_01_" + s) - head("pinky_01_" + s))
        # The roll between forearm and hand is spread over both, or the wrist takes all of it and pinches
        axis = (head("hand_" + s) - head("lowerarm_" + s)).normalized()
        turn = (want @ frame().inverted()).to_quaternion()
        roll = 2.0 * math.atan2(Vector((turn.x, turn.y, turn.z)).dot(axis), turn.w)
        roll = (roll + math.pi) % math.tau - math.pi
        print("WL people hand %s: rolled %.0f deg, turned %.0f deg" % (s, math.degrees(roll),
                                                                      math.degrees(turn.angle)))
        rotate("lowerarm_" + s, Matrix.Rotation(0.5 * roll, 3, axis))
        rotate("hand_" + s, want @ frame().inverted())


# Where the face bones go for a smile (figure's own right side, m): the avatars look grim at rest, and a fan does not
# In a child's face these offsets make a broad smile already, an adult's takes twice as much
SMILE = {"MouthCorner": (0.004, -0.002, 0.006), "Cheek": (0.001, 0.001, 0.003), "MouthBottom": (0.001, 0.0, 0.0015)}


def smile(arm, amount):
    for bone in arm.pose.bones:
        m = re.fullmatch(r"Bip\d+ ([LR])(\w+)", bone.name)
        if m and m.group(2) in SMILE:
            x, y, z = (amount * v for v in SMILE[m.group(2)])
            move = Matrix.Translation((x if m.group(1) == "R" else -x, y, z))
            bone.matrix = arm.matrix_world.inverted() @ move @ arm.matrix_world @ bone.matrix
            bpy.context.view_layer.update()


def collapse_part(body, slots, target):
    """Decimates the faces of these material slots only; the other parts stay as they are."""
    me = body.data
    own = [p for p in me.polygons if p.material_index in slots]
    tris = sum(len(p.vertices) - 2 for p in own)
    if tris <= target:
        return
    group = body.vertex_groups.new(name="Collapse")
    group.add(sorted({i for p in own for i in p.vertices}), 1.0, "REPLACE")
    R.collapse(body, R.tri_count(body) - tris + target, group.name)
    left = body.vertex_groups.get("Collapse")
    if left:
        body.vertex_groups.remove(left)


def drop_faces(body, test):
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if test(f, bm.loops.layers.uv[0])], context="FACES")
    bm.to_mesh(body.data)
    bm.free()


def prepare(name, lod, ref, src):
    """Stands in for make_people_models.prepare: the avatar on the street figures' rig, origin on the ground between
    the feet, facing +Y. lod: skin (full mesh), near or far."""
    avatar, prefix, _, height = PEOPLE[name]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    fbx, _ = fetch(name, src)
    bpy.ops.import_scene.fbx(filepath=fbx, use_anim=False)
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    body = next(o for o in bpy.data.objects if o.type == "MESH")
    arm.matrix_world = Matrix.Rotation(math.pi, 4, "Z") @ arm.matrix_world   # the avatars face -Y
    for b in arm.data.bones:   # renaming a bone renames the mesh's vertex group with it
        m = re.fullmatch(r"Bip\d+ (?:([LR]) )?(\w+)", b.name)
        if m and m.group(2) in BIPED:
            b.name = BIPED[m.group(2)] + ("_" + m.group(1).lower() if m.group(1) else "")
    parents = {b.name: b.parent.name if b.parent else None for b in arm.data.bones}
    found = {b: b for b in parents if b in R.BONE_NAMES}
    missing = [b for b in list(BIPED.values()) if b not in found and not {b + "_l", b + "_r"} <= set(found)]
    assert not missing, "%s: no bone for %s in %s" % (name, missing, sorted(parents))
    bpy.context.view_layer.update()
    align(arm, ref)
    smile(arm, 1.0 if avatar.startswith("Children") else 2.0)
    pb = arm.pose.bones
    joints = {b: arm.matrix_world @ pb[b].head for b in found}
    tongue = arm.matrix_world @ next(b.head for b in pb if b.name.endswith("MTongue"))
    assert joints["upperarm_r"].x > 0.0 > joints["upperarm_l"].x, "%s: left and right swapped" % name
    # The posture into the mesh, in world space with the avatar's weights
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.modifier_apply(modifier=next(m.name for m in body.modifiers if m.type == "ARMATURE"))
    mw = body.matrix_world.copy()
    body.parent = None
    body.data.transform(mw)
    body.matrix_world = Matrix.Identity(4)
    for o in [o for o in bpy.data.objects if o != body]:
        bpy.data.objects.remove(o)
    body.name = body.data.name = "Person_" + name
    for m in body.data.materials:
        m.node_tree.nodes.clear()   # the slot name says it all; the FBX points at textures that are not there
        part = m.name.rsplit("_", 1)[1]
        m.name = ("Hair_" if part == "opacity" else "Atlas_") + texture_name(prefix, part + "_color")
    slots = [m.name for m in body.data.materials]
    hair = {i for i, n in enumerate(slots) if n.startswith("Hair_")}
    head = {i for i, n in enumerate(slots) if n.endswith("_head")}
    # Height and ground, before any decimation, so the levels do not differ in size
    vs = [v.co for v in body.data.vertices]
    zmin, zmax = min(v.z for v in vs), max(v.z for v in vs)
    feet = [v for v in vs if v.z < zmin + 0.05]
    mid = Vector(((min(v.x for v in feet) + max(v.x for v in feet)) * 0.5,
                  (min(v.y for v in feet) + max(v.y for v in feet)) * 0.5, zmin))
    T = Matrix.Scale(height / (zmax - zmin), 4) @ Matrix.Translation(-mid)
    body.data.transform(T)
    joints = {k: T @ v for k, v in joints.items()}
    tongue = T @ tongue
    if lod != "skin":
        budget = BUDGET[lod]
        # Mouth cavity, teeth and tongue: their own corner of the head texture. Some avatars keep a piece of their
        # hair in that corner too, so the place counts as well. The skinned figure keeps them, its smile parts the lips
        drop_faces(body, lambda f, uv: f.material_index in head and (f.calc_center_median() - tongue).length < 0.06
                   and all(l[uv].uv.x < 0.205 and l[uv].uv.y < 0.41 for l in f.loops))
        eyes = joints["head"].z + 0.04
        # The lashes are thinner than a pixel at the distance a baked figure is seen from
        drop_faces(body, lambda f, uv: f.material_index in hair and f.calc_center_median().z > eyes
                   and max(l.edge.calc_length() for l in f.loops) < 0.012)
        collapse_part(body, hair, budget[2])
        collapse_part(body, head, budget[1])
        collapse_part(body, set(range(len(slots))) - hair - head, budget[0])
    # The rig on the avatar's joints; the fingers are real, so they replace landmarks()' stand-ins
    L = S.landmarks(joints, {s: joints["middle_01_" + s] for s in "lr"}, height)
    for f in R.FINGERS:
        pts = [(joints["%s_%02d_r" % (f, k)] + Vector((-1, 1, 1)) * joints["%s_%02d_l" % (f, k)]) * 0.5
               for k in (1, 2, 3)]
        L["fingers"][f] = pts + [pts[2] + (pts[2] - pts[1]) * 0.9]
    rig = R.build_rig(L, height)
    S.rename_weights(body, found, parents)
    body.parent = rig
    body.matrix_parent_inverse = Matrix.Identity(4)
    body.modifiers.new("Armature", "ARMATURE").object = rig
    R.split_weights(body, rig)
    empty = R.finish_weights(body)
    P.wear(body, 0.0)
    print("WL people %s %s height %.2f m, %d tris, %d unweighted verts, slots %s" % (
        name, lod, height, R.tri_count(body), empty, slots))
    return body, rig


# ----------------------------------------------------------------------------------------------------
# Previews from the exported files

def dress(folder):
    """Materials on the imported slots, as the game puts them on by slot name."""
    for mat in bpy.data.materials:
        m = re.fullmatch(r"(Atlas|Hair)_(T_RB_\w+?)(\.\d+)?", mat.name)
        if not m:
            continue
        nodes, links = mat.node_tree.nodes, mat.node_tree.links
        nodes.clear()
        out, bsdf = nodes.new("ShaderNodeOutputMaterial"), nodes.new("ShaderNodeBsdfPrincipled")
        links.new(bsdf.outputs[0], out.inputs[0])
        bsdf.inputs["Roughness"].default_value = 0.7
        # One-sided as in the game: every hair card is there once per side, and rb_polo's dark collar lining cuts
        # through the front of his shirt
        mat.use_backface_culling = True
        files = {os.path.splitext(f)[0]: os.path.join(folder, f) for f in os.listdir(folder)}
        tex = nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(files[m.group(2)], check_existing=True)
        links.new(tex.outputs[0], bsdf.inputs["Base Color"])
        if m.group(1) == "Hair":
            cut = nodes.new("ShaderNodeMath")
            cut.operation = "GREATER_THAN"
            cut.inputs[1].default_value = 0.4
            links.new(tex.outputs[1], cut.inputs[0])
            links.new(cut.outputs[0], bsdf.inputs["Alpha"])
        else:
            nrm, nmap = nodes.new("ShaderNodeTexImage"), nodes.new("ShaderNodeNormalMap")
            nrm.image = bpy.data.images.load(files[m.group(2) + "_N"], check_existing=True)
            nrm.image.colorspace_settings.name = "Non-Color"
            links.new(nrm.outputs[0], nmap.inputs["Color"])
            links.new(nmap.outputs[0], bsdf.inputs["Normal"])


def stage(folder, objs, path, step, look=None, res=(2400, 1100)):
    """A row of figures facing the camera, or with look=(object, target, width) a close-up of one of them."""
    scene = bpy.context.scene
    dress(folder)
    scene.render.engine = "BLENDER_EEVEE"
    scene.eevee.taa_render_samples = 32
    scene.view_settings.view_transform = "Standard"
    scene.render.resolution_x, scene.render.resolution_y = res
    world = bpy.data.worlds.new("w")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.45, 0.5, 0.58, 1.0)
    scene.world = world
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
    sun.data.energy = 3.0
    sun.rotation_euler = (math.radians(50), 0, math.radians(150))
    scene.collection.objects.link(sun)
    bpy.ops.mesh.primitive_plane_add(size=60)
    for i, ob in enumerate(objs):
        ob.location.x = -(i - (len(objs) - 1) * 0.5) * step   # left to right as the camera sees them
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    scene.collection.objects.link(cam)
    target = look[1] if look else Vector((0, 0, 1.1))
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = look[2] if look else max(len(objs) * step, 2.5 * res[0] / res[1])
    cam.location = target + (look[0] if look else Vector((0, 8, 0.6)))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam
    bpy.context.view_layer.update()
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    print("WL people preview:", path)


def load(out, stem):
    """One exported file as a single root object."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=os.path.join(out, stem + ".glb"))
    for o in [o for o in bpy.data.objects if o.name.startswith("Icosphere")]:   # the importer's bone shape
        bpy.data.objects.remove(o)
    return next(o for o in bpy.data.objects if o not in before and o.parent is None and o.type != "LIGHT")


def previews(out, folder, names):
    os.makedirs(folder, exist_ok=True)
    tex = os.path.join(out, "Textures")
    fresh = lambda: bpy.ops.wm.read_factory_settings(use_empty=True)
    for lod in ("near", "far"):
        fresh()
        stage(tex, [load(out, "people_%s_stand_%s" % (n, lod)) for n in names],
              os.path.join(folder, "lineup_%s.png" % lod), 0.95, res=(3000, 560 if len(names) > 6 else 1400))
    for name in names:
        fresh()
        stage(tex, [load(out, "people_%s_%s_near" % (name, p)) for p in P.POSES],
              os.path.join(folder, "poses_%s.png" % name), 1.05, res=(2400, 900))
        # Every loop of the skinned figure in the middle of its gesture
        fresh()
        rigs = []
        for loop in P.ANIMS:
            known = set(bpy.data.actions)
            rig = load(out, "people_%s_anim" % name)
            action = next(a for a in bpy.data.actions if a not in known and a.name.startswith(loop))
            rig.animation_data_clear()
            data = rig.animation_data_create()
            data.action = action
            data.action_slot = action.slots[0]
            rigs.append(rig)
        bpy.context.scene.frame_set(44)
        stage(tex, rigs, os.path.join(folder, "loops_%s.png" % name), 1.0, res=(3000, 600))
    for name in names:
        for loop in ("stand", "wave"):
            # The skinned figure at full detail: the face at rest, the hand while it waves
            fresh()
            rig = load(out, "people_%s_anim" % name)
            rig.animation_data_clear()
            P.reset_pose(rig)
            P.POSES[loop](rig, name)
            bone = rig.pose.bones["head" if loop == "stand" else "hand_r"]
            at = rig.matrix_world @ (bone.head.lerp(bone.tail, 0.45 if loop == "stand" else 1.1))
            stage(tex, [rig], os.path.join(folder, "%s_%s.png" % ("face" if loop == "stand" else "hand", name)), 1.0,
                  (Vector((0.35, 1.5, 0.05)), at, 0.42 if loop == "stand" else 0.36), res=(900, 900))


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--src", default=os.path.join(ROOT, "RawAssets", "Rocketbox"))
    parser.add_argument("--out", default=os.path.join(ROOT, "RawAssets", "Models", "People"))
    parser.add_argument("--render", default=None)
    parser.add_argument("--render-only", action="store_true")
    parser.add_argument("--only", action="append", choices=sorted(PEOPLE))
    args = parser.parse_args(argv)
    names = args.only or list(PEOPLE)
    P.MOCAP.SEX = {name: "f" if "Female" in who[0] else "m" for name, who in PEOPLE.items()}
    if not args.render_only:
        tex_dir = os.path.join(args.out, "Textures")
        os.makedirs(tex_dir, exist_ok=True)
        # Everything is fetched first: a failed download leaves the last build alone
        for name in names:
            for path in fetch(name, args.src)[1].values():
                shutil.copy(path, tex_dir)
        R.fetch_bundle()
        ref = reference()
        P.prepare = lambda figure, lod: prepare(figure, lod, ref, args.src)
        for name in names:
            for f in os.listdir(args.out):
                if f.startswith("people_%s_" % name) and f.endswith(".glb"):
                    os.remove(os.path.join(args.out, f))
            for lod in ("near", "far"):
                P.build(name, lod, sorted(P.POSES), args.out)
            P.build_anim(name, "skin", args.out)
        print("WL rocketbox people: %d figure(s)" % len(names))
    if args.render:
        previews(args.out, args.render, names)


if __name__ == "__main__":
    main()
