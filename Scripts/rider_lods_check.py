"""Checks the three rider detail levels built by make_rider_model.py (21.1, 38.3).

The levels are only useful if the game can swap them at runtime, so they must share bones, material
slots and UV channels; and the triangle counts must actually differ, or a wrong LOD factor would go
unnoticed. Reads the GLBs directly (stdlib only), so it runs without Blender:
  python3 -I Scripts/rider_lods_check.py [RawAssets/Models/Rider]
Skips only when the whole folder is missing (RawAssets is not in the repository); a folder that holds
only some of the three levels fails, so a half-finished build cannot pass the gate.
"""
import json
import math
import os
import struct
import sys

LEVELS = ("low", "mid", "high")
FIGURES = ("male", "female")
# Budgets of Docs/konzept-fahrer.md section 4, for the largest combination that can show at once (since
# 105.1 the hat and the two helmets exclude each other, so the file total is a little above the visible
# total); they catch a broken factor, not a few percent of geometry tuning
TRI_RANGES = {"low": (2000, 6500), "mid": (8000, 20000), "high": (80000, 150000)}
# Skin above the neck line (glTF Y is height, the neck sits at 1.41 m). One global budget let the big
# torso surfaces eat the head down to 514 triangles at a total that stayed green (card 25.9).
FACE_Z, FACE_MIN_TRIS = 1.40, 1000
# AWLBike resolves the slots by these names, all figures and levels in this order; one missing name
# silently leaves that part in its base color
SLOTS = ["Rider_Skin", "Rider_Jersey", "Rider_Shorts", "Rider_Socks",
         "Rider_Helmet", "Rider_Glasses", "Rider_Shoes", "Rider_Trim", "Rider_Hair", "Rider_Hat"]
# WLPose::Solve drives the bones by name and every figure and level must carry the same list
# (Docs/konzept-fahrer.md 3.6); a rename or a lost bone breaks the pose silently. The GLB orders the
# joints depth-first, so the set is pinned here and the order compared between the files.
JOINTS = ["pelvis", "spine_01", "spine_02", "spine_03", "spine_04", "neck_01", "neck_02", "head", "ik_sit",
          "acc_helmet_road", "acc_helmet_tt", "acc_glasses", "acc_hair_a", "acc_hair_b", "acc_bottle",
          "ponytail_01", "ponytail_02", "acc_hat", "hat_tip_01", "hat_tip_02"] + ["%s_%s" % (bone, side) for side in ("l", "r") for bone in (
    "hip_half", "knee_half", "shoulder_half",  # 129.4: turned by WLPose::Solve
    "clavicle", "upperarm", "lowerarm", "lowerarm_twist_01", "hand", "ik_grip", "thigh", "calf", "foot", "ball",
    *("%s_%02d" % (f, k) for f in ("thumb", "index", "middle", "ring", "pinky") for k in (1, 2, 3)))]


def read_gltf(path):
    """JSON chunk and binary chunk of a GLB."""
    with open(path, "rb") as f:
        data = f.read()
    assert data[:4] == b"glTF", path + " is not a GLB"
    length = struct.unpack("<I", data[12:16])[0]
    gltf = json.loads(data[20:20 + length])
    blob = b""
    off = 20 + length
    while off + 8 <= len(data):
        chunk_length, chunk_type = struct.unpack_from("<II", data, off)
        if chunk_type == 0x004E4942:  # "BIN"
            blob = data[off + 8:off + 8 + chunk_length]
        off += 8 + chunk_length
    return gltf, blob


def accessor(gltf, blob, index):
    acc = gltf["accessors"][index]
    view = gltf["bufferViews"][acc["bufferView"]]
    fmt, width = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5126: ("f", 4), 5123: ("H", 2),
                  5125: ("I", 4)}[acc["componentType"]]
    count = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[acc["type"]]
    stride = view.get("byteStride", width * count)
    start = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
    rows = [struct.unpack_from("<" + fmt * count, blob, start + i * stride) for i in range(acc["count"])]
    if acc.get("normalized"):
        # Colour attributes come as normalized integers; glTF wants 1.0 for the largest value, not 65535
        top = {5120: 127.0, 5121: 255.0, 5122: 32767.0, 5123: 65535.0, 5125: 4294967295.0}[acc["componentType"]]
        rows = [tuple(v / top for v in row) for row in rows]
    return rows


