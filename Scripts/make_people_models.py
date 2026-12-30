"""Builds the Wattlands street figures (spectators and passers-by) in Blender and exports them as GLBs.

Same CC0 base meshes as the rider (make_rider_model.py, Blender Studio "Human Base Meshes"), the same rig
and skin weights, but street clothes instead of the kit: T-shirt with short sleeves, trousers, shoes and
hair, all material zones cut cleanly into the body with a hem at every edge. The clothes sit half a
centimetre to a centimetre off the skin, so the figures do not read as painted bodies. One figure is
posed (stand, wave, cheer, walk, hold, signup), the pose is baked into a static mesh and exported; the game
places many instances of a few poses per world. With --anim the near figure keeps its rig and gets sixteen
4 s loops (46.1, 46.4, 96.1-96.3, 110.1: ten of them motion capture, people_mocap.py) for the spectators right
beside the rider. Coordinates: meters,
X = figure's right, Y = forward, Z = up, origin on the ground.
UV0 is the rider's cylindrical layout, so the figures can wear the rider's cloth and skin textures.
Nothing is downloaded beyond the bundle the rider already uses; run people_mocap.py once before.

Usage (headless, from the project folder):
  blender -b --python Scripts/make_people_models.py -- [--figure male|female]...
      [--pose stand|wave|cheer|walk|hold|signup]... [--lod near|far]... [--out DIR] [--render DIR] [--anim]
Writes RawAssets/Models/People/people_<figure>_<pose>_<lod>.glb and, with --render DIR,
DIR/people_<figure>_<lod>.png (all poses in a row, one head-wear variant each). With --anim it writes
people_<figure>_anim.glb (rig, weights, sixteen loops) and DIR/people_<figure>_<loop>.png instead
(one sheet per loop, SHEET_FRAMES left to right).
"""
import argparse
import importlib.util
import math
import os
import sys
import zlib

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

HERE = os.path.dirname(os.path.abspath(__file__))


def script(name):
    """A script beside this one as a module. make_rider_model.py: body, rig, weights, cut zones and band profiles are
    shared, so the figures cannot drift away from the rider's build (same rig index, same UVs, same budgets);
    people_mocap.py: the captured loops."""
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


R = script("make_rider_model")

# The realistic bodies of the bundle; male and female share the topology, so joint_rings() finds the
# joints of either with the indices of the male one
BODIES = {"male": "GEO-body_male_realistic", "female": "GEO-body_female_realistic"}

# Slot names are what WLRoadLife dresses the figure by; the order is the mesh's material order.
# Person_Iris is the one slot the game never recolours: an iris in the shoe or hair slot would turn
# with the shoes or the hair of every instance
MATERIALS = ["Person_Skin", "Person_Shirt", "Person_Trousers", "Person_Shoes", "Person_Hair", "Person_Eye",
             "Person_Iris", "Person_Cap"]
SKIN, SHIRT, TROUSERS, SHOES, HAIR, EYE, IRIS, CAP = range(8)
PALETTE = {  # reference colours; the game recolours every instance except the iris
    "Person_Skin": ((0.62, 0.38, 0.27), 0.0, 0.55), "Person_Shirt": ((0.55, 0.60, 0.68), 0.0, 0.75),
    "Person_Trousers": ((0.08, 0.09, 0.13), 0.0, 0.8), "Person_Shoes": ((0.03, 0.03, 0.035), 0.0, 0.45),
    "Person_Hair": ((0.045, 0.032, 0.022), 0.0, 0.55), "Person_Eye": ((0.82, 0.82, 0.80), 0.0, 0.15),
    "Person_Iris": ((0.06, 0.045, 0.03), 0.0, 0.25), "Person_Cap": ((0.16, 0.10, 0.07), 0.0, 0.7)}
R.MATERIALS = MATERIALS  # part_object and the mesh slots read the module global

# Hem profiles, as in the rider's table: rows of (along the cut normal, out along the surface, material of
# the strip from the previous row). A t-shirt hem is a rolled edge, a trouser hem a simple fold. The
# neckband is no cut and so no profile: it is a strip lying on the neck (see add_collar).
R.BANDS.update({
    "shirt_hem": [(-0.008, -0.0015, None), (-0.008, 0.006, SHIRT), (0.002, 0.007, SHIRT), (0.003, -0.0015, SHIRT)],
    "sleeve": [(-0.006, -0.0015, None), (-0.006, 0.006, SHIRT), (0.002, 0.007, SHIRT), (0.003, -0.0015, SHIRT)],
    "trouser_hem": [(-0.004, -0.0015, None), (-0.004, 0.0045, TROUSERS), (0.010, 0.0045, TROUSERS),
                    (0.011, -0.0015, TROUSERS)],
})

# Triangle budgets per level: near for the sidewalk the camera rides past, far for the rows along the
# route. The face keeps its share, otherwise the big smooth torso eats it (as in rider_lods_check.py).
LODS = {"near": dict(body_tris=1550, head_tris=2300, eye_tris=240, res=0.30, bands=True),
        "far": dict(body_tris=340, head_tris=680, eye_tris=45, res=0.12, bands=False)}


class StreetZones(R.Zones):
    """Cut planes for street clothes. The rider's kit planes (gloves, socks, jersey hem above the hip) do
    not apply; the feet stay and become the shoes, which shoes() rounds off below the trouser hem."""

    def __init__(self, L, rig, female):
        super().__init__(L, rig)
        self.female = female
        self.ear, self.eye = L["ear"], L["eye"]
        hip, eye, ear = L["hip"], L["eye"], L["ear"]
        # T-shirt hem just above the hip joint, so it hangs over the trousers' waistband. Below the crotch
        # the plane cut the torso and both thighs, and the band's single ring bridged them (white flaps)
        self.hem = (Vector((0, 0, hip.z + 0.02)), Vector((0, -0.12, 1)).normalized())
        # Hairline above the brow, dropping towards the back of the skull; the female plane drops faster,
        # so her hair reaches the nape where his stops above the ears. One plane keeps the edge clean; a
        # second rule for the sides (tried first) left a dark band around the ears like headphones
        self.hair = (Vector((0, eye.y - 0.015, eye.z + (0.04 if female else 0.06))),
                     Vector((0, -0.8 if female else -0.5, 1)).normalized())

        for side, sx in (("l", -1.0), ("r", 1.0)):
            m = lambda p: Vector((sx * p.x, p.y, p.z))
            arm = (m(L["elbow"]) - m(L["shoulder"])).normalized()
            calf = (m(L["ankle"]) - m(L["knee"])).normalized()
            self.sides[side]["sleeve"] = (m(L["shoulder"]).lerp(m(L["elbow"]), 0.38), arm)
            self.sides[side]["trouser"] = (m(L["ankle"]) - calf * 0.03, calf)
        self.shoe_top = -1.0  # cut_kit drops the feet for the rider's own shoe part; the figures keep them

    def material(self, co, bone, low, pts=None):
        if bone == "head":
            ear = self.ear
            # The ear sticks out further than the skull above it; keyed on that, the ear stays skin
            # without punching a bald patch into the hair, which the hairline plane would otherwise
            # cut across the top of the ear (dark caps on both ears, seen in the first renders)
            if (abs(co.x) > abs(ear.x) - 0.015 and abs(co.z - ear.z) < 0.03 and co.y < self.eye.y
                    and abs(co.x) < abs(ear.x) + 0.02):
                return SKIN
            if R.plane_side(co, self.hair) > 0:
                return HAIR
            return SKIN
        if bone == "neck_01" or self.in_neck(co, pts):
            return SKIN
        if bone.startswith("spine") or bone == "pelvis":
            # The chin and jaw lie above the neckline and in front of the neck; the shoulder plate beside
            # them stays clothed (the rider's rule, see Zones.material)
            if self.above_neck(co):
                return SKIN
            return SHIRT if R.plane_side(co, self.hem) > 0 else TROUSERS
        part, side = bone.rsplit("_", 1)
        z = self.sides[side]
        if part == "upperarm":
            return SHIRT if R.plane_side(co, z["sleeve"]) < 0 else SKIN
        if part in ("lowerarm", "hand"):
            return SKIN
        if part == "thigh":
            return SHIRT if R.plane_side(co, self.hem) > 0 else TROUSERS
        if part in ("calf", "foot", "ball"):
            return SHOES if R.plane_side(co, z["trouser"]) > 0 else TROUSERS
        return SKIN

    def cuts(self):
        out = [(self.hem, self.hem[0], 0.30, {"pelvis", "spine_01", "spine_02", "spine_03", "thigh_l", "thigh_r"},
                "shirt_hem"),
               (self.hair, self.hair[0], 0.16, {"head", "neck_01"}, None)]
        for side, z in self.sides.items():
            out += [(z["sleeve"], z["sleeve"][0], 0.075, {"upperarm_" + side, "spine_04"}, "sleeve"),
                    (z["trouser"], z["trouser"][0], 0.09, {"calf_" + side, "foot_" + side}, "trouser_hem")]
        return out


# How far the clothes stand off the skin; the shirt ramps up to it behind the neckband, so the neckline
# stays flush and the band lies on the cloth instead of hovering over a step. The ramp starts at the
# measured neckline: measured from the neck's own radius it left the shirt standing a few millimetres
# proud where the collar ring runs wider, and that edge poked through the band.
SHIRT_OFF = 0.009


def puff(body, zones, shirt=SHIRT_OFF, trousers=0.010):
    """Clothes sit a centimetre off the skin instead of following it like paint. This runs before
    the zones are cut, so each cut line and its hem band land on the same surface and no step opens."""
    neck = zones.neck[0]
    for v in body.data.vertices:
        m = zones.material(v.co, zones.bone(v.co), v.co)
        if m == SHIRT:
            r0 = zones.neck[1] if zones.neck_r is None else zones.neck_r[zones.neck_index(v.co)]
            ramp = min(1.0, (math.hypot(v.co.x - neck.x, v.co.y - neck.y) - r0) / 0.06)
            v.co += v.normal * (shirt * max(0.0, ramp))
        elif m == TROUSERS:
            v.co += v.normal * trousers


