"""Motion capture loops for the street figures' rig, from the Microsoft Rocketbox library (MIT).

The library's clips move a 3ds Max Biped ("Bip01 ..."). A Biped bone carries its anatomy in its axes: X runs along
the bone, Y points forward (trunk, legs), backward (arms) or out of the palm (hands, fingers). So a clip is stored
as those world axes per frame, and posing a figure means giving each of its bones the same axes, measured from the
figure's own rest pose: no bone names of the figure's origin, no rest pose of the clip and no proportions enter.
The trunk leads, the feet stay planted: the pelvis moves and turns as captured and the legs are solved from it
to the standing feet, only the heels may come up. The gesture is faded in and out of make_people_models.pose_stand.

make_people_models.py asks loops(pose_stand) for its functions fn(rig, u, figure). Run as a script, this file
downloads the clips named in TAKES and writes them into RawAssets/Rocketbox/mocap.npz, so a figure build parses
no FBX (RawAssets/Rocketbox/clips keeps the downloads; it may be deleted afterwards). Exit code 3 = only a download
failed, an older mocap.npz is left alone:
  blender -b --python-exit-code 1 --python Scripts/people_mocap.py -- [--clip NAME]... [--out FILE]
"""
import argparse
import http.client
import math
import os
import shutil
import sys
import urllib.request

import bpy
import numpy as np
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STORE = os.path.join(ROOT, "RawAssets", "Rocketbox")
DATA = os.path.join(STORE, "mocap.npz")
URL = "https://raw.githubusercontent.com/microsoft/Microsoft-Rocketbox/master/Assets/Animations/all_animations_max_motextr_"
FPS = 30.0  # the clips' rate
LOOP_S = 4.0
DOWNLOAD_FAILED = 3  # exit code for Scripts/build_all.sh, as in make_rider_model.py

SIDES = ("L", "R")
TURNS = ["Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Head"] + [
    s + " " + b for s in SIDES for b in ("Clavicle", "UpperArm", "Forearm", "Hand", "Foot") + tuple(
        "Finger%d%s" % (f, k) for f in range(5) for k in ("", "1", "2"))]
POINTS = ["Pelvis", "Head"] + [s + " " + b for s in SIDES for b in (
    "UpperArm", "Forearm", "Hand", "Finger2", "Thigh", "Calf", "Foot", "Toe0")]


# ----------------------------------------------------------------------------------------------------
# Clips to arrays

def download(url, path):
    """One file of the library, whole or not at all; a failure ends the script with DOWNLOAD_FAILED."""
    print("WL rocketbox: downloading", url)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    part = path + ".part"
    try:
        with urllib.request.urlopen(url, timeout=120) as src, open(part, "wb") as dst:
            shutil.copyfileobj(src, dst)
            want = src.headers["Content-Length"]
            # A connection that breaks early raises nothing here
            if want and dst.tell() != int(want):
                raise OSError("%d of %s bytes" % (dst.tell(), want))
        os.replace(part, path)
    except (OSError, http.client.HTTPException) as err:
        print("WL rocketbox: could not get %s (%s)" % (url, err))
        raise SystemExit(DOWNLOAD_FAILED)
    finally:
        if os.path.exists(part):
            os.remove(part)


def fetch(name):
    path = os.path.join(STORE, "clips", name + ".max.fbx")
    if not os.path.exists(path):
        download(URL + ("xy/" if "_walk" in name else "static/") + name + ".max.fbx", path)
    return path


