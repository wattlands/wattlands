"""Builds the Wattlands rider (figure without bike) in Blender and exports it as rigged GLB.

The body comes from Blender Studio's CC0 "Human Base Meshes" bundle, downloaded into
RawAssets/HumanBaseMeshes/ on the first run. Everything else is generated here: the rig WLPose::Solve
drives (38.3: 70 bones with clavicles, a second neck bone, forearm twist, 30 finger bones, helper bones
for contact points and accessories, a ponytail and the hat's two wind bones), skin weights, the kit as material zones cut cleanly
into the body (jersey with sleeves, shorts, socks, fingerless gloves), raised edges (cuffs, collar,
hems), zipper, three rear pockets, aero road helmet with dark panels and straps (100.6), the time trial helmet with its visor
(38.7), sport glasses, cycling shoes and the Santa hat of 22-31 December (105.1). One
mesh, one armature, ten Principled-BSDF slots, no textures (colors live in Base Color).
Coordinates: meters, X = rider's right, Y = forward, Z = up, scaled to the leg length LEG_LEN, origin on
the ground between the feet. UV0 is cylindrical around the body axis (u around, v = height / 1.8 m in
Blender; the glTF export flips it, so the engine sees 1 - height / 1.8 m) so M_Jersey can put its dots
and the rider textures their weave and print.

Usage (headless, from the project folder):
  blender -b --python Scripts/make_rider_model.py -- [--lod low|mid|high]... [--out DIR] [--render DIR]
Writes RawAssets/Models/Rider/rider_male_<lod>.glb for every level (default: all three) and, with
--render DIR, DIR/rider_male_<lod>_<view>.png.
"""
import argparse
import math
import os
import shutil
import sys
import urllib.request
import zipfile

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.geometry import intersect_point_line
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUNDLE_URL = "https://mirror.blender.org/demo/asset-bundles/human-base-meshes/human-base-meshes-bundle-v1.4.1.zip"
BUNDLE_ROOT = os.path.join(PROJECT, "RawAssets", "HumanBaseMeshes")
BUNDLE = os.path.join(BUNDLE_ROOT, "human_base_meshes_bundle.blend")
DOWNLOAD_FAILED = 3  # exit code for Scripts/build_all.sh
# 38.3: hip joint to ankle in the rest pose. Every figure gets this leg, so a rider of about 1.78 m and
# a rider of about 1.73 m share one; the bike is fitted to it (38.4 sets the saddle for 38 degrees of knee
# bend at the bottom of the stroke), not the figure to a saddle that was drawn for a taller rider.
LEG_LEN = 0.84
# 38.12: the jersey hem of the male figure in the final mesh, in metres. make_rider_textures.py draws the
# print (chevron, hem stripes) in metres above this hem; every other figure shifts its UV0 by the
# difference to its own hem, so the print sits on its jersey instead of at the male's height.
PRINT_HEM_Z = 1.011

# Slot names carry Rider_ so AWLBike finds them by name; WLBike colors helmet, glasses and shoes from
# the garage. The indices (SKIN..HAT) are the slot order of the mesh and of M_Jersey. Every slot gets at
# least one triangle in every file, otherwise the glTF export drops it and the order shifts.
MATERIALS = ["Rider_Skin", "Rider_Jersey", "Rider_Shorts", "Rider_Socks",
             "Rider_Helmet", "Rider_Glasses", "Rider_Shoes", "Rider_Trim", "Rider_Hair", "Rider_Hat"]
SKIN, JERSEY, SHORTS, SOCKS, HELMET, GLASSES, SHOES, TRIM, HAIR, HAT = range(10)
# Gloves, soles, straps, the helmet liner and its dark panels share the dark SHORTS slot
GLOVE = SOLE = DARK = SHORTS

# Bone names, parents and order: the same list for every figure and level, so a swap shifts no index.
# CORE are the bones WLPose::Solve drives and the kit zones are cut from.
CORE = [("pelvis", None), ("spine_01", "pelvis"), ("spine_02", "spine_01"), ("spine_03", "spine_02"),
        ("spine_04", "spine_03"), ("neck_01", "spine_04"), ("head", "neck_02")]
for _s in ("l", "r"):
    CORE += [("upperarm_" + _s, "clavicle_" + _s), ("lowerarm_" + _s, "upperarm_" + _s), ("hand_" + _s, "lowerarm_" + _s),
             ("thigh_" + _s, "pelvis"), ("calf_" + _s, "thigh_" + _s), ("foot_" + _s, "calf_" + _s),
             ("ball_" + _s, "foot_" + _s)]
CORE_NAMES = [b for b, _ in CORE]
FINGERS = ("thumb", "index", "middle", "ring", "pinky")
BONES = CORE[:6] + [("neck_02", "neck_01")] + CORE[6:]
for _s in ("l", "r"):
    BONES.insert(BONES.index(("upperarm_" + _s, "clavicle_" + _s)), ("clavicle_" + _s, "spine_04"))
    BONES.insert(BONES.index(("thigh_" + _s, "pelvis")), ("lowerarm_twist_01_" + _s, "lowerarm_" + _s))
    at = BONES.index(("thigh_" + _s, "pelvis"))
    for _f in FINGERS:
        BONES[at:at] = [("%s_01_%s" % (_f, _s), "hand_" + _s), ("%s_02_%s" % (_f, _s), "%s_01_%s" % (_f, _s)),
                        ("%s_03_%s" % (_f, _s), "%s_02_%s" % (_f, _s))]
        at += 3
    BONES.insert(at, ("ik_grip_" + _s, "hand_" + _s))
BONES += [("ik_sit", "pelvis"), ("acc_helmet_road", "head"), ("acc_helmet_tt", "head"), ("acc_glasses", "head"),
          ("acc_hair_a", "head"), ("acc_hair_b", "head"), ("acc_bottle", "pelvis"), ("ponytail_01", "head"),
          ("ponytail_02", "ponytail_01"), ("acc_hat", "head"), ("hat_tip_01", "acc_hat"),
          ("hat_tip_02", "hat_tip_01")]
# 129.4: helper bones at the joints that bend far: (name, parent, the bone whose turn it takes half of). They belong to
# the riders only (add_helpers); the street figures have no solver to turn them
HELPERS = [("%s_half_%s" % (n, _s), p + ("" if p == "pelvis" else "_" + _s), c + "_" + _s) for _s in ("l", "r")
           for n, p, c in (("hip", "pelvis", "thigh"), ("knee", "thigh", "calf"), ("shoulder", "clavicle", "upperarm"))]
BONE_NAMES = [b for b, _ in BONES]
# Left out of the automatic weights: contact points never deform, accessories and the ponytail are
# weighted by hand (or not at all), the twist and the second neck bone take a share of their parent's
SPLIT = {"neck_02": "neck_01", "lowerarm_twist_01_l": "lowerarm_l", "lowerarm_twist_01_r": "lowerarm_r"}
NO_AUTO = [b for b in BONE_NAMES if b.startswith(("ik_", "acc_", "ponytail_", "hat_"))] + list(SPLIT)
# Fingertips by vertex index of the base mesh (right hand; male and female share the topology), from the
# thumb to the little finger. The left hand takes the mirrored vertex.
FINGER_TIPS = (4626, 4561, 4828, 4377, 4608)
# m behind the wrist joint. 128.2: at 12 mm the edge crossed the back of the hand (38.3 moved the joint 2.5 cm forward)
GLOVE_CUFF = 0.036
# Where each finger's knuckle sits along the hand, as a share of the middle fingertip's reach from the wrist
# 128.2: the little finger spreads out and ends early; its knuckle sits further back
KNUCKLE = (None, 0.46, 0.46, 0.44, 0.37)

# The base mesh: object name and joint guesses for the right side (after turning the body to face +Y,
# centred on x = 0, feet on z = 0). The guesses are only seeds; refine() centres each in its limb.
BODY = dict(name="GEO-body_male_realistic", shoulder=(0.175, 0.0, 1.36), elbow=(0.29, -0.02, 1.05),
            wrist=(0.385, 0.0, 0.85), hip=(0.09, 0.0, 0.875), knee=(0.10, 0.0, 0.47),
            ankle=(0.11, -0.03, 0.075))

# 38.12: the two figures of Docs/konzept-fahrer.md 3.2. Both come from the CC0 bundle and share the topology,
# so the joint rings found on the male body (joint_rings) fit the female one; only the mouth corner of the
# smile sits elsewhere. Both carry the ponytail mesh: the game shows it for the "Zopf" hairstyle, so a
# hairstyle is a choice of either figure, not a property of the mesh.
FIGURES = {
    "male": dict(name=BODY["name"], mouth=Vector((0.0255, 0.1376, 1.5069))),
    "female": dict(name="GEO-body_female_realistic", mouth=Vector((0.0209, 0.1405, 1.4632))),
}

# Base color (linear), metallic, roughness per slot
PALETTE = {  # navy kit, black helmet and shoes, blue mirror lenses
    "Rider_Skin": ((0.62, 0.38, 0.27), 0.0, 0.55), "Rider_Jersey": ((0.020, 0.045, 0.16), 0.0, 0.62),
    "Rider_Shorts": ((0.012, 0.018, 0.045), 0.0, 0.55), "Rider_Socks": ((0.015, 0.022, 0.06), 0.0, 0.8),
    "Rider_Helmet": ((0.025, 0.025, 0.028), 0.0, 0.35), "Rider_Glasses": ((0.08, 0.30, 0.75), 0.8, 0.08),
    "Rider_Shoes": ((0.02, 0.02, 0.022), 0.0, 0.4), "Rider_Trim": ((0.85, 0.85, 0.87), 0.0, 0.45),
    "Rider_Hair": ((0.025, 0.017, 0.012), 0.0, 0.6), "Rider_Hat": ((0.55, 0.02, 0.02), 0.0, 0.55)}

# Triangle budgets: the body is decimated to body_tris before the kit is cut into it, so material edges
# stay clean; res scales every segment count of the generated parts. The lowest level splits its budget
# into torso/legs and head, otherwise the big smooth surfaces eat the face; the two add up to the body
# budget it had as one number, so the level keeps its size.
LODS = {"low": dict(body_tris=1100, head_tris=1500, eye_tris=40, res=0.14, vents=False),
        "mid": dict(body_tris=10300, eye_tris=160, res=0.32, vents=True),
        "high": dict(body_tris=300000, eye_tris=4000, res=1.0, vents=True)}
RES = 1.0


def seg(n, minimum=3):
    return max(minimum, int(round(n * RES)))


def lerp(a, b, t):
    return a + (b - a) * t