def summary(gltf):
    """Triangle count, joint names, slot names and whether every primitive has UV0 and UV1."""
    tris = 0
    uvs = uvs1 = True
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            assert prim.get("mode", 4) == 4, "only triangle primitives expected"
            tris += gltf["accessors"][prim["indices"]]["count"] // 3
            uvs = uvs and "TEXCOORD_0" in prim["attributes"]
            uvs1 = uvs1 and "TEXCOORD_1" in prim["attributes"]
            assert "JOINTS_1" not in prim["attributes"], "more than four bone influences"
    joints = [gltf["nodes"][i]["name"] for i in gltf["skins"][0]["joints"]]
    return tris, joints, [m["name"] for m in gltf["materials"]], uvs, uvs1


def face_tris(gltf, blob):
    """Skin triangles above the neck line: only the head keeps the face readable, the total alone does
    not notice when the torso eats it."""
    tris = 0
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            if gltf["materials"][prim["material"]]["name"] != "Rider_Skin":
                continue
            pos = accessor(gltf, blob, prim["attributes"]["POSITION"])
            idx = [i[0] for i in accessor(gltf, blob, prim["indices"])]
            tris += sum(1 for k in range(0, len(idx), 3)
                        if min(pos[i][1] for i in idx[k:k + 3]) > FACE_Z)
    return tris