def read_clip(path):
    """(frames, TURNS, 4) quaternions of the bones' world axes and (frames, POINTS, 3) joints in metres, turned so
    that the clip faces +Y like the figures (the library faces -Y)."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=path)
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    first, last = (int(round(x)) for x in arm.animation_data.action.frame_range)
    face = Matrix.Rotation(math.pi, 4, "Z")
    bones = {n: arm.pose.bones["Bip01 " + n] for n in dict.fromkeys(TURNS + POINTS)}
    q, p = [], []
    for frame in range(first, last + 1):
        bpy.context.scene.frame_set(frame)
        world = {n: face @ arm.matrix_world @ pb.matrix for n, pb in bones.items()}
        q.append([world[n].to_quaternion()[:] for n in TURNS])
        p.append([world[n].translation[:] for n in POINTS])
    q = np.array(q, np.float32)
    for i in range(1, len(q)):  # one sign along the clip, so neighbouring frames can be interpolated
        q[i][np.sum(q[i] * q[i - 1], axis=1) < 0] *= -1
    return q, np.array(p, np.float32)


# ----------------------------------------------------------------------------------------------------
# Posing

def frame(x, y):
    """Biped axes from a bone direction and a second direction: X along the bone, Y as near `y` as possible."""
    x = x.normalized()
    y = (y - x * y.dot(x)).normalized()
    return Matrix((x, y, x.cross(y))).transposed()


# How far the trunk bones' X axes lean forward in the library's neutral avatars (Female_Adult_01, Male_Adult_01)
LEAN = {"f": {"Pelvis": 0.0, "Spine": -0.02, "Spine1": -0.11, "Spine2": -0.16, "Neck": 0.22, "Head": 0.16},
        "m": {"Pelvis": 0.0, "Spine": -0.04, "Spine1": -0.07, "Spine2": -0.04, "Neck": 0.29, "Head": 0.15}}
TRUNK = {"pelvis": ("Pelvis", "Pelvis"), "spine_01": ("Spine", "Spine"), "spine_02": ("Spine1", "Spine1"),
         "spine_03": ("Spine1", "Spine2"), "spine_04": ("Spine2", "Spine2"), "neck_01": ("Neck", "Neck"),
         "neck_02": ("Neck", "Head"), "head": ("Head", "Head")}
FINGERS = {"thumb": 0, "index": 1, "middle": 2, "ring": 3, "pinky": 4}
# The thumb's Y axis on the right hand in the figures' rest posture (measured on the library's avatars in it); the
# other fingers' is the palm's
THUMB_PAD = Vector((0.22, -0.73, -0.63))


def ease(a, b, u):
    t = min(1.0, max(0.0, (u - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)


class Clip:
    def __init__(self, name, q, p):
        self.name, self.q, self.p = name, q, p
        self.sex = name[0]
        self.length = (len(q) - 1) / FPS

    def mirrored(self):
        """Left and right swapped: a Biped bone's X and Y mirror with the body, so its Z comes out negated."""
        other = lambda n: {"L ": "R ", "R ": "L "}.get(n[:2], n[:2]) + n[2:]
        q = self.q[:, [TURNS.index(other(n)) for n in TURNS]][:, :, [2, 3, 0, 1]]
        return Clip(self.name, q, self.p[:, [POINTS.index(other(n)) for n in POINTS]] * np.float32((-1, 1, 1)))

    def at(self, t):
        x = min(max(t, 0.0), self.length) * FPS
        i = min(int(x), len(self.q) - 2)
        f = x - i
        q = self.q[i] * (1.0 - f) + self.q[i + 1] * f
        p = self.p[i] * (1.0 - f) + self.p[i + 1] * f
        return ({n: Quaternion(q[k]).normalized() for k, n in enumerate(TURNS)},
                {n: Vector(p[k]) for k, n in enumerate(POINTS)})


CLIPS = {}


def clip(name):
    if name not in CLIPS:
        assert os.path.exists(DATA), "%s is missing: run Scripts/people_mocap.py" % DATA
        with np.load(DATA) as data:
            q, p = (data.get(name + "." + k) for k in "qp")
        assert q is not None and q.shape[1] == len(TURNS), "%s is out of date: run Scripts/people_mocap.py" % DATA
        CLIPS[name] = Clip(name, q, p)
    return CLIPS[name]