def smoothstep(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


# ----------------------------------------------------------------------------------------------------
# Loading and preparing the base body

def fetch_bundle():
    """Download the CC0 bundle on first use, leaving either the .blend or an empty folder behind."""
    if os.path.exists(BUNDLE):
        return
    os.makedirs(BUNDLE_ROOT, exist_ok=True)
    archive = os.path.join(BUNDLE_ROOT, "human-base-meshes.zip")
    print("WL rider: downloading", BUNDLE_URL)
    try:
        with urllib.request.urlopen(BUNDLE_URL, timeout=120) as src, open(archive, "wb") as dst:
            shutil.copyfileobj(src, dst)
        with zipfile.ZipFile(archive) as z:
            bundle = next(n for n in z.namelist() if n.endswith("human_base_meshes_bundle.blend"))
            with z.open(bundle) as src, open(BUNDLE, "wb") as dst:
                shutil.copyfileobj(src, dst)
    except Exception as err:  # noqa: BLE001 — also zlib.error and IncompleteRead, which are no OSError
        if os.path.exists(BUNDLE):  # a half-written .blend would look like a finished download
            os.remove(BUNDLE)
        print("WL rider: could not get the base mesh bundle from %s (%s). Download it by\n"
              "hand and unpack human_base_meshes_bundle.blend into %s." % (BUNDLE_URL, err, BUNDLE))
        # Exit code 3 = only the download failed; Scripts/build_all.sh then builds on without the figures
        raise SystemExit(DOWNLOAD_FAILED)
    finally:
        if os.path.exists(archive):
            os.remove(archive)


def load_body(name=BODY["name"]):
    wanted = [name, name + ".eye.L", name + ".eye.R"]
    with bpy.data.libraries.load(BUNDLE, link=False) as (src, dst):
        dst.objects = [n for n in src.objects if n in wanted]
    objs = {o.name: o for o in dst.objects}
    body, eyes = objs[name], [objs[name + ".eye.L"], objs[name + ".eye.R"]]
    for o in [body] + eyes:
        bpy.context.collection.objects.link(o)
    # Bake world transforms, turn the figure from -Y to +Y and centre it
    turn = Matrix.Rotation(math.pi, 4, "Z")
    bpy.context.view_layer.update()
    shift = Matrix.Translation((-body.matrix_world.translation.x, 0.0, 0.0))
    world = {o.name: o.matrix_world.copy() for o in [body] + eyes}
    for o in [body] + eyes:
        mw = world[o.name]
        o.parent = None
        o.data.transform(turn @ shift @ mw)
        o.matrix_world = Matrix.Identity(4)
        o.data.materials.clear()
        for p in o.data.polygons:
            p.use_smooth = True
        o.data.uv_layers[0].name = "UVMap"
    zmin = min(v.co.z for v in body.data.vertices)
    for o in [body] + eyes:
        o.data.transform(Matrix.Translation((0, 0, -zmin)))
    return body, eyes


# Right mouth corner by vertex index of the base mesh (the left takes the mirror), where the lips part. The
# index is the same on both figures (shared topology); where it sits after load_body is per figure (FIGURES).
MOUTH_CORNER = 2443


def smile(body, at, lift=0.0015):
    """The corners of the closed mouth on the base cage: 1.5 mm up is a neutral mouth (129.4; 5 mm, as the street
    figures keep it, was a grin in every sprint). The bundle has no shape keys; Multires keeps its displacement
    relative to the cage, so the sculpted detail follows. The corners go up and a little back and out and fade out
    smoothly, so the lip line curves up towards them and the middle of the lips stays put. A falloff narrower than
    3.5 cm left marionette creases on the decimated mid level."""
    c = body.data.vertices[MOUTH_CORNER].co.copy()
    assert (c - at).length < 0.005, "vertex %d is no longer the mouth corner: %s" % (MOUTH_CORNER, c)
    for v in body.data.vertices:
        co = v.co.copy()
        for sx in (-1.0, 1.0):  # both sides on every vertex: no crease where they meet on the middle line
            w = smoothstep(1.0 - (co - Vector((sx * c.x, c.y, c.z))).length / 0.035)
            v.co += Vector((sx * 0.3, -0.2, 1.0)) * (lift * w)


# ----------------------------------------------------------------------------------------------------
# Landmarks and rig

def refine(verts, guess, axis, radius, side=None, slab=0.012, rounds=3):
    """Centre a joint guess in the limb: centroid of the cross-section through it, square to axis.
    Returns the centre and the vertex indices of that cross-section."""
    g, a = Vector(guess), Vector(axis).normalized()
    pick = []
    for _ in range(rounds):
        found = [i for i, v in enumerate(verts) if abs((v - g).dot(a)) < slab and (v - g).length < radius
                 and (side is None or v.x * side > 0.0)]
        if not found:
            break
        pick = found
        g = sum((verts[i] for i in pick), Vector()) / len(pick)
    return g, pick


RINGS = {}  # joint -> vertex indices of its cross-section on the male base mesh


def joint_rings():
    """38.3: the limb cross-sections refine() finds on the male body, as vertex indices. Male and female
    share the topology, so the same indices centre the joints of either figure, wherever its limbs sit;
    the seeds in BODY are male coordinates and would miss on another figure."""
    if RINGS:
        return RINGS
    body, eyes = load_body(BODY["name"])
    vs = [v.co.copy() for v in body.data.vertices]
    seeds = BODY
    sh, RINGS["shoulder"] = refine(vs, seeds["shoulder"], (1, 0, -0.3), 0.07, 1)
    el, RINGS["elbow"] = refine(vs, seeds["elbow"], Vector(seeds["elbow"]) - Vector(seeds["shoulder"]), 0.07, 1)
    _, RINGS["wrist"] = refine(vs, seeds["wrist"], Vector(seeds["wrist"]) - Vector(seeds["elbow"]), 0.06, 1)
    _, RINGS["hip"] = refine(vs, seeds["hip"], (0, 0, 1), 0.09, 1, slab=0.015)
    _, RINGS["knee"] = refine(vs, seeds["knee"], (0, 0, 1), 0.08, 1)
    _, RINGS["ankle"] = refine(vs, seeds["ankle"], (0, 0, 1), 0.06, 1)
    for o in [body] + eyes:
        bpy.data.objects.remove(o)
    return RINGS


def finger_joints(body, vs, wr):
    """38.3: four joints per finger of the right hand (knuckle to tip; the thumb from the root by the wrist)
    from the fingertip vertices. A finger's own vertices are the island beyond the point where the
    fingers part; their centre and the tip give its axis, the knuckle line sets where it starts."""
    mid = vs[FINGER_TIPS[2]]
    d = (mid - wr).normalized()
    reach = (mid - wr).dot(d)
    adj = [[] for _ in vs]
    for e in body.data.edges:
        a, b = e.vertices
        adj[a].append(b)
        adj[b].append(a)
    near = {i for i, v in enumerate(vs) if v.x > 0.0 and (v - wr).length < reach * 1.3}

    def island(tip, cut):
        sel = {i for i in near if (vs[i] - wr).dot(d) > cut * reach}
        seen, stack = {tip}, [tip]
        while stack:
            for k in adj[stack.pop()]:
                if k in sel and k not in seen:
                    seen.add(k)
                    stack.append(k)
        return [vs[i] for i in seen]

    out = {}
    for name, tip, knuckle in zip(FINGERS, FINGER_TIPS, KNUCKLE):
        if knuckle is None:  # thumb: parts from the palm earlier, its root sits by the wrist
            own = sorted(island(tip, 0.32), key=lambda v: (v - wr).dot(d))
            base = sum(own[:max(1, len(own) // 3)], Vector()) / max(1, len(own) // 3)
            axis = (vs[tip] - base).normalized()
            end = vs[tip] - axis * 0.007
            out[name] = [wr.lerp(base, 0.35), base, base.lerp(end, 0.55), end]
            continue
        cut = 0.58
        # 128.2: past 0.58 of the reach only the little finger's last centimetre is left, and its axis came out
        # pointing straight ahead beside the finger. Its island goes back to where it parts from the ring finger
        while name == "pinky" and cut > 0.3 and vs[FINGER_TIPS[3]] not in island(tip, cut - 0.01):
            cut -= 0.01
        own = island(tip, cut)
        axis = (vs[tip] - sum(own, Vector()) / len(own)).normalized()
        end = vs[tip] - axis * 0.007  # the bone ends inside the fingertip pad
        root = end - axis * (((end - wr).dot(d) - knuckle * reach) / axis.dot(d))
        out[name] = [root, root.lerp(end, 0.45), root.lerp(end, 0.75), end]
    return out


def landmarks(body, eyes):
    vs = [v.co.copy() for v in body.data.vertices]
    rings = joint_rings()
    ring = lambda key: sum((vs[i] for i in rings[key]), Vector()) / len(rings[key])
    sh, el, wr = ring("shoulder"), ring("elbow"), ring("wrist")
    hand_dir = (wr - el).normalized()
    fingers = finger_joints(body, vs, wr)
    # 38.3: the joint sat 2-3 cm up the forearm from where the hand bends
    wr = wr + hand_dir * 0.025
    hand_end = fingers["middle"][0]
    hip = ring("hip")
    # 38.3: the cross-section through the hip is the whole thigh top, its centre 14 cm out; the joint
    # itself sits about half way between the middle and the outside of the hips (the outer edge of that
    # cross-section; a slice at hip height would also catch the hanging hand)
    hip.x = 0.5 * max(vs[i].x for i in rings["hip"])
    knee, ankle = ring("knee"), ring("ankle")
    foot = [v for v in vs if v.x > 0 and v.z < 0.06 and (v.xy - ankle.xy).length < 0.3]
    toe_y = max(v.y for v in foot)
    heel_y = min(v.y for v in foot)
    toe_pts = [v for v in foot if v.y > toe_y - 0.03]
    toe = sum(toe_pts, Vector()) / len(toe_pts)
    ball = Vector((lerp(ankle.x, toe.x, 0.8), heel_y + 0.72 * (toe_y - heel_y), 0.03))
    toe.z = 0.025
    # Torso column: centroids of horizontal slabs, a little behind the middle where the spine runs
    def column(z):
        pick = [v for v in vs if abs(v.z - z) < 0.01 and abs(v.x) < 0.12]
        return Vector((0.0, sum(v.y for v in pick) / len(pick) - 0.02, z))
    eye_c = [sum((e.matrix_world @ v.co for v in e.data.vertices), Vector()) / len(e.data.vertices) for e in eyes]
    eye = (eye_c[0] + eye_c[1]) * 0.5
    eye_r = max((v.co - eye_c[0]).length for v in eyes[0].data.vertices)
    # Ear: the outermost head vertices around eye height
    head_vs = [v for v in vs if eye.z - 0.07 < v.z < eye.z + 0.02 and v.y < eye.y - 0.04]
    xmax = max(v.x for v in head_vs)
    ear_pts = [v for v in head_vs if v.x > xmax - 0.012]
    ear = sum(ear_pts, Vector()) / len(ear_pts)
    ear_top = max(v.z for v in ear_pts)
    # Lowest point of the face profile; the y limit keeps the neck front and the sternum out
    chin_pts = [v for v in vs if abs(v.x) < 0.015 and v.y > eye.y - 0.04 and eye.z - 0.17 < v.z < eye.z - 0.05]
    chin = min(chin_pts, key=lambda v: v.z)
    neck_base = sh.z + 0.035
    head_joint = Vector((0.0, ear.y + 0.005, ear.z - 0.035))
    L = dict(shoulder=sh, elbow=el, wrist=wr, hand_end=hand_end, fingers=fingers, hip=hip,
             knee=knee, ankle=ankle, ball=ball, toe=toe, heel_y=heel_y, toe_y=toe_y, eye=eye, eye_r=eye_r, ear=ear,
             ear_top=ear_top, chin=chin, neck_base=neck_base, head_joint=head_joint, eye_centres=eye_c)
    pelvis = column(hip.z)
    spine_top = column(neck_base)
    L["spine"] = [column(lerp(hip.z + 0.07, neck_base, f)) for f in (0.0, 0.222, 0.444, 0.667)] + [spine_top]
    L["pelvis"] = pelvis
    return L


def bottle_bone_head(L):
    """38.10: where acc_bottle starts in the rest pose. The bottle mesh sits on it with its base at the head
    and its axis up the bone, so the solver places the bottle by moving that one bone."""
    return Vector((0.0, L["pelvis"].y + 0.25, L["hip"].z - 0.25))


BOTTLE_BODY = 0.193  # m, base to the shoulder of a 750 ml bottle
BOTTLE_TOP = 0.217   # m, base to the top of the cap
BOTTLE_R = 0.037     # m, fits the 3.9 cm half opening of the cage (make_bike_models.bottle)


def bottle_part(L, scale=1.0):
    """38.10: the rider's bottle (Docs/konzept-fahrer.md 3.10), skinned to acc_bottle. Only this mesh rides
    with the rider; the bike carries the empty cage. The figure is scaled to the leg length at the end of
    build(), so the bottle is modelled at 1/scale to keep its real size in the game."""
    p = Part("bottle", {"acc_bottle": 1.0})
    base = bottle_bone_head(L)
    body_h, top_h, r = BOTTLE_BODY / scale, BOTTLE_TOP / scale, BOTTLE_R / scale
    # (radius, height): the rounded base, the straight body, the shoulder, the neck and the cap
    prof = [(0.0, 0.0), (r * 0.62, 0.004 / scale), (r * 0.92, 0.011 / scale), (r, 0.022 / scale),
            (r, body_h - 0.028), (r * 0.96, body_h - 0.010), (r * 0.62, body_h),
            (r * 0.52, body_h + 0.004 / scale), (r * 0.52, top_h - 0.012 / scale),
            (r * 0.40, top_h - 0.004 / scale), (0.0, top_h)]
    n = seg(20, 8)
    u, v = Vector((1.0, 0.0, 0.0)), Vector((0.0, 1.0, 0.0))
    rows, heights = [], []
    for rad, h in prof:
        c = base + Vector((0.0, 0.0, h))
        rows.append([p.v(c, (0.0, h / top_h))] if rad < 1e-6 else
                    [p.v(c + (u * math.cos(2 * math.pi * j / n) + v * math.sin(2 * math.pi * j / n)) * rad,
                         (j / n, h / top_h)) for j in range(n)])
        heights.append(h)
    for k in range(len(rows) - 1):
        a, b = rows[k], rows[k + 1]
        mat = TRIM if heights[k] < body_h - 1e-6 else DARK
        if len(a) == 1:
            for j in range(n):
                p.f((a[0], b[(j + 1) % n], b[j]), mat)
        elif len(b) == 1:
            for j in range(n):
                p.f((a[j], a[(j + 1) % n], b[0]), mat)
        else:
            p.grid([a, b], [mat])
    p.sharp = True
    return p


# Radius of the ponytail along its length: thin at the tie, fullest a hand below it, tapering to the tip
PONYTAIL_PROFILE = [(0.0, 0.006), (0.03, 0.017), (0.10, 0.026), (0.30, 0.025), (0.55, 0.019),
                    (0.75, 0.013), (0.90, 0.008), (1.0, 0.002)]
PONYTAIL_ROWS = 16  # stations from the tie to the tip; the bones split the tail at the same places
PONYTAIL_SPLIT = 1.0 / 3.0  # where ponytail_01 hands over to ponytail_02


def ponytail_radius(t):
    for (t0, r0), (t1, r1) in zip(PONYTAIL_PROFILE, PONYTAIL_PROFILE[1:]):
        if t <= t1:
            return lerp(r0, r1, (t - t0) / max(1e-6, t1 - t0))
    return PONYTAIL_PROFILE[-1][1]


def ponytail_curve(L, bvh, top):
    """38.12: the line the ponytail hangs on, from under the helmet rim down the back (top = the rim's
    height at the nape). Measured against the skin, then lifted off it: the tail lies on the jersey instead
    of being painted onto it, and the lift peaks in the middle so it reads as hanging free. The lift starts
    small under the rim, because a tail that swells there pushes out through the helmet shell above it.
    Both the mesh and the two bones built from it follow this line, so the tail bends where it is skinned."""
    bottom = top - 0.33
    pts = []
    for j in range(PONYTAIL_ROWS):
        t = j / (PONYTAIL_ROWS - 1)
        co, n = surface(bvh, (0.0, -1.0, lerp(top, bottom, t)), (0, 1, 0))
        if co is None:
            co, n = Vector((0.0, -0.12, lerp(top, bottom, t))), Vector((0, -1, 0))
        pts.append(co + n * (0.008 + 0.020 * smoothstep(t / 0.4)))
    return pts


def ponytail_part(L):
    """38.12: the ponytail of the "Zopf" hairstyle (Docs/konzept-fahrer.md 3.2, research 6). It rides on
    ponytail_01/02, which the pose aims with the swing of the ride and collapses for the short cut; the
    game also tucks it away under the time trial helmet, whose shell covers the nape."""
    p = Part("ponytail")
    pts = L["ponytail"]
    rows, ring_n = len(pts), seg(10, 5)
    grid = []
    for j, co in enumerate(pts):
        t = j / (rows - 1)
        tan = (pts[min(j + 1, rows - 1)] - pts[max(j - 1, 0)]).normalized()
        side = Vector((1.0, 0.0, 0.0))
        side = (side - tan * side.dot(tan)).normalized()
        up = tan.cross(side).normalized()
        # 38.12: the top third follows ponytail_01, the rest ponytail_02, smoothly in between
        w1 = 1.0 - smoothstep((t - 0.2) / 0.3)
        weight = {b: w for b, w in (("ponytail_01", w1), ("ponytail_02", 1.0 - w1)) if w > 0.001}
        r = ponytail_radius(t)
        row = []
        for i in range(ring_n):
            a = math.tau * i / ring_n
            # Slightly flattened, like a tail of hair rather than a rope
            row.append(p.v(co + side * math.cos(a) * r + up * math.sin(a) * r * 0.8, (i / ring_n, t), weight))
        grid.append(row)
    p.grid(grid, [HAIR] * (rows - 1))
    p.fan(grid[0], pts[0] - (pts[1] - pts[0]).normalized() * 0.004, HAIR, flip=True)
    p.fan(grid[-1], pts[-1] + (pts[-1] - pts[-2]).normalized() * 0.004, HAIR)
    return p


def build_rig(L, helmet_top, hat_curve=None):
    arm = bpy.data.armatures.new("RiderRig")
    rig = bpy.data.objects.new("RiderRig", arm)
    bpy.context.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    sp, hj, up = L["spine"], L["head_joint"], Vector((0, 0, 1))
    # The street figures (make_people_models.py) wear no cap: they get a short chain behind the head, so the
    # hat bones still exist on the skeleton their loops are authored on
    if not hat_curve:
        hat_curve = [hj + Vector((0.0, -0.08, 0.02)), hj + Vector((0.0, -0.10, -0.10)),
                     hj + Vector((0.0, -0.12, -0.18))]
    neck_mid = sp[4].lerp(hj, 0.5)
    joints = {"pelvis": (L["pelvis"], sp[0]), "spine_01": (sp[0], sp[1]), "spine_02": (sp[1], sp[2]),
              "spine_03": (sp[2], sp[3]), "spine_04": (sp[3], sp[4]), "neck_01": (sp[4], neck_mid),
              "neck_02": (neck_mid, hj), "head": (hj, Vector((0.0, hj.y, helmet_top))),
              # Contact and accessory helpers: where they sit in the rest pose only matters for the
              # accessories (they carry their parts); the solver places the others on the bike's points
              "ik_sit": (Vector((0.0, L["hip"].y - 0.02, L["hip"].z - 0.085)), Vector((0.0, L["hip"].y - 0.02, L["hip"].z - 0.035))),
              "acc_bottle": (bottle_bone_head(L), bottle_bone_head(L) + Vector((0.0, 0.0, 0.20)))}
    pony = L["ponytail"]
    joints["ponytail_01"] = (pony[0], pony[round(PONYTAIL_SPLIT * (len(pony) - 1))])
    joints["ponytail_02"] = (joints["ponytail_01"][1], pony[-1])
    for acc in ("acc_helmet_road", "acc_helmet_tt", "acc_hair_a", "acc_hair_b", "acc_hat"):
        joints[acc] = (hj.copy(), hj + up * 0.08)
    # 105.1: the two bones of the hat's drooping tail follow the same curve its mesh was built on; the first
    # bends where the cap folds over, the second carries the tip and the pompom
    hat_at = lambda t: hat_curve[round(t * (len(hat_curve) - 1))]
    joints["hat_tip_01"] = (hat_at(0.32), hat_at(0.66))
    joints["hat_tip_02"] = (hat_at(0.66), hat_at(1.0) + (hat_at(1.0) - hat_at(0.85)).normalized() * 0.02)
    joints["acc_glasses"] = (L["eye"].copy(), L["eye"] + Vector((0, 0.04, 0)))
    for side, sx in (("l", -1.0), ("r", 1.0)):
        m = lambda p: Vector((sx * p.x, p.y, p.z))
        f = {n: [m(p) for p in pts] for n, pts in L["fingers"].items()}
        joints.update({"clavicle_" + side: (m(Vector((0.025, sp[4].y + 0.03, L["shoulder"].z - 0.01))), m(L["shoulder"])),
                       "upperarm_" + side: (m(L["shoulder"]), m(L["elbow"])),
                       "lowerarm_" + side: (m(L["elbow"]), m(L["wrist"])),
                       "lowerarm_twist_01_" + side: (m(L["elbow"].lerp(L["wrist"], 0.5)), m(L["wrist"])),
                       "hand_" + side: (m(L["wrist"]), m(L["hand_end"])),
                       "thigh_" + side: (m(L["hip"]), m(L["knee"])),
                       "calf_" + side: (m(L["knee"]), m(L["ankle"])),
                       "foot_" + side: (m(L["ankle"]), m(L["ball"])),
                       "ball_" + side: (m(L["ball"]), m(L["toe"]))})
        for n, pts in f.items():
            for k in range(3):
                joints["%s_%02d_%s" % (n, k + 1, side)] = (pts[k], pts[k + 1])
        # Middle of the grip: in the palm, below the middle finger's knuckle
        palm = m(L["wrist"]).lerp(f["middle"][0], 0.8) + Vector((-sx * 0.015, 0, 0))
        joints["ik_grip_" + side] = (palm, palm + (f["middle"][0] - m(L["wrist"])).normalized() * 0.03)
    bones = {}
    for name, parent in BONES:
        b = arm.edit_bones.new(name)
        b.head, b.tail = joints[name]
        b.parent = bones[parent] if parent else None
        b.use_deform = name not in NO_AUTO
        bones[name] = b
    bpy.ops.object.mode_set(mode="OBJECT")
    return rig


def split_weights(body, rig):
    """38.3: the second neck bone and the forearm twist take a share of their parent's automatic weight,
    growing along it (twist: from the elbow to the wrist; neck: from its base to the skull)."""
    me = body.data
    for child, parent in SPLIT.items():
        src = body.vertex_groups.get(parent)
        dst = body.vertex_groups.get(child) or body.vertex_groups.new(name=child)
        b = rig.data.bones[parent if child == "neck_02" else child]
        a, z = (b.head_local, b.tail_local + (b.tail_local - b.head_local)) if child == "neck_02" else \
            (rig.data.bones[parent].head_local, b.tail_local)
        for v in me.vertices:
            w = next((g.weight for g in v.groups if g.group == src.index), 0.0)
            if w <= 0.0:
                continue
            t = min(1.0, max(0.0, (v.co - a).dot(z - a) / (z - a).length_squared))
            src.add([v.index], w * (1.0 - t), "REPLACE")
            dst.add([v.index], w * t, "REPLACE")
    for b in rig.data.bones:
        b.use_deform = not b.name.startswith("ik_")


def free_wrist(body, rig):
    """128.2: the thumb's root lies behind the wrist joint, so the automatic weights let it pull the forearm's skin and
    the glove's cuff along when it is aimed at the bar. Its share goes to the forearm at the cuff and is back in half
    a centimetre behind the joint: any later, and the ball of the thumb stays with the forearm when the wrist bends."""
    for side in ("l", "r"):
        arm = rig.data.bones["lowerarm_" + side]
        wrist, fore = rig.data.bones["hand_" + side].head_local, (arm.tail_local - arm.head_local).normalized()
        thumbs = {g.index: g for g in body.vertex_groups if g.name.startswith("thumb_") and g.name.endswith("_" + side)}
        lower = body.vertex_groups["lowerarm_" + side]
        for v in body.data.vertices:
            keep = smoothstep(((v.co - wrist).dot(fore) + 0.025) / 0.02)
            moved = 0.0
            for i, w in [(g.group, g.weight) for g in v.groups if g.group in thumbs]:
                if keep < 1.0:
                    thumbs[i].add([v.index], w * keep, "REPLACE")
                    moved += w * (1.0 - keep)
            if moved > 0.0:
                lower.add([v.index], moved, "ADD")


def free_spine(body, reach=0.10):
    """129.4: the automatic weights let collarbones and upper arms pull at the skin over the spine, a little and unevenly,
    and arms stretched forward creased the back along it. Their share there goes to the chest."""
    chest = body.vertex_groups["spine_04"]
    arms = {body.vertex_groups[n + s].index for n in ("clavicle", "upperarm") for s in ("_l", "_r")}
    for v in body.data.vertices:
        keep = smoothstep((abs(v.co.x) - 0.02) / reach)
        moved = 0.0
        for i, w in [(g.group, g.weight) for g in v.groups if g.group in arms]:
            if keep < 1.0:
                body.vertex_groups[i].add([v.index], w * keep, "REPLACE")
                moved += w * (1.0 - keep)
        if moved > 0.0:
            chest.add([v.index], moved, "ADD")


def add_helpers(body, rig):
    """129.4: at a bend of 110 degrees linear skinning kept 58 % of a joint's thickness: the skin between two bones takes
    the straight line between their two places. A helper bone at the joint turns by half (WLPose::Solve), and the shared
    part of each vertex's two weights goes to it: skin half way between the bones follows the helper alone."""
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    bones = rig.data.edit_bones
    for name, parent, child in HELPERS:
        b = bones.new(name)
        b.head = bones[child].head
        b.tail = b.head + (bones[child].tail - bones[child].head).normalized() * 0.05
        b.roll = bones[child].roll
        b.parent = bones[parent]
        b.use_connect = False
    bpy.ops.object.mode_set(mode="OBJECT")
    for name, parent, child in HELPERS:
        half = body.vertex_groups.new(name=name)
        a, b = body.vertex_groups[parent], body.vertex_groups[child]
        for v in body.data.vertices:
            w = {g.group: g.weight for g in v.groups}
            shared = min(w.get(a.index, 0.0), w.get(b.index, 0.0))
            if shared > 0.005:
                half.add([v.index], 2.0 * shared, "REPLACE")
                a.add([v.index], w[a.index] - shared, "REPLACE")
                b.add([v.index], w[b.index] - shared, "REPLACE")


def skin_body(body, eyes, rig):
    """Heat weights on the base cage; subdividing later interpolates them."""
    bpy.ops.object.select_all(action="DESELECT")
    body.select_set(True)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    for m in body.modifiers:
        m.show_viewport = False
    bpy.ops.object.parent_set(type="ARMATURE_AUTO")
    for m in body.modifiers:
        m.show_viewport = True
    free_wrist(body, rig)
    split_weights(body, rig)
    for e in eyes:
        e.vertex_groups.new(name="head").add(range(len(e.data.vertices)), 1.0, "REPLACE")


def apply_detail(body, lod):
    multires = next((m for m in body.modifiers if m.type == "MULTIRES"), None)
    # All levels keep the sculpted body (multires 1). 38.3: the high level no longer adds a subdivision
    # on top (281 k instead of ~106 k triangles looked the same close up). What separates the levels is
    # the decimate target and the segment count of the kit parts.
    bpy.context.view_layer.objects.active = body
    if multires:
        multires.levels = 1
        bpy.ops.object.modifier_apply(modifier=multires.name)


def tri_count(obj):
    return sum(len(p.vertices) - 2 for p in obj.data.polygons)


def collapse(obj, target, group=None, invert=False):
    """Decimate to `target` triangles. The modifier's ratio counts the whole mesh; a vertex group only
    decides which triangles may go (inverted: the rest), so a target beyond what that region holds is
    simply not reached."""
    tris = tri_count(obj)
    if tris <= target:
        return
    bpy.context.view_layer.objects.active = obj
    mod = obj.modifiers.new("Decimate", "DECIMATE")
    mod.ratio = target / tris
    if group:
        mod.vertex_group = group
        mod.invert_vertex_group = invert
    bpy.ops.object.modifier_apply(modifier=mod.name)


def face_group(obj, head_z):
    """Vertex group of everything above the neck; built fresh for each pass because the collapse
    sometimes takes the group with it when it applies the modifier."""
    leftover = obj.vertex_groups.get("Face")
    if leftover:
        obj.vertex_groups.remove(leftover)
    group = obj.vertex_groups.new(name="Face")
    group.add([v.index for v in obj.data.vertices if v.co.z > head_z], 1.0, "REPLACE")
    return group.name


def decimate_head(obj, body_tris, head_tris, head_z):
    """Body and head each keep their own budget: the torso and legs are large and smooth at any count,
    the face needs its rings or it turns into a wedge. Two passes, each restricted to one region, so
    the shared rings at the neck never move in both directions. The modifier's ratio is a target for the
    whole mesh, so each pass aims at the other region staying as it is. Both budgets are soft, because
    the faces along the neck line belong to both counts."""
    head = sum(len(p.vertices) - 2 for p in obj.data.polygons
               if min(obj.data.vertices[i].co.z for i in p.vertices) > head_z)
    collapse(obj, head + body_tris, face_group(obj, head_z), invert=True)
    collapse(obj, tri_count(obj) - head + head_tris, face_group(obj, head_z))
    leftover = obj.vertex_groups.get("Face")
    if leftover:
        obj.vertex_groups.remove(leftover)


def relax_chest(body, L, reach=0.05, strength=0.5):
    """38.12: the female jersey bridges the bust instead of following it (Docs/konzept-fahrer.md 3.2). The
    front of the chest is relaxed before the kit is cut, so the fabric reads as cloth over a body rather
    than painted skin. A falloff keeps the neckline, the armpits and the back out of it; the collar is
    measured afterwards on the untouched skin above.
    A Laplacian round spreads by one edge length, so the count follows the mesh's own resolution instead of
    a guessed number: it runs on the detailed body before decimation, and the count aims the diffusion
    path at `reach` metres."""
    z0, z1 = L["hip"].z + 0.10, L["neck_base"] - 0.045

    def inside(co):
        return z0 < co.z < z1 and abs(co.x) < 0.20 and co.y > 0.0

    def falloff(co):
        return (smoothstep((co.z - z0) / 0.06) * smoothstep((z1 - co.z) / 0.06)
                * smoothstep(co.y / 0.04) * (1.0 - smoothstep((abs(co.x) - 0.12) / 0.08)))

    bm = bmesh.new()
    bm.from_mesh(body.data)
    bm.verts.ensure_lookup_table()
    region = [v for v in bm.verts if inside(v.co) and falloff(v.co) > 0.0 and v.link_edges]
    edges = [e.calc_length() for v in region for e in v.link_edges if inside(e.other_vert(v).co)]
    step = sum(edges) / len(edges) if edges else 0.02
    rounds = max(4, min(400, int(round((reach / (step * math.sqrt(strength))) ** 2))))
    if os.environ.get("WL_DEBUG"):
        print("WL relax chest: %d verts, %.1f mm edges, %d rounds (%.1f cm reach)"
              % (len(region), step * 1000, rounds, reach * 100))
    for _ in range(rounds):
        moves = {}
        for v in region:
            w = falloff(v.co)
            avg = sum((e.other_vert(v).co for e in v.link_edges), Vector()) / len(v.link_edges)
            moves[v] = (avg - v.co) * (strength * w)
        for v, d in moves.items():
            v.co += d
    bm.to_mesh(body.data)
    bm.free()


def loosen_jersey(body, L, push, rounds=30):
    """129.4: the torso as cloth over a body: the muscles smoothed away (Taubin: a shrinking and a growing step by turns, so
    the volume stays; everything finer than about 9 cm goes, at 12 mm an edge) and the surface lifted by push metres.
    Fades out towards hem, neckline and armpits, where the bands sit on the skin."""
    me = body.data
    co = np.empty(3 * len(me.vertices))
    me.vertices.foreach_get("co", co)
    co = co.reshape(-1, 3)
    edge = np.empty(2 * len(me.edges), dtype=np.int64)
    me.edges.foreach_get("vertices", edge)
    a, b = edge[0::2], edge[1::2]
    z0, z1 = L["hip"].z + 0.10, L["neck_base"] - 0.045

    def step(x):
        x = np.clip(x, 0.0, 1.0)
        return x * x * (3.0 - 2.0 * x)
    w = step((co[:, 2] - z0) / 0.05) * step((z1 - co[:, 2]) / 0.06) * (1.0 - step((np.abs(co[:, 0]) - 0.11) / 0.06))
    use = (w[a] > 0.0) | (w[b] > 0.0)
    a, b = a[use], b[use]
    n = len(co)
    count = np.maximum(np.bincount(a, minlength=n) + np.bincount(b, minlength=n), 1)
    for k in range(rounds):
        mean = np.stack([(np.bincount(a, co[b, i], n) + np.bincount(b, co[a, i], n)) / count for i in range(3)], axis=1)
        co += (mean - co) * (w * (0.5 if k % 2 == 0 else -0.546))[:, None]
    me.vertices.foreach_set("co", co.ravel())
    me.update()
    normal = np.empty(3 * n)
    me.vertices.foreach_get("normal", normal)
    co += normal.reshape(-1, 3) * (push * w)[:, None]
    me.vertices.foreach_set("co", co.ravel())
    me.update()
    print("WL jersey: %d verts loosened" % int((w > 0.0).sum()))


# ----------------------------------------------------------------------------------------------------
# Kit: material zones cut into the body

BONE_RADIUS = {"pelvis": 0.13, "spine_01": 0.13, "spine_02": 0.13, "spine_03": 0.13, "spine_04": 0.12,
               "neck_01": 0.055, "head": 0.08, "upperarm": 0.045, "lowerarm": 0.035, "hand": 0.025,
               "thigh": 0.075, "calf": 0.05, "foot": 0.035, "ball": 0.025}


def plane_side(co, plane):
    return (co - plane[0]).dot(plane[1])


class Zones:
    """Cut planes in the rest pose, derived from the landmarks; one table drives cuts and colors."""

    def __init__(self, L, rig):
        self.L = L
        # Only the core bones: fingers, twist and helpers would split the zone table into pieces
        self.segments = [(b.name, b.head_local.copy(), b.tail_local.copy()) for b in rig.data.bones if b.name in CORE_NAMES]
        sh, el, wr = L["shoulder"], L["elbow"], L["wrist"]
        hip, knee, ankle = L["hip"], L["knee"], L["ankle"]
        # The neckline is a crew neck: a plane through the neck base cut the shoulder slopes, which are
        # 30 cm apart at that height, so the first version opened the shirt from shoulder to shoulder like
        # a boat neck. Cuts round the neck (cylinder, ellipsoid) do not work either: the edge runs along the
        # crease where the neck meets the shoulders, and every cut surface grazing it came apart into two
        # rings or a zigzag. The neckline is therefore measured on the skin instead (collar_ring): `neck` is
        # the axis it runs around and a first guess of its radius, `neckline` the height it runs at, dropping
        # towards the front as a crew neck does. It runs 2.4 cm above the neck base, 1.3 cm under the chin of
        # both bodies; higher and the front rays leave the neck and follow the jaw.
        # It has to run close under the chin too: the shoulder plate is flat from the neck out to the arms,
        # so a ring drawn lower down grazes it and the collar opens 20 cm wide again, while the same ring
        # 2.4 cm up the neck (where the plate is behind it) measures the neck itself, 12..16 cm across
        self.neck = (Vector((0, (L["head_joint"].y + L["spine"][4].y) / 2, L["neck_base"])), 0.062)
        self.neckline = (Vector((0, self.neck[0].y, L["neck_base"] + 0.024)), Vector((0, 0.10, 1)).normalized())
        self.neck_r = None  # radius and height of the measured ring per angle, set by collar_ring
        self.neck_z = None
        # Jersey hem a hand above the hip joint, dropping a little at the back
        self.hem = (Vector((0, 0, hip.z + 0.085)), Vector((0, -0.15, 1)).normalized())
        self.sides = {}
        for side, sx in (("l", -1.0), ("r", 1.0)):
            m = lambda p: Vector((sx * p.x, p.y, p.z))
            arm = (m(el) - m(sh)).normalized()
            fore = (m(wr) - m(el)).normalized()
            thigh = (m(knee) - m(hip)).normalized()
            calf = (m(ankle) - m(knee)).normalized()
            self.sides[side] = dict(
                sleeve=(m(sh).lerp(m(el), 0.52), arm),
                # 129.5: the armhole seam, from the top of the shoulder down to the armpit
                armhole=(m(sh) + Vector((-0.003 * sx, 0, -0.115)), Vector((0.99 * sx, 0, 0.13)).normalized()), glove=(m(wr) - fore * GLOVE_CUFF, fore),
                fingers=self.finger_cuts(L["fingers"], m), shorts=(m(knee).lerp(m(hip), 0.30), thigh),
                sock=(m(ankle) - calf * 0.125, calf))
        self.shoe_top = ankle.z - 0.004
        self.rim, self.rim_c = None, None

    @staticmethod
    def finger_cuts(fingers, m):
        """128.2: per finger its joints and the plane its glove ends at, short of the middle joint (the thumb's at
        its middle one). One plane across the hand covered the thumb to its tip and the little finger further than the others."""
        out = []
        for name, pts in fingers.items():
            pts = [m(p) for p in (pts[1:] if name == "thumb" else pts)]
            out.append((pts, (pts[0].lerp(pts[1], 0.0 if name == "thumb" else 0.75), (pts[1] - pts[0]).normalized())))
        return out

    def bare_finger(self, co, cuts):
        def off(pts):
            best = 9.0
            for a, b in zip(pts, pts[1:]):
                f = min(1.0, max(0.0, intersect_point_line(co, a, b)[1]))
                best = min(best, (co - a.lerp(b, f)).length)
            return best
        return plane_side(co, min(cuts, key=lambda c: off(c[0]))[1]) > 0

    def bone(self, co):
        """Nearest bone segment: a geometric segmentation that does not wobble with the skin weights."""
        best, name = 9.0, "pelvis"
        for n, a, b in self.segments:
            ab = b - a
            t = min(1.0, max(0.0, (co - a).dot(ab) / ab.length_squared))
            # Minus the limb's own thickness, or the flank under the armpit counts as arm
            d = (co - (a + ab * t)).length - BONE_RADIUS[n.rsplit("_", 1)[0] if n[-2] == "_" else n]
            if d < best:
                best, name = d, n
        return name

    def neck_index(self, co):
        """Index into the measured collar ring for the direction of a point from the neck axis."""
        d = co - self.neck[0]
        return int((math.atan2(d.y, d.x) % math.tau) / math.tau * len(self.neck_r))

    def in_neck(self, co, pts=None):
        """Inside the neckline: within the measured radius and above the ring at that angle. The height
        half matters at the front, where the chest below the collar is narrow as well; the radius alone
        painted a strip of skin down the sternum. The jaw and chin are wider than the ring and belong to
        spine_04, not to the neck, so above_neck covers them.
        A face counts when one corner is within the radius, but the height is judged by its centre: by the
        corners a face at the front, where the neckline drops, already counted as skin with its centre a
        full face below the ring, and that showed as a skin wedge under the band. The radius stays
        corner-based, or the edge climbs the neck in spikes. Before collar_ring measured the ring, the
        first guess of the radius stands."""
        d = co - self.neck[0]
        if self.neck_r is None:
            return math.hypot(d.x, d.y) < self.neck[1]
        pts = pts or (co,)
        if not any(math.hypot(p.x - self.neck[0].x, p.y - self.neck[0].y) < self.neck_r[self.neck_index(p)]
                   for p in pts):
            return False
        return co.z > self.neck_z[self.neck_index(co)]

    def above_neck(self, co):
        """Above the neckline and in front of the neck axis: the chin and jaw, which the body weights to
        spine_04 (the nearest bone segment is the neck's) and which reach wider than the collar ring at
        their sides. Without this the jaw sides came back as shirt. Judged by the face centre, as the
        lowest corner already is for the hair: by its corners the rule also painted the chest under the
        band, which then showed as a sliver of skin below it."""
        if self.neck_r is None:
            return False
        return co.z > self.neck_z[self.neck_index(co)] + 0.002 and co.y > self.neck[0].y + 0.02

    def material(self, co, bone, low, pts=None):
        """Kit slot of a body face from its centre, its lowest corner and its nearest bone; pts are the
        face's corners for the boundaries that follow the face grid."""
        if bone == "head":
            # Short dark hair under the helmet, so the vents and the gap at the rim show no bald scalp. The whole
            # face has to be under the shell: judged by its centre, the coarse levels showed hair teeth at the rim
            if self.rim and low.z > self.rim(math.atan2(low.x, low.y - self.rim_c.y)) + 0.004:
                return HAIR
            return SKIN
        # Crew neck: skin inside the measured neckline, the neck itself, and the chin and jaw above it —
        # the body weights those to spine_04, so they cannot be placed by the bone alone
        if (self.in_neck(co, pts) or bone == "neck_01"
                or (bone.startswith("spine") and self.above_neck(co))):
            return SKIN
        if bone.startswith("spine") or bone == "pelvis":
            return JERSEY if plane_side(co, self.hem) > 0 else SHORTS
        part, side = bone.rsplit("_", 1)
        z = self.sides[side]
        if part == "thigh" and plane_side(co, self.hem) > 0:
            return JERSEY
        if part == "upperarm":
            # 129.4: the flank under the armpit can lie nearer to the arm than to the spine; it is no arm, and showed as
            # specks of skin in the jersey
            return JERSEY if plane_side(co, z["sleeve"]) < 0 or abs(co.x) < self.L["shoulder"].x else SKIN
        if part == "lowerarm":
            if plane_side(co, z["glove"]) <= 0:
                return SKIN
        if part in ("hand", "lowerarm"):  # the thumb counts as forearm, the thicker of the two
            return SKIN if self.bare_finger(co, z["fingers"]) else GLOVE
        if part == "thigh":
            return SHORTS if plane_side(co, z["shorts"]) < 0 else SKIN
        return SOCKS if plane_side(co, z["sock"]) > 0 else SKIN  # calf, foot, ball

    def cuts(self):
        """(plane, centre, radius, bones, band) per cut; band = (material rows, along axis, profile).
        The neckline is no cut: it is measured on the skin by collar_ring."""
        out = [(self.hem, self.hem[0], 0.30, {"pelvis", "spine_01", "spine_02", "spine_03", "thigh_l", "thigh_r"},
                "hem")]
        for side, z in self.sides.items():
            out += [(z["sleeve"], z["sleeve"][0], 0.075, {"upperarm_" + side, "spine_04"}, "cuff"),
                    (z["armhole"], z["armhole"][0] + Vector((0, 0, 0.08)), 0.10, {"upperarm_" + side, "spine_03", "spine_04"}, None),
                    (z["glove"], z["glove"][0], 0.06, {"lowerarm_" + side, "hand_" + side}, "glove"),
                    (z["shorts"], z["shorts"][0], 0.11, {"thigh_" + side, "pelvis"}, "gripper"),
                    (z["sock"], z["sock"][0], 0.08, {"calf_" + side, "foot_" + side}, "sock")]
            # the lowest level is seen from 30 m: no hem there
            out += [(cut, cut[0], 0.012, {"hand_" + side, "lowerarm_" + side}, "finger" if RES > 0.2 else None) for _, cut in z["fingers"]]
        return out


# Band profiles: rows of (along the cut normal, out along the surface normal, material of the strip
# from the previous row). The first and last rows sit just under the skin so no gap opens.
BANDS = {
    # The collar is jersey to its rolled top edge: as a white trim it read as a broken white ring,
    # because the edge dips into the skin where the neck is narrower than the band's reach. It reaches
    # 16 mm down and 17 mm up: the neckline follows the face grid, and the faces at the collar are up to
    # a centimetre and a half tall on the coarse level, so a narrower band let skin show under it.
    "collar": [(-0.016, -0.0015, None), (-0.016, 0.0025, JERSEY), (0.002, 0.003, JERSEY),
               (0.010, 0.003, JERSEY), (0.016, 0.002, JERSEY), (0.017, -0.0015, JERSEY)],
    "hem": [(-0.010, -0.0015, None), (-0.010, 0.002, JERSEY), (0.003, 0.0025, JERSEY), (0.004, -0.0015, JERSEY)],
    "cuff": [(-0.014, -0.0015, None), (-0.014, 0.0025, TRIM), (0.004, 0.003, TRIM), (0.005, -0.0015, TRIM)],
    # 128.2: the hem round each finger of the glove
    "finger": [(-0.002, -0.0015, None), (-0.002, 0.0011, GLOVE), (0.002, 0.0011, GLOVE), (0.003, -0.0015, GLOVE)],
    # The glove's edge: a 10 mm cuff on the forearm, GLOVE_CUFF behind the wrist. Narrower than the jersey
    # trims and sunk deeper at both ends, because the wrist bends here.
    "glove": [(-0.003, -0.004, None), (-0.003, 0.0025, TRIM), (0.006, 0.0025, TRIM), (0.007, -0.004, TRIM)],
    "gripper": [(-0.020, -0.0015, None), (-0.020, 0.0025, SHORTS), (0.003, 0.003, SHORTS),
                (0.004, -0.0015, SHORTS)],
    "sock": [(-0.003, -0.0015, None), (-0.003, 0.0022, SOCKS), (0.016, 0.0022, SOCKS), (0.017, -0.0015, SOCKS)],
}


def cut_kit(body, zones):
    """Bisect the body along every kit edge, color its faces and return the cut loops for the bands."""
    bm = bmesh.new()
    bm.from_mesh(body.data)
    cache = {}

    def face_bone(f):
        c = f.calc_center_median().freeze()
        if c not in cache:
            cache[c] = zones.bone(c)
        return cache[c]
    loops = []
    for plane, centre, radius, bones, band in zones.cuts():
        faces = [f for f in bm.faces if (f.calc_center_median() - centre).length < radius * 1.6
                 and min(plane_side(v.co, plane) for v in f.verts) < 0 < max(plane_side(v.co, plane) for v in f.verts)
                 and face_bone(f) in bones]
        geom = list({e for f in faces for e in f.edges}) + faces + list({v for f in faces for v in f.verts})
        res = bmesh.ops.bisect_plane(bm, geom=geom, plane_co=plane[0], plane_no=plane[1], dist=0.0004)
        cut_verts = [g for g in res["geom_cut"] if isinstance(g, bmesh.types.BMVert)]
        if band and len(cut_verts) >= 3:
            loops.append((band, plane, cut_verts))
    bm.normal_update()
    seam = bm.faces.layers.int.new("Sleeve")  # for cylindrical_uv
    for f in bm.faces:
        f[seam] = int(any(plane_side(f.calc_center_median(), z["armhole"]) > 0 for z in zones.sides.values()))
        f.material_index = zones.material(f.calc_center_median(), face_bone(f),
                                          min((v.co for v in f.verts), key=lambda c: c.z),
                                          [v.co for v in f.verts])
    # Feet go: the shoes enclose them
    doomed = [f for f in bm.faces if face_bone(f).split("_")[0] in ("foot", "ball", "calf")
              and all(v.co.z < zones.shoe_top for v in f.verts)]
    bmesh.ops.delete(bm, geom=doomed, context="FACES")
    # Keep only band loops whose vertices survived, in the order they run along the cut edges
    ordered = []
    for band, plane, verts in loops:
        verts = [v for v in verts if v.is_valid]
        if len(verts) < 3:
            continue
        ring = cut_loop(verts)
        if len(ring) < 3:
            continue
        # The walk starts anywhere and may run either way; the strip's faces need the ring the way the old
        # angle sort gave it, counter-clockwise about the band axis, or their outside faces the body
        area = sum((v.co.cross(ring[(i + 1) % len(ring)].co) for i, v in enumerate(ring)), Vector())
        if area.dot(plane[1]) < 0:
            ring.reverse()
        ordered.append((band, plane[1].copy(), [(v.co.copy(), v.normal.copy()) for v in ring]))
    bm.to_mesh(body.data)
    bm.free()
    return ordered


def cut_loop(verts):
    """The cut vertices in the order they run along the cut, walked from edge to edge. 38.5: it used to
    sort them by angle around their centre, which folds the strip where the cut is not star-shaped about
    that centre — at the wrist the thumb's base leaves a notch, and the glove's white edge came out with a
    tear on the thumb side. The walk keeps the loop's own order, and takes the longest of the pieces a
    bisect can leave (the coarse levels left slivers at the sleeve)."""
    left = set(verts)
    comps = []
    while left:
        stack, comp = [left.pop()], []
        while stack:
            x = stack.pop()
            comp.append(x)
            for e in x.link_edges:
                o = e.other_vert(x)
                if o in left:
                    left.remove(o)
                    stack.append(o)
        comps.append(comp)
    comp = max(comps, key=len)
    members = set(comp)
    adj = {v: [e.other_vert(v) for e in v.link_edges if e.other_vert(v) in members] for v in comp}
    ring, seen, prev = [], set(), None
    cur = next((v for v in adj if len(adj[v]) == 1), next(iter(adj)))
    while cur is not None and cur not in seen:
        ring.append(cur)
        seen.add(cur)
        prev, cur = cur, next((v for v in adj[cur] if v is not prev and v not in seen), None)
    return ring


# ----------------------------------------------------------------------------------------------------
# Generated parts

class Part:
    """Vertices, faces, materials, UVs and weights of one generated piece."""

    def __init__(self, name, weight=None):
        self.name = name
        self.verts, self.faces, self.mats, self.uvs, self.weights = [], [], [], [], []
        self.weight = weight  # fixed weight for every vertex, or None to look it up on the body
        self.sharp = False

    def v(self, co, uv=(0.0, 0.0), weight=None):
        self.verts.append(Vector(co))
        self.uvs.append(uv)
        self.weights.append(weight)  # 38.12: a vertex's own weights, else the part's or the body lookup
        return len(self.verts) - 1

    def f(self, idx, mat):
        self.faces.append(tuple(idx))
        self.mats.append(mat)

    def grid(self, rows, mats, closed=True):
        """Bridge consecutive rows of vertex indices; mats[i] colors the strip from row i to i+1."""
        for i in range(len(rows) - 1):
            a, b = rows[i], rows[i + 1]
            n = len(a)
            for j in range(n if closed else n - 1):
                k = (j + 1) % n
                self.f((a[j], a[k], b[k], b[j]), mats[i])

    def fan(self, ring, centre_co, mat, flip=False, weight=None):
        # 105.1: a fan centre may belong to a different bone than the part (the pompom's poles ride the
        # last tip bone, the ring around them does too)
        c = self.v(centre_co, weight=weight)
        n = len(ring)
        for j in range(n):
            k = (j + 1) % n
            self.f((ring[k], ring[j], c) if flip else (ring[j], ring[k], c), mat)


def band_part(loops, body_bvh, weight_of=None):
    """A band is a strip of the skin raised off it. 38.5: it used to be lifted by a fixed offset from the
    loop centre, which on a curved surface (the wrist has a 15 mm radius) sank the rows at the end of the
    strip into the skin: the glove poked through the white cuff in a fist as a ring of teeth. Each row now
    takes the skin's radius at its station (nearest point on the body) and sits that radius plus the offset
    out along the ring's own radial; keeping the radial stops a row folding over another where the surface
    creases at the thumb."""
    p = Part("bands")

    def cuff_weight(co):
        """128.2: the glove's cuff never follows the thumb; on the low level the skin's long faces still carry its share here."""
        out = {}
        for n, w in weight_of(co).items():
            n = "lowerarm_" + n[-1] if n.startswith("thumb_") else n
            out[n] = out.get(n, 0.0) + w
        return out
    for band, axis, ring in loops:
        prof = BANDS[band]
        step = max(1, int(round(len(ring) / max(8, len(ring) * RES))))
        ring = ring[::step]
        rows = []
        centre = sum((co for co, _ in ring), Vector()) / len(ring)
        for along, out, _ in prof:
            row = []
            for i, (co, _) in enumerate(ring):
                nn = co - centre
                nn = (nn - axis * nn.dot(axis)).normalized()
                # The skin's radius at this station, not the ring's: that is the sag the strip needs to
                # clear. A radius keeps every row on the ring's own radial line, so no row can fold over
                # another where the surface creases (the thumb at the wrist)
                hit = body_bvh.find_nearest(co + axis * along + nn * out)
                radius = (hit[0] - (centre + axis * along)).dot(nn) if hit[0] is not None else (co - centre).dot(nn)
                at = centre + axis * along + nn * (radius + out)
                row.append(p.v(at, (i / len(ring), along * 10), cuff_weight(at) if band == "glove" and weight_of else None))
            rows.append(row)
        p.grid(rows, [m for _, _, m in prof[1:]])
    return p


def surface(bvh, origin, direction):
    hit = bvh.ray_cast(Vector(origin), Vector(direction).normalized(), 2.0)
    return (hit[0], hit[1]) if hit[0] is not None else (None, None)


def collar_ring(bvh, zones, steps=96):
    """Neckline and its collar band, measured on the skin: from the neck axis outward at the collar
    height, once per angle. Also leaves the radii behind, because the shirt's edge is where this ring
    runs (Zones.in_neck). Ninety-six steps, because both builders thin the ring again: band_part by RES,
    the figures by taking every third point. At 48 the collar came out as a sixteen-sided loop and its
    edge waved."""
    c, n = zones.neckline
    ring = []
    for i in range(steps):
        a = math.tau * i / steps
        d = Vector((math.cos(a), math.sin(a), 0))
        z = c.z - n.y / n.z * zones.neck[1] * d.y  # the neckline drops towards the front
        co, nrm = surface(bvh, Vector((c.x, c.y, z)) + d * 0.02, d)
        assert co is not None, "collar ring: the ray to the neck at %d degrees missed" % round(360 * i / steps)
        ring.append((co + nrm * 0.0006, nrm))
    zones.neck_r = [math.hypot(co.x - zones.neck[0].x, co.y - zones.neck[0].y) for co, _ in ring]
    zones.neck_z = [co.z for co, _ in ring]
    return ring


def ribbon(p, pts, normals, width, thick, mat, closed=False):
    """Flat strip along pts lying on a surface with the given normals. closed joins the last cross-section
    back to the first and leaves the end caps off: a collar is a ring, an open strip left a gap of one
    segment behind the neck."""
    rows = []
    count = len(pts)
    for i, (c, n) in enumerate(zip(pts, normals)):
        if closed:
            t = (pts[(i + 1) % count] - pts[i - 1]).normalized()
        else:
            t = (pts[min(i + 1, count - 1)] - pts[max(i - 1, 0)]).normalized()
        s = n.cross(t).normalized() * (width * 0.5)
        rows.append([p.v(c - s, (0, i)), p.v(c + s, (1, i)), p.v(c + s + n * thick, (1, i)),
                     p.v(c - s + n * thick, (0, i))])
    if closed:
        rows.append(rows[0])
    p.grid(rows, [mat] * (len(rows) - 1))
    if not closed:
        p.f(rows[0][::-1], mat)
        p.f(rows[-1], mat)


def zipper_part(bvh, zones):
    p = Part("zipper")
    z0 = zones.hem[0].z + 0.012
    z1 = zones.neck_z[len(zones.neck_z) // 4] - 0.006  # up to the collar ring, measured at the front
    pts, nors = [], []
    for i in range(seg(40, 14)):
        z = lerp(z0, z1, i / (seg(40, 14) - 1))
        co, n = surface(bvh, (0, 1.0, z), (0, -1, 0))
        if co is not None:
            pts.append(co + n * 0.0012)
            nors.append(n)
    ribbon(p, pts, nors, 0.007, 0.0016, TRIM)
    top, n = pts[-1], nors[-1]
    ribbon(p, [top + n * 0.002, top + n * 0.003 - Vector((0, 0, 0.022))], [n, n], 0.008, 0.002, TRIM)
    return p


def pockets_part(bvh, zones):
    """Three rear pockets: bulging panels, a dark opening along the top and a light piping."""
    p = Part("pockets")
    # Pocket bottom about 2.5 cm above the hem origin, so the lower edge clears the hem band
    z0 = zones.hem[0].z + zones.hem[1].y / zones.hem[1].z * -0.12 + 0.008
    z1 = z0 + 0.15
    nu, nv = seg(14, 3), seg(12, 2)
    # Spread the three pockets over the middle of the back, whatever the body's width
    width = 0.0
    for i in range(1, 40):
        co, _ = surface(bvh, (i * 0.005, -1.0, z0 + 0.05), (0, 1, 0))
        if co is None or co.y > -0.02:
            break
        width = i * 0.005
    pitch = width * 0.62
    for k in (-1, 0, 1):
        xa, xb = k * pitch - pitch * 0.48, k * pitch + pitch * 0.48
        front, back = [], []
        for j in range(nv + 1):
            fr, bk = [], []
            v = 0.95 * j / (nv - 1) if j < nv else 1.0  # the last strip is the piping
            for i in range(nu + 1):
                u = i / nu
                x = lerp(xa, xb, u)
                z = lerp(z0, z1, v) + 0.003 * math.cos((x / 0.15) * math.pi)
                co, n = surface(bvh, (x, -1.0, z), (0, 1, 0))
                if co is None:
                    co, n = Vector((x, -0.12, z)), Vector((0, -1, 0))
                depth = 0.009 * math.sin(math.pi * u) ** 0.35 * v ** 0.6
                fr.append(p.v(co + n * (0.0012 + depth), (u, v)))
                bk.append(p.v(co + n * 0.0002, (u, v)))
            front.append(fr)
            back.append(bk)
        for j in range(nv):
            for i in range(nu):
                mat = TRIM if j == nv - 1 else JERSEY
                p.f((front[j][i], front[j][i + 1], front[j + 1][i + 1], front[j + 1][i]), mat)
        # Opening: from the top edge of the panel back down to the jersey, dark like a shadow
        top_f, top_b = front[nv], back[nv]
        for i in range(nu):
            p.f((top_f[i], top_f[i + 1], top_b[i + 1], top_b[i]), DARK)
    return p


def helmet_part(head_bvh, L, vents, tt=False):
    """Shell offset from the skull, cut at the brow, above the ears and low at the back, with a liner.

    38.7: the time trial helmet is a second shell on acc_helmet_tt — no vents, over the ears, with a short
    tail and a visor down to the cheeks. The game shows it on the time trial bike instead of the road
    helmet and hides the glasses for it (WLPose::HiddenAccessoriesForModel)."""
    p = Part("helmet_tt" if tt else "helmet", {"acc_helmet_tt" if tt else "acc_helmet_road": 1.0})
    eye, ear = L["eye"], L["ear"]
    c = Vector((0.0, lerp(ear.y, eye.y, 0.45), eye.z + 0.005))
    # The brow sits above the eye, but cartoon eyes are twice the size of real ones. The centre sits over the
    # skull and the back stops at the occiput: further back and lower, the helmet looked worn back. With the
    # centre forward the side rim has to clear the ear top, lower the shell caught it and flared out there
    # 38.14: fit rule 1 (Docs/konzept-fahrer.md 3.9): the rim runs horizontally one to two finger widths
    # above the brows. The brow ridge is the skin just above the eye, 6 mm past its top here.
    brow = eye.z + min(L["eye_r"], 0.03) + 0.006
    z_front = brow + 0.018
    if tt:
        # The rim stays just above the ears like the road helmet's: lower it and the shell follows the ear
        # bulge and the rim outline waves. The aero look comes from the smooth shell without vents, the
        # stubby tail (research: long tails cost drag whenever the head moves) and the visor
        z_side, z_back = L["ear_top"] + 0.012, ear.z - 0.006
        na, nv = seg(64, 10), seg(24, 6)
        shell, tail, crown = 0.020, 0.030, -0.005
    else:
        # 38.14: fit rules 2 and 3: the shell sits 20-25 mm past the skull (21 mm) and bows down over the
        # nape (10 mm below the ear line) instead of stopping at eye height
        # 100.6: the longer tail carries the back rim along its downward ray, so it starts 5 mm higher
        z_side, z_back = L["ear_top"] + 0.014, ear.z - 0.005
        na, nv = seg(128, 16), seg(40, 5)
        # 100.6: an aero road helmet: a 3 cm tail, of which the Kamm cut (below) takes 14 mm, so the shell runs
        # about 1 cm further back than before and ends flat
        shell, tail, crown = 0.021, 0.030, -0.004

    def rim(phi):
        t = abs(phi) / math.pi
        return lerp(z_front, z_side, smoothstep(t / 0.5)) if t < 0.5 else lerp(z_side, z_back, smoothstep((t - 0.5) / 0.5))

    def hit_r(d):
        co, _ = surface(head_bvh, c + d * 0.4, -d)  # from outside in: the outermost skin
        return (co - c).length if co is not None else 0.09

    outer, inner = [], []
    radial, rim_th = [], {}
    for j in range(nv):
        radial.append([])
        for i in range(na):
            phi = -math.pi + 2.0 * math.pi * i / na
            r0 = hit_r(Vector((math.sin(phi), math.cos(phi), 0.0)))
            th0 = math.asin(max(-0.95, min(0.95, (rim(phi) - c.z) / (r0 + 0.02))))
            th = lerp(th0, math.radians(86), (j / nv) ** 0.9)
            rim_th[i] = th0
            d = Vector((math.sin(phi) * math.cos(th), math.cos(phi) * math.cos(th), math.sin(th)))
            radial[j].append((d, hit_r(d)))
    # Smooth the skull radius around each ring so ears and brows do not dent the shell
    for j in range(nv):
        rs = [r for _, r in radial[j]]
        for _ in range(3):
            rs = [max(rs[i], (rs[i - 1] + rs[i] + rs[(i + 1) % na]) / 3) for i in range(na)]
        radial[j] = [(d, r) for (d, _), r in zip(radial[j], rs)]
    for j in range(nv):
        orow, irow = [], []
        for i, (d, r) in enumerate(radial[j]):
            # 100.6: a 3 cm tail, of which the Kamm cut takes the last 14 mm; before, 5 cm past the skull made the
            # helmet look worn back
            aero = tail * max(0.0, -d.y) ** 2.5 + crown * max(0.0, d.z) ** 4
            uv = (i / na, j / nv)
            orow.append(p.v(c + d * (r + shell + aero), uv))
            irow.append(p.v(c + d * (r + 0.004), uv))
        outer.append(orow)
        inner.append(irow)
    if not tt:
        # 100.6: Kamm tail: the last 14 mm of the tail are cut off flat, a vertical face across the back
        y_cut = min(p.verts[v].y for row in outer for v in row) + 0.014
        for row in outer:
            for v in row:
                p.verts[v].y = max(p.verts[v].y, y_cut)
    top_r = hit_r(Vector((0, 0, 1)))
    p.grid(outer, [HELMET] * nv)
    p.fan(outer[-1], c + Vector((0, 0, top_r + 0.017)), HELMET)
    p.grid(inner[::-1], [DARK] * nv)
    p.fan(inner[-1], c + Vector((0, 0, top_r + 0.004)), DARK, flip=True)
    p.grid([inner[0], outer[0]], [HELMET])
    if tt:
        # The visor hangs from the brow rim down to cheek height, its sides wrapping back towards the
        # temples; one lens 2.5 mm thick in the glasses slot, so it reads dark like a pair of glasses
        vw = abs(ear.x)
        nx, nz = seg(32, 8), seg(6, 2)
        front, back = [], []
        for j in range(nz + 1):
            v = j / nz
            fr, bk = [], []
            for i in range(nx + 1):
                u = -1.0 + 2.0 * i / nx
                side = smoothstep((abs(u) - 0.55) / 0.45)
                top = z_front - 0.006 * side
                bottom = lerp(eye.z - 0.055, eye.z - 0.022, side)
                z = lerp(bottom, top, v)
                co, _ = surface(head_bvh, (u * vw, 1.0, z), (0, -1, 0))
                y = (co.y if co is not None else 0.05) + lerp(0.012, 0.016, v) + 0.003 * (1.0 - u * u)
                fr.append(p.v(Vector((u * vw, y, z)), (i / nx, v)))
                bk.append(p.v(Vector((u * vw, y - 0.0025, z)), (i / nx, v)))
            front.append(fr)
            back.append(bk)
        for j in range(nz):
            for i in range(nx):
                p.f((front[j][i], front[j][i + 1], front[j + 1][i + 1], front[j + 1][i]), GLASSES)
                p.f((back[j][i + 1], back[j][i], back[j + 1][i], back[j + 1][i + 1]), GLASSES)
        for i in range(nx):  # top and bottom rims
            p.f((front[nz][i], front[nz][i + 1], back[nz][i + 1], back[nz][i]), GLASSES)
            p.f((back[0][i], back[0][i + 1], front[0][i + 1], front[0][i]), GLASSES)
        for i in (0, nx):
            col_f = [front[j][i] for j in range(nz + 1)]
            col_b = [back[j][i] for j in range(nz + 1)]
            for j in range(nz):
                q = (col_f[j], col_b[j], col_b[j + 1], col_f[j + 1])
                p.f(q if i == 0 else q[::-1], GLASSES)
    # 38.14: check the fit on what was built (fit rules 1-3): the rim and the nape on the built rim
    # vertices, the shell as the gap between that vertex and the fitted skull radius. The game's
    # close-ups depend on these; a change to the construction values fails the build here.
    i_side = 3 * na // 4
    d_side, r_side = radial[0][i_side]
    aero_side = tail * max(0.0, -d_side.y) ** 2.5 + crown * max(0.0, d_side.z) ** 4
    rim_mm = p.verts[outer[0][na // 2]].z - brow
    shell_mm = (p.verts[outer[0][i_side]] - c).length - r_side - aero_side
    nape_mm = p.verts[outer[0][0]].z - ear.z  # index 0 is phi = -pi, the back of the rim
    p.fit = (rim_mm, shell_mm, nape_mm)
    if not tt:
        assert 0.018 <= rim_mm <= 0.032, "road helmet rim %.0f mm above the brow, want 18..32" % (rim_mm * 1000)
        assert 0.020 <= shell_mm <= 0.025, "road helmet shell %.1f mm beside the skull, want 20..25" % (shell_mm * 1000)
        assert -0.014 <= nape_mm <= -0.006, "road helmet bows %.0f mm under the ear line, want 6..14" % (-nape_mm * 1000)
        print("WL helmet road: rim %.0f mm over the brow, shell %.0f mm, nape %.0f mm under the ear line"
              % (rim_mm * 1000, shell_mm * 1000, -nape_mm * 1000))
    p.helmet_top = c.z + top_r + 0.017
    p.rim = rim
    # 100.6: the rim elevation comes from the raw skull radius, which jumps over the ears; long channels laid
    # out against it came out with saw-tooth edges. Smoothed around the ring and read between the samples
    rim_s = [rim_th[i] for i in range(na)]
    for _ in range(max(1, na // 16)):
        rim_s = [(rim_s[i - 1] + 2 * rim_s[i] + rim_s[(i + 1) % na]) / 4 for i in range(na)]

    def rim_elevation(phi):
        u = (phi + math.pi) / (2 * math.pi) * na
        i = math.floor(u)
        return lerp(rim_s[i % na], rim_s[(i + 1) % na], u - i)
    p.rim_elevation = rim_elevation
    p.sharp = True
    p.vents = vents
    # 100.6: rings and lift of the dark panels (helmet_inlays): the mid level keeps its triangle budget
    p.inlay = (10, 0.002) if na >= 100 else (5, 0.004)
    p.centre = c
    return p


def rrect(cx, cy, hw, hh, n=40):
    """Outline of a rounded rectangle (superellipse) around (cx, cy) with half sizes hw and hh."""
    pts = []
    for k in range(n):
        a = 2 * math.pi * k / n
        ca, sa = math.cos(a), math.sin(a)
        pts.append((cx + hw * math.copysign(abs(ca) ** 0.5, ca), cy + hh * math.copysign(abs(sa) ** 0.5, sa)))
    return pts


def band(p0, p1, off, n=20):
    """Outline of a strip from p0 to p1, off to either side of that line."""
    line = [(lerp(p0[0], p1[0], k / (n - 1)), lerp(p0[1], p1[1], k / (n - 1))) for k in range(n)]
    return [(x + off[0], y + off[1]) for x, y in line] + [(x - off[0], y - off[1]) for x, y in line[::-1]]


def helmet_inlays(helmet_obj, centre, rim_elevation, inlay):
    """100.6: the road helmet after an aero road helmet: a closed white shell whose black parts are flush
    panels, laid 2 mm (4 mm on the coarser mid shell) over it in the dark slot: a crown panel, a channel either side of the nose shield,
    a long channel rising along each side to the back and the diffuser under the Kamm tail. Outlines live in
    (azimuth from the front in degrees, height between rim 0 and crown 1) on the sides and in a plane over
    the crown on the top; each is shrunk ring by ring to its centre so the panel follows the curve.
    ponytail: panels instead of cut vents; boolean slabs (EXACT and MANIFOLD) cut the dense shell in steps
    along its grid. Real openings need a shell built around them."""
    bvh = BVHTree.FromObject(helmet_obj, bpy.context.evaluated_depsgraph_get())
    p = Part("helmet_inlays", {"acc_helmet_road": 1.0})
    rings, lift = inlay  # the Kamm crease and the crown curve between rings; checked below

    def side(az, frac):
        phi = math.radians(az)
        th = lerp(rim_elevation(phi), math.radians(86), frac)
        return Vector((math.sin(phi) * math.cos(th), math.cos(phi) * math.cos(th), math.sin(th)))

    def top(x, y):
        return Vector((x, y, 0.42)).normalized()

    def on_shell(d):
        # lifted along the shell's normal: along the ray, slopes like the Kamm tail kept only lift·cos
        co, n = surface(bvh, centre + d * 0.5, -d)
        return co + n * lift if co is not None else centre + d * 0.12

    features = [(top, rrect(0.0, -0.16, 0.17, 0.26)), (side, rrect(180, 0.16, 34, 0.09))]
    for sx in (-1, 1):
        features.append((side, band((sx * 31, 0.03), (sx * 16, 0.62), (8, 0))))
        features.append((side, band((sx * 48, 0.11), (sx * 144, 0.60), (0, 0.075))))
    for to_dir, outline in features:
        cx = sum(x for x, _ in outline) / len(outline)
        cy = sum(y for _, y in outline) / len(outline)
        rows = [[p.v(on_shell(to_dir(cx + (x - cx) * k / rings, cy + (y - cy) * k / rings))) for x, y in outline]
                for k in range(rings, 0, -1)]
        p.grid(rows, [DARK] * (rings - 1))
        p.fan(rows[-1], on_shell(to_dir(cx, cy)), DARK)
    # No panel may dip under the shell (it showed as white teeth on the white default helmet): from each face
    # centre, outward along its normal, the shell must not come within 5 mm
    under = []
    for f in p.faces:
        co = sum((p.verts[i] for i in f), Vector()) / len(f)
        n = (p.verts[f[1]] - p.verts[f[0]]).cross(p.verts[f[2]] - p.verts[f[0]]).normalized()
        n = n if n.dot(co - centre) > 0 else -n
        if bvh.ray_cast(co, n, 0.005)[0] is not None:
            d = (co - centre).normalized()
            under.append("az %.0f el %.0f" % (math.degrees(math.atan2(d.x, d.y)), math.degrees(math.asin(d.z))))
    assert not under, "helmet: %d of %d panel faces lie under the shell: %s" % (len(under), len(p.faces), ", ".join(under[:12]))
    print("WL helmet panels: %d faces over the shell" % len(p.faces))
    return p


def hat_part(head_bvh, L):
    """105.1: the Santa hat of 22 to 31 December, a red cap over the skull with a white fur brim and a
    drooping tip ending in a pompom. The cap and the first stretch of the tail ride on acc_hat, the upper
    tail on hat_tip_01/02, which WLPose::Solve bends with the wind; one accessory bit therefore hides or
    shows the whole hat."""
    p = Part("hat", {"acc_hat": 1.0})
    eye, ear = L["eye"], L["ear"]
    c = Vector((0.0, lerp(ear.y, eye.y, 0.45), eye.z + 0.005))
    # The brim sits above the brow (not on the glasses) and over the ears, so the fur band covers the hair
    # line instead of the forehead
    brow = eye.z + min(L["eye_r"], 0.03) + 0.006
    z_front, z_side, z_back = brow + 0.030, L["ear_top"] + 0.030, ear.z + 0.012

    def rim(phi):
        t = abs(phi) / math.pi
        return lerp(z_front, z_side, smoothstep(t / 0.5)) if t < 0.5 else lerp(z_side, z_back, smoothstep((t - 0.5) / 0.5))

    def hit_r(d):
        co, _ = surface(head_bvh, c + d * 0.4, -d)  # from outside in: the outermost skin
        return (co - c).length if co is not None else 0.09

    # Cap: the helmet's spherical fit, but stopping at 74 degrees so a ring wide enough for the drooping
    # tail remains at the crown (the helmet closes to a point)
    na, nv = seg(64, 10), 10
    radial = []
    for j in range(nv):
        radial.append([])
        for i in range(na):
            phi = -math.pi + 2.0 * math.pi * i / na
            r0 = hit_r(Vector((math.sin(phi), math.cos(phi), 0.0)))
            th0 = math.asin(max(-0.95, min(0.95, (rim(phi) - c.z) / (r0 + 0.02))))
            th = lerp(th0, math.radians(74), (j / nv) ** 0.85)
            d = Vector((math.sin(phi) * math.cos(th), math.cos(phi) * math.cos(th), math.sin(th)))
            radial[j].append((d, hit_r(d)))
    # Smooth the skull radius around each ring, as the helmet does, so ears and brow do not dent the cap
    for j in range(nv):
        rs = [r for _, r in radial[j]]
        for _ in range(3):
            rs = [max(rs[i], (rs[i - 1] + rs[i] + rs[(i + 1) % na]) / 3) for i in range(na)]
        radial[j] = [(d, r) for (d, _), r in zip(radial[j], rs)]
    # Slack fabric: the cap stands off the skull more than the helmet does, and the slack grows towards the
    # crown, so the hat reads as a loose bag instead of a tight beanie. The lean tips the crown backwards
    def slack(t):
        return 0.020 + 0.014 * t ** 1.3

    def lean(t):
        return Vector((0.0, -0.030 * smoothstep(t), 0.0))

    rows = []
    for j in range(nv):
        # The fur brim is a rolled band: a narrow lower edge, the fattest ring, then a shoulder that tucks
        # back under the red cap, so it reads as a roll of fur rather than a flat plate
        bulge = slack(j / nv) + {0: 0.010, 1: 0.024, 2: 0.014}.get(j, 0.0)
        row = []
        for i, (d, r) in enumerate(radial[j]):
            drop = Vector((0.0, 0.0, {0: -0.016, 1: -0.004}.get(j, 0.0)))
            row.append(p.v(c + d * (r + bulge) + lean(j / nv) + drop, (i / na, j / nv)))
        rows.append(row)
    top_r = hit_r(Vector((0, 0, 1)))
    p.grid(rows, [TRIM] * 3 + [HAT] * (nv - 3))
    crown = c + Vector((0.0, 0.0, top_r + slack(1.0))) + lean(1.0)
    p.fan(rows[-1], crown + Vector((0, 0, 0.002)), HAT)

    # Tail: a tapered tube from inside the crown back and down over the rider's right shoulder, ending in a
    # fur pompom beside the head (the flop of the reference hat). Its base starts below the cap's surface, so
    # the fold has no open rim
    base = crown - Vector((0.0, 0.0, 0.045))
    P0 = base
    P1 = crown + Vector((0.012, -0.045, 0.030))
    P2 = crown + Vector((0.090, -0.125, 0.010))
    P3 = crown + Vector((0.200, -0.135, -0.130))

    def bez(t):
        u = 1.0 - t
        return P0 * (u * u * u) + P1 * (3.0 * u * u * t) + P2 * (3.0 * u * t * t) + P3 * (t * t * t)
    tube_n = seg(18, 8)
    tube = [bez(j / (tube_n - 1)) for j in range(tube_n)]
    ring_n = seg(10, 5)
    tube_rows = []
    for j, co in enumerate(tube):
        t = j / (tube_n - 1)
        tan = (tube[min(j + 1, tube_n - 1)] - tube[max(j - 1, 0)]).normalized()
        side = Vector((1.0, 0.0, 0.0))
        side = (side - tan * side.dot(tan)).normalized()
        up = tan.cross(side).normalized()
        r = lerp(0.030, 0.014, smoothstep(t))
        # The first third stays on acc_hat (it is the fold of the cap); then the wind bones take over
        w1 = smoothstep((t - 0.22) / 0.25)
        w2 = smoothstep((t - 0.62) / 0.25)
        weight = {b: w for b, w in (("acc_hat", 1.0 - w1), ("hat_tip_01", w1 - w2), ("hat_tip_02", w2))
                  if w > 0.001}
        row = []
        for i in range(ring_n):
            a = math.tau * i / ring_n
            row.append(p.v(co + side * math.cos(a) * r + up * math.sin(a) * r, (i / ring_n, t), weight))
        tube_rows.append(row)
    p.grid(tube_rows, [HAT] * (tube_n - 1))
    # Close the buried base so no open rim can show through the cap
    p.fan(tube_rows[0], base - (tube[1] - tube[0]).normalized() * 0.002, HAT, flip=True)

    # Pompom at the tip, in the fur slot; it rides on the last tip bone so it swings with the hat
    centre = tube[-1] + (tube[-1] - tube[-2]).normalized() * 0.030
    pompom_r = 0.042
    nr, ns = seg(10, 6), seg(14, 7)
    pompom = []
    for j in range(1, nr):
        lat = math.pi * j / nr
        pompom.append([p.v(centre + pompom_r * Vector((math.sin(lat) * math.cos(math.tau * i / ns),
                                                       math.sin(lat) * math.sin(math.tau * i / ns),
                                                       math.cos(lat))), (i / ns, j / nr), {"hat_tip_02": 1.0})
                       for i in range(ns)])
    p.grid(pompom, [TRIM] * (nr - 2))
    p.fan(pompom[0], centre + Vector((0, 0, pompom_r)), TRIM, flip=True, weight={"hat_tip_02": 1.0})
    p.fan(pompom[-1], centre - Vector((0, 0, pompom_r)), TRIM, weight={"hat_tip_02": 1.0})
    p.hat_curve = tube
    return p


def straps_part(head_bvh, L, bone="acc_helmet_road"):
    """Chin straps in front of and behind each ear down to a buckle, joined under the chin.

    38.7: once for the road helmet and once for the time trial one, each on its own bone, so the straps
    disappear with the helmet they belong to."""
    p = Part("straps" + ("_tt" if bone == "acc_helmet_tt" else ""), {bone: 1.0})
    ear, chin = L["ear"], L["chin"]
    n_pts = seg(10, 3)
    # 38.14: fit rule 4 (Docs/konzept-fahrer.md 3.9): the front and rear straps meet in a V just under the
    # ear, not low at the chin; the buckle sits at that V
    buckle_z = ear.z - 0.022
    for sx in (-1.0, 1.0):
        for y0, y1 in ((ear.y + 0.03, ear.y + 0.010), (ear.y - 0.032, ear.y + 0.002)):
            pts, nors = [], []
            for i in range(n_pts):
                t = i / (n_pts - 1)
                y = lerp(y0, y1, t)
                z = lerp(L["ear_top"] + 0.01, buckle_z, t)
                co, n = surface(head_bvh, (sx * 0.4, y, z), (-sx, 0, 0))
                if co is not None:
                    pts.append(co + n * 0.0015)
                    nors.append(n)
            if len(pts) > 1:
                ribbon(p, pts, nors, 0.011, 0.0015, DARK)
    # Under the chin: from buckle to buckle, raycast from below. 38.14: fit rule 5 wants a finger of air
    # between the chin strap and the chin, so the strap hangs below the skin instead of lying on it.
    pts, nors = [], []
    chin_gap = 0.0
    n_chin = seg(16, 5)
    for i in range(n_chin):
        t = i / (n_chin - 1)
        x = lerp(-1.0, 1.0, t)
        y = lerp(ear.y + 0.010, chin.y - 0.025, 1.0 - abs(x) ** 1.6)
        gap = 0.004 + 0.013 * math.sin(math.pi * t) ** 1.2
        # From just under the chin: started lower, the ray met the chest of the short-necked body
        co, n = surface(head_bvh, (x * 0.06, y, chin.z - 0.06), (0, 0, 1))
        if co is None:
            co, n = surface(head_bvh, (x * 0.4, y, buckle_z), (-x, 0, 0))
        if co is not None:
            pts.append(co + n * gap)
            nors.append(n)
            chin_gap = max(chin_gap, gap)
    if len(pts) > 1:
        ribbon(p, pts, nors, 0.012, 0.0015, DARK)
    p.fit = (ear.z - buckle_z, chin_gap)
    # Both values are construction constants, not measurements: the buckle z is set above and the gap is
    # the offset applied to the raycast point. The asserts keep them from drifting out of the fit rules.
    assert 0.015 <= ear.z - buckle_z <= 0.032, "the strap V sits %.0f mm under the ear, want 15..32" % (
        (ear.z - buckle_z) * 1000)
    assert 0.012 <= chin_gap <= 0.020, "the chin strap clears the chin by %.0f mm, want 12..20" % (chin_gap * 1000)
    if os.environ.get("WL_DEBUG"):
        print("WL straps: V %.0f mm under the ear, chin gap %.0f mm" % (p.fit[0] * 1000, p.fit[1] * 1000))
    for sx in (-1.0, 1.0):
        co, n = surface(head_bvh, (sx * 0.4, ear.y + 0.01, buckle_z), (-sx, 0, 0))
        if co is not None:
            ribbon(p, [co + n * 0.002 - Vector((0, 0, 0.008)), co + n * 0.002 + Vector((0, 0, 0.008))], [n, n],
                   0.014, 0.004, DARK)
    return p


def glasses_part(target_bvh, L, z_mid, lift):
    """Wrap-around shield lens standing lift off the face, plus temples back to the ears."""
    p = Part("glasses", {"acc_glasses": 1.0})
    nx, nz = seg(48, 8), seg(10, 2)
    wx = abs(L["ear"].x) * 0.98
    xs = [lerp(-wx, wx, i / (nx - 1)) for i in range(nx)]
    face = []
    for x in xs:
        best = -1.0
        for dz in (-0.012, 0.0, 0.012):
            co, _ = surface(target_bvh, (x, 1.0, z_mid + dz), (0, -1, 0))
            if co is not None:
                best = max(best, co.y)
        face.append(best)
    # Upper envelope with a gentle curvature: the lens spans the nose instead of following it
    ys = [max(face[k] - 9.0 * (x - xs[k]) ** 2 for k in range(nx)) + lift for x in xs]
    for _ in range(4):
        ys = [ys[0]] + [(ys[i - 1] + 2 * ys[i] + ys[i + 1]) / 4 for i in range(1, nx - 1)] + [ys[-1]]
    front, back = [], []
    for j in range(nz + 1):
        v = j / nz
        fr, bk = [], []
        for i, x in enumerate(xs):
            u = abs(x) / wx
            half = 0.021 * (1.0 - 0.55 * smoothstep((u - 0.75) / 0.25))
            top = z_mid + half + 0.003
            bottom = z_mid - half + 0.024 * math.exp(-(x / 0.011) ** 2)
            z = lerp(bottom, top, v)
            curve = 0.004 * (1 - (2 * v - 1) ** 2)
            co = Vector((x, ys[i] + curve, z))
            fr.append(p.v(co, (i / nx, v)))
            bk.append(p.v(co - Vector((0, 0.0025, 0)), (i / nx, v)))
        front.append(fr)
        back.append(bk)
    for j in range(nz):
        for i in range(nx - 1):
            p.f((front[j][i], front[j][i + 1], front[j + 1][i + 1], front[j + 1][i]), GLASSES)
            p.f((back[j][i + 1], back[j][i], back[j + 1][i], back[j + 1][i + 1]), GLASSES)
    for i in range(nx - 1):  # top and bottom rims
        p.f((front[nz][i], front[nz][i + 1], back[nz][i + 1], back[nz][i]), GLASSES)
        p.f((back[0][i], back[0][i + 1], front[0][i + 1], front[0][i]), GLASSES)
    for i in (0, nx - 1):
        col_f = [front[j][i] for j in range(nz + 1)]
        col_b = [back[j][i] for j in range(nz + 1)]
        for j in range(nz):
            q = (col_f[j], col_b[j], col_b[j + 1], col_f[j + 1])
            p.f(q if i == 0 else q[::-1], GLASSES)
    # Temples back along the side of the head to just above the ear. 38.14: they end above the ear top,
    # where the helmet's straps start, and stand 4 mm off the skin so they run over the straps instead of
    # disappearing beneath them.
    for sx, i in ((-1.0, 0), (1.0, nx - 1)):
        start = Vector((xs[i], ys[i] - 0.004, z_mid + 0.008))
        pts, nors = [start], [Vector((sx, 0, 0))]
        for k in range(1, seg(8, 3)):
            t = k / (seg(8, 3) - 1)
            y = lerp(start.y, L["ear"].y - 0.01, t)
            z = lerp(start.z, L["ear_top"] + 0.018, t)
            co, n = surface(target_bvh, (sx * 0.4, y, z), (-sx, 0, 0))
            if co is not None:
                pts.append(co + n * 0.004)
                nors.append(n)
        ribbon(p, pts, nors, 0.007, 0.003, GLASSES)
    p.sharp = True
    return p


def shoe_part(foot_verts, sx, L):
    """Cycling shoe lofted around the foot: upper, a dark sole, two light straps and a dial."""
    p = Part("shoe_" + ("l" if sx < 0 else "r"))
    heel = Vector((sx * L["ankle"].x, L["heel_y"], 0))
    toe = Vector((sx * L["toe"].x, L["toe_y"], 0))
    axis = (toe - heel).normalized()
    lat = Vector((axis.y, -axis.x, 0)) * sx
    length = (toe - heel).length
    n_sl, n_ring = seg(30, 9), seg(40, 10)
    collar = L["ankle"].z + 0.012
    secs = []
    s0, s1 = -0.008, length + 0.012
    lo, hi = -0.04, 0.04
    spare = 0.004  # 129.4: the shell beside the foot; 9 mm made boots of them
    for k in range(n_sl + 1):
        s = lerp(s0, s1, k / n_sl)
        pick = [v for v in foot_verts if abs((v - heel).dot(axis) - s) < 0.012]
        if pick:
            ls = [(v - heel).dot(lat) for v in pick]
            lo, hi = min(ls), max(ls)
        measured = max((v.z for v in pick), default=0.0) + 0.008
        # The upper's top line: up to the collar behind the instep, down to a low toe box in front;
        # the measured foot only pushes it up, so no toe or ankle bone pokes through
        profile = lerp(collar + 0.010, 0.042, smoothstep((s / length - 0.35) / 0.6))
        secs.append([s, (lo + hi) * 0.5, (hi - lo) * 0.5 + spare, max(profile, min(measured, collar + 0.006))])
    for _ in range(3):  # smooth toes and heel into one surface
        secs = [secs[0]] + [[b[0]] + [(a[q] + 2 * b[q] + c[q]) / 4 for q in (1, 2, 3)]
                            for a, b, c in zip(secs, secs[1:], secs[2:])] + [secs[-1]]
    for sec in secs:  # round toe box and heel cup as elliptic ends
        u_toe = (sec[0] - (s1 - 0.045)) / 0.045
        u_heel = ((s0 + 0.03) - sec[0]) / 0.03
        f = math.sqrt(max(0.0, 1.0 - max(u_toe, u_heel, 0.0) ** 2))
        sec[2] *= max(0.06 if u_toe > 0 else 0.3, f)
        if u_toe > 0:
            sec[3] = lerp(0.014, sec[3], max(0.35, f))
    if os.environ.get("WL_DEBUG"):
        print("WL shoe", sx, "ankle", L["ankle"], "heel", heel, "toe", toe, "n", len(foot_verts))
        for sec in secs:
            print("WL shoe sec", ["%.3f" % x for x in sec])
    rows = []
    for k, (s, lm, hw, zt) in enumerate(secs):
        row = []
        for i in range(n_ring):
            a = 2 * math.pi * i / n_ring
            ca, sa = math.cos(a), math.sin(a)
            x = math.copysign(abs(ca) ** 0.6, ca) * hw
            zb = 0.004
            z = lerp(zb, zt, 0.5 + 0.5 * math.copysign(abs(sa) ** (0.45 if sa < 0 else 0.8), sa))
            co = heel + axis * s + lat * (lm + x) + Vector((0, 0, z))
            row.append(p.v(co, (i / n_ring, k / n_sl)))
        rows.append(row)
    p.grid(rows, [SHOES] * n_sl)
    p.fan(rows[0], sum((p.verts[i] for i in rows[0]), Vector()) / n_ring, SHOES, flip=True)
    p.fan(rows[-1], sum((p.verts[i] for i in rows[-1]), Vector()) / n_ring, SHOES)
    # Sole: a flat slab a little wider than the upper
    srows = []
    for k, (s, lm, hw, _) in enumerate(secs):
        ring_top, ring_bot = [], []
        for i in range(n_ring):
            a = 2 * math.pi * i / n_ring
            x = math.copysign(abs(math.cos(a)) ** 0.6, math.cos(a)) * (hw + 0.0025)
            base = heel + axis * s + lat * lm
            if i < n_ring // 2:
                continue
            ring_top.append(base + lat * x + Vector((0, 0, 0.006)))
            ring_bot.append(base + lat * x + Vector((0, 0, -0.003)))  # 129.4: a stiff 9 mm sole, it was 17
        srows.append((ring_top, ring_bot))
    outline_t, outline_b = [], []
    for side in (0, 1):  # walk the outline: one side heel to toe, the other toe to heel
        ks = range(len(srows)) if side == 0 else range(len(srows) - 1, -1, -1)
        for k in ks:
            t_ring, b_ring = srows[k]
            idx = 0 if side == 0 else len(t_ring) - 1
            outline_t.append(t_ring[idx])
            outline_b.append(b_ring[idx])
    top_i = [p.v(c) for c in outline_t]
    bot_i = [p.v(c) for c in outline_b]
    p.grid([bot_i, top_i], [SOLE])
    p.fan(top_i, sum(outline_t, Vector()) / len(outline_t), SOLE)
    p.fan(bot_i, sum(outline_b, Vector()) / len(outline_b), SOLE, flip=True)
    # Two straps over the instep and a dial on the outer one
    for frac, width in ((0.42, 0.016), (0.60, 0.016)):
        k = int(round(frac * n_sl))
        s, lm, hw, zt = secs[k]
        arcs = [[], []]
        for i in range(seg(14, 4) + 1):
            a = lerp(math.radians(15), math.radians(165), i / seg(14, 4))
            x = math.copysign(abs(math.cos(a)) ** 0.6, math.cos(a)) * hw
            z = lerp(0.004, zt, 0.5 + 0.5 * math.sin(a) ** 0.8)
            for e, ds in enumerate((-width / 2, width / 2)):
                base = heel + axis * (s + ds) + lat * (lm + x) + Vector((0, 0, z))
                arcs[e].append(base)
        n_in = [(c - (heel + axis * s + lat * lm + Vector((0, 0, zt * 0.45)))).normalized() for c in arcs[0]]
        rows2 = [[p.v(c - n * 0.001) for c, n in zip(arcs[0], n_in)], [p.v(c + n * 0.0025) for c, n in zip(arcs[0], n_in)],
                 [p.v(c + n * 0.0025) for c, n in zip(arcs[1], n_in)], [p.v(c - n * 0.001) for c, n in zip(arcs[1], n_in)]]
        p.grid(rows2, [TRIM] * 3, closed=False)
    s, lm, hw, zt = secs[int(round(0.51 * n_sl))]
    dial_c = heel + axis * s + lat * (lm + hw * 0.55) + Vector((0, 0, zt - 0.004))
    dn = (lat * 0.5 + Vector((0, 0, 1))).normalized()
    du = axis
    dv = dn.cross(du)
    ring_lo = [p.v(dial_c + (du * math.cos(a) + dv * math.sin(a)) * 0.011) for a in
               [2 * math.pi * i / seg(16, 6) for i in range(seg(16, 6))]]
    ring_hi = [p.v(dial_c + dn * 0.007 + (du * math.cos(a) + dv * math.sin(a)) * 0.010) for a in
               [2 * math.pi * i / seg(16, 6) for i in range(seg(16, 6))]]
    p.grid([ring_lo, ring_hi], [TRIM])
    p.fan(ring_hi, dial_c + dn * 0.008, TRIM)
    # Heel tab
    s, lm, hw, zt = secs[1]
    ribbon(p, [heel + axis * (s - 0.004) + lat * lm + Vector((0, 0, zt - 0.03)),
               heel + axis * (s - 0.004) + lat * lm + Vector((0, 0, zt + 0.003))],
           [-axis, -axis], 0.02, 0.003, TRIM)
    p.sharp = True
    return p


def eye_materials(eyes):
    """38.14: the eyeballs share the skin slot and take sclera and iris from the face mask (B and A), so
    the face needs no extra material slot and keeps one texture for skin, brows, lips and eyes."""
    for e in eyes:
        for poly in e.data.polygons:
            poly.material_index = SKIN


# 38.14: UV1 into T_RiderFace_M (make_rider_textures.py). The head skin is projected frontally into the
# left two thirds of the tile, the eyeballs into a disc atlas in the right third; everything else keeps
# (0, 0), which is neutral in the mask. The numbers here and in the tile generator must match.
FACE_U = (0.02, 0.64)
FACE_MID, FACE_SPAN = 0.33, 0.31
EYE_ATLAS = (0.85, 0.55)


def eye_face_uv(e, centre, radius):
    """UV1 for one eyeball: its front hemisphere projected into the eye atlas. The glTF export flips V;
    the discs are symmetric, so the flip only mirrors the iris centre, not the sclera."""
    uv = e.data.uv_layers.get("FaceMask") or e.data.uv_layers.new(name="FaceMask")
    for poly in e.data.polygons:
        for li in poly.loop_indices:
            co = e.data.vertices[e.data.loops[li].vertex_index].co
            d = (co - centre) / max(radius, 1e-4)
            uv.data[li].uv = (EYE_ATLAS[0] + 0.040 * d.x, EYE_ATLAS[1] - 0.040 * d.z)


def face_uv(body, L, T, scale):
    """UV1 for the skin: a frontal face projection in the anatomical face frame (chin at V 0, brow at
    V 1, middle line at U 0.33), applied after the mesh has been scaled into the game's frame. The back
    of the head, the ears, the neck and the hands keep the neutral (0, 0) the joined mesh fills in; the
    eyeballs already carry their atlas UV.

    38.14 review: the tile in make_rider_textures.py is drawn in mask space (v = 0 at the chin), stored
    at the row (1 - v), and the shader reads the row glTF V. So the chin needs glTF V = 1 and the brow
    glTF V = 0; the export flips the authored V, so Blender is authored v = h (chin 0, brow 1). The
    mirrored version put the lips above the mouth and the brows on the chin, and no check saw it."""
    me = body.data
    uv = me.uv_layers.get("FaceMask") or me.uv_layers.new(name="FaceMask")
    eye, chin, ear = T @ L["eye"], T @ L["chin"], T @ L["ear"]
    brow = eye.z + (min(L["eye_r"], 0.03) + 0.006) * scale
    half_w = max(abs(ear.x), 0.02)
    for poly in me.polygons:
        if me.materials[poly.material_index].name != "Rider_Skin":
            continue
        for li in poly.loop_indices:
            if uv.data[li].uv.length > 1e-6:
                continue  # the eyeballs keep their atlas UV
            co = me.vertices[me.loops[li].vertex_index].co
            if co.y < eye.y - 0.08 or co.z < chin.z - 0.005 or co.z > brow + 0.04:
                continue
            h = min(max((co.z - chin.z) / max(brow - chin.z, 1e-4), 0.0), 1.0)
            u = min(max(FACE_MID + FACE_SPAN * co.x / half_w, FACE_U[0]), FACE_U[1])
            uv.data[li].uv = (u, h)


# ----------------------------------------------------------------------------------------------------
# Assembly

def make_material(name, palette):
    color, metallic, roughness = palette[name]
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def part_object(part, weight_of):
    me = bpy.data.meshes.new(part.name)
    me.from_pydata([tuple(v) for v in part.verts], [], part.faces)
    for i, poly in enumerate(me.polygons):
        poly.material_index = part.mats[i]
        poly.use_smooth = True
    uv = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        for li in poly.loop_indices:
            uv.data[li].uv = part.uvs[me.loops[li].vertex_index]
    me.validate()
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    if part.sharp:
        for e in bm.edges:
            if len(e.link_faces) == 2 and e.calc_face_angle(0.0) > math.radians(55):
                e.smooth = False
    bm.to_mesh(me)
    bm.free()
    for name in MATERIALS:
        me.materials.append(bpy.data.materials[name])
    ob = bpy.data.objects.new(part.name, me)
    bpy.context.collection.objects.link(ob)
    groups = {n: ob.vertex_groups.new(name=n) for n in BONE_NAMES + [h for h, _, _ in HELPERS]}
    for i, v in enumerate(me.vertices):
        weights = part.weights[i] if i < len(part.weights) and part.weights[i] else (part.weight or weight_of(v.co))
        for bone, w in weights.items():
            groups[bone].add([v.index], w, "REPLACE")
    return ob


def orient_open_parts(obj, body_bvh):
    """recalc_face_normals guesses on open strips; turn each island to face away from the body."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    seen = set()
    for f in bm.faces:
        if f.index in seen:
            continue
        island, stack = [], [f]
        seen.add(f.index)
        while stack:
            g = stack.pop()
            island.append(g)
            for e in g.edges:
                for h in e.link_faces:
                    if h.index not in seen:
                        seen.add(h.index)
                        stack.append(h)
        if all(len(e.link_faces) == 2 for g in island for e in g.edges):
            continue  # closed: recalc already got it right
        score = 0.0
        for g in island:
            hit = body_bvh.find_nearest(g.calc_center_median())
            if hit[0] is not None:
                score += g.calc_area() * g.normal.dot(hit[1])
        if score < 0:
            for g in island:
                g.normal_flip()
    bm.to_mesh(obj.data)
    bm.free()


def body_weight_lookup(body):
    kd = KDTree(len(body.data.vertices))
    for v in body.data.vertices:
        kd.insert(v.co, v.index)
    kd.balance()
    names = {g.index: g.name for g in body.vertex_groups}
    table = [{names[g.group]: g.weight for g in v.groups if g.weight > 0} for v in body.data.vertices]

    def weight_of(co):
        acc = {}
        hits = kd.find_n(co, 4)
        total = 0.0
        for _, idx, dist in hits:
            k = 1.0 / max(dist, 1e-4) ** 2
            total += k
            for n, w in table[idx].items():
                acc[n] = acc.get(n, 0.0) + w * k
        return {n: w / total for n, w in acc.items()} or {"pelvis": 1.0}
    return weight_of


def finish_weights(obj):
    """At most four influences, normalized, nothing unweighted, only rig bones."""
    for g in list(obj.vertex_groups):
        if g.name not in BONE_NAMES + [n for n, _, _ in HELPERS]:
            obj.vertex_groups.remove(g)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode="WEIGHT_PAINT")
    bpy.ops.object.vertex_group_clean(group_select_mode="ALL", limit=0.01)
    bpy.ops.object.vertex_group_limit_total(group_select_mode="ALL", limit=4)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    empty = [v.index for v in obj.data.vertices if not any(g.weight > 0 for g in v.groups)]
    if empty:
        kd = KDTree(len(obj.data.vertices) - len(empty))
        es = set(empty)
        for v in obj.data.vertices:
            if v.index not in es:
                kd.insert(v.co, v.index)
        kd.balance()
        for i in empty:
            _, src, _ = kd.find(obj.data.vertices[i].co)
            for g in obj.data.vertices[src].groups:
                obj.vertex_groups[g.group].add([i], g.weight, "REPLACE")
    return len(empty)


def build(lod, figure="male"):
    global RES
    RES = LODS[lod]["res"]
    spec = FIGURES[figure]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for name in MATERIALS:
        make_material(name, PALETTE)
    joint_rings()
    body, eyes = load_body(spec["name"])
    smile(body, spec["mouth"])
    L = landmarks(body, eyes)
    head_bvh_src = bmesh.new()
    head_bvh_src.from_mesh(body.data)
    head_bvh = BVHTree.FromBMesh(head_bvh_src)
    helmet = helmet_part(head_bvh, L, LODS[lod]["vents"])
    # 38.7: the time trial helmet hangs on its own bone and only shows on the time trial bike
    helmet_tt = helmet_part(head_bvh, L, False, tt=True)
    # 105.1: the Santa hat of 22 to 31 December; in the rest pose it shows, the game collapses it by its bit
    hat = hat_part(head_bvh, L)
    # 38.12: the tail's line is measured on the full-resolution back, before decimation; the mesh and the
    # two bones that carry it both follow it
    L["ponytail"] = ponytail_curve(L, head_bvh, helmet.rim(math.pi) - 0.003)
    rig = build_rig(L, helmet.helmet_top, hat.hat_curve)
    # The figure is scaled to the leg length at the very end; parts that keep a fixed size in the game (the
    # bottle in the bottle cage) divide that scale out, so they are built against it here
    mesh_scale = LEG_LEN / (rig.data.bones["thigh_r"].length + rig.data.bones["calf_r"].length)
    skin_body(body, eyes, rig)
    free_spine(body)
    add_helpers(body, rig)
    apply_detail(body, lod)
    if figure == "female":
        # 38.12: the jersey bridges the bust instead of following it (Docs/konzept-fahrer.md 3.2)
        relax_chest(body, L)
    loosen_jersey(body, L, 0.0035 if figure == "male" else 0.002)
    # Shoes are lofted around the foot before decimation thins it out
    foot_verts = {s: [v.co.copy() for v in body.data.vertices if v.co.x * s > 0.02 and v.co.z < L["ankle"].z + 0.03
                      and (v.co.xy - Vector((s * L["ankle"].x, L["ankle"].y))).length < 0.28]
                  for s in (-1.0, 1.0)}
    if lod == "low":
        decimate_head(body, LODS[lod]["body_tris"], LODS[lod]["head_tris"], L["neck_base"])
    else:
        collapse(body, LODS[lod]["body_tris"])
    for e in eyes:
        collapse(e, LODS[lod]["eye_tris"])
    for name in MATERIALS:
        body.data.materials.append(bpy.data.materials[name])
        for e in eyes:
            e.data.materials.append(bpy.data.materials[name])
    eye_materials(eyes)
    weight_of = body_weight_lookup(body)
    zones = Zones(L, rig)
    zones.rim, zones.rim_c = helmet.rim, helmet.centre
    # The neckline is measured on the skin before the kit is cut; the collar band sits on it
    pre = bmesh.new()
    pre.from_mesh(body.data)
    collar = collar_ring(BVHTree.FromBMesh(pre), zones)
    pre.free()
    loops = cut_kit(body, zones)
    loops.append(("collar", Vector((0, 0, 1)), collar))
    bm = bmesh.new()
    bm.from_mesh(body.data)
    body_bvh = BVHTree.FromBMesh(bm)
    parts = [band_part(loops, body_bvh, weight_of), zipper_part(body_bvh, zones), pockets_part(body_bvh, zones), helmet,
             straps_part(head_bvh, L), helmet_tt, straps_part(head_bvh, L, "acc_helmet_tt"), hat]
    parts += [shoe_part(foot_verts[s], s, L) for s in (-1.0, 1.0)]
    # 38.10: the bottle on acc_bottle; the cage it sits in belongs to the bike (make_bike_models.bottle)
    parts.append(bottle_part(L, mesh_scale))
    # 38.12: both figures carry the tail; the pose decides whether it shows (short cut vs. ponytail)
    parts.append(ponytail_part(L))
    objs = [part_object(pt, weight_of) for pt in parts]
    print("WL parts:", {o.name: sum(len(p.vertices) - 2 for p in o.data.polygons) for o in objs + [body] + eyes})
    helmet_obj = objs[parts.index(helmet)]  # by name, not by position: only the road helmet gets vents
    if helmet.vents:
        objs.append(part_object(helmet_inlays(helmet_obj, helmet.centre, helmet.rim_elevation, helmet.inlay), weight_of))
    objs.append(part_object(glasses_part(head_bvh, L, L["eye"].z + 0.002, 0.009), weight_of))
    for ob in objs:
        orient_open_parts(ob, body_bvh)
    for ob in objs + eyes:
        for g in list(ob.vertex_groups):
            if g.name not in BONE_NAMES + [n for n, _, _ in HELPERS]:
                ob.vertex_groups.remove(g)
    # 38.14: the eyeballs carry their atlas UV before the join; the join fills the same layer on every
    # other object with (0, 0), and the body's face projection comes after the scale (face_uv)
    for e, c in zip(eyes, L["eye_centres"]):
        eye_face_uv(e, c, L["eye_r"])
    # 100.3: before the join, so the helmets, glasses, ponytail and bottle (in the rest pose all on, in the
    # game each only now and then) do not darken the skin under them
    skin_shade(body, eyes, L, objs, zones)
    # One mesh
    bpy.ops.object.select_all(action="DESELECT")
    for ob in objs + eyes + [body]:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    body.name = body.data.name = "Rider"
    for m in list(body.modifiers):
        if m.type != "ARMATURE":
            body.modifiers.remove(m)
    # Scale to the leg length (hip joint to ankle) and put the origin on the ground between the feet
    vs = [v.co for v in body.data.vertices]
    zmin, zmax = min(v.z for v in vs), max(v.z for v in vs)
    feet = [v for v in vs if v.z < zmin + 0.03]
    ymid = (min(v.y for v in feet) + max(v.y for v in feet)) * 0.5
    s = mesh_scale
    T = Matrix.Scale(s, 4) @ Matrix.Translation((0.0, -ymid, -zmin))
    body.data.transform(T)
    rig.data.transform(T)
    body.parent = rig
    body.matrix_parent_inverse = Matrix.Identity(4)
    arm_mod = next(m for m in body.modifiers if m.type == "ARMATURE")
    arm_mod.object = rig
    empty = finish_weights(body)
    # The joined object can carry stray attributes from the base mesh; drop the sculpt-only ones
    for name in [a.name for a in body.data.attributes if a.name.startswith(".sculpt") or a.name == "crease_edge"]:
        body.data.attributes.remove(body.data.attributes[name])
    # Keep the cylindrical UV0 and the face-mask UV1; the join can leave further copies of "UVMap"
    for layer in [l.name for l in body.data.uv_layers if l.name not in ("UVMap", "FaceMask")]:
        body.data.uv_layers.remove(body.data.uv_layers[layer])
    face_uv(body, L, T, s)
    # 38.12: the print heights in make_rider_textures.py are metres above the male jersey hem; every figure
    # shifts its UV0 by the difference to its own hem, so the print sits on each jersey (PRINT_HEM_Z). A
    # figure whose hem sits higher than the male's must move the print up with it, so the lift is the hem
    # minus PRINT_HEM_Z, not the other way round
    print_lift = (L["hip"].z + 0.085 - zmin) * s - PRINT_HEM_Z
    cylindrical_uv(body, print_lift)
    if os.environ.get("WL_DEBUG"):
        final = lambda z: (z - zmin) * s
        print("WL torso %s: hip %.3f hem %.3f collar %.3f" % (
            figure, final(L["hip"].z), final(L["hip"].z + 0.085), final(L["neck_base"] + 0.024)))
    tris = sum(len(p.vertices) - 2 for p in body.data.polygons)
    print("WL rider %s %s tris: %d verts: %d slots: %s scale: %.4f height: %.3f bones: %d filled: %d" % (
        figure, lod, tris, len(body.data.vertices), [m.name for m in body.data.materials], s, (zmax - zmin) * s,
        len(rig.data.bones), empty))
    return rig, body


def cylindrical_uv(body, print_lift=0.0):
    """UV0 as M_Jersey and the rider textures expect it: u one turn around the body axis, +0.5 so
    the chest seam sits at u = 0.5 and the seam behind the rider at 0/1, v = height / 1.8 m in Blender
    (the glTF export flips it to 1 - height / 1.8, which is what M_Jersey and the tile generator
    assume), so the dots, the print bands and the weave sit in meters. print_lift moves the whole texture
    up or down by the figure's jersey hem (38.12), so a print drawn at a height above the male's hem also
    lands right on a shorter jersey. Every face is laid along its shortest arc,
    starting behind its widest gap: a face crossing the seam then gets u past 1 instead of wrapping
    to 0, and the GPU does not squeeze the whole tile onto the strip along the spine."""
    me = body.data
    uv = me.uv_layers["UVMap"].data
    # 129.4: the sleeves hang at the height of the chevron, so it ran round both arms. They read the tile half its height
    # further on, below the knee, where it carries neither print nor folds (0.5 is a whole number of weave tiles)
    seam = me.attributes["Sleeve"].data  # cut_kit, along the armhole
    kit = {i for i, m in enumerate(me.materials) if m.name == "Rider_Jersey"}
    for poly in me.polygons:
        down = 0.5 if poly.material_index in kit and seam[poly.index].value else 0.0
        loops = [(li, me.vertices[me.loops[li].vertex_index].co) for li in poly.loop_indices]
        angles = [(math.atan2(co.x, co.y) / (2.0 * math.pi) + 0.5) % 1.0 for _, co in loops]
        order = sorted(angles)
        gaps = [(order[(i + 1) % len(order)] - order[i]) % 1.0 for i in range(len(order))]
        start = order[(gaps.index(max(gaps)) + 1) % len(order)]
        for (li, co), a in zip(loops, angles):
            uv[li].uv = start + (a - start) % 1.0, (co.z - print_lift) / 1.8 - down


AO_RAYS = 24        # 100.3: cosine-weighted hemisphere rays per skin vertex
AO_REACH = 0.06     # metres; folds, eye sockets and ears, not the whole body's shadow
HAIR_ROOT = 0.6     # 100.4: hair colour at the scalp and the top of the ponytail, as a share of the strands
# 100.3: where skin is thin and well supplied with blood it reads redder: (name, radius m, strength)
FLUSH = (("ear", 0.030, 0.8), ("nose", 0.018, 0.6), ("cheek", 0.026, 0.45), ("knee", 0.045, 0.5),
         ("knuckle", 0.022, 0.55), ("elbow", 0.032, 0.4))


def hemisphere(n):
    """n fixed directions over the +Z hemisphere, cosine-weighted (Fibonacci spiral on the disc, lifted),
    so counting hits gives ambient occlusion directly and every build casts the same rays."""
    golden = math.pi * (3.0 - math.sqrt(5.0))
    out = []
    for i in range(n):
        r = math.sqrt((i + 0.5) / n)
        a = i * golden
        out.append(Vector((r * math.cos(a), r * math.sin(a), math.sqrt(max(0.0, 1.0 - r * r)))))
    return out


def flush_centres(skin, L):
    """Centres of the redder zones on the rest-pose skin, both sides; skin is the list of skin vertex
    positions. Each centre is the skin point that sticks out furthest in its direction near its landmark."""
    eye = L["eye"]

    def extreme(pick, key):
        pts = [c for c in skin if pick(c)]
        return max(pts, key=key) if pts else None

    out = []
    for side in (-1.0, 1.0):
        ear, knee, elbow, knuckle = (L[k] for k in ("ear", "knee", "elbow", "hand_end"))
        out += [
            ("ear", extreme(lambda c: c.x * side > 0 and (c - Vector((side * abs(ear.x), ear.y, ear.z))).length < 0.04,
                            lambda c: c.x * side)),
            ("cheek", extreme(lambda c: abs(c.x - side * 0.04) < 0.008 and eye.z - 0.05 < c.z < eye.z - 0.02,
                              lambda c: c.y)),
            ("knee", extreme(lambda c: c.x * side > 0 and abs(c.z - knee.z) < 0.03 and abs(abs(c.x) - abs(knee.x)) < 0.06,
                             lambda c: c.y)),
            ("elbow", extreme(lambda c: c.x * side > 0 and (c - Vector((side * abs(elbow.x), elbow.y, elbow.z))).length < 0.06,
                              lambda c: -c.y)),
            ("knuckle", extreme(lambda c: (c - Vector((side * abs(knuckle.x), knuckle.y, knuckle.z))).length < 0.03,
                                lambda c: c.x * side)),
        ]
    out.append(("nose", extreme(lambda c: abs(c.x) < 0.01 and eye.z - 0.06 < c.z < eye.z - 0.015, lambda c: c.y)))
    return [(name, c) for name, c in out if c is not None]


def _bvh(objs, keep=None):
    """One BVH over the world-space faces of objs; keep(centre) filters faces."""
    bm = bmesh.new()
    for ob in objs:
        part = bmesh.new()
        part.from_mesh(ob.data)
        part.transform(ob.matrix_world)
        if keep:
            bmesh.ops.delete(part, geom=[f for f in part.faces if not keep(f.calc_center_median())], context="FACES")
        me = bpy.data.meshes.new("_bvh")
        part.to_mesh(me)
        part.free()
        bm.from_mesh(me)
        bpy.data.meshes.remove(me)
    tree = BVHTree.FromBMesh(bm)
    bm.free()
    return tree


def skin_shade(body, eyes, L, others, zones=None):
    """100.3: per-vertex shading the rider materials read from COLOR_0, because UV0 wraps the body several
    times and has no room for a baked map. White is neutral, because the slots that keep the importer's
    material (shorts, socks, trim) multiply their colour by COLOR_0: R is ambient occlusion within AO_REACH
    (1 open, 0 closed), G one minus how much redder the skin is there (FLUSH), B on the skin one minus how pale it is
    (129.4: the strip under sleeve and shorts that the sun hardly sees), on the hair its root (M_RiderHair,
    100.4: darker at the scalp and the top of the ponytail). Cast in the rest pose against the body and the
    eyeballs only, before the parts are joined: helmets, glasses and ponytail come and go in the game. Below
    the crotch each leg sees only its own side, because the rest pose holds the legs closer than any pedal
    stroke does. The other parts get white here; the join would fill them with zero.
    ponytail: per-vertex AO in the rest pose (arms and legs sit closer than on the bike, coarse on low); a
    bake in the riding pose or into a second, non-overlapping UV would follow the pose."""
    full = _bvh([body] + eyes)
    crotch = L["hip"].z - 0.06
    sides = {s: _bvh([body], keep=lambda c, s=s: c.z > crotch or c.x * s > -0.005) for s in (-1.0, 1.0)}
    dirs = hemisphere(AO_RAYS)
    skin_slot = [i for i, m in enumerate(body.data.materials) if m.name == "Rider_Skin"][0]
    hair_slot = [i for i, m in enumerate(body.data.materials) if m.name == "Rider_Hair"][0]
    targets = [(body, sorted({vi for p in body.data.polygons if p.material_index == skin_slot for vi in p.vertices}))]
    targets += [(e, range(len(e.data.vertices))) for e in eyes]
    centres = flush_centres([body.matrix_world @ body.data.vertices[i].co for i in targets[0][1]], L)
    radius = {k: (r, st) for k, r, st in FLUSH}
    ao_all = []
    for ob, idx in targets:
        me = ob.data
        me.update()
        rot = ob.matrix_world.to_3x3().normalized()
        # Per face corner: the kit borders share their vertices with the skin, and glTF splits them per
        # material anyway, so the shorts' copy of a border vertex stays white
        attr = me.color_attributes.get("SkinShade") or me.color_attributes.new("SkinShade", "FLOAT_COLOR", "CORNER")
        values = [(1.0, 1.0, 1.0, 1.0)] * len(me.vertices)
        for i in idx:
            v = me.vertices[i]
            co = ob.matrix_world @ v.co
            n = (rot @ v.normal).normalized()
            tree = sides[1.0 if co.x > 0 else -1.0] if co.z < crotch and ob is body else full
            basis = n.to_track_quat("Z", "Y")
            origin = co + n * 0.0005
            hits = sum(1 for d in dirs if tree.ray_cast(origin, basis @ d, AO_REACH)[0] is not None)
            red = max([st * math.exp(-((co - c).length / r) ** 2) for name, c in centres for r, st in [radius[name]]]
                      or [0.0])
            pale = 0.0
            for side, z in (zones.sides.items() if zones and ob is body else ()):
                if (co.x > 0) == (side == "r"):
                    for plane, reach in ((z["sleeve"], 0.10), (z["shorts"], 0.14)):
                        d = plane_side(co, plane)
                        if d > -0.01 and (co - plane[0]).length < reach:
                            pale = max(pale, 1.0 - smoothstep((d - 0.012) / 0.012))
            values[i] = (1.0 - hits / AO_RAYS, 1.0 - red, 1.0 - pale, 1.0)
            ao_all.append(values[i][0])
        for poly in me.polygons:
            skin = ob is not body or poly.material_index == skin_slot
            hair = ob is body and poly.material_index == hair_slot
            for li in poly.loop_indices:
                attr.data[li].color = values[me.loops[li].vertex_index] if skin else (
                    (1.0, 1.0, HAIR_ROOT, 1.0) if hair else (1.0, 1.0, 1.0, 1.0))
        me.color_attributes.active_color = attr
    for ob in others:
        me = ob.data
        attr = me.color_attributes.new("SkinShade", "FLOAT_COLOR", "CORNER")
        uv = me.uv_layers[0].data if ob.name.startswith("ponytail") and me.uv_layers else None
        for li in range(len(me.loops)):  # the ponytail's UV runs from its root (v 0) to the tip (v 1)
            root = lerp(HAIR_ROOT, 1.0, smoothstep(uv[li].uv[1] / 0.4)) if uv else 1.0
            attr.data[li].color = (1.0, 1.0, root, 1.0)
        me.color_attributes.active_color = attr
    print("WL skin shade: %d skin verts, AO mean %.3f, %d flush zones" % (
        len(ao_all), sum(ao_all) / max(len(ao_all), 1), len(centres)))


def export(rig, body, path):
    bpy.ops.object.select_all(action="DESELECT")
    rig.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = rig
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=False,
                              export_skins=True, export_animations=False, export_morph=False,
                              export_cameras=False, export_lights=False, export_texcoords=True,
                              export_normals=True, export_vertex_color="NAME",
                              export_vertex_color_name="SkinShade")  # 100.3: COLOR_0 for M_RiderSkin
    print("WL rider model:", path)


def riding_pose(rig):
    """Rough riding posture to check the skinning: lean, hips and knees bent, arms reaching forward."""
    for name, _, child in HELPERS:  # half way between its parent's turn and its bone's, as WLPose::Solve does
        turn_half = rig.pose.bones[name].constraints.new("COPY_ROTATION")
        turn_half.target, turn_half.subtarget, turn_half.influence = rig, child, 0.5
    def turn(name, axis, degrees):
        pb = rig.pose.bones[name]
        pivot = pb.head.copy()
        r = Matrix.Translation(pivot) @ Matrix.Rotation(math.radians(degrees), 4, axis) @ Matrix.Translation(-pivot)
        pb.matrix = r @ pb.matrix
        bpy.context.view_layer.update()
    turn("pelvis", "X", -10)
    for b in ("spine_01", "spine_02", "spine_03"):
        turn(b, "X", -12)
    turn("neck_01", "X", 25)
    for side in ("l", "r"):
        turn("thigh_" + side, "X", 95)
        turn("calf_" + side, "X", -95)
        turn("upperarm_" + side, "X", 75)
        turn("lowerarm_" + side, "X", 20)


def grip_pose(rig):
    """38.3: the right hand closed around a bar of 24 mm, to check the finger bones and their weights.
    Each finger bends about the knuckle line; the bar goes where the curled fingers leave room."""
    bones = rig.pose.bones
    side = (bones["index_01_r"].head - bones["pinky_01_r"].head).normalized()
    palm = Vector((-1.0, 0.0, 0.0))  # the right palm faces the thigh in the rest pose

    def turn(name, axis, degrees):
        pb = bones[name]
        pivot = pb.head.copy()
        pb.matrix = Matrix.Translation(pivot) @ Matrix.Rotation(math.radians(degrees), 4, axis) @ Matrix.Translation(-pivot) @ pb.matrix
        bpy.context.view_layer.update()
    # Which way is "closing" depends on the bone axes the base mesh gave; try it on one finger
    tip = bones["index_03_r"].tail.copy()
    turn("index_01_r", side, 10)
    sign = 1.0 if (bones["index_03_r"].tail - tip).dot(palm) > 0 else -1.0
    turn("index_01_r", side, -10)
    for f in FINGERS[1:]:
        for k, angle in ((1, 50), (2, 75), (3, 45)):
            turn("%s_%02d_r" % (f, k), side, sign * angle)
    # The thumb closes over the bar from the other side: it bends across the palm, about its own axis
    # turned square to the palm
    thumb_axis = (bones["thumb_02_r"].tail - bones["thumb_02_r"].head).cross(palm).normalized()
    tip = bones["thumb_03_r"].tail.copy()
    turn("thumb_01_r", thumb_axis, 10)
    thumb_sign = 1.0 if (bones["thumb_03_r"].tail - tip).dot(side) < 0 else -1.0
    turn("thumb_01_r", thumb_axis, -10)
    for k, angle in ((1, 25), (2, 35), (3, 30)):
        turn("thumb_%02d_r" % k, thumb_axis, thumb_sign * angle)
    centre = (bones["middle_02_r"].head + bones["middle_03_r"].tail + bones["ik_grip_r"].head) / 3.0
    bpy.ops.mesh.primitive_cylinder_add(radius=0.012, depth=0.22, location=centre,
                                        rotation=side.to_track_quat("Z", "Y").to_euler())
    bar = bpy.context.active_object
    bar.data.materials.append(bpy.data.materials["Rider_Shorts"])
    return centre, side


def render(out_dir, lod, rig, figure="male"):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 900
    scene.render.resolution_y = 1400
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("WLWorld")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.13, 0.14, 0.16, 1.0)
    world.node_tree.nodes["Background"].inputs[1].default_value = 1.0
    scene.world = world
    for name, energy, rot in (("key", 3.5, (50, 0, 35)), ("fill", 1.2, (60, 0, -140)), ("rim", 2.0, (70, 0, 180))):
        light = bpy.data.objects.new(name, bpy.data.lights.new(name, "SUN"))
        light.data.energy = energy
        light.data.angle = math.radians(15)
        light.rotation_euler = [math.radians(a) for a in rot]
        scene.collection.objects.link(light)
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    scene.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 1.95
    scene.camera = cam
    os.makedirs(out_dir, exist_ok=True)
    views = [("front", (0, 6, 0.88), (0, 0, 0.88), 1.95), ("side", (6, 0, 0.88), (0, 0, 0.88), 1.95),
             ("back", (0, -6, 0.88), (0, 0, 0.88), 1.95),
             ("head_front", (0, 6, 1.64), (0, 0, 1.64), 0.42), ("head_side", (6, 0.02, 1.64), (0, 0.02, 1.64), 0.46),
             ("head_back", (0, -6, 1.64), (0, 0, 1.64), 0.42), ("head_q", (4.2, 4.2, 1.9), (0, 0.02, 1.64), 0.46)]
    if os.environ.get("WL_DEBUG"):  # close-ups for checking details, not part of the delivery
        views += [("dbg_head", (2.5, 4.5, 1.75), (0, 0, 1.58), 0.42), ("dbg_feet", (3.0, 4.0, 0.5), (0.1, 0.05, 0.08), 0.5),
                  ("dbg_back", (-1.5, -5, 1.3), (0, 0, 1.15), 0.8), ("dbg_hand", (5, 1.5, 0.95), (0.4, 0, 0.85), 0.45)]
    if os.environ.get("WL_DEBUG"):
        views.append(("dbg_pose", (6, 0.4, 0.9), (0, 0.2, 0.85), 2.0))
    views.append(("grip", None, None, 0.22))
    # 38.12: the male preview shows the short cut, as the game does for hairstyle 0. Both figures carry the
    # tail strip; the pose collapses its two bones, so the preview collapses them too
    tail = [rig.pose.bones[n] for n in ("ponytail_01", "ponytail_02") if n in rig.pose.bones]

    def show_tail():
        for pb in tail:
            pb.scale = (1.0, 1.0, 1.0) if figure == "female" else (0.0, 0.0, 0.0)
        # 38.12: the bottle rides beside the hip in the rest pose, because its cage belongs to the bike and
        # the preview shows no bike. Collapse it the way the game hides an accessory a bike does not carry
        # 100.6: the preview shows the road helmet, as the game does on the road bike; the time trial shell
        # sits over it and used to hide it, its visor reading as a pair of glasses
        # 105.1: WL_HAT=1 previews the Santa hat instead of the road helmet; the game never shows both
        for acc in ("acc_bottle", "acc_helmet_tt"):
            if acc in rig.pose.bones:
                rig.pose.bones[acc].scale = (0.0, 0.0, 0.0)
        if "acc_hat" in rig.pose.bones:
            hat = rig.pose.bones["acc_hat"]
            hat.scale = (0.0, 0.0, 0.0)
            if os.environ.get("WL_HAT") not in (None, "", "0") and "acc_helmet_road" in rig.pose.bones:
                rig.pose.bones["acc_helmet_road"].scale = (0.0, 0.0, 0.0)
                hat.scale = (1.0, 1.0, 1.0)
        bpy.context.view_layer.update()

    show_tail()
    for view, loc, target, scale in views:
        if view == "dbg_pose":
            riding_pose(rig)
        if view == "grip":
            for pb in rig.pose.bones:
                pb.matrix_basis = Matrix.Identity(4)
            show_tail()
            bpy.context.view_layer.update()
            target, side = grip_pose(rig)
            loc = target + side * 0.6 + Vector((0.25, 0.2, 0.15))
        cam.location = loc
        cam.data.ortho_scale = scale
        cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = os.path.join(out_dir, "rider_%s_%s_%s.png" % (figure, lod, view))
        bpy.ops.render.render(write_still=True)
        print("WL rider preview:", scene.render.filepath)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--lod", action="append", choices=sorted(LODS), help="only this level (repeatable)")
    parser.add_argument("--body", action="append", choices=sorted(FIGURES), help="only this figure (repeatable)")
    parser.add_argument("--out", default="RawAssets/Models/Rider")
    parser.add_argument("--render", default=None, help="also render previews into this folder")
    args = parser.parse_args(argv)
    fetch_bundle()
    for figure in args.body or sorted(FIGURES):
        for lod in args.lod or sorted(LODS):  # each level gets a fresh scene, otherwise objects and materials pile up
            rig, body = build(lod, figure)
            export(rig, body, os.path.join(args.out, "rider_%s_%s.glb" % (figure, lod)))
            if args.render:
                render(args.render, lod, rig, figure)


if __name__ == "__main__":
    main()