def check_face_uv(gltf, blob, level):
    """38.14: UV1 is the face mask (T_RiderFace_M). The head skin is projected into the left two thirds,
    the eyeballs into the disc atlas on the right; everything else keeps the neutral column u = 0 (the
    glTF export flips the unset Blender (0, 0) to (0, 1), still outside the face tile). A missing or
    collapsed UV1 would leave the whole figure plain skin: the brows, lips and eyes would disappear."""
    face = atlas = neutral = 0
    head = []  # (height in m, glTF V) of the projected head skin, for the orientation check
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            uv = accessor(gltf, blob, prim["attributes"]["TEXCOORD_1"])
            assert all(-1e-4 <= c <= 1.0 + 1e-4 for t in uv for c in t), level + " UV1 leaves the 0..1 tile"
            if gltf["materials"][prim["material"]]["name"] != "Rider_Skin":
                continue
            face += sum(1 for u, v in uv if 0.01 < u < 0.65 and 0.0 < v < 1.0)
            atlas += sum(1 for u, v in uv if u > 0.79)
            neutral += sum(1 for u, v in uv if abs(u) < 1e-3)
            pos = accessor(gltf, blob, prim["attributes"]["POSITION"])
            head += [(p[1], t[1]) for p, t in zip(pos, uv) if 0.01 < t[0] < 0.65]
    assert face > 50, "%s: only %d skin vertices carry a face UV; the mask would not show" % (level, face)
    assert atlas > 3, "%s: no eyeball carries the atlas UV; sclera and iris would stay skin" % level
    # Arms, torso and the back of the head must stay on the neutral texel: a projection that reached
    # them would print brows and lips on the arms, which no close-up of the face would show
    assert neutral > 50, "%s: only %d skin vertices keep the neutral UV1 (0, 0)" % (level, neutral)
    # Orientation, not just presence: the tile is drawn with v = 0 at the chin and stored upside down in
    # the array, so the shader's row is glTF V. The brow must therefore read a low V and the chin a high
    # one; the mirrored projection (38.14 review) put the lips above the mouth and the brows on the chin.
    head.sort()
    edge = max(len(head) // 50, 5)
    brow_v = sum(v for _, v in head[-edge:]) / edge  # highest skin = brow, must read a low V
    chin_v = sum(v for _, v in head[:edge]) / edge   # lowest skin = chin, must read a high V
    assert brow_v < 0.2 and chin_v > 0.8, (
        "%s: face UV1 runs the wrong way (glTF V %.2f at the brow, %.2f at the chin, want low/high)"
        % (level, brow_v, chin_v))


def check_uv(gltf, blob, level):
    """Every vertex must carry the documented cylindrical UV0: u one turn around the body axis with
    +0.5 (chest at 0.5, seam behind), v = height / 1.8 shifted by one constant per figure (38.12: the
    jersey print sits at a fixed height above the male hem, the female's hem sits elsewhere). glTF is Y-up
    and flips v, so u comes from atan2(x, -z) and v from 1 - (y - lift) / 1.8. The lift is taken from the
    file and must be the same for every vertex and small; the u of a face must span exactly the arc its own
    vertices cover, no more: a face that wraps at the seam instead of running past u = 1 would squeeze the
    whole tile onto the narrow strip along the spine. Returns the lift and where the jersey hem sits once
    the lift is applied — the two figures must land on the same height there, whatever their hem."""
    worst_u, worst_v, lifts, sleeves = 0.0, 0.0, [], 0
    jersey_bottom = None
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            if gltf["materials"][prim["material"]]["name"] == "Rider_Hat":
                # 105.1: the hat samples no texture. Its cap surrounds the body's vertical axis, where the
                # cylindrical u is ambiguous, so the face-seam rule cannot hold there
                continue
            uv = accessor(gltf, blob, prim["attributes"]["TEXCOORD_0"])
            pos = accessor(gltf, blob, prim["attributes"]["POSITION"])
            ang = [((math.atan2(p[0], -p[2]) / (2.0 * math.pi)) + 0.5) % 1.0 for p in pos]
            for p, t in zip(pos, uv):
                du = abs(t[0] - ((math.atan2(p[0], -p[2]) / (2.0 * math.pi) + 0.5) % 1.0)) % 1.0
                worst_u = max(worst_u, min(du, 1.0 - du))
                lift = p[1] - 1.8 * (1.0 - t[1])  # the constant the file shifts v by
                sleeve = lift > 0.45 and gltf["materials"][prim["material"]]["name"] == "Rider_Jersey"
                sleeves += sleeve
                lifts.append(lift - 0.9 * sleeve)  # 129.4: the sleeves read the tile half its height further on, without the print
            if gltf["materials"][prim["material"]]["name"] == "Rider_Jersey" and pos:
                low = min(p[1] for p in pos)
                jersey_bottom = low if jersey_bottom is None else min(jersey_bottom, low)
            idx = [i[0] for i in accessor(gltf, blob, prim["indices"])]
            for k in range(0, len(idx), 3):
                tri = idx[k:k + 3]
                a = sorted(ang[i] for i in tri)
                gap = max((a[(j + 1) % 3] - a[j]) % 1.0 for j in range(3))
                # Three vertices on one ray (degenerate face) have no gap at all; their arc is zero, not a full turn
                arc = 1.0 - gap if gap else 0.0
                us = [uv[i][0] for i in tri]
                assert abs(max(us) - min(us) - arc) < 2e-3, (
                    "%s: a face spans %.3f UV turns but its vertices only cover %.3f; the u at the seam must be unrolled"
                    % (level, max(us) - min(us), arc))
    assert worst_u < 1e-3, "%s UV0 turns %.3f off the cylindrical convention (u = atan2(x, -z) / 2π + 0.5)" % (level, worst_u)
    assert lifts, level + " has no UV vertices"
    assert sleeves > 0, level + ": the print runs round the sleeves"
    spread = max(lifts) - min(lifts)
    assert spread < 1e-3, "%s UV0 height varies by %.3f m across the mesh; every vertex shares one print lift" % (level, spread)
    lift, lowest, highest = sum(lifts) / len(lifts), min(lifts), max(lifts)
    # The print is one texture for every figure; the lift only moves it by the difference of the jersey hems
    assert max(-lowest, highest) < 0.05, "%s UV0 is shifted %.3f m, more than a jersey hem differs" % (
        level, max(-lowest, highest))
    assert jersey_bottom is not None, level + " has no Rider_Jersey primitive"
    # The lift is what makes the print land on the jersey, so what must match is the hem once the lift is
    # applied. Checking only the size of the difference let the wrong sign through (the female got a lift
    # of -11.8 mm instead of +11.8 mm and the hem stripes fell below her jersey)
    return lift, jersey_bottom - lift


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "RawAssets", "Models", "Rider")
    if not os.path.isdir(folder):
        print("rider LODs: not built yet, skipped")
        return
    detail = {}
    lifts = {}
    for figure in FIGURES:
        lifts[figure] = check_figure(folder, figure, detail)
    # 38.12 review: the print height is per figure; a regression that gives the female the male's lift passed
    # the old per-file check, which only asked for one constant lift per mesh. The hem lands where the print
    # expects it only when the lift carries the figure's own hem along, so compare that height, not the lift
    for level in LEVELS:
        lift, male_hem = lifts["male"][level]
        female_lift, female_hem = lifts["female"][level]
        assert abs(female_lift - lift) >= 0.005, (
            "%s: the figures' print heights differ by only %.1f mm; the jersey hems are further apart" % (
                level, abs(female_lift - lift) * 1000))
        assert abs(female_hem - male_hem) < 0.002, (
            "%s: the lifted jersey hem sits %.1f mm off the other figure's; the print lift must move the "
            "print with the figure's own hem" % (level, abs(female_hem - male_hem) * 1000))
    # One skeleton and one slot set across figures too, so a figure swap shifts no index
    first = detail[(FIGURES[0], "low")]
    assert all(d[1] == first[1] and d[2] == first[2] for d in detail.values()), "figures differ in bones or slots"
    print("rider LODs: ok")