class Poser:
    """One pose of one figure: rest geometry, the standing pose to blend from, and the world turns found so far."""

    def __init__(self, rig, stand):
        self.rig = rig
        bones = rig.data.bones
        self.rest = {b.name: b.matrix_local.to_3x3() for b in bones}
        self.head = {b.name: b.head_local.copy() for b in bones}
        self.tail = {b.name: b.tail_local.copy() for b in bones}
        self.parent = {b.name: b.parent.name if b.parent else None for b in bones}
        self.stand = stand
        self.turn = {}   # bone -> world turn away from the rest pose (identity = rest)
        self.shift = Vector()

    def at(self, bone):
        """The bone's head in the pose found so far."""
        parent = self.parent[bone]
        if parent is None:
            return self.head[bone] + self.shift
        return self.at(parent) + self.world(parent) @ (self.head[bone] - self.head[parent])

    def world(self, bone):
        if bone in self.turn:
            return self.turn[bone]
        parent = self.parent[bone]
        return self.world(parent) @ self.local(bone, self.stand[bone]) if parent else Matrix.Identity(3)

    def local(self, bone, q):
        """A turn in the bone's own axes, seen in the rest pose's axes."""
        return self.rest[bone] @ q.to_matrix() @ self.rest[bone].transposed()

    def basis(self, bone):
        """The pose bone's own rotation for the world turn found."""
        parent = self.parent[bone]
        up = self.world(parent) if parent else Matrix.Identity(3)
        return (self.rest[bone].transposed() @ up.transposed() @ self.turn[bone] @ self.rest[bone]).to_quaternion()

    def limb(self, root, mid, end, target, pole, bend):
        """Two-bone IK: `end`'s head to `target`, `mid` bent towards `pole`, which stands for the rest pose's `bend`."""
        a, b = (self.head[mid] - self.head[root]).length, (self.head[end] - self.head[mid]).length
        start = self.at(root)
        d = target - start
        dist = min(max(d.length, abs(a - b) + 1e-3), a + b)
        x = (a * a - b * b + dist * dist) / (2.0 * dist)
        side = (pole - d * pole.dot(d) / d.length_squared).normalized()
        knee = start + d.normalized() * x + side * math.sqrt(max(0.0, a * a - x * x))
        foot = start + d.normalized() * dist
        self.turn[root] = frame(knee - start, side) @ frame(self.head[mid] - self.head[root], bend).transposed()
        self.turn[mid] = frame(foot - knee, side) @ frame(self.head[end] - self.head[mid], bend).transposed()


def trunk_axes(sex, bone):
    lean = LEAN[sex][bone]
    return frame(Vector((0.0, lean, math.sqrt(1.0 - lean * lean))), Vector((0.0, 1.0, 0.0)))


def captured(rig, sex, stand, turns, arms):
    """The figure in the captured pose from the pelvis up; `arms` is a hook that may still move the hands."""
    f = Poser(rig, stand)
    for bone, (a, b) in TRUNK.items():
        q = (turns[a].to_matrix() @ trunk_axes(sex, a).transposed()).to_quaternion()
        if a != b:
            q = q.slerp((turns[b].to_matrix() @ trunk_axes(sex, b).transposed()).to_quaternion(), 0.5)
        f.turn[bone] = q.to_matrix()
    back = Vector((0.0, -1.0, 0.0))
    for side, sx in (("l", -1.0), ("r", 1.0)):
        S = side.upper() + " "
        palm = Vector((-sx, 0.0, 0.0))  # the base mesh's hands hang with the palm towards the thigh
        axes = lambda name: turns[S + name].to_matrix()
        # The clavicle hangs in both rest poses; measured against the library's standing one, not by direction
        f.turn["clavicle_" + side] = axes("Clavicle") @ frame(Vector((0.95 * sx, 0.0, -0.31)), back).transposed()
        for bone, name, second in (("upperarm_", "UpperArm", back), ("lowerarm_", "Forearm", back),
                                   ("hand_", "Hand", palm)):
            # The own figures' hand bone ends at a knuckle beside the hand's axis, so the hand is measured to the fingertip
            end = f.tail["middle_03_" + side if bone == "hand_" else bone + side]
            along = end - f.head[bone + side]
            f.turn[bone + side] = axes(name) @ frame(along, second).transposed()
        for finger, k in FINGERS.items():
            second = THUMB_PAD * Vector((sx, 1.0, 1.0)) if finger == "thumb" else palm
            for j, part in enumerate(("", "1", "2"), 1):
                bone = "%s_%02d_%s" % (finger, j, side)
                along = f.tail[bone] - f.head[bone]
                f.turn[bone] = axes("Finger%d%s" % (k, part)) @ frame(along, second).transposed()
    if arms:
        arms(f)
    for side in ("l", "r"):
        clear_body(f, side)
        roll_forearm(f, side)
    return f


def roll_forearm(f, side):
    """The Biped forearm only bends, all of the palm's turning sits in the wrist. On a skinned arm that wrings the
    wrist, so the forearm takes a part of the turn and its twist bone the rest."""
    low, hand = f.turn["lowerarm_" + side], f.turn["hand_" + side]
    axis = low @ (f.tail["lowerarm_" + side] - f.head["lowerarm_" + side]).normalized()
    q = (hand @ low.transposed()).to_quaternion()
    if q.w < 0.0:
        q.negate()
    roll = 2.0 * math.atan2(Vector(q[1:]).dot(axis), q.w)
    f.turn["lowerarm_" + side] = Matrix.Rotation(0.4 * roll, 3, axis) @ low
    f.turn["lowerarm_twist_01_" + side] = Matrix.Rotation(roll, 3, axis) @ low


