"""Turns hand-downloaded Sketchfab people (CC BY 4.0, zips or GLBs in RawAssets/Sketchfab) into street figures
for the crowd (87.10), with the same file set make_people_models.py writes for its own two figures:
people_<name>_<pose>_<lod>.glb (six baked poses, near and far) and people_<name>_anim.glb (rig and loops).

Every pack has its own skeleton, so none of them is animated directly. Each figure is put onto the street figures'
own rig instead: its arms and legs are first posed into the rest posture of the base mesh the rig was built for,
that posture is applied to the mesh, the rig is built on the figure's joints (make_rider_model.build_rig), and the
pack's skin weights are renamed onto the rig's bones. From there make_people_models.py does the rest unchanged:
the same poses, the same loops with their checks, the same bake and export. The pack's own animations are dropped.
Material slots keep the pack's look instead of the street figures' recolourable zones:
  Atlas_<texture>  textured part; the game puts M_PersonAtlas with /Game/People/Textures/<texture> on it
  Color_RRGGBB     untextured part, its sRGB base colour in hex
Textures are copied once to <out>/Textures, deduplicated by content.

Usage (headless):
  blender -b --python Scripts/make_sketchfab_people.py -- [--src RawAssets/Sketchfab] [--out RawAssets/Models/People]
      [--render DIR]
A missing download is skipped and its old files removed (the game then falls back to its own two figures); a failed
check ends Blender with an error.
"""
import argparse
import hashlib
import importlib.util
import os
import re
import shutil
import sys
import tempfile
import zipfile

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def people_script():
    spec = importlib.util.spec_from_file_location("make_people_models", os.path.join(HERE, "make_people_models.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


P = people_script()
R = P.R

# Game name -> (download, height in m). Order and names must match SketchfabFigures in WLRoadLife.cpp.
PEOPLE = {
    "sf_man": ("low-poly_man.zip", 1.78),
    "sf_woman": ("low-poly_woman.zip", 1.68),
    "sf_girl": ("low-poly_girl.zip", 1.63),
    "sf_casual2": ("low-poly_man_casual_clothes_2.zip", 1.81),
    "sf_casual5": ("low-poly_man_casual_clothes_5.zip", 1.75),
    "sf_woman2": ("low-poly_woman_casual_2.zip", 1.70),
    "sf_woman3": ("low-poly_woman_casual_3.zip", 1.66),
    "sf_bearded": ("bearded_man_-_low_poly_animated.glb", 1.80),
    "sf_ordinary": ("low_poly_ordinary_man_in_shirt_and_pants.zip", 1.76),
}
FAR_TRIS = 1100  # the far level's budget; the packs' near meshes have 2000 to 3500

# The rig's bones and the pack bone names that stand for them, after norm() (lower case, side and counter
# stripped). Earlier candidates win, and a pack bone serves one rig bone only: "shoulder" is the clavicle in one
# pack and the upper arm in the pack that has a "clavicle" as well.
MAP = [
    ("pelvis", ("hips", "pelvis", "lowerbody")),
    ("spine_01", ("spine", "torso", "middlebody")),
    ("spine_02", ("chest", "spine1")),
    ("spine_03", ("upperchest", "spine2", "upperbody")),
    ("neck_01", ("neck", "lowerneck")),
    ("head", ("head",)),
    ("clavicle", ("clavicle", "shoulder")),
    ("upperarm", ("upperarm", "arm", "shoulder")),
    ("lowerarm", ("lowerarm", "forearm")),
    ("hand", ("hand", "palm", "hand1")),
    ("thigh", ("upperleg", "thigh", "upleg")),
    ("calf", ("lowerleg", "calf", "leg")),
    ("foot", ("foot", "upperfoot")),
    ("ball", ("toes", "toebase", "lowerfoot", "middlefoot")),
]
SIDED = {"clavicle", "upperarm", "lowerarm", "hand", "thigh", "calf", "foot", "ball"}
# Posed into the base mesh's rest posture, parent first: the rig's poses turn from that posture
ALIGN = (("upperarm", "lowerarm"), ("lowerarm", "hand"), ("thigh", "calf"), ("calf", "foot"))


def norm(name):
    """Pack bone name -> (base, side). 'mixamorig:LeftForeArm_24' -> ('forearm', 'l'), 'R.upperArm_026' ->
    ('upperarm', 'r'), 'UpperLeg.L_044' -> ('upperleg', 'l')."""
    n = name.lower().replace("mixamorig:", "")
    n = re.sub(r"_armature$", "", re.sub(r"_\d+$", "", n))
    side = None
    for pat, s in ((r"^left", "l"), (r"^right", "r"), (r"^l\.", "l"), (r"^r\.", "r"), (r"\.l$", "l"), (r"\.r$", "r")):
        if re.search(pat, n):
            side = s
            n = re.sub(pat, "", n)
            break
    return n, side


def bone_map(arm):
    """Rig bone -> pack bone name; asserts that every rig bone the posing needs was found."""
    found = {}
    used = set()
    for target, keys in MAP:
        for side in ("l", "r") if target in SIDED else (None,):
            name = target + "_" + side if side else target
            for key in keys:
                hit = next((b.name for b in arm.data.bones if b.name not in used and norm(b.name) == (key, side)), None)
                if hit:
                    found[name] = hit
                    used.add(hit)
                    break
    needed = ["pelvis", "head"] + ["%s_%s" % (b, s) for b in ("upperarm", "lowerarm", "hand", "thigh", "calf", "foot")
                                   for s in "lr"]
    missing = [n for n in needed if n not in found]
    assert not missing, "%s: no bone for %s in %s" % (arm.name, missing, [b.name for b in arm.data.bones])
    return found


def reference_directions():
    """Limb directions of the base mesh the rig's poses were made for (right side, figure facing +Y)."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    R.joint_rings()
    body, eyes = R.load_body(P.BODIES["male"])
    L = R.landmarks(body, eyes)
    return {"upperarm": (L["elbow"] - L["shoulder"]).normalized(), "lowerarm": (L["wrist"] - L["elbow"]).normalized(),
            "thigh": (L["knee"] - L["hip"]).normalized(), "calf": (L["ankle"] - L["knee"]).normalized()}


class Textures:
    """Copies each distinct image once and hands out its asset name (as make_sketchfab_cars.py)."""

    def __init__(self, folder):
        self.folder = folder
        self.by_hash = {}
        self.names = set()
        for f in sorted(os.listdir(folder)):   # what an --only run keeps from the figures it leaves alone
            stem = os.path.splitext(f)[0]
            with open(os.path.join(folder, f), "rb") as fh:
                self.by_hash[hashlib.sha1(fh.read()).hexdigest()] = stem
            self.names.add(stem.lower())

    def name(self, image):
        data = bytes(image.packed_file.data) if image.packed_file else open(bpy.path.abspath(image.filepath), "rb").read()
        digest = hashlib.sha1(data).hexdigest()
        if digest not in self.by_hash:
            stem = re.sub(r"\W", "_", os.path.splitext(os.path.basename(image.filepath or image.name))[0])
            name = "T_SF_" + stem
            k = 2
            while name.lower() in self.names:   # macOS files and UE asset names ignore case
                name = "T_SF_%s_%d" % (stem, k)
                k += 1
            self.names.add(name.lower())
            ext = ".jpg" if data[:3] == b"\xff\xd8\xff" else ".png"
            with open(os.path.join(self.folder, name + ext), "wb") as f:
                f.write(data)
            self.by_hash[digest] = name
        return self.by_hash[digest]


def slot_name(mat, textures):
    """Atlas_<texture> for a textured material, Color_RRGGBB for a plain one."""
    bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None) if mat.use_nodes else None
    socket = bsdf.inputs["Base Color"] if bsdf else None
    if socket and socket.is_linked:
        node = socket.links[0].from_node
        while node is not None and node.type != "TEX_IMAGE":   # the importer may put a mix with the factor in between
            node = next((i.links[0].from_node for i in node.inputs if i.is_linked), None)
        if node is not None and node.image:
            name = "Atlas_" + textures.name(node.image)
            assert len(name) <= 63, "slot name %s too long for Blender (63 characters)" % name
            return name
    c = socket.default_value if socket else mat.diffuse_color
    srgb = [round(255 * (12.92 * x if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055)) for x in c[:3]]
    return "Color_%02X%02X%02X" % tuple(max(0, min(255, v)) for v in srgb)


def load_pack(path, tmp):
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            z.extractall(tmp)
        path = os.path.join(tmp, "scene.gltf")
    bpy.ops.import_scene.gltf(filepath=path)
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    # The importer adds a bone display shape (an icosphere) without weights: only the skinned meshes count
    meshes = [o for o in bpy.data.objects if o.type == "MESH" and any(m.type == "ARMATURE" for m in o.modifiers)]
    for a in bpy.data.actions:
        bpy.data.actions.remove(a)
    if arm.animation_data:
        arm.animation_data.action = None
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()
    return arm, meshes


def prepare(name, lod, refs, textures, src):
    """Stands in for make_people_models.prepare: the pack's figure rigged with the street figures' rig, origin on
    the ground between the feet, facing +Y."""
    archive, height = PEOPLE[name]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    tmp = tempfile.mkdtemp()
    try:
        arm, meshes = load_pack(os.path.join(src, archive), tmp)
        found = bone_map(arm)
        parents = {b.name: b.parent.name if b.parent else None for b in arm.data.bones}
        pb = arm.pose.bones
        head = lambda rig_bone: arm.matrix_world @ pb[found[rig_bone]].head
        # Upright and facing +Y: the packs come lying down or on their heads (Sketchfab's own axis node on top of
        # the importer's), so up is taken from feet to head and forward from heel to toe, not from any file axis
        feet = (head("foot_l") + head("foot_r")) * 0.5
        up = (head("head") - feet).normalized()
        toe = sum(((head("ball_" + s) if "ball_" + s in found else arm.matrix_world @ pb[found["foot_" + s]].tail)
                   - head("foot_" + s) for s in "lr"), Vector())
        fwd = (toe - up * toe.dot(up)).normalized()
        basis = Matrix((fwd.cross(up), fwd, up))   # rows: where the figure's right, front and up point now
        turn = basis.to_4x4()
        for o in [o for o in bpy.data.objects if o.parent is None]:
            o.matrix_world = turn @ o.matrix_world
        bpy.context.view_layer.update()
        assert head("upperarm_r").x > head("upperarm_l").x, "%s: left and right swapped" % name
        # Arms and legs into the base mesh's rest posture, parent first; the left side mirrored
        for bone, child in ALIGN:
            for s, sx in (("r", 1.0), ("l", -1.0)):
                ref = refs[bone].copy()
                ref.x *= sx
                p = pb[found[bone + "_" + s]]
                now = (head(child + "_" + s) - head(bone + "_" + s)).normalized()
                pivot = head(bone + "_" + s)
                rot = now.rotation_difference(ref).to_matrix().to_4x4()
                world = Matrix.Translation(pivot) @ rot @ Matrix.Translation(-pivot)
                # pose matrices live in armature space, whose object carries the pack's axis turn and scale
                p.matrix = arm.matrix_world.inverted() @ world @ arm.matrix_world @ p.matrix
                bpy.context.view_layer.update()
        joints = {b: head(b) for b in found}
        hand_end = {s: sum((arm.matrix_world @ c.head for c in pb[found["hand_" + s]].children), Vector())
                    / max(1, len(pb[found["hand_" + s]].children)) if pb[found["hand_" + s]].children
                    else arm.matrix_world @ pb[found["hand_" + s]].tail for s in "lr"}
        # The posture into the mesh, then one mesh in world space with the pack's weights
        for o in meshes:
            bpy.context.view_layer.objects.active = o
            for m in [m for m in o.modifiers if m.type != "ARMATURE"]:
                o.modifiers.remove(m)
            bpy.ops.object.modifier_apply(modifier=next(m.name for m in o.modifiers if m.type == "ARMATURE"))
            mw = o.matrix_world.copy()
            o.parent = None
            o.data.transform(mw)
            o.matrix_world = Matrix.Identity(4)
        bpy.ops.object.select_all(action="DESELECT")
        for o in meshes:
            o.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        if len(meshes) > 1:
            bpy.ops.object.join()
        body = meshes[0]
        for o in [o for o in bpy.data.objects if o != body]:
            bpy.data.objects.remove(o)
        body.name = body.data.name = "Person_" + name
        while len(body.data.uv_layers) > 1:
            body.data.uv_layers.remove(body.data.uv_layers[-1])
        # Materials by slot name (several pack materials may share one texture)
        names = [slot_name(m, textures) for m in body.data.materials]
        order = list(dict.fromkeys(names))
        index = [order.index(n) for n in names]
        old = [poly.material_index for poly in body.data.polygons]   # clear() resets every face to slot 0
        body.data.materials.clear()
        for n in order:
            body.data.materials.append(bpy.data.materials.get(n) or bpy.data.materials.new(n))
        for poly, i in zip(body.data.polygons, old):
            poly.material_index = index[i]
        # Scale to the figure's height, origin on the ground between the feet
        vs = [v.co for v in body.data.vertices]
        zmin, zmax = min(v.z for v in vs), max(v.z for v in vs)
        feet = [v for v in vs if v.z < zmin + 0.05]
        mid = Vector(((min(v.x for v in feet) + max(v.x for v in feet)) * 0.5,
                      (min(v.y for v in feet) + max(v.y for v in feet)) * 0.5, zmin))
        s = height / (zmax - zmin)
        T = Matrix.Scale(s, 4) @ Matrix.Translation(-mid)
        body.data.transform(T)
        joints = {k: T @ v for k, v in joints.items()}
        hand_end = {k: T @ v for k, v in hand_end.items()}
        # After the scale: near and far are measured on the same full mesh, so the LOD switch does not move
        if lod == "far":
            # The packs split their vertices at every flat-shaded edge; collapsing such a mesh tears it into
            # spikes and holes, so the shells are welded first (UVs live on the corners and survive the weld)
            bm = bmesh.new()
            bm.from_mesh(body.data)
            bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-4 * max(body.dimensions))
            bm.to_mesh(body.data)
            bm.free()
            tris = sum(len(p.vertices) - 2 for p in body.data.polygons)
            dec = body.modifiers.new("far", "DECIMATE")
            dec.ratio = min(1.0, FAR_TRIS / tris)
            bpy.context.view_layer.objects.active = body
            bpy.ops.object.modifier_apply(modifier=dec.name)
        rig = R.build_rig(landmarks(joints, hand_end, height), height)
        rename_weights(body, found, parents)
        body.parent = rig
        body.matrix_parent_inverse = Matrix.Identity(4)
        body.modifiers.new("Armature", "ARMATURE").object = rig
        R.split_weights(body, rig)
        empty = R.finish_weights(body)
        P.wear(body, 0.0)   # no head wear: the game's material hides nothing on these figures
        print("WL people %s %s height %.2f m, %d tris, %d unweighted verts, slots %s" % (
            name, lod, height, sum(len(p.vertices) - 2 for p in body.data.polygons), empty, order))
        return body, rig
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def landmarks(j, hand_end, height):
    """make_rider_model.build_rig's landmarks from the pack's joints. Sided points are the figure's right (+X), the
    mean of the right joint and the mirrored left one, so the rig is symmetric; the centre line has x = 0. Fingers,
    eyes and ponytail are only stand-ins: the pack's fingers are weighted to the hand (see rename_weights)."""
    mirror = lambda v: Vector((-v.x, v.y, v.z))
    side = lambda b: (j[b + "_r"] + mirror(j[b + "_l"])) * 0.5
    centre = lambda v: Vector((0.0, v.y, v.z))
    sh, el, wr = side("upperarm"), side("lowerarm"), side("hand")
    he = (hand_end["r"] + mirror(hand_end["l"])) * 0.5
    if (he - wr).length < 0.04:
        he = wr + (wr - el).normalized() * 0.08
    hip, knee, ankle = side("thigh"), side("calf"), side("foot")
    ball = side("ball") if "ball_r" in j and "ball_l" in j else ankle + Vector((0, 0.12, -ankle.z + 0.03))
    toe = ball + Vector((0, 0.06, 0))
    ball.z = max(ball.z, 0.02)
    toe.z = 0.02
    pelvis = centre(j["pelvis"])
    s1 = centre(j.get("spine_01", pelvis.lerp(j["neck_01"] if "neck_01" in j else j["head"], 0.2)))
    top = centre(j.get("neck_01", j["head"].lerp(s1, 0.15)))
    s2 = centre(j["spine_02"]) if "spine_02" in j else s1.lerp(top, 0.33)
    s3 = centre(j["spine_03"]) if "spine_03" in j else s2.lerp(top, 0.5)
    hj = centre(j["head"])
    hand = (he - wr)
    across = Vector((0, 1, 0)).cross(hand).normalized() if abs(hand.normalized().y) < 0.9 else Vector((1, 0, 0))
    fingers = {}
    for k, f in enumerate(R.FINGERS):
        base = wr + hand * 0.9 + across * (k - 2) * 0.012
        step = hand.normalized() * 0.025
        fingers[f] = [base + step * i for i in range(4)]
    eye = hj + Vector((0, 0.08, 0.05))
    return dict(shoulder=sh, elbow=el, wrist=wr, hand_end=he, fingers=fingers, hip=hip, knee=knee, ankle=ankle,
                ball=ball, toe=toe, spine=[s1, s2, s3, s3.lerp(top, 0.5), top], pelvis=pelvis, head_joint=hj,
                eye=eye, ponytail=[hj + Vector((0, -0.09, 0.02)), hj + Vector((0, -0.11, -0.06)),
                                   hj + Vector((0, -0.12, -0.14))])


def rename_weights(body, found, parents):
    """The pack's vertex groups onto the rig's bones. A pack bone the rig has no match for (fingers, face, hip
    helpers, toe ends) hands its weight to its nearest mapped ancestor, so the hand carries the fingers."""
    to_rig = {v: k for k, v in found.items()}

    def target(bone):
        while bone is not None and bone not in to_rig:
            bone = parents.get(bone)
        return to_rig[bone] if bone is not None else "pelvis"

    names = {g.index: target(g.name) for g in body.vertex_groups}
    weights = []
    for v in body.data.vertices:
        w = {}
        for g in v.groups:
            w[names[g.group]] = w.get(names[g.group], 0.0) + g.weight
        weights.append(w)
    body.vertex_groups.clear()
    groups = {}
    for i, w in enumerate(weights):
        for bone, x in w.items():
            if bone not in groups:
                groups[bone] = body.vertex_groups.new(name=bone)
            groups[bone].add([i], x, "REPLACE")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--src", default=os.path.join(ROOT, "RawAssets", "Sketchfab"))
    parser.add_argument("--out", default=os.path.join(ROOT, "RawAssets", "Models", "People"))
    parser.add_argument("--render", default=None)
    parser.add_argument("--only", action="append", choices=sorted(PEOPLE))
    args = parser.parse_args(argv)
    os.makedirs(args.out, exist_ok=True)
    tex_dir = os.path.join(args.out, "Textures")
    # A changed set must not leave last run's textures behind; with --only the others' textures stay
    # The folder is shared with make_rocketbox_people.py: only this script's own textures go
    os.makedirs(tex_dir, exist_ok=True)
    for f in os.listdir(tex_dir) if not args.only else ():
        if f.startswith("T_SF_"):
            os.remove(os.path.join(tex_dir, f))
    textures = Textures(tex_dir)
    P.MOCAP.SEX = {name: "f" if "woman" in name or "girl" in name else "m" for name in PEOPLE}
    R.fetch_bundle()
    refs = reference_directions()
    written = 0
    for name in args.only or list(PEOPLE):
        for f in os.listdir(args.out):
            if f.startswith("people_%s_" % name) and f.endswith(".glb"):
                os.remove(os.path.join(args.out, f))
        if not os.path.exists(os.path.join(args.src, PEOPLE[name][0])):
            print("WL people %s: %s missing, skipped" % (name, PEOPLE[name][0]))
            continue
        # make_people_models builds and checks; it asks prepare() for the figure, this script hands it the pack's
        P.prepare = lambda figure, lod: prepare(figure, lod, refs, textures, args.src)
        for lod in ("near", "far"):
            P.build(name, lod, sorted(P.POSES), args.out, args.render)
        P.build_anim(name, "near", args.out, args.render)
        written += 1
    print("WL sketchfab people: %d figure(s), %d texture(s)" % (written, sum(n.startswith("t_sf_") for n in textures.names)))


if __name__ == "__main__":
    main()