def add_collar(part, ring):
    """Ribbed neckband: a flat strip along the measured neckline on the neck, joined into a ring. The
    shirt's colour edge follows the face grid, so it is ragged at this triangle count; the band covers it
    and gives the neckline its smooth outline. It is 30 mm wide because the faces at the collar are up to
    47 mm high (p95 33 mm); a narrower band let skin show under it or shirt above it. At the back of the
    male figure one shirt corner still stands about 10 mm above the band's upper edge: the shoulder face
    there is 4 cm tall, it carries the band's own colour, and covering it would take a 52 mm band, three
    quarters wider. Every third ring point: the band is four quads per point, and at full resolution it
    alone cost 768 triangles of the near level's 6000."""
    ring = ring[::3]
    R.ribbon(part, [co for co, _ in ring], [n for _, n in ring], 0.030, 0.0035, SHIRT, closed=True)


def shoes(body, zones, lift=0.008, sole=0.004):
    """Shoes instead of a dark colour zone over the bare foot, without a triangle: the foot is smoothed
    into one closed upper, lifted to the bulk of a shoe and laid on a flat sole. The toes keep faint
    bumps; at the distance the figures are seen they disappear, and a lofted shoe like the rider's
    (`make_rider_model.shoe_part`) would cost a budget the near level does not have."""
    bm = bmesh.new()
    bm.from_mesh(body.data)
    shoe = [v for v in bm.verts
            if zones.material(v.co.copy(), zones.bone(v.co.copy()), v.co.copy()) == SHOES]
    for _ in range(5):
        bmesh.ops.smooth_vert(bm, verts=shoe, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    bm.normal_update()
    for v in shoe:
        v.co += v.normal * lift
        v.co.z = max(v.co.z, sole)
    bm.to_mesh(body.data)
    bm.free()


# Head wear (46.4): a cap with a visor, a beanie and long hair. All three are built into every figure and
# the vertex colour names which one a face belongs to; M_PersonCloth drops the two a figure does not wear,
# so the game keeps one mesh per figure, pose and level and still varies the heads per instance.
WEAR_NAME = "Wear"
WEAR_KINDS = ("cap", "beanie", "hair")
WEAR_CODES = (0.25, 0.5, 0.75)


def headwear(head_bvh, L, kind, lod):
    """A shell over the skull, cut at its own rim line like the rider's helmet: the cap above the brow with
    a visor, the beanie a little lower with a rolled cuff, the long hair as a bob down over the ears with a
    tail tied at the nape. The rim heights come from the same landmarks as the hairline of the face cut, so
    the painted hair edge disappears under the shape instead of peeking out below it."""
    p = R.Part(kind, {"head": 1.0})
    eye, ear = L["eye"], L["ear"]
    c = Vector((0.0, R.lerp(ear.y, eye.y, 0.45), eye.z + 0.02))
    brow = eye.z + min(L["eye_r"], 0.03)
    # (front, side, back) rim height. The hairline of StreetZones sits at brow + 0.04 (male) / + 0.06
    # (female); the hats start at or above it, so the painted hair edge never shows below them. The long
    # hair may cross it at the sides, where the painted hair underneath is hair as well
    rims = {"cap": (brow + 0.075, L["ear_top"] + 0.045, ear.z + 0.045),
            "beanie": (brow + 0.085, L["ear_top"] + 0.015, ear.z - 0.005),
            "hair": (brow + 0.060, ear.z - 0.010, ear.z - 0.005)}
    # The base hair lies up to a centimetre over the skull, so every shape keeps clear of it rather than
    # being laid on the skin, where it would poke out of the hair at the crown
    offset = {"cap": 0.023, "beanie": 0.028, "hair": 0.030}[kind]
    front, side, back = rims[kind]

    def hit_r(d):
        co, _ = R.surface(head_bvh, c + d * 0.4, -d)  # from outside in: the outermost skin
        return (co - c).length if co is not None else 0.09

    def rim(phi):
        t = abs(phi) / math.pi
        if t < 0.5:
            # Flat across the brow and only dropping towards the ear: a drop from the middle on drew a
            # pointed hairline into every shape
            return R.lerp(front, side, R.smoothstep(max(0.0, (t - 0.2) / 0.3)))
        return R.lerp(side, back, R.smoothstep((t - 0.5) / 0.5))

    # Coarse on purpose: all three shapes ride along in every figure and two of them are dropped per
    # instance, so their triangles are paid for and rarely seen
    na = 20 if lod == "near" else 10
    nv = 3 if lod == "near" else 1
    rows, phis = [], []
    for j in range(nv + 1):
        row = []
        for i in range(na):
            phi = -math.pi + 2.0 * math.pi * i / na
            r0 = hit_r(Vector((math.sin(phi), math.cos(phi), 0.0)))
            th0 = math.asin(max(-0.95, min(0.95, (rim(phi) - c.z) / (r0 + 0.02))))
            th = R.lerp(th0, math.radians(87), (j / nv) ** 0.9)
            d = Vector((math.sin(phi) * math.cos(th), math.cos(phi) * math.cos(th), math.sin(th)))
            pt = c + d * (hit_r(d) + offset)
            row.append(p.v(pt, (i / na, j / nv)))
            if j == 0:
                phis.append(phi)
        rows.append(row)
    p.grid(rows, [CAP] * nv)
    # The lid closes the top row, sitting on its mean height: above the crown the rays all hit the same
    # point at different lengths, and an apex on that point alone drew every shape to a spike
    crown = sum((p.verts[i] for i in rows[-1]), Vector()) / len(rows[-1]) + Vector((0.0, 0.0, 0.004))
    p.fan(rows[-1], crown, CAP)
    p.sharp = kind != "hair"  # long hair reads softer; the hats keep their hard knit edge
    if kind == "cap":
        # Visor: the front of the rim pulled forward and a little down. Its ends stop well before the ears
        arc = [i for i in range(na) if abs(phis[i]) < math.radians(50)]
        tip = [p.v(p.verts[rows[0][i]] + Vector((math.sin(phis[i]), math.cos(phis[i]), 0.0)) * 0.075
                   + Vector((0.0, 0.0, -0.020))) for i in arc]
        p.grid([[rows[0][i] for i in arc], tip], [CAP], closed=False)
    elif kind == "beanie":
        # Cuff: the rim rolled over once and standing 4 mm proud, so the knit edge reads at 20 m
        cuff = []
        for i in range(na):
            d = Vector((math.sin(phis[i]), math.cos(phis[i]), 0.0))
            r0 = hit_r(d)
            th = math.asin(max(-0.95, min(0.95, (rim(phis[i]) - 0.026 - c.z) / (r0 + 0.02))))
            e = Vector((math.sin(phis[i]) * math.cos(th), math.cos(phis[i]) * math.cos(th), math.sin(th)))
            cuff.append(p.v(c + e * (hit_r(e) + offset + 0.004)))
        p.grid([cuff, rows[0]], [CAP])
    elif kind == "hair":
        # Long hair tied at the nape: a tail of three tapering rings hanging from the back of the head,
        # so the hair reads as long from the front too and not only as a hood around the skull
        nape = c.y - hit_r(Vector((0.0, -1.0, 0.0))) - offset
        top = ear.z + 0.005
        rings = []
        for k, (drop, rad) in enumerate(((0.0, 0.036), (0.10, 0.028), (0.21, 0.018))):
            ring = []
            for i in range(8):
                a = math.tau * i / 8
                ring.append(p.v(Vector((c.x + math.sin(a) * rad,
                                        nape - drop * 0.12 + math.cos(a) * rad,
                                        top - drop)), (i / 8, k / 3)))
            rings.append(ring)
        p.grid(rings, [CAP, CAP])
        p.fan(rings[-1], Vector((c.x, nape - 0.21 * 0.12, top - 0.21)), CAP, flip=True)
    return p


def wear(ob, code):
    """Marks every vertex of the object with its head-wear variant (0 = none). Blender joins the colour
    layers, the glTF exporter writes them as COLOR_0 and the game's cloth material reads R."""
    me = ob.data
    attr = me.color_attributes.get(WEAR_NAME) or me.color_attributes.new(WEAR_NAME, "FLOAT_COLOR", "POINT")
    for d in attr.data:
        d.color = (code, 0.0, 0.0, 1.0)
    for i, a in enumerate(me.color_attributes):
        if a.name == WEAR_NAME:
            me.color_attributes.active_color_index = i
            me.color_attributes.render_color_index = i


def only_wear(ob, code):
    """Drops the head wear this figure does not wear: a preview mesh would otherwise show all three shapes
    on one head. The game hides them in the vertex shader instead (M_PersonCloth). The colour layer comes
    back from an imported GLB on the corners, from the build on the vertices, so both are read."""
    me = ob.data
    # The build keeps the layer as Wear; a GLB read back in holds it as its only colour layer, Color
    attr = me.color_attributes.get(WEAR_NAME) or (me.color_attributes[0] if len(me.color_attributes) == 1 else None)
    verts = [0.0] * len(me.vertices)
    if attr is not None:
        if attr.domain == "POINT":
            for i, d in enumerate(attr.data):
                verts[i] = d.color[0]
        else:
            for poly in me.polygons:
                for li in poly.loop_indices:
                    verts[me.loops[li].vertex_index] = attr.data[li].color[0]
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.verts.ensure_lookup_table()
    drop = [f for f in bm.faces
            if any(verts[v.index] > 0.05 and abs(verts[v.index] - code) > 0.02 for v in f.verts)]
    bmesh.ops.delete(bm, geom=drop, context="FACES")
    bm.to_mesh(me)
    bm.free()


def eye_materials(eyes, forward=Vector((0, 1, 0)), iris=0.45):
    """Sclera in the eye slot, iris in the fixed iris slot: the figures need no iris texture."""
    for e in eyes:
        me = e.data
        c = sum((v.co for v in me.vertices), Vector()) / len(me.vertices)
        for poly in me.polygons:
            d = (poly.center - c).normalized()
            poly.material_index = IRIS if d.dot(forward) > math.cos(iris) else EYE


# ----------------------------------------------------------------------------------------------------
# Poses, applied to the rig and then baked

def turn(rig, name, axis, degrees):
    """Rotate a pose bone about a world axis through its head (the rider's own helper, riding_pose)."""
    pb = rig.pose.bones[name]
    pivot = pb.head.copy()
    r = Matrix.Translation(pivot) @ Matrix.Rotation(math.radians(degrees), 4, axis) @ Matrix.Translation(-pivot)
    pb.matrix = r @ pb.matrix
    bpy.context.view_layer.update()


def palm_normal(rig, side):
    """The direction the palm faces in the current pose. The base mesh's hands hang with the palm towards
    the thigh, and no bone points that way, so it is taken once from the rest pose and turned with the
    hand bone from there."""
    hand = rig.pose.bones["hand_" + side]
    local = hand.bone.matrix_local.to_3x3().inverted() @ Vector((-1.0 if side == "r" else 1.0, 0.0, 0.0))
    return (hand.matrix.to_3x3() @ local).normalized()


def palm_to(rig, side, direction, amount=1.0):
    """Rolls the arm about its own axis until the palm faces `direction`, as far as the palm's fixed
    angle to the forearm allows. Without it a raised hand shows its back: lifting the arm turns the palm
    (down-inwards while it hangs) outwards, and the figure shows its knuckles to the person it greets.
    96.2: `amount` scales the roll, so a gesture's envelope fades it in from the rest pose. 110.1: the hand gets all
    of the roll, upper arm, forearm and wrist reach it in steps; all at the elbow it wrings a sleeve like a sweet
    wrapper."""
    bones = rig.pose.bones
    arm = bones["lowerarm_" + side]
    axis = (arm.tail - arm.head).normalized()
    n = palm_normal(rig, side)
    n = n - axis * n.dot(axis)
    t = Vector(direction).normalized()
    t = t - axis * t.dot(axis)
    if n.length < 0.1:  # palm and forearm in a line: nothing to roll, the angle would come out of noise
        return
    if t.length < 0.2:  # the target lies along the forearm, no roll can reach it
        return
    n.normalize()
    t.normalize()
    roll = amount * math.atan2(axis.dot(n.cross(t)), n.dot(t))
    parts = [(bones["%s_%s" % (b, side)], share) for b, share in (
        ("upperarm", 0.35), ("lowerarm", 0.65), ("lowerarm_twist_01", 0.85), ("hand", 1.0))]
    want = []
    for pb, share in parts:
        own = axis if pb.name.startswith("hand") else (pb.tail - pb.head).normalized()
        at = Matrix.Translation(pb.head)
        want.append(at @ Matrix.Rotation(share * roll, 4, own) @ at.inverted() @ pb.matrix)
    for (pb, _), matrix in zip(parts, want):
        pb.matrix = matrix
        bpy.context.view_layer.update()


CURL = (12, 18, 10)  # pose_stand's loose hand


def curl(rig, side, amounts=CURL, index=None):
    """Loose fingers instead of a flat hand: each joint bends about the knuckle line, the index by `index` if given. Which
    way is 'closing' depends on the bone axes the base mesh gave, so it is probed on one finger first. 110.1: the thumb
    does not bend like a finger, or it sticks out: it lies beside the index in a loose hand and folds over the
    fingers in a fist."""
    bones = rig.pose.bones
    axis = (bones["index_01_" + side].head - bones["pinky_01_" + side].head).normalized()
    palm = palm_normal(rig, side)
    tip = bones["index_03_" + side].tail.copy()
    turn(rig, "index_01_" + side, axis, 10)
    sign = 1.0 if (bones["index_03_" + side].tail - tip).dot(palm) > 0 else -1.0
    turn(rig, "index_01_" + side, axis, -10)
    for f in R.FINGERS:
        for k, angle in enumerate(index if index and f == "index" else amounts, 1):
            turn(rig, "%s_%02d_%s" % (f, k, side), axis, sign * angle)
    loose = R.smoothstep((amounts[0] - 6.0) / 6.0)  # an open hand keeps its thumb spread
    fist = R.smoothstep((amounts[0] - 28.0) / 30.0)
    if loose <= 0.0:
        return
    ahead = (bones["middle_01_" + side].head - bones["hand_" + side].head).normalized()
    # (towards the fingertips, out of the palm, towards the index) of the three joints
    for k, (rest, closed) in enumerate((((0.90, 0.38, 0.22), (0.75, 0.65, 0.0)),
                                        ((0.97, 0.22, 0.00), (0.45, 0.35, -0.8)),
                                        ((0.98, 0.18, -0.06), (0.1, -0.1, -1.0))), 1):
        x, y, z = L(rest, closed, fist)
        bone = bones["thumb_%02d_%s" % (k, side)]
        q = (bone.tail - bone.head).rotation_difference(ahead * x + palm * y + axis * z)
        turn(rig, bone.name, q.axis, loose * math.degrees(q.angle))


def pose_stand(rig, female):
    for side, sx in (("l", -1.0), ("r", 1.0)):
        turn(rig, "upperarm_" + side, "Y", sx * (16.0 if female else 18.0))
        turn(rig, "lowerarm_" + side, "X", 12)
        curl(rig, side)
    turn(rig, "head", "Z", 8)


# 110.1: but for the plain standing one the baked poses are their loops at the moment the game hands over to them
# (WLCrowd::StartPhase). hold: both hands in front of the chest, palms towards the figure, holding a card up to the road;
# signup: the card raised overhead. The card is a box the game places at the hands (WLRoadLife)
POSES = {"stand": lambda rig, figure: pose_stand(rig, figure == "female"),
         "wave": lambda rig, figure: ANIMS["wave"](rig, ARMS_UP, figure),
         "cheer": lambda rig, figure: ANIMS["cheer"](rig, ARMS_UP, figure),
         "walk": lambda rig, figure: ANIMS["walk"](rig, WALK_START, figure),
         "hold": lambda rig, figure: anim_hold(rig, 0.0, figure),
         "signup": lambda rig, figure: anim_signup(rig, SIGNUP_START, figure)}


# ----------------------------------------------------------------------------------------------------
# Loops for the animated figures (46.1): the same helpers, driven by the phase of the loop, keyed into
# Blender actions. The game plays them on skinned figures near the rider; the baked poses above stay for
# the rest of the crowd.
# 96.2: every loop is a 4 s phrase. The standing loops (STAND_FAMILY) rise out of the standing pose, play
# their gesture and settle back into it, so frame 0 of each is exactly pose_stand: a figure enters its loop
# there from the baked standing pose, and a cross-fade (UWLCrowdAnim, 110.2) may start there. Under every
# standing loop runs the same body layer (weight shift, breathing), scaled per figure, so a row of
# spectators does not stand like mannequins between their gestures.

ANIM_FPS = 24
ANIM_FRAMES = 96  # 4 s at 24 fps; the last key repeats the first so the loop closes
LOOP_S = ANIM_FRAMES / ANIM_FPS
RAISE = {"r": -1.0, "l": 1.0}  # sign of an upperarm Y turn that lifts the arm out to the side


def smooth(a, b, u):
    return R.smoothstep((u - a) / (b - a))


def env(u, up=(0.02, 0.14), down=(0.72, 0.84)):
    """0 in the rest window (u in [0.84, 1) and [0, 0.02), about 0.7 s), 1 through the gesture. Every loop's
    envelopes keep to that window: the game starts a figure baked standing at 0.86..0.99 of its loop
    (WLCrowd::StartPhase), where it must still be the baked pose. 96.2: the loops stagger their up and down
    inside it, so a group that enters the pool together does not raise and drop its arms as one."""
    return smooth(*up, u) * (1.0 - smooth(*down, u))


def L(a, b, e):
    """Lerp of numbers or of curl tuples."""
    if isinstance(a, tuple):
        return tuple(L(x, y, e) for x, y in zip(a, b))
    return a + (b - a) * e


def S(u, f, lag=0.0):
    """Oscillation at f Hz over the 4 s loop, lagging by `lag` cycles. Every gesture term is multiplied by
    its envelope, so any frequency closes the seam."""
    return math.sin(2.0 * math.pi * (f * LOOP_S * u - lag))


def K(figure):
    """Per-figure amplitude of the body layer, 0.7 .. 1.3. crc32, not hash(): that one is salted per run."""
    return 0.7 + 0.6 * (zlib.crc32(figure.encode()) % 100) / 100.0


def SX(figure):
    """Per-figure side of the weight shift, so half the figures start onto the other leg."""
    return 1.0 if zlib.crc32(figure.encode()) & 0x100 else -1.0


def rest_y(side, female):
    return -RAISE[side] * (16.0 if female else 18.0)  # pose_stand's arm


SHOULDER = 0.38  # 110.1: degrees of shoulder per degree of arm above the horizontal; anatomy has a third to a half


def lift_shoulder(rig, side, degrees):
    """The shoulder rises, the arm keeps its direction; applied before the upper arm's own turns. Without it a raised
    arm leaves a notch where the sleeve meets the trunk."""
    turn(rig, "clavicle_" + side, "Y", RAISE[side] * degrees)
    turn(rig, "upperarm_" + side, "Y", -RAISE[side] * degrees)


def shrug(rig, side, raise_deg):
    """The shoulder comes up with an arm lifted above the horizontal; about 7 degrees at 150 carry the arm along."""
    over = max(0.0, raise_deg - 90.0)
    turn(rig, "clavicle_" + side, "Y", RAISE[side] * 0.12 * over)
    lift_shoulder(rig, side, (SHOULDER - 0.12) * over)


def rest_arm(rig, side, female):
    turn(rig, "upperarm_" + side, "Y", rest_y(side, female))
    turn(rig, "lowerarm_" + side, "X", 12)
    curl(rig, side)


# 96.2: the start windows of WLCrowd::StartPhase. The body layer rests in both, the gestures in the second;
# talk also rests in the first, where the second partner of a talking pair starts (listening)
LISTEN = (0.43, 0.49)
REST = (0.86, 0.99)


def body_phase(u):
    """96.2: the body layer's phase, 0 .. 1 over the loop: a shift onto one leg and back over [0, 0.42], onto
    the other and back over [0.5, 0.84], standing still (zero, with zero slope) on [0.42, 0.5] and [0.84, 1],
    so the layer is exactly the standing pose in both start windows."""
    return 0.5 * smooth(0.0, 0.42, u) + 0.5 * smooth(0.5, 0.84, u)


def relaxed(x):
    """max(0, x) without the corner: the knee eases in where the weight changes sides."""
    return smooth(0.0, 1.0, x) * x


def body(rig, u, k, sx, shoulders=True):
    """96.2: two weight shifts (one onto each leg) and two breaths per loop, zero in both start windows. The
    hip drops on the relaxed side and its knee unlocks, the legs stay plumb under it, the spine tilts back so
    the head stays over the feet.
    96.3: `shoulders` False leaves out the breath's shoulder lift, which would swing the sign holders' hands
    apart and together by 2 cm."""
    s = body_phase(u)
    w = sx * math.sin(2.0 * math.pi * s)
    b = (1.0 - math.cos(4.0 * math.pi * s)) * 0.5
    turn(rig, "pelvis", "Y", 2.5 * k * w)  # a positive turn drops the right hip
    for side, relaxed_ in (("l", relaxed(-w)), ("r", relaxed(w))):
        turn(rig, "thigh_" + side, "Y", -2.5 * k * w)
        turn(rig, "thigh_" + side, "X", 4 * k * relaxed_)
        turn(rig, "calf_" + side, "X", -8 * k * relaxed_)
        turn(rig, "foot_" + side, "X", 4 * k * relaxed_)
    turn(rig, "spine_01", "Y", -1.5 * k * w)
    turn(rig, "spine_02", "X", 1.0 * b)
    for side in ("l", "r") if shoulders else ():
        turn(rig, "clavicle_" + side, "Y", RAISE[side] * 0.8 * b)


SIGN_GAP = 0.50  # 96.3: the hands' distance on the card, 6 cm inside its edges (WLRoadLife: 0.62 m wide)
SIGN_ARMS = (17, 71)  # 110.3: upper arm and forearm of pose_hold; the forearms lie nearly level, the card ends below the chin
# 96.3: pose_hold's palm direction (0, -1, 0) seen before its X turns
SIGN_PALM = Matrix.Rotation(math.radians(-sum(SIGN_ARMS)), 3, "X") @ Vector((0.0, -1.0, 0.0))


def sign_arms(rig, upper_x, lower_x, raise_deg=0.0):
    """96.3: both arms on the card. The frontal (Y) turns come first and never change, only the X turns move.
    110.1: shoulders that rise with the arms pull the hands together and every figure's arms are of another length, so at
    the end the forearms turn in or out until the grip points stand SIGN_GAP apart: the card the game hangs between them
    (ik_grip_l/r) fits in every frame."""
    for side, sx in (("r", -1.0), ("l", 1.0)):
        lift_shoulder(rig, side, SHOULDER * max(0.0, raise_deg - 90.0))
        turn(rig, "upperarm_" + side, "Y", sx * -16)
        turn(rig, "lowerarm_" + side, "Y", sx * 18)
        # Palms back at the chest (the card lies against them), rolled before the X turns: a roll after them
        # would change with the arm's angle and swing the grip points in and out by 2 cm
        palm_to(rig, side, SIGN_PALM)
        turn(rig, "upperarm_" + side, "X", upper_x)
        turn(rig, "lowerarm_" + side, "X", lower_x)
        curl(rig, side, (24, 28, 14))  # a loose grip on the card's edge
    l, r = grip_points(rig)
    across, half = (r - l).normalized(), (SIGN_GAP - (r - l).length) * 0.5
    for side, grip, out in (("l", l, -across), ("r", r, across)):
        arm = grip - rig.pose.bones["lowerarm_" + side].head
        reach = arm.dot(out)
        turn(rig, "lowerarm_" + side, arm.cross(out).normalized(),
             math.degrees(math.asin((reach + half) / arm.length) - math.asin(reach / arm.length)))


def anim_hold(rig, u, figure):
    """The sign held up to the road at the chest: the arms keep their grip, the body layer and a look along
    the road move the figure, so the card stays in the hands. 96.3: frame 0 is pose_hold."""
    body(rig, u, K(figure), SX(figure), shoulders=False)
    sign_arms(rig, *SIGN_ARMS)
    turn(rig, "spine_03", "X", 2)
    turn(rig, "head", "X", 4 + 3 * math.sin(4.0 * math.pi * u))
    turn(rig, "head", "Z", 14 * math.sin(2.0 * math.pi * u))


# 96.3: where the game starts a figure baked with its card raised; body layer and pump pass zero there
SIGNUP_START = 0.5


def anim_signup(rig, u, figure):
    """96.3: the card goes up over the head in about 0.6 s, is pumped there about three times and comes
    down again; frame 0 is pose_hold, so the game can cut between hold and signup."""
    e = env(u, (0.04, 0.20), (0.68, 0.84))
    # The forearms straighten ahead of the upper arms and bend again only after they have come down, so the
    # card goes up and down at arm's length in front of the face instead of brushing the nose
    e_fore = env(u, (0.02, 0.14), (0.72, 0.84))
    body(rig, u, K(figure), SX(figure), shoulders=False)
    # Overhead a little in front (upper arm 140, forearm 25 degrees ahead of vertical); the pump stretches the
    # elbow as the shoulder lifts, so the forearm never tips back over the face
    sign_arms(rig, L(SIGN_ARMS[0], 135, e) + 6 * e * S(u, 1.5),
              L(SIGN_ARMS[1], 15, e_fore) - 10 * e_fore * S(u, 1.5), L(SIGN_ARMS[0], 135, e))
    turn(rig, "spine_03", "X", 2 + 3 * e * S(u, 1.5, 0.15))
    turn(rig, "pelvis", "Z", 3 * e * S(u, 0.75))
    turn(rig, "head", "X", L(4, 8, e))  # chin up, under the card


def anim_point(rig, u, figure):
    """One arm stretched towards the road, in one slow sweep along it (a generic sweep: its timing and
    direction know nothing of the rider); the other one hangs relaxed. The palm is turned down (a palm towards the
    road would read as a wave), 110.1: the index straight along the forearm, the other fingers closed."""
    female = figure == "female"
    e = env(u, (0.09, 0.22), (0.70, 0.84))
    sweep = 2.0 * smooth(0.14, 0.7, u) - 1.0
    late = 2.0 * smooth(0.2, 0.76, u) - 1.0  # the head follows the hand
    body(rig, u, K(figure), SX(figure))
    turn(rig, "upperarm_l", "Y", rest_y("l", female))
    turn(rig, "upperarm_l", "X", 8 * e)
    turn(rig, "lowerarm_l", "X", L(12, 18, e))
    curl(rig, "l", L(CURL, (12, 15, 9), e))
    turn(rig, "upperarm_r", "Y", rest_y("r", female))
    turn(rig, "upperarm_r", "X", L(0, 88, e))
    turn(rig, "upperarm_r", "Z", -25 * e * sweep)  # along the road, not up and down; wide enough to read at 20 m
    turn(rig, "lowerarm_r", "X", L(12, 4, e))
    palm_to(rig, "r", (0, 0, -1), e)
    curl(rig, "r", L(CURL, (60, 80, 50), e), L(CURL, (2, 3, 2), e))
    bones = rig.pose.bones
    q = (bones["index_03_r"].tail - bones["index_01_r"].head).rotation_difference(
        bones["lowerarm_r"].tail - bones["lowerarm_r"].head)
    turn(rig, "hand_r", q.axis, e * math.degrees(q.angle))
    turn(rig, "spine_03", "Z", -4 * e * sweep)
    turn(rig, "head", "Z", L(8, -16, e) - 6 * e * late)


def anim_fistpump(rig, u, figure):
    """One fist driven up and down, the shoulder working with it, the elbow lagging, the body rocking into
    the beat; the fist squeezes at the top and drops to head height between the punches."""
    female = figure == "female"
    e = env(u, (0.05, 0.15))
    p = S(u, 1.5)
    body(rig, u, K(figure), SX(figure))
    turn(rig, "upperarm_l", "Y", rest_y("l", female))
    turn(rig, "upperarm_l", "X", 8 * e)
    turn(rig, "lowerarm_l", "X", L(12, 20, e))
    curl(rig, "l", L(CURL, (12, 15, 9), e))
    # 10 degrees lower than 96.1's -148: the shrug lifts the whole arm by up to 7 more, and the fist crossed
    # over the head of the short-armed Sketchfab figures at the top of the pump
    y = L(rest_y("r", female), -136, e) - 10 * e * p
    shrug(rig, "r", -y)
    turn(rig, "upperarm_r", "Y", y)
    turn(rig, "upperarm_r", "X", e * (-14 + 12 * p))
    turn(rig, "lowerarm_r", "X", L(12, 45, e) - 35 * e * S(u, 1.5, 0.1))
    squeeze = 4 * e * max(0.0, p)
    curl(rig, "r", tuple(a + squeeze for a in L(CURL, (60, 80, 50), e)))  # a closed fist
    turn(rig, "spine_03", "Z", -5 * e * S(u, 1.5, 0.15))
    turn(rig, "pelvis", "Z", 3 * e * p)
    turn(rig, "head", "Z", 8)
    turn(rig, "head", "X", 8 * e)  # chin up


def anim_bounce(rig, u, figure):
    """Knees bending with the beat and the bent arms pumping in front of the body with it: the hype of a sprint or a
    finish. 110.3: no longer out sideways, where the hands went into the next figure. The knees only dip as far as the soles stay on the ground: the feet are planted in
    every standing loop, so nobody hops."""
    female = figure == "female"
    e = env(u, (0.04, 0.13))
    beat = S(u, 2)
    body(rig, u, K(figure), SX(figure))
    for side in ("l", "r"):
        turn(rig, "thigh_" + side, "X", e * (6 - 3 * beat))
        turn(rig, "calf_" + side, "X", e * (-10 + 6 * beat))
        turn(rig, "upperarm_" + side, "Y", L(rest_y(side, female), RAISE[side] * (3 + 5 * beat), e))
        turn(rig, "lowerarm_" + side, "Y", -RAISE[side] * 14 * e)
        turn(rig, "upperarm_" + side, "X", (16 + 14 * beat) * e)
        turn(rig, "lowerarm_" + side, "X", L(12, 62 + 20 * beat, e))
        curl(rig, side, L(CURL, (18, 22, 12), e))
    turn(rig, "spine_03", "X", e * (3 + 3 * beat))
    turn(rig, "head", "Z", 8)
    turn(rig, "head", "X", e * (5 - 2 * beat))


def pose_peer(rig, u, figure, e, raise_, swing, fold, e_fold=None):
    """96.2: `e_fold` leads `e` on the way up and trails it on the way down, so the forearm comes in towards
    the body before the elbow climbs, instead of a raised elbow with the hand dangling below it."""
    female = figure == "female"
    e_fold = e if e_fold is None else e_fold
    body(rig, u, K(figure), SX(figure))
    rest_arm(rig, "l", female)
    # The elbow goes out and up to shoulder height and swings forward, the forearm folds in at the brow,
    # fingers pointing to the other side: a visor, not a hand on the face
    y = L(rest_y("r", female), -raise_, e)
    shrug(rig, "r", -y)
    turn(rig, "upperarm_r", "Y", y)
    turn(rig, "upperarm_r", "Z", swing * e)
    turn(rig, "lowerarm_r", "Z", fold * e_fold)
    turn(rig, "lowerarm_r", "X", L(12, 10, e))
    palm_to(rig, "r", (0, 0, -1), e)
    curl(rig, "r", L(CURL, (10, 12, 8), e))
    turn(rig, "spine_02", "X", -6 * e)  # negative X leans forward, towards the road
    turn(rig, "spine_03", "X", -4 * e)
    turn(rig, "head", "Z", L(8, -20, e))
    turn(rig, "head", "X", 4 * e)


def hand_middle(rig, side):
    bones = rig.pose.bones
    return (bones["hand_" + side].head + bones["middle_03_" + side].tail) * 0.5


PEER_FOLD = {}


def forearm_points(rig, side):
    """Five points from elbow to wrist."""
    arm = rig.pose.bones["lowerarm_" + side]
    return [arm.head.lerp(arm.tail, t / 4.0) for t in range(5)]


def face_cover(points, joint, size, eyes, width=0.5):
    """96.2: how far (m) the forearm `points` hang below the height `eyes` where they are in front of the
    face (ahead of the head `joint` and within `width` head lengths `size` of its midline): a forearm across
    the eyes reads as covering them, a visor sits at the brow with the forearm angled up to it from the side."""
    return max([0.0] + [eyes - p.z for p in points if p.y > joint.y and abs(p.x - joint.x) < width * size])


def peer_fold(rig, figure):
    """The shoulder raise and swing and the forearm fold that bring the middle of the hand in front of the
    brow, searched once per figure: the Sketchfab rigs have upper arms a third shorter and larger heads than
    the own two, and one set of angles put their hand into the face. The target is in head lengths, so it
    scales with the head: 0.75 head lengths up from the head joint (the brow) and 0.55 head lengths
    plus 6 cm forward; the fingers are kept level. The forearm must not cross the face below the eyes, with a
    margin over the build check (0.6 head lengths, half a head length either side), since the body layer sways
    the figure during the gesture: short-armed figures then shade the brow from the side."""
    if figure not in PEER_FOLD:
        bones = rig.pose.bones

        def pose(raise_, swing, fold):
            reset_pose(rig)
            pose_peer(rig, 0.5, figure, 1.0, raise_, swing, fold)  # the body layer rests at 0.5
            head = bones["head"]
            target = (head.head + (head.tail - head.head).normalized() * 0.75 * head.length
                      + Vector((0, 0.55 * head.length + 0.06, 0)))
            return head, target

        def miss(raise_, swing, fold):
            head, target = pose(raise_, swing, fold)
            size = head.length
            fingers = (bones["middle_03_r"].tail - bones["middle_01_r"].head).normalized()
            return ((hand_middle(rig, "r") - target).length + 0.06 * abs(fingers.z)
                    + 10.0 * face_cover(forearm_points(rig, "r"), head.head, size, head.head.z + 0.68 * size, 0.6))

        def height(raise_):
            target = pose(raise_, 70, 95)[1]
            return abs(hand_middle(rig, "r").z - target.z)

        # The fold turns the forearm about the vertical, so the hand's height is the raise's alone, and it is
        # steep there (about a head length per 10 degrees): the raise is found on a fine grid first, then the
        # swing and fold around it
        raise_ = min(range(88, 131), key=height)
        best = min((miss(r, swing, fold), r, swing, fold) for r in range(raise_ - 2, raise_ + 5, 2)
                   for swing in range(30, 101, 10) for fold in range(60, 151, 5))
        reset_pose(rig)
        PEER_FOLD[figure] = best[1:]
        print("WL people anim %s peer: raise %d swing %d fold %d, hand %.3f m off its target" % (figure, *best[1:],
                                                                                                  best[0]))
    return PEER_FOLD[figure]


def anim_peer(rig, u, figure):
    """96.2: the right hand at the brow against the light, the body leaning towards the road: looking out
    for the rider still far off."""
    pose_peer(rig, u, figure, env(u, (0.08, 0.25), (0.70, 0.82)), *peer_fold(rig, figure),
              e_fold=env(u, (0.04, 0.16), (0.72, 0.84)))


# wave, cheer, clap, talk, walk, idle, cheer2, photo, dance and laugh are motion capture (people_mocap.py)
ANIMS = {"hold": anim_hold, "point": anim_point, "fistpump": anim_fistpump, "bounce": anim_bounce,
         "peer": anim_peer, "signup": anim_signup}
MOCAP = script("people_mocap")
ANIMS.update(MOCAP.loops(pose_stand))
# 96.2: the loops whose frame 0 is pose_stand, where a figure takes over from its baked standing pose
STAND_FAMILY = ("wave", "cheer", "clap", "talk", "point", "fistpump", "bounce", "idle", "peer", "cheer2",
                "photo", "dance", "laugh")
# 96.3: the sign holders' loops, whose frame 0 is pose_hold; the card hangs between their ik_grip joints
SIGN_FAMILY = ("hold", "signup")
CARD_HALF_H = 0.22  # half the card's height (WLRoadLife: 0.44 m)
CARD_AHEAD = 0.03   # the card's plane in front of the grip points (WLCrowd::CardPose)


def card_lift(hands_up, height):
    """96.3: WLCrowd::CardLift. A raised card is held by its lower part, so it stands over the head instead of
    in front of the face: its centre goes up to 0.14 m over the grips as their middle rises from 1.48 m (above
    every chest grip) to 1.66 m (below every raised one) over the ground. 110.1: heights of a figure of 1.75 m, scaled
    to this one's `height`: a child's raised hands only just reach them."""
    t = max(0.0, min(1.0, (hands_up * 1.75 / height - 1.48) / (1.66 - 1.48)))
    return 0.14 * t * t * (3.0 - 2.0 * t)


# Where every envelope above is fully open, the window the gesture checks look at; talk speaks earlier
BURST = (0.25, 0.6)
TALK_BURST = (0.12, 0.31)
# Where the game starts a figure baked waving, cheering or walking (WLCrowd::StartPhase); a stride is a quarter loop
ARMS_UP = 0.5
WALK_START = 0.0625
CHEER_WIDTH = 1.2  # m; the crowd stands 0.7 to 1.1 m apart, and most of a race course's shows the baked cheer
KNEE_TRAVEL = 0.05  # m a knee may move from one frame to the next while the feet stand


# ----------------------------------------------------------------------------------------------------
# Assembly, bake and export

def prepare(figure, lod):
    """The dressed and rigged figure in the scene, before any pose: body joined, scaled to the rider's leg
    length, origin on the ground, UVs laid out. Both the baked poses and the animated export start here."""
    level = LODS[lod]
    R.RES = level["res"]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for name in MATERIALS:
        R.make_material(name, PALETTE)
    R.joint_rings()
    body, eyes = R.load_body(BODIES[figure])
    # The rider's smile reads the mouth corner by vertex index; the female head is shorter, the vertex sits
    # elsewhere, so the position the assert pins is taken from the loaded body instead of the male constant
    corner = body.data.vertices[R.MOUTH_CORNER].co.copy()
    eye_c = sum((e.matrix_world @ v.co for e in eyes for v in e.data.vertices), Vector())
    eye_c /= sum(len(e.data.vertices) for e in eyes)
    # Taking the position from the loaded body would make smile()'s own assert tautological, so the corner is
    # pinned here: near the midline, below the eyes. A shifted vertex fails loudly here; smile() then checks
    # that this is the corner it is about to move.
    assert abs(corner.x) < 0.06 and corner.z < eye_c.z - 0.01, (
        "vertex %d is not the mouth corner: %s" % (R.MOUTH_CORNER, corner))
    R.smile(body, corner, 0.005)
    L = R.landmarks(body, eyes)
    # The rider's rig carries a ponytail chain (38.12) and build_rig expects its landmarks; the street figures
    # wear no ponytail mesh, but the bones belong to the skeleton the loops are authored on. A short chain
    # behind the head keeps them in place without asking the meshes for hair they do not have.
    hj = L["head_joint"]
    L["ponytail"] = [hj + Vector((0.0, -0.05, -0.02)), hj + Vector((0.0, -0.07, -0.12)),
                     hj + Vector((0.0, -0.06, -0.22))]
    rig = R.build_rig(L, max(v.co.z for v in body.data.vertices))
    R.skin_body(body, eyes, rig)
    R.apply_detail(body, lod)
    R.decimate_head(body, level["body_tris"], level["head_tris"], L["neck_base"])
    for e in eyes:
        R.collapse(e, level["eye_tris"])
    for name in MATERIALS:
        body.data.materials.append(bpy.data.materials[name])
        for e in eyes:
            e.data.materials.append(bpy.data.materials[name])
    eye_materials(eyes)
    weight_of = R.body_weight_lookup(body)
    zones = StreetZones(L, rig, figure == "female")
    # The neckline is measured on the skin before the clothes are puffed: the ring and the shirt's edge
    # (StreetZones.in_neck) must come from the same surface, or a face the puff took for skin turns into
    # shirt afterwards and stays sunk in by the cloth's thickness
    pre = bmesh.new()
    pre.from_mesh(body.data)
    collar = R.collar_ring(BVHTree.FromBMesh(pre), zones)
    pre.free()
    puff(body, zones)
    shoes(body, zones)
    loops = R.cut_kit(body, zones)
    bm = bmesh.new()
    bm.from_mesh(body.data)
    body_bvh = BVHTree.FromBMesh(bm)
    # The far level has no hem bands: at 30 m they are a pixel wide, and their coarse rings cost triangles
    # The rider's band builder thins its ring by RES; at the near level that left the hem as a ten-point
    # polyline with visible steps, so the figures' bands keep every cut vertex
    res = R.RES
    R.RES = 1.0
    if level["bands"]:
        part = R.band_part(loops, body_bvh)
        add_collar(part, collar)
        bands = R.part_object(part, weight_of)
    else:
        bands = None
    R.RES = res
    if bands:
        R.orient_open_parts(bands, body_bvh)
    # 46.4: the three head shapes, each marked with its own colour code; the game shows one per instance
    heads = [R.part_object(headwear(body_bvh, L, kind, lod), weight_of) for kind in WEAR_KINDS]
    for ob, code in zip(heads, WEAR_CODES):
        wear(ob, code)
        R.orient_open_parts(ob, body_bvh)  # open shells: recalc_face_normals alone points them inward
    for ob in [body] + ([bands] if bands else []) + eyes:
        wear(ob, 0.0)
    for ob in ([bands] if bands else []) + eyes + heads:
        for g in list(ob.vertex_groups):
            if g.name not in R.BONE_NAMES:
                ob.vertex_groups.remove(g)
    # One mesh
    bpy.ops.object.select_all(action="DESELECT")
    for ob in ([bands] if bands else []) + eyes + heads + [body]:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    body.name = body.data.name = "Person_" + figure
    for m in list(body.modifiers):
        if m.type != "ARMATURE":
            body.modifiers.remove(m)
    # Scale to the rider's leg length and put the origin on the ground between the feet, as for the rider
    vs = [v.co for v in body.data.vertices]
    zmin, zmax = min(v.z for v in vs), max(v.z for v in vs)
    feet = [v for v in vs if v.z < zmin + 0.03]
    ymid = (min(v.y for v in feet) + max(v.y for v in feet)) * 0.5
    thigh, calf = rig.data.bones["thigh_r"], rig.data.bones["calf_r"]
    s = R.LEG_LEN / (thigh.length + calf.length)
    T = Matrix.Scale(s, 4) @ Matrix.Translation((0.0, -ymid, -zmin))
    body.data.transform(T)
    rig.data.transform(T)
    body.parent = rig
    body.matrix_parent_inverse = Matrix.Identity(4)
    next(m for m in body.modifiers if m.type == "ARMATURE").object = rig
    R.finish_weights(body)
    for name in [a.name for a in body.data.attributes if a.name.startswith(".sculpt") or a.name == "crease_edge"]:
        body.data.attributes.remove(body.data.attributes[name])
    while len(body.data.uv_layers) > 1:
        body.data.uv_layers.remove(body.data.uv_layers[-1])
    R.cylindrical_uv(body)
    print("WL people %s %s height %.3f m bones %d" % (figure, lod, (zmax - zmin) * s, len(rig.data.bones)))
    return body, rig


def build(figure, lod, poses, out_dir, render_dir=None):
    body, rig = prepare(figure, lod)
    baked = []
    for pose in poses:
        reset_pose(rig)
        POSES[pose](rig, figure)
        bpy.context.view_layer.update()
        baked.append(bake(body, "people_%s_%s_%s" % (figure, pose, lod),
                          os.path.join(out_dir, "people_%s_%s_%s.glb" % (figure, pose, lod))))
        xs = [v.co.x for v in baked[-1].data.vertices]
        wide = max(xs) - min(xs)
        print("WL people %s %s %s width %.2f m" % (figure, pose, lod, wide))
        assert pose != "cheer" or wide < CHEER_WIDTH, "%s cheers %.2f m wide" % (figure, wide)
        if pose in SIGN_FAMILY and lod == "near":
            # 96.3: where the game puts the baked card (WLRoadLife CardGrips): figure space, in metres, on the
            # baked mesh, whose feet bake() moved onto the ground. Near only: the game bakes from the near mesh,
            # and the far one's grips differ by 2 cm
            l, r = grip_points(rig)
            mid = (l + r) * 0.5 - Vector((0.0, 0.0, baked[-1]["drop"]))
            print("WL people grip %s %s: mid %.3f %.3f %.3f gap %.3f" % (figure, pose, mid.x, mid.y, mid.z,
                                                                         (r - l).length))
    if render_dir:
        body.hide_render = True  # the unposed body would stand between the baked poses
        # One head-wear variant per pose in the row, so the preview shows the cap, the beanie, the long
        # hair and a plain head instead of all three shapes stacked on every figure
        preview = (0.0,) + WEAR_CODES
        for i, ob in enumerate(baked):
            only_wear(ob, preview[i % len(preview)])
        render_sheet(render_dir, figure, lod, baked)
    return baked


def reset_pose(rig):
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()


def grip_points(rig):
    """96.3: the heads of ik_grip_l and ik_grip_r, where the game hangs the card (WLCrowd::CardPose)."""
    return tuple(rig.pose.bones["ik_grip_" + side].head.copy() for side in ("l", "r"))


def segment_distance(point, a, b):
    """Distance from a point to the segment a-b: how far a hand is from the body's axis."""
    ab = b - a
    t = 0.0 if ab.length_squared < 1e-9 else max(0.0, min(1.0, (point - a).dot(ab) / ab.length_squared))
    return (point - (a + ab * t)).length


def anim_frames(rig, fn, figure, grips=False):
    """Every frame of one loop as the pose bones' rotations, the distance between the hands, where the
    palms face, the smallest hand-to-body distance over the loop, and per frame the feet (foot tails) and
    the head tail;
    with `grips` (96.3, the sign family) also the card's grip points. Posed without an action assigned: turn() reads the bone
    matrices the depsgraph updated, and an assigned action would overwrite the pose with the interpolated
    curve on the very same update, leaving every key at frame 1's pose."""
    bones = rig.pose.bones
    rec = {"frames": [], "pelvis": [], "gaps": [], "palms": [], "feet": [], "head": [], "hand_r": [],
           "hand_l": [], "head_joint": [], "forearm_r": [], "knees": []}
    clear = []
    for i in range(ANIM_FRAMES + 1):  # the last key repeats the first, so the loop closes
        reset_pose(rig)
        fn(rig, i / ANIM_FRAMES, figure)
        bpy.context.view_layer.update()
        rec["frames"].append({pb.name: pb.rotation_quaternion.copy() for pb in bones})
        rec["pelvis"].append(bones["pelvis"].location.copy())
        rec["gaps"].append((bones["hand_r"].tail - bones["hand_l"].tail).length)
        rec["palms"].append((palm_normal(rig, "r"), palm_normal(rig, "l")))
        # 96.1: a gesture may come close to the body but must not pass through it. Measured against the spine
        # instead of a full mesh test: a hand that clears the torso axis by this much clears the cloth too
        low, high = bones["spine_01"].head.copy(), bones["spine_04"].head.copy()
        for side in ("r", "l"):
            clear.append(segment_distance(bones["hand_" + side].tail.copy(), low, high))
        rec["feet"].append({side: bones["foot_" + side].tail.copy() for side in ("l", "r")})
        rec["knees"].append([bones["calf_" + side].head.copy() for side in ("l", "r")])
        rec["head"].append(bones["head"].tail.copy())
        rec["hand_r"].append(hand_middle(rig, "r"))
        rec["hand_l"].append(hand_middle(rig, "l"))
        rec["head_joint"].append(bones["head"].head.copy())
        rec["forearm_r"].append(forearm_points(rig, "r"))
        if grips:
            rec.setdefault("grips", []).append(grip_points(rig))
    rec["clear"] = min(clear)
    return rec


def check_signs(rig, figure, poses, stand_head, height):
    """96.3: the sign family. Frame 0 of hold and signup is pose_hold to the last bone (the game cuts between
    them there); the hands keep their distance in every frame, so the card fits between them; the card never
    stands in the face; and the raised card is above the head while it is pumped."""
    bones = rig.pose.bones
    reset_pose(rig)
    POSES["hold"](rig, figure)
    bpy.context.view_layer.update()
    hold = {pb.name: pb.rotation_quaternion.copy() for pb in bones}
    reset_pose(rig)
    for name in SIGN_FAMILY:
        first = poses[name]["frames"][0]
        for bone, q in hold.items():
            assert abs(q.dot(first[bone])) > 1.0 - 1e-6, "%s frame 0: %s is not pose_hold's" % (name, bone)
    burst = [i for i in range(ANIM_FRAMES + 1) if BURST[0] <= i / ANIM_FRAMES <= BURST[1]]
    for name in SIGN_FAMILY:
        rec = poses[name]
        gaps = [(r - l).length for l, r in rec["grips"]]
        assert max(gaps) - min(gaps) < 0.02 and abs(sum(gaps) / len(gaps) - SIGN_GAP) < 0.015, (
            "%s: the hands are %.3f..%.3f m apart, the card does not fit" % (name, min(gaps), max(gaps)))
        worst = 1.0
        for i, (l, r) in enumerate(rec["grips"]):
            mid = (l + r) * 0.5
            face = max(rec["head"][i].y, rec["head_joint"][i].y)
            ahead = mid.y + CARD_AHEAD - face
            above = mid.z + card_lift(mid.z, height) - CARD_HALF_H - rec["head"][i].z
            assert ahead >= 0.13 or above > 0.02, (
                "%s frame %d: the card stands in the face (%.3f m ahead of the head, bottom %.3f m above it)" % (
                    name, i, ahead, above))
            worst = min(worst, max(ahead - 0.13, above - 0.02))
        print("WL people anim %s %s grips: gap %.3f..%.3f m, card clears the face by %.3f m" % (
            figure, name, min(gaps), max(gaps), worst))
    # 110.3: a card at the chest leaves the face free: its top edge against the head joint (the skull's base)
    tops = [((l + r) * 0.5).z + CARD_HALF_H - head.z for (l, r), head in zip(poses["hold"]["grips"], poses["hold"]["head_joint"])]
    size = (poses["hold"]["head"][0] - poses["hold"]["head_joint"][0]).length
    print("WL people anim %s hold: card top %.3f..%.3f m over the head joint, head %.3f m" % (figure, min(tops), max(tops), size))
    assert max(tops) < 0.03, "hold: the card's top edge covers the face up to %.3f m over the head joint" % max(tops)
    mids = [((l + r) * 0.5).z for l, r in (poses["signup"]["grips"][i] for i in burst)]
    bottoms = [z + card_lift(z, height) - CARD_HALF_H - stand_head.z for z in mids]
    # The Sketchfab arms are short (0.43 m from shoulder to grip on sf_man): straight up their grips reach
    # only to the crown, so the card held by its lower part (card_lift) is what lifts it over the head. Its
    # bottom edge may cover the hairline, never the eyes
    assert min(bottoms) >= -0.10, "signup: the card's bottom edge is %.3f m below the head top" % -min(bottoms)
    print("WL people anim %s signup: card bottom %.3f..%.3f m from the head top" % (
        figure, min(bottoms), max(bottoms)))


def action_curves(action):
    """The curves of one action. Blender 5 keeps them in the channel bag of a slot's strip; up to 4.4 they
    hung on the action itself."""
    if hasattr(action, "fcurves"):
        return list(action.fcurves)
    return [fc for layer in action.layers for strip in layer.strips
            for bag in strip.channelbags for fc in bag.fcurves]


def check_loop(action):
    """A loop that does not move, or jumps at its seam, is what a broken key leaves behind: it is cheap to
    look and far cheaper than a figure that stands stiff in the game."""
    moved = 0
    for fc in action_curves(action):
        vals = [k.co[1] for k in fc.keyframe_points]
        assert len(vals) == ANIM_FRAMES + 1, "%s %s: %d keys" % (action.name, fc.data_path, len(vals))
        # A quaternion and its negation are the same rotation, so the seam is compared either way round
        assert min(abs(vals[0] - vals[-1]), abs(vals[0] + vals[-1])) < 1e-4, (
            "loop does not close: %s %s" % (action.name, fc.data_path))
        moved += max(vals) - min(vals) > 1e-3
    assert moved >= 6, "%s barely moves: %d curves change" % (action.name, moved)


def build_anim(figure, lod, out_dir, render_dir=None):
    """46.1: the same figure kept skinned, with each loop (4 s since 96.2) as a Blender action. The game plays
    these on the skinned figures near the rider; the crowd elsewhere keeps the baked poses above."""
    body, rig = prepare(figure, lod)
    scene = bpy.context.scene
    scene.render.fps = ANIM_FPS
    for pb in rig.pose.bones:
        pb.rotation_mode = "QUATERNION"
    if rig.animation_data is None:
        rig.animation_data_create()
    poses = {name: anim_frames(rig, fn, figure, name in SIGN_FAMILY) for name, fn in ANIMS.items()}
    bones = rig.pose.bones
    reset_pose(rig)
    rest_feet = {side: bones["foot_" + side].tail.copy() for side in ("l", "r")}
    pose_stand(rig, figure == "female")
    bpy.context.view_layer.update()
    stand = {pb.name: pb.rotation_quaternion.copy() for pb in bones}
    stand_head = bones["head"].tail.copy()
    # 96.2: the shared seam. The game cuts between standing loops at frame 0, so frame 0 of every one of them
    # has to be pose_stand to the last bone, or every switch pops. The game also starts a figure baked standing
    # at REST of its loop (WLCrowd::StartPhase), and a talking pair's second partner at LISTEN of talk: there
    # the whole figure, legs and hips too, must still be the baked pose, or every handover snaps a knee
    for name in STAND_FAMILY:
        windows = [(0.0, 0.0), (REST[0], 1.0)] + ([LISTEN] if name == "talk" else [])
        for i in range(ANIM_FRAMES + 1):
            if not any(a <= i / ANIM_FRAMES <= b for a, b in windows):
                continue
            frame = poses[name]["frames"][i]
            assert poses[name]["pelvis"][i].length < 1e-5, "%s frame %d: the hips are not pose_stand's" % (name, i)
            for bone, q in stand.items():
                assert abs(q.dot(frame[bone])) > 1.0 - 1e-6, "%s frame %d: %s is not pose_stand's (%s against %s)" % (
                    name, i, bone, tuple(round(x, 4) for x in frame[bone]), tuple(round(x, 4) for x in q))
    # 96.2: a figure baked waving, cheering or walking starts its loop where the baked pose was taken: hands and head
    # have to be close to the baked pose there, or the handover jumps
    # 96.3: likewise the figure baked with its card raised: the baked pose is the loop at SIGNUP_START, so the
    # check looks at the ends of the game's start jitter (WLCrowd::StartPhase, +-0.01), a frame either side
    for name, starts in (("wave", (ARMS_UP,)), ("cheer", (ARMS_UP,)),
                         ("walk", (WALK_START - 0.01, WALK_START + 0.01)),
                         ("signup", (SIGNUP_START - 0.01, SIGNUP_START + 0.01))):
        reset_pose(rig)
        POSES[name](rig, figure)
        bpy.context.view_layer.update()
        ref = (hand_middle(rig, "r"), hand_middle(rig, "l"), bones["head"].tail.copy())
        worst = 0.0
        for start in starts:
            i, rec = round(start * ANIM_FRAMES), poses[name]
            worst = max(worst, (rec["hand_r"][i] - ref[0]).length, (rec["hand_l"][i] - ref[1]).length,
                        (rec["head"][i] - ref[2]).length)
        assert worst < 0.08, "%s starts %.3f m off its baked pose" % (name, worst)
        print("WL people anim %s %s handover: %.3f m off the baked pose" % (figure, name, worst))
    # 96.1: the standing loops keep their feet down (only the pelvis has location keys, 110.1, so a "hop" would
    # just tuck the legs and lift the soles); the walking loop is not one of them. 96.2: the
    # weight shift turns the hips, so each foot is also held at its height and in its place: no sinking into
    # the ground, no foot hanging above it, no moonwalk
    for name, rec in poses.items():
        assert rec["clear"] > 0.10, "the %s loop brings a hand %.2f m from the body" % (name, rec["clear"])
        knee = max((b - a).length for now, then in zip(rec["knees"], rec["knees"][1:]) for a, b in zip(now, then))
        print("WL people anim %s %s knees: at most %.3f m per frame" % (figure, name, knee))
        if name == "walk":
            continue
        assert knee < KNEE_TRAVEL, "%s: a knee snaps %.3f m in one frame" % (name, knee)
        worst = [0.0, 0.0, 0.0, 0.0]  # lift, sink, height apart, slide
        for i, feet in enumerate(rec["feet"]):
            dz = {side: feet[side].z - rest_feet[side].z for side in ("l", "r")}
            drift = max((feet[side] - rest_feet[side]).to_2d().length for side in ("l", "r"))
            worst = [max(worst[0], min(dz.values())), min(worst[1], min(dz.values())),
                     max(worst[2], abs(dz["l"] - dz["r"])), max(worst[3], drift)]
            assert min(dz.values()) < 0.03, "%s frame %d lifts the feet %.3f m off the ground" % (
                name, i, min(dz.values()))
            assert min(dz.values()) > -0.015, "%s frame %d sinks a foot %.3f m" % (name, i, min(dz.values()))
            assert abs(dz["l"] - dz["r"]) < 0.015, "%s frame %d: the feet stand %.3f m apart in height" % (
                name, i, abs(dz["l"] - dz["r"]))
            assert drift < 0.02, "%s frame %d slides a foot %.3f m" % (name, i, drift)
        print("WL people anim %s %s feet: lift %.3f sink %.3f apart %.3f slide %.3f m" % (figure, name, *worst))
    # 96.2: the gestures are judged where every envelope is fully open (peer's and talk's included); before and
    # after it the arms pass through the rest pose, where no palm or gap can be asked for
    burst = [i for i in range(ANIM_FRAMES + 1) if BURST[0] <= i / ANIM_FRAMES <= BURST[1]]
    talk_burst = [i for i in range(ANIM_FRAMES + 1) if TALK_BURST[0] <= i / ANIM_FRAMES <= TALK_BURST[1]]
    # The clap is the one loop whose gesture is a distance: the hands have to meet, and open wide again,
    # or the figure swings its arms about in front of the chest
    gaps = [poses["clap"]["gaps"][i] for i in burst]
    near, far = min(gaps), max(gaps)
    # 96.2: a quick clap opens about 0.3 m, not an arm's width
    assert near < 0.12 and 0.22 < far < 0.4, "the clap opens the hands %.2f m and brings them %.2f m together" % (
        far, near)
    # A raised hand that shows its knuckles to the road all the time reads wrong. The captured hands turn while they
    # swing, so the palm is judged by its mean over the burst's frames with the hand above the chin. A mirrored take
    # waves with the left hand, and in the cheer that claps overhead the palms face each other, not the road
    for name, sides, least in (("wave", 1, 0.5), ("cheer", 2, 0.1)):
        front = []
        for k, side in enumerate("rl"):
            up = [poses[name]["palms"][i][k].y for i in burst
                  if poses[name]["hand_" + side][i].z > poses[name]["head_joint"][i].z]
            if len(up) > 3:
                front.append(sum(up) / len(up))
        assert len(front) >= sides and min(front) > least, "%s: the raised palms do not face the front (%s)" % (
            name, front)
    # A captured clap brings one hand down onto the other: the palms have to face each other, not the midline
    facing = [r.dot(l) for r, l in (poses["clap"]["palms"][i] for i in burst)]
    assert max(facing) < 0.3 and sum(facing) / len(facing) < -0.4, "the clap's palms do not face each other (%.2f, %.2f)" % (
        max(facing), sum(facing) / len(facing))
    # The talking hand never turns over; how far its palm looks up is the actor's
    up = max(([poses["talk"]["palms"][i][k].z for i in talk_burst] for k in (0, 1)), key=sum)
    assert min(up) > 0.0 and sum(up) / len(up) > 0.2, (
        "the talking hand does not turn its palm up (lowest %.2f, mean %.2f)" % (min(up), sum(up) / len(up)))
    # 110.3: hands swinging at chest height stay beside the body, the next figure stands 0.7 m away. Only while the
    # gesture runs: on the way up an arm may pass 0.5 m for a moment
    for name in ("dance", "bounce"):
        wide = max(abs(poses[name]["hand_" + side][i].x) for i in burst for side in "rl")
        print("WL people anim %s %s: a hand %.2f m to the side" % (figure, name, wide))
        assert wide < 0.48, "%s: a hand reaches %.2f m to the side, into the next figure" % (name, wide)
    # 96.2: peer's hand shades the brow, and the body leans out towards the road (+Y), not back from it
    # In head lengths, as peer_fold aims: the Sketchfab heads are up to 1.6 times the own figures' (6..20 cm
    # from the head top on the own two). The hand also has to stand clear in front of the head joint, not in
    # the face
    peer = poses["peer"]
    size = bones["head"].length
    reach = [(peer["hand_r"][i] - peer["head"][i]).length / size for i in burst]
    ahead = min(peer["hand_r"][i].y - peer["head_joint"][i].y for i in burst) / size
    lean = min(peer["head"][i].y - stand_head.y for i in burst)
    assert 0.35 < min(reach) and max(reach) < 1.2, "peer: the hand is %.2f..%.2f head lengths from the head top" % (
        min(reach), max(reach))
    assert ahead > 0.6, "peer: the hand is only %.2f head lengths in front of the head" % ahead
    assert lean >= 0.04, "peer: the head comes only %.3f m forward" % lean
    # A visor, not a hand over the eyes: in front of the face the forearm stays above the eye line
    cover = max(face_cover(peer["forearm_r"][i], peer["head_joint"][i], size, peer["head_joint"][i].z + 0.6 * size)
                for i in burst)
    assert cover <= 0.0, "peer: the forearm hangs %.3f m below the eyes in front of the face" % cover
    print("WL people anim %s checks: clap %.2f..%.2f m, talk palm %.2f, peer hand %.2f..%.2f heads, %.2f ahead, "
          "lean %.3f m" % (figure, near, far, min(up), min(reach), max(reach), ahead, lean))
    check_signs(rig, figure, poses, stand_head, max(v.co.z for v in body.data.vertices))
    for name, rec in poses.items():
        frames = rec["frames"]
        action = bpy.data.actions.new(name)
        action.use_fake_user = True  # keeps it when the next action is assigned to the rig
        rig.animation_data.action = action
        for i, frame in enumerate(frames):
            for pb in rig.pose.bones:
                pb.rotation_quaternion = frame[pb.name]
            for pb in rig.pose.bones:
                # From frame 0: the exported animation then runs from t=0, and the importer's bake, which
                # starts at 0, does not hold the first pose for an extra frame
                pb.keyframe_insert("rotation_quaternion", frame=i)
            # The captured loops move the hips over the planted feet; no other bone is keyed off its place
            rig.pose.bones["pelvis"].location = rec["pelvis"][i]
            rig.pose.bones["pelvis"].keyframe_insert("location", frame=i)
        check_loop(action)
        print("WL people anim %s %s: %s over %d frames" % (figure, name, action.frame_range, ANIM_FRAMES))
    rig.animation_data.action = None
    scene.frame_set(0)
    name = "people_%s_anim" % figure
    path = os.path.join(out_dir, name + ".glb")
    export_anim(rig, body, path)
    if render_dir:
        render_anim_sheet(render_dir, figure, rig, body)
    return path


def export_anim(rig, body, path):
    """Skinned figure with every action as its own animation, so the importer makes one animation asset
    per loop; the mesh keeps the armature and its weights."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    rig.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=False,
                              export_skins=True, export_animations=True, export_animation_mode="ACTIONS",
                              export_frame_range=False, export_force_sampling=True, export_morph=False,
                              export_cameras=False, export_lights=False, export_texcoords=True,
                              export_normals=True, export_vertex_color="NAME",
                              export_vertex_color_name=WEAR_NAME)
    print("WL people anim export:", path)


# 96.2: the frames a sheet shows. Not evenly spaced: walk's stride (24 frames) and clap's beat (8) would land
# on the same phase in every one. These show walk on either leg, clap opening, open and closed, the 2 Hz
# gestures at both ends of their swing, talk speaking, peer rising, and the rest window last
SHEET_FRAMES = (18, 32, 52, 90)


def render_anim_sheet(out_dir, figure, rig, body):
    """Four phases of every loop in a row per loop: the only way to judge whether the motion reads."""
    for name in ANIMS:
        rig.animation_data.action = bpy.data.actions[name]
        copies = []
        for i, frame in enumerate(SHEET_FRAMES):
            bpy.context.scene.frame_set(frame)
            dg = bpy.context.evaluated_depsgraph_get()
            me = bpy.data.meshes.new_from_object(body.evaluated_get(dg))
            ob = bpy.data.objects.new("%s_%d" % (name, i), me)
            bpy.context.collection.objects.link(ob)
            ob.matrix_world = body.matrix_world.copy()
            for m in list(ob.modifiers):
                ob.modifiers.remove(m)
            only_wear(ob, ((0.0,) + WEAR_CODES)[i])  # one head-wear variant per phase of the loop
            copies.append(ob)
        body.hide_render = True
        rig.hide_render = True
        # 96.2: the camera looks at the figures' faces, so render_sheet's +X row reads right to left; reversed,
        # the sheet reads in loop order from the left
        render_sheet(out_dir, figure, name, copies[::-1])
        for ob in copies:
            bpy.data.objects.remove(ob, do_unlink=True)
        body.hide_render = False
        rig.hide_render = False
    rig.animation_data.action = None


def bake(body, name, path):
    """The posed mesh as its own object; the armature and its weights are dropped, the game only places
    instances of a static mesh."""
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(body.evaluated_get(dg))
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    ob.matrix_world = body.matrix_world.copy()
    for m in list(ob.modifiers):
        ob.modifiers.remove(m)
    for g in list(ob.vertex_groups):
        ob.vertex_groups.remove(g)
    # Feet on the ground: a walk pose swings one leg, and the ground under the figure is flat
    drop = min(v.co.z for v in me.vertices)
    me.transform(Matrix.Translation((0.0, 0.0, -drop)))
    ob["drop"] = drop  # 96.3: the grip print measures on the baked mesh
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_apply=False,
                              export_skins=False, export_animations=False, export_morph=False,
                              export_cameras=False, export_lights=False, export_texcoords=True,
                              export_normals=True, export_vertex_color="NAME",
                              export_vertex_color_name=WEAR_NAME)
    tris = sum(len(p.vertices) - 2 for p in me.polygons)
    print("WL people %s tris %d slots %s" % (name, tris, [m.name for m in me.materials]))
    return ob


def render_sheet(out_dir, figure, lod, objs):
    """All poses of one figure in a row: the only way to judge whether the figures look like people."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 2200
    scene.render.resolution_y = 1000
    # The --anim run renders one sheet per loop in the same scene: the lights and the floor of the sheet
    # before would stay and every further sheet would be brighter and stack floors
    for stale in [ob for ob in scene.collection.objects if ob.name.split(".")[0] in ("key", "fill", "rim", "floor")]:
        bpy.data.objects.remove(stale, do_unlink=True)
    world = bpy.data.worlds.new("WLWorld")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.16, 0.17, 0.19, 1.0)
    scene.world = world
    for name, energy, rot in (("key", 3.2, (50, 0, 35)), ("fill", 1.1, (60, 0, -140)), ("rim", 1.8, (70, 0, 180))):
        light = bpy.data.objects.new(name, bpy.data.lights.new(name, "SUN"))
        light.data.energy = energy
        light.data.angle = math.radians(15)
        light.rotation_euler = [math.radians(a) for a in rot]
        scene.collection.objects.link(light)
    bpy.ops.mesh.primitive_plane_add(size=20, location=(0, 0, 0))
    floor = bpy.context.active_object
    floor.name = "floor"  # the operator calls it "Plane"; the stale filter above looks for this name
    floor.data.materials.append(R.make_material("floor", {"floor": ((0.20, 0.20, 0.21), 0.0, 0.9)}))
    for i, ob in enumerate(objs):
        ob.location.x = (i - (len(objs) - 1) * 0.5) * 1.3
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    scene.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    # Frame the whole row and the whole figure: the width is the larger sensor side
    cam.data.ortho_scale = max(len(objs) * 1.3, 2.4 * scene.render.resolution_x / scene.render.resolution_y)
    cam.location = (0, 6.5, 1.1)
    cam.rotation_euler = (Vector((0, 0, 1.1)) - Vector(cam.location)).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam
    os.makedirs(out_dir, exist_ok=True)
    scene.render.filepath = os.path.join(out_dir, "people_%s_%s.png" % (figure, lod))
    bpy.ops.render.render(write_still=True)
    print("WL people preview:", scene.render.filepath)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--figure", action="append", choices=sorted(BODIES))
    parser.add_argument("--pose", action="append", choices=sorted(POSES))
    parser.add_argument("--lod", action="append", choices=sorted(LODS))
    parser.add_argument("--out", default=os.path.join("RawAssets", "Models", "People"))
    parser.add_argument("--render", default=None, help="also render previews into this folder")
    parser.add_argument("--anim", action="store_true",
                        help="skinned figure with the loops of ANIMS instead of the baked poses (near level)")
    args = parser.parse_args(argv)
    R.fetch_bundle()
    for figure in args.figure or sorted(BODIES):
        if args.anim:
            # One file per figure with all loops: the skinned figures are only used near the rider
            build_anim(figure, "near", args.out, args.render)
            continue
        for lod in args.lod or sorted(LODS):
            build(figure, lod, args.pose or sorted(POSES), args.out, args.render)


if __name__ == "__main__":
    main()