def knuckles(f, side):
    return f.at("hand_" + side) + f.turn["hand_" + side] @ (f.tail["hand_" + side] - f.head["hand_" + side])


def clear_body(f, side):
    """A hand captured on the actor's belly would sink into a wider figure: wrist and knuckles are kept outside an
    ellipse around the trunk, sized by the shoulders.
    ponytail: an ellipse, not the mesh; a figure with a real paunch would need its own depth measured"""
    wide = abs(f.head["upperarm_" + side].x)
    low, high = f.at("spine_01"), f.at("upperarm_l").lerp(f.at("upperarm_r"), 0.5)
    trunk = f.turn["spine_02"]
    push = Vector()
    for point in (f.at("hand_" + side), knuckles(f, side)):
        along = (point - low).dot(high - low) / (high - low).length_squared
        inside = ease(-0.45, -0.15, along) * (1.0 - ease(0.95, 1.15, along))
        p = trunk.transposed() @ (point - low.lerp(high, along))
        flat = Vector((p.x / (0.85 * wide), (p.y - 0.02) / (0.80 * wide), 0.0))
        if inside > 0.0 and 1e-3 < flat.length < 1.0:
            out = flat * (1.0 / flat.length - 1.0) * inside
            out = trunk @ Vector((out.x * 0.85 * wide, out.y * 0.80 * wide, 0.0))
            push = max(push, out, key=lambda v: v.length)
    if push.length > 0.0:
        reach(f, side, f.at("hand_" + side) + push)


def heel(turns, S):
    """How far (radians) the captured heel is up; the first degrees are noise of a standing foot."""
    down = -turns[S + " Foot"].to_matrix().col[1].z
    return min(0.6, max(0.0, math.asin(max(-1.0, min(1.0, down))) - 0.06))


def lower_hips(f, ankles, e=1.0):
    """Lowers the hips until both legs reach their ankles, and a little more (faded in with `e`) before a leg is
    straight: in the last percent a millimetre of the hips throws the knee forward by centimetres."""
    drop = 0.0
    for side, ankle in ankles.items():
        hip = f.at("thigh_" + side)
        whole = (f.head["foot_" + side] - f.head["thigh_" + side]).length  # the standing leg, all but straight
        x = (hip - ankle).length / whole
        soft = x if x < 0.955 else 0.955 + 0.033 * (1.0 - math.exp((0.955 - x) / 0.033))
        span = min(x + (soft - x) * e, 0.9998) * whole
        flat = (hip - ankle).to_2d().length
        drop = max(drop, hip.z - ankle.z - math.sqrt(span * span - flat * flat))
    f.shift.z -= drop


def apply(rig, f, e, lifts):
    """Blends the captured pose over the standing one by `e` and solves the legs from the blended pelvis."""
    out = Poser(rig, f.stand)
    out.shift = f.shift * e
    basis = {}
    for bone in f.rest:  # parents come first
        if bone.startswith(("thigh", "calf", "foot", "ball")):
            continue
        q = f.stand[bone].copy()
        if bone in f.turn:
            b = f.basis(bone)
            if q.dot(b) < 0.0:
                b.negate()
            q = q.slerp(b, e)
        basis[bone] = q
        parent = out.parent[bone]
        out.turn[bone] = (out.turn[parent] if parent else Matrix.Identity(3)) @ out.local(bone, q)
    ankles = {}
    for side in ("l", "r"):
        ball, ankle = out.head["ball_" + side], out.head["foot_" + side]
        ahead = ball - ankle
        across = Vector((ahead.y, -ahead.x, 0.0)).normalized()
        out.turn["foot_" + side] = Matrix.Rotation(-lifts[side] * e, 3, across)
        ankles[side] = ball + out.turn["foot_" + side] @ (ankle - ball)
        out.turn["ball_" + side] = Matrix.Identity(3)
    lower_hips(out, ankles, e)
    for side, ankle in ankles.items():
        rest = out.head["foot_" + side] - out.head["thigh_" + side]
        knee = out.head["calf_" + side] - out.head["thigh_" + side]
        # The rest pose's own bend plane is the reference, so the standing leg stays exactly as it is
        knee = knee - rest * knee.dot(rest) / rest.length_squared
        out.limb("thigh_" + side, "calf_" + side, "foot_" + side, ankle, out.turn["pelvis"] @ knee, knee)
        for bone in ("thigh_", "calf_", "foot_", "ball_"):
            basis[bone + side] = out.basis(bone + side)
    write(rig, out, basis)