def joint_side(gltf, blob, name):
    """How far a joint sits from the middle in the bind pose, from its inverse bind matrix (column-major,
    3x3 part R^T/s, translation -R^T p/s for a joint at p: the first column dotted with the translation,
    over its squared length, is -p.x)."""
    skin = gltf["skins"][0]
    m = accessor(gltf, blob, skin["inverseBindMatrices"])[[gltf["nodes"][i]["name"] for i in skin["joints"]].index(name)]
    t = m[12:15]
    return abs(sum(m[k] * t[k] for k in range(3))) / sum(m[k] ** 2 for k in range(3))


def check_holes(gltf, blob, level):
    """129.4: no patch of skin inside the jersey. The skin's pieces (joined by position) between hem and collar must be
    whole arms or the neck, which reach out of that band; a patch lies in it entirely."""
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            if gltf["materials"][prim["material"]]["name"] != "Rider_Skin":
                continue
            pos = [tuple(round(c, 4) for c in p) for p in accessor(gltf, blob, prim["attributes"]["POSITION"])]
            root = {p: p for p in pos}

            def find(p):
                while root[p] != p:
                    root[p] = root[root[p]]
                    p = root[p]
                return p
            idx = [i[0] for i in accessor(gltf, blob, prim["indices"])]
            for k in range(0, len(idx), 3):
                a, b, c = (find(pos[i]) for i in idx[k:k + 3])
                root[b] = a
                root[find(c)] = a
            pieces = {}
            for p in root:
                pieces.setdefault(find(p), []).append(p)
            holes = [piece for piece in pieces.values() if min(p[1] for p in piece) > 1.03 and max(p[1] for p in piece) < 1.38]
            arm = [len(piece) for piece in pieces.values() if max(p[1] for p in piece) > 1.10 and min(abs(p[0]) for p in piece) > 0.15]
            assert len(arm) == 2, "%s: %d pieces of skin on the arms under the cuffs, expected two whole ones" % (level, len(arm))
            assert not holes, "%s: %d patches of skin in the jersey, one at %s" % (level, len(holes), holes[0][0])


def check_skin_shade(gltf, blob, level, figure):
    """100.3: COLOR_0 of the skin is make_rider_model.skin_shade: R ambient occlusion, G one minus the redder
    zones. The material multiplies the skin by R, so a missing attribute, one cast against the helmets and
    glasses (the eyes went black) or against the other leg (the inner legs went dark) all show here: limbs
    below the face must stay open, the head must hold some shade (eye sockets, ears) and the flush must exist.
    Every other slot must read white (hair: B is its root shade), because the importer's material on shorts,
    socks and trim multiplies its colour by COLOR_0: the join's zero fill turned them black."""
    limbs, head, red = [], [], 0.0
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            name = gltf["materials"][prim["material"]]["name"]
            if name != "Rider_Skin":
                if "COLOR_0" in prim["attributes"]:
                    col = accessor(gltf, blob, prim["attributes"]["COLOR_0"])
                    low = min(min(c[0], c[1], c[3] if len(c) > 3 else 1.0) for c in col)
                    low_b = min(c[2] for c in col)
                    assert low > 0.99 and low_b > (0.5 if name == "Rider_Hair" else 0.99), \
                        "%s: COLOR_0 on %s is not white (min %.2f, blue %.2f); its colour would darken" % (
                            level, name, low, low_b)
                continue
            assert "COLOR_0" in prim["attributes"], level + ": the skin has no COLOR_0 (skin_shade)"
            pos = accessor(gltf, blob, prim["attributes"]["POSITION"])
            col = accessor(gltf, blob, prim["attributes"]["COLOR_0"])
            for p, c in zip(pos, col):
                (head if p[1] > FACE_Z else limbs).append(c[0])
                red = max(red, 1.0 - c[1])
    limbs_ao, head_ao = sum(limbs) / len(limbs), sum(head) / len(head)
    print("rider %s %-4s skin shade: AO limbs %.2f head %.2f, flush max %.2f" % (figure, level, limbs_ao, head_ao, red))
    assert limbs_ao > 0.85, "%s: arms and legs average AO %.2f; something occludes the open skin" % (level, limbs_ao)
    assert 0.3 < head_ao < 0.95, "%s: head AO %.2f, expected shade in eye sockets and ears" % (level, head_ao)
    assert red > 0.3, "%s: no flush zone reaches %.2f" % (level, red)