def write(rig, f, basis):
    for bone, q in basis.items():
        pb = rig.pose.bones[bone]
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = q
        pb.location = f.rest[bone].transposed() @ f.shift if f.parent[bone] is None else (0.0, 0.0, 0.0)
    bpy.context.view_layer.update()


# ----------------------------------------------------------------------------------------------------
# Which clip plays in which loop

SEX = {"female": "f", "male": "m"}  # the figures in their order; a script that brings others puts its own here

# loop -> sex -> [(clip, its second at the loop's start, speed), ...]. The figures of a sex take turns through the list,
# and once it is through they take it mirrored, so no two of the crowd's women cheer alike.
# The middle of wave and cheer (2 s in) is also the baked pose of everyone beyond the skinned few: hands over the head
# and not far apart there, or the figures reach into each other (make_people_models.CHEER_WIDTH).
# Some takes are the other sex's: m_cheer_04 holds a stretched flat arm that reads as a salute, m_cheer_01 and _05 stay
# below the shoulders. The first and last 14 % of the loop fade from and to the standing pose
TAKES = {
    "wave": {"f": [("f_wave_02", 3.7, 1.0), ("m_wave_01", 0.1, 0.75), ("f_wave_02", 3.4, 0.9)],
             "m": [("m_wave_01", 0.1, 0.75), ("f_wave_02", 3.5, 1.0), ("m_wave_01", 0.2, 0.8), ("f_wave_02", 3.9, 1.0)]},
    "cheer": {"f": [("m_wave_02", 2.4, 1.0), ("f_cheer_02", 3.9, 1.0), ("m_wave_02", 1.4, 1.0)],
              "m": [("m_wave_02", 1.2, 1.0), ("f_cheer_02", 3.5, 1.0), ("m_wave_02", 2.2, 1.0), ("m_wave_02", 1.8, 1.0)]},
    "cheer2": {"f": [("f_cheer_02", 4.9, 0.9)], "m": [("f_cheer_02", 4.9, 0.9)]},
    "clap": {"f": [("f_claphands_02", 0.35, 1.0), ("f_claphands_01", 0.5, 1.0)],
             "m": [("m_claphands_01", 0.1, 1.0), ("m_claphands_02", 0.3, 1.0)]},
    "talk": {"f": [("f_gestic_talk_relaxed_01", 1.5, 1.0)], "m": [("m_gestic_talk_neutral_01", 7.0, 1.0)]},
    "listen": {"f": [("f_gestic_listen_accept_01", 0.0, 1.0)], "m": [("m_gestic_listen_accept_02", 0.0, 1.0)]},
    "idle": {"f": [("f_idle_look_around_01", 0.1, 1.0), ("f_idle_neutral_02", 0.8, 1.0), ("f_idle_neutral_09", 1.0, 1.0)],
             "m": [("m_idle_look_around_02", 0.3, 1.0), ("m_idle_neutral_09", 10.0, 1.0), ("m_idle_neutral_09", 8.5, 1.0)]},
    "photo": {"f": [("f_take_picture", 1.2, 1.0)], "m": [("m_take_picture", 0.9, 1.0)]},
    "dance": {"f": [("f_dancing_cool", 7.5, 1.0), ("f_dancing_cool", 1.9, 1.0)], "m": [("m_dancing_cool", 1.9, 1.0)]},
    # The quieter laughs of the library drop the head and read as grief from the road
    "laugh": {"f": [("f_gestic_laugh_extreme", 4.9, 1.0)], "m": [("f_gestic_laugh_extreme", 5.3, 1.0)]},
    "walk": {"f": [("f_walk_slow_02", 0.0, 1.0)], "m": [("m_walk_slow_02", 0.0, 1.0)]},
}
STRIDES = 4       # walk cycles in the loop; WLCrowd::StartPhase starts a walker at the left foot's reach of one
STRIDE_M = 0.9    # what the game moves a walker in one cycle (WLCrowd::WalkAlongCm in WalkPeriodS)
PHONE_GAP = 0.15  # between the grip joints of a figure taking a picture: a phone held at both ends


class Take:
    """A stretch of a clip: turned to face the road, with the hips' travel measured from where they mostly are."""

    def __init__(self, clip_, start, speed=1.0, seconds=LOOP_S):
        self.clip, self.start, self.speed = clip_, start, speed
        i, j = int(start * FPS), int((start + seconds * speed) * FPS) + 1
        q, p = clip_.q[i:j], clip_.p[i:j]
        ahead = sum((Quaternion(x).to_matrix().col[1] for x in q[:, TURNS.index("Pelvis")]), Vector())
        self.face = Matrix.Rotation(math.atan2(ahead.x, ahead.y), 3, "Z")
        at = lambda n: p[:, POINTS.index(n)]
        travel = at("Pelvis") - (at("L Toe0") + at("R Toe0")) * 0.5
        travel[:, 2] = at("Pelvis")[:, 2]
        self.middle = Vector([float(x) for x in np.median(travel, axis=0)])
        self.middle.z = float(np.percentile(travel[:, 2], 90))
        self.leg = sum(float(np.median(np.linalg.norm(at("L " + a) - at("L " + b), axis=1)))
                       for a, b in (("Thigh", "Calf"), ("Calf", "Foot")))

    def at(self, s):
        """Turns, joints and the hips' travel, `s` seconds into the take."""
        turns, joints = self.clip.at(self.start + s * self.speed)
        q = self.face.to_quaternion()
        travel = joints["Pelvis"] - (joints["L Toe0"] + joints["R Toe0"]) * 0.5
        travel.z = joints["Pelvis"].z
        return ({n: q @ x for n, x in turns.items()}, {n: self.face @ x for n, x in joints.items()},
                self.face @ (travel - self.middle))


def leg_length(rig):
    b = rig.data.bones
    return b["thigh_r"].length + b["calf_r"].length


def play(rig, take, s, e, stand, arms=None):
    """The figure `s` seconds into the take, `e` of the way from the standing pose."""
    turns, joints, travel = take.at(s)
    travel *= leg_length(rig) / take.leg
    flat = travel.to_2d()
    if flat.length > 1e-6:  # the feet do not step, so wide travel is squeezed to under 9 cm
        flat *= 0.09 * math.tanh(flat.length / 0.09) / flat.length
    take.sway = flat.x  # how far the hips stand beside the feet, for arms_in
    f = captured(rig, take.clip.sex, stand, turns, arms and (lambda f: arms(f, joints, take)))
    f.shift = Vector((flat.x, flat.y, max(-0.16, min(0.0, travel.z))))
    apply(rig, f, e, {side: heel(turns, side.upper()) for side in ("l", "r")})


def reach(f, side, wrist):
    """Moves the wrist by the smallest turns of the captured arm; the hand keeps its direction."""
    up, low, hand = "upperarm_" + side, "lowerarm_" + side, "hand_" + side
    a, b, start = (f.head[low] - f.head[up]).length, (f.head[hand] - f.head[low]).length, f.at(up)
    elbow, old = f.at(low), f.at(hand)
    d = wrist - start
    dist = min(max(d.length, abs(a - b) + 0.02), (a + b) * 0.995)
    d.normalize()
    out = elbow - start
    out = (out - d * out.dot(d)).normalized()
    x = (a * a - b * b + dist * dist) / (2.0 * dist)
    knee = start + d * x + out * math.sqrt(max(0.0, a * a - x * x))
    end = start + d * dist
    f.turn[up] = (elbow - start).rotation_difference(knee - start).to_matrix() @ f.turn[up]
    f.turn[low] = (old - elbow).rotation_difference(end - knee).to_matrix() @ f.turn[low]