def check_cuff(gltf, blob, level):
    """128.2: the glove's white cuff follows the forearm; a share of the thumb bones tears it when the thumb closes."""
    names = [gltf["nodes"][i]["name"] for i in gltf["skins"][0]["joints"]]
    worst = 0.0
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            if gltf["materials"][prim["material"]]["name"] != "Rider_Trim":
                continue
            joints = accessor(gltf, blob, prim["attributes"]["JOINTS_0"])
            weights = accessor(gltf, blob, prim["attributes"]["WEIGHTS_0"])
            worst = max([worst] + [sum(w for j, w in zip(js, ws) if names[j].startswith("thumb_")) for js, ws in zip(joints, weights)])
    assert worst < 0.1, "%s: the thumb holds %.2f of the glove's cuff" % (level, worst)


def check_figure(folder, figure, out):
    paths = {level: os.path.join(folder, "rider_%s_%s.glb" % (figure, level)) for level in LEVELS}
    missing = [level for level, path in paths.items() if not os.path.exists(path)]
    assert not missing, "%s missing in %s; build every level (make_rider_model.py without --lod)" % (", ".join(missing), folder)
    found = {level: read_gltf(path) for level, path in paths.items()}
    detail = {}
    lifts = {}
    for level in LEVELS:
        gltf, blob = found[level]
        tris, joints, slots, uvs, uvs1 = summary(gltf)
        detail[level] = (tris, joints, slots)
        face = face_tris(gltf, blob)
        print("rider %s %-4s %6d tris, %4d in the face, %2d bones, %d slots, UVs: %s/%s"
              % (figure, level, tris, face, len(joints), len(slots), uvs, uvs1))
        low, high = TRI_RANGES[level]
        assert low <= tris <= high, "%s has %d triangles, expected %d..%d" % (level, tris, low, high)
        assert face >= FACE_MIN_TRIS, (
            "%s keeps %d skin triangles above %.2f m; the face needs its own budget, not just a share of "
            "the whole mesh" % (level, face, FACE_Z))
        assert uvs, level + " has a primitive without UVs"
        assert uvs1, level + " has a primitive without the face-mask UV1"
        check_face_uv(gltf, blob, level)
        check_skin_shade(gltf, blob, level, figure)
        assert sorted(joints) == sorted(JOINTS), "%s joints: %s missing, %s extra" % (
            level, sorted(set(JOINTS) - set(joints)), sorted(set(joints) - set(JOINTS)))
        check_cuff(gltf, blob, level)
        check_holes(gltf, blob, level)
        lifts[level] = check_uv(gltf, blob, level)
        # 38.3 review: the hip joints sit well inside the shoulders (about half as wide); a slice through the
        # hanging hands once put them outside
        ratio = joint_side(gltf, blob, "thigh_r") / joint_side(gltf, blob, "upperarm_r")
        assert 0.3 < ratio < 0.7, "%s: hip joint %.2f of the shoulder width, expected 0.3..0.7" % (level, ratio)
        out[(figure, level)] = detail[level]
    assert detail["low"][0] < detail["mid"][0] < detail["high"][0], "levels must grow in detail"
    assert detail["low"][1] == detail["mid"][1] == detail["high"][1], "bones differ between levels"
    assert detail["low"][2] == detail["mid"][2] == detail["high"][2], "material slots differ between levels"
    assert detail["low"][2] == SLOTS, "slots are %s, want %s" % (detail["low"][2], SLOTS)
    return lifts


if __name__ == "__main__":
    main()