def meet_hands(f, joints, take):
    """Clapping: the figure's own shoulders and arms would leave the palms apart or push them through each other, so
    the knuckles get the captured distance, stretched to a clap that opens 0.26 m or more."""
    if not hasattr(take, "gaps"):
        a, b = (take.clip.p[:, POINTS.index(s + " Finger2")] for s in SIDES)
        i = int((take.start + 0.8) * FPS)
        g = np.linalg.norm(a - b, axis=1)[i:i + int(2.0 * FPS)]
        take.gaps = float(g.min()), float(g.max())
    low, high = take.gaps
    apart = joints["R Finger2"] - joints["L Finger2"]
    gap = 0.04 + (apart.length - low) * (max(0.26, min(0.32, high)) - 0.04) / (high - low)
    now = {s: knuckles(f, s) for s in "lr"}
    near = 1.0 - ease(0.35, 0.55, apart.length)  # coming up and going down the arms stay as captured
    middle = (now["l"] + now["r"]) * 0.5
    for s, sx in (("l", -0.5), ("r", 0.5)):
        want = middle + apart.normalized() * gap * sx
        reach(f, s, f.at("hand_" + s) + (want - now[s]) * near)


def hold_phone(f, joints, take):
    """Taking a picture: the phone sits level between the grip joints, an arm's bend in front of the eyes."""
    head = f.at("head")
    up = ease(-0.12, 0.12, (joints["L Hand"].z + joints["R Hand"].z - joints["L UpperArm"].z - joints["R UpperArm"].z) * 0.5)
    size = (f.tail["head"] - f.head["head"]).length
    arm = (f.head["hand_r"] - f.head["upperarm_r"]).length
    ahead = f.turn["spine_04"].col[1].to_2d().normalized().to_3d()
    across = Vector((ahead.y, -ahead.x, 0.0))
    look = f.turn["head"].col[1] * Vector((1.0, 1.0, 0.7))  # the actor bends over his camera more than one does for a phone
    phone = head + f.turn["head"] @ Vector((0.0, 0.0, 0.48 * size)) + look.normalized() * (0.45 * size + 0.42 * arm)
    grips = {s: f.at("ik_grip_" + s) for s in "lr"}
    for s, sx in (("l", -0.5), ("r", 0.5)):
        reach(f, s, f.at("hand_" + s) + (phone + across * PHONE_GAP * sx - grips[s]) * up)


ARM_ROOM = (0.24, 0.34)  # m to the side of the feet: a dancer's wrist slows down from here and never passes there


def arms_in(f, joints, take):
    """110.3: dancing in a row whose next figure stands 0.7 m away: the wrists stay beside the body."""
    free, most = ARM_ROOM
    middle = f.at("pelvis").x - take.sway
    for s in "lr":
        wrist = f.at("hand_" + s)
        side = abs(wrist.x - middle)
        if side > free:
            side = free + (most - free) * math.tanh((side - free) / (most - free))
            reach(f, s, Vector((middle + math.copysign(side, wrist.x - middle), wrist.y, wrist.z)))


HOOKS = {"clap": meet_hands, "photo": hold_phone, "dance": arms_in}


def walk(rig, take, u, stand):
    """The captured cycle, shortened to the game's pace: the feet run on their own captured paths under the hips."""
    phase = (STRIDES * u + take.lead) % 1.0
    turns, joints = take.clip.at(phase * take.clip.length)
    f = captured(rig, take.clip.sex, stand, turns, None)
    scale = leg_length(rig) / take.leg
    squeeze = STRIDE_M / (take.stride * scale)
    f.shift = Vector(((joints["Pelvis"].x - take.middle.x) * scale, 0.0, (joints["Pelvis"].z - take.top) * scale))
    ankles = {}
    for side in ("l", "r"):
        S = side.upper() + " "
        p = joints[S + "Foot"] - joints["Pelvis"]
        ankle, ball = f.head["foot_" + side], f.head["ball_" + side]
        toe = f.tail["ball_" + side]
        f.turn["foot_" + side] = turns[S + "Foot"].to_matrix() @ frame(
            Vector((0.0, 0.0, -1.0)), (ball - ankle) * Vector((1.0, 1.0, 0.0))).transposed()
        ahead = f.turn["foot_" + side] @ (ball - ankle)
        # The toes stay on the ground while the heel comes up; with the heel down they follow the foot
        across = f.turn["foot_" + side] @ Vector(((ball - ankle).y, (ankle - ball).x, 0.0)).normalized()
        f.turn["ball_" + side] = Matrix.Rotation(heel(turns, side.upper()), 3, across) @ f.turn["foot_" + side]
        at = Vector((f.head["pelvis"].x + f.shift.x + p.x * scale, f.head["pelvis"].y + (p.y - take.ahead) * scale * squeeze,
                     ankle.z + (joints[S + "Foot"].z - take.floor) * scale))
        # Whatever part of the sole is lowest must not go below the ground
        back = Vector((ankle.x, ankle.y - 0.05, 0.0))
        low = min((at + f.turn["foot_" + side] @ (back - ankle)).z, (at + ahead).z - ball.z,
                  (at + ahead + f.turn["ball_" + side] @ (toe - ball)).z - toe.z)
        ankles[side] = at + Vector((0.0, 0.0, max(0.0, -low)))
    lower_hips(f, ankles)
    for side, ankle in ankles.items():
        f.limb("thigh_" + side, "calf_" + side, "foot_" + side, ankle, f.turn["pelvis"].col[1],
               Vector((0.0, 1.0, 0.0)))
    write(rig, f, {b: f.basis(b) if b in f.turn else stand[b] for b in f.rest})


def take_for(name, figure):
    takes = TAKES[name][SEX[figure]]
    turn = [f for f in SEX if SEX[f] == SEX[figure]].index(figure)
    c, start, speed = takes[turn % len(takes)]
    flip = turn // len(takes) % 2 == 1
    key = (c, start, speed, flip)
    if key not in PREPARED:
        t = PREPARED[key] = Take(clip(c).mirrored() if flip else clip(c), start, speed)
        if name == "walk":
            p = t.clip.p
            at = lambda n: p[:, POINTS.index(n)]
            t.stride = float(np.linalg.norm(at("Pelvis")[-1, :2] - at("Pelvis")[0, :2]))
            t.top = float(at("Pelvis")[:, 2].max())
            t.floor = float(min(at(s + " Foot")[:, 2].min() for s in SIDES))
            feet = [at(s + " Foot")[:, 1] - at("Pelvis")[:, 1] for s in SIDES]
            t.ahead = float(sum(x.min() + x.max() for x in feet) / 4.0)
            t.lead = float(feet[0].argmax()) / (len(p) - 1) - 0.25  # the left foot reaches furthest at u = 1/16
    return PREPARED[key]


PREPARED = {}


def loops(pose_stand):
    """The loops by name, as fn(rig, u, figure). `pose_stand` is make_people_models': the pose every gesture leaves
    and comes back to."""
    def standing(rig, figure):
        pose_stand(rig, figure == "female")
        bpy.context.view_layer.update()
        return {pb.name: pb.matrix_basis.to_quaternion() for pb in rig.pose.bones}

    def gesture(name, up=(0.0, 0.14), down=(0.72, 0.86)):
        def fn(rig, u, figure):
            stand = standing(rig, figure)
            e = ease(*up, u) * (1.0 - ease(*down, u))
            if e > 0.0:
                play(rig, take_for(name, figure), u * LOOP_S, e, stand, HOOKS.get(name))
        return fn

    def talk(rig, u, figure):
        """Speaks over the first 0.42 of the loop, nods along after 0.5; a pair starts half a loop apart."""
        first = u < 0.46
        name, start = ("talk", 0.0) if first else ("listen", 0.5)
        stand = standing(rig, figure)
        e = ease(0.0, 0.10, u) * (1.0 - ease(0.31, 0.42, u)) if first else ease(0.5, 0.6, u) * (1.0 - ease(0.74, 0.86, u))
        if e > 0.0:
            play(rig, take_for(name, figure), (u - start) * LOOP_S, e, stand)

    def walking(rig, u, figure):
        walk(rig, take_for("walk", figure), u, standing(rig, figure))

    out = {n: gesture(n) for n in ("wave", "cheer", "clap", "idle", "cheer2", "photo", "dance", "laugh")}
    out.update(talk=talk, walk=walking)
    return out


# ----------------------------------------------------------------------------------------------------

def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--clip", action="append", help="more clips than TAKES names, e.g. to try one")
    parser.add_argument("--out", default=DATA)
    args = parser.parse_args(argv)
    names = sorted({c for sexes in TAKES.values() for takes in sexes.values() for c, _, _ in takes} | set(args.clip or []))
    data = {}
    for name in names:
        data[name + ".q"], data[name + ".p"] = read_clip(fetch(name))
        assert len(data[name + ".q"]) > 20, "%s holds no motion" % name
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    np.savez_compressed(args.out, **data)
    print("WL mocap: %d clips, %.1f MB in %s" % (len(names), os.path.getsize(args.out) / 1e6, args.out))


if __name__ == "__main__":
    main()
