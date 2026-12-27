"""Checks the street figures built by make_people_models.py (42.1), make_sketchfab_people.py (87.10) and
make_rocketbox_people.py (110.1).

The game dresses every figure by slot name (WLRoadLife) and picks one of the two detail levels, so the
figures of one level must share their slot order, and a level must stay inside its triangle budget or a
crowd costs more than the rider did. A missing pose costs the whole crowd, so every figure, pose and
level has to be there; only a folder that was never built is skipped (RawAssets is not in the
repository). Reads the GLBs directly (stdlib only), so it runs without Blender:
  python3 -I Scripts/people_lods_check.py [RawAssets/Models/People]
"""
import glob
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rider_lods_check import accessor, read_gltf  # noqa: E402  (one GLB reader for all LOD checks)

FIGURES = ("male", "female")
POSES = ("stand", "wave", "cheer", "walk", "hold", "signup")  # 96.3: signup, the card raised overhead
LEVELS = ("near", "far")
# Order of the mesh's material slots; WLRoadLife finds skin, shirt, trousers, shoes, hair and eyes by
# these names and recolours all but the iris. Person_Cap (46.4) is the last slot: it carries the cap, the
# beanie and the long hair in one mesh, and the game picks one of them per figure
SLOTS = ["Person_Skin", "Person_Shirt", "Person_Trousers", "Person_Shoes", "Person_Hair", "Person_Eye",
         "Person_Iris", "Person_Cap"]
# The three head shapes ride in every figure even though each one shows only one of them, so the near
# level pays about 350 triangles more than before 46.4
TRI_RANGES = {"near": (2500, 6400), "far": (800, 1600)}
# The head-wear variants are marked in the colour attribute; the game hides the ones a figure does not wear
WEAR_CODES = (0.25, 0.5, 0.75)
# Triangles above the neck line (glTF Y is height). As for the rider, one global budget let the smooth
# torso grow while the face shrank; the near level has ~86 triangles of headroom below its cap anyway
FACE_Z = 1.40
FACE_MIN_TRIS = {"near": 2600, "far": 700}
# Skinned figures (46.1): the same near figure with its rig and its loops. The game plays them on the
# spectators around the rider, so the loops must be there, close their seam and actually move
# 96.1-96.3, 110.1: the same sixteen loops make_people_models.ANIMS builds and WLRoadLife.CrowdLoopNames loads
ANIMS = ("wave", "cheer", "clap", "talk", "walk", "hold", "point", "fistpump", "bounce", "idle", "peer", "signup",
         "cheer2", "photo", "dance", "laugh")
# 96.2: every loop is a 4 s phrase, and the standing ones share frame 0 (pose_stand): a figure takes over
# from its baked standing pose there, so their first keys must agree joint by joint
LOOP_SECONDS = (3.9, 4.1)
STAND_FAMILY = ("wave", "cheer", "clap", "talk", "point", "fistpump", "bounce", "idle", "peer", "cheer2", "photo",
                "dance", "laugh")
# 96.3: the sign holders' loops share frame 0 (pose_hold) the same way
SIGN_FAMILY = ("hold", "signup")
# A figure is about 1.75 m; the crowd is scaled from the bounds, so a wrong scale hides silently
HEIGHT = (1.60, 1.90)
# Width and depth of a baked figure: the crowd stands 0.7 to 1.1 m apart, wider ones reach into each other
SPREAD = 1.2
# 110.1: the Rocketbox figures bring their own textures; hair cards beside body and head, so another budget
ROCKETBOX_TRIS = {"near": (2500, 4600), "far": (700, 1500)}


def summary(gltf, blob, skinned=False):
    """Triangle count per slot, head triangles, slot names, UVs, the bounds in meters (glTF is Y up) and the
    head-wear codes in the colour attribute per slot."""
    per_slot = {}
    wear = {}
    face = 0
    uvs = True
    lo = [1e9, 1e9, 1e9]
    hi = [-1e9, -1e9, -1e9]
    for mesh in gltf["meshes"]:
        for prim in mesh["primitives"]:
            assert prim.get("mode", 4) == 4, "only triangle primitives expected"
            assert ("JOINTS_0" in prim["attributes"]) == skinned, (
                "the baked figures carry no skin, the animated one must")
            per_slot[gltf["materials"][prim["material"]]["name"]] = (
                per_slot.get(gltf["materials"][prim["material"]]["name"], 0)
                + gltf["accessors"][prim["indices"]]["count"] // 3)
            uvs = uvs and "TEXCOORD_0" in prim["attributes"]
            if "COLOR_0" in prim["attributes"]:
                slot = gltf["materials"][prim["material"]]["name"]
                wear.setdefault(slot, set()).update(
                    round(c[0], 2) for c in accessor(gltf, blob, prim["attributes"]["COLOR_0"]))
            pos = accessor(gltf, blob, prim["attributes"]["POSITION"])
            idx = [i[0] for i in accessor(gltf, blob, prim["indices"])]
            face += sum(1 for k in range(0, len(idx), 3) if min(pos[i][1] for i in idx[k:k + 3]) > FACE_Z)
            for p in pos:
                for k in range(3):
                    lo[k] = min(lo[k], p[k])
                    hi[k] = max(hi[k], p[k])
    return per_slot, face, [m["name"] for m in gltf["materials"]], uvs, lo, hi, wear


def check_wear(name, wear):
    """The cap, the beanie and the long hair are three shapes in one mesh; each is marked with its own code
    in the colour attribute, and the game hides the two a figure does not wear. A cap slot without the
    three codes shows either all three heads at once or none, and a stray code on the body would erase it."""
    assert set(wear) >= set(SLOTS), "%s: slots without a colour attribute: %s" % (
        name, sorted(set(SLOTS) - set(wear)))
    codes = wear["Person_Cap"]
    for code in WEAR_CODES:
        assert any(abs(c - code) < 0.02 for c in codes), (
            "%s: the colour attribute of Person_Cap has %s, want a mark at %s" % (
                name, sorted(codes), ", ".join(str(c) for c in WEAR_CODES)))
    odd = sorted(c for c in codes if not any(abs(c - code) < 0.02 for code in WEAR_CODES))
    # 0 would pass for an unmarked shape without a figure: the shader only hides marked faces, so all three
    # shapes would show at once. The cap slot carries nothing else, so every value there has to be a code
    assert not odd, "%s: Person_Cap carries colour values that are no head-wear code: %s" % (name, odd)
    stray = [(slot, sorted(c for c in codes_ if c > 0.05))
             for slot, codes_ in wear.items() if slot != "Person_Cap"]
    stray = [(slot, codes_) for slot, codes_ in stray if codes_]
    assert not stray, "%s: head-wear codes outside Person_Cap: %s" % (name, stray)


def check_anim(folder, figure):
    """The skinned figure with its loops: skeleton, one animation per loop, every loop closing its seam and
    moving at least a few joints. A loop that stands still is what a keying mistake leaves behind, and it
    would pass any check that only counts animations."""
    name = "people_%s_anim" % figure
    path = os.path.join(folder, name + ".glb")
    assert os.path.exists(path), "%s missing in %s; build it with --anim" % (name, folder)
    gltf, blob = read_gltf(path)
    per_slot, face, slots, uvs, lo, hi, wear = summary(gltf, blob, skinned=True)
    skin = gltf["skins"][0]
    joints = len(skin["joints"])
    tris = sum(per_slot.values())
    print("%-28s %5d tris  head %5d  height %.2f m  slots %d  joints %d  loops %s"
          % (name, tris, face, hi[1] - lo[1], len(slots), joints, len(gltf.get("animations", []))))
    # The dressing (budget, recolourable slots, head wear, UVs) is the own figures'; a Sketchfab figure keeps
    # its pack's slots and triangles (make_sketchfab_people.py), its plain Color_ parts carry no UVs, and it
    # shares only the rig and the loops
    if figure in FIGURES:
        low, high = TRI_RANGES["near"]
        assert low <= tris <= high, "%s has %d triangles, expected %d..%d" % (name, tris, low, high)
        assert slots == SLOTS, "%s slots are %s, want %s" % (name, slots, SLOTS)
        check_wear(name, wear)
        assert uvs, name + " has a primitive without UVs"
    assert 60 <= joints <= 90, "%s has %d joints, expected the rider's rig" % (name, joints)
    # 96.3 places the card at the grip points, so they must survive the export as joints
    joint_names = {gltf["nodes"][j].get("name") for j in skin["joints"]}
    assert {"ik_grip_l", "ik_grip_r"} <= joint_names, "%s has no ik_grip joints" % name
    assert abs(lo[1]) < 0.002, "%s stands %.3f m off the ground" % (name, lo[1])
    loops = gltf.get("animations", [])
    assert sorted(a["name"] for a in loops) == sorted(ANIMS), (
        "%s loops are %s, want %s" % (name, [a["name"] for a in loops], list(ANIMS)))
    signatures = []
    first_keys = {}
    for anim in loops:
        seconds, moved, widest, start = 0.0, 0, 0.0, None
        spans = []
        firsts = first_keys.setdefault(anim["name"], {})
        for ch in anim["channels"]:
            sampler = anim["samplers"][ch["sampler"]]
            times = [t[0] for t in accessor(gltf, blob, sampler["input"])]
            vals = accessor(gltf, blob, sampler["output"])
            seconds = max(seconds, times[-1] - times[0])
            start = times[0] if start is None else start
            first, last = vals[0], vals[-1]
            if ch["target"]["path"] == "rotation":
                firsts[ch["target"]["node"]] = first
            # A quaternion and its negation are the same rotation, so the seam is compared either way round
            seams = [[abs(a - b) for a, b in zip(first, last)], [abs(a + b) for a, b in zip(first, last)]]
            assert min(max(s) for s in seams) < 2e-3, (
                "%s %s: %s jumps at the seam from %s to %s" % (name, anim["name"], ch["target"]["path"],
                                                               first, last))
            span = max(max(v[k] for v in vals) - min(v[k] for v in vals) for k in range(len(vals[0])))
            widest = max(widest, span)
            moved += span > 2e-3
            spans.append(round(span, 3))
        # From t=0: the importer bakes from 0, so a loop keyed from frame 1 would hold its first pose for an
        # extra frame, and the span would still be exactly the loop's length
        assert start < 1e-4, "%s %s starts at %.4f s instead of 0" % (name, anim["name"], start)
        assert LOOP_SECONDS[0] < seconds < LOOP_SECONDS[1], "%s %s lasts %.2f s" % (name, anim["name"], seconds)
        # A wave moves three bones (forearm, hand, head), the walk ten; a loop keyed at one pose moves none.
        # 0.05 of a quaternion component is about 6 degrees, the smallest gesture that still reads
        assert moved >= 3 and widest > 0.05, (
            "%s %s moves %d channels, widest by %.3f; the loop is standing still" % (
                name, anim["name"], moved, widest))
        signatures.append((moved, tuple(sorted(spans))))
    # As many different gestures as loops: if the builder ever handed the same frames to two actions, every check above
    # would still pass while the figure waved through the walk
    assert len(set(signatures)) == len(ANIMS), (
        "%s: only %d of the %d loops move differently" % (name, len(set(signatures)), len(ANIMS)))
    # 96.2: the shared seam. A joint a loop leaves out keeps its node rotation, so that is what it is compared as
    rest = lambda node: gltf["nodes"][node].get("rotation", [0.0, 0.0, 0.0, 1.0])
    for family in (STAND_FAMILY, SIGN_FAMILY):
        base = first_keys[family[0]]
        for loop in family[1:]:
            other = first_keys[loop]
            for node in set(base) | set(other):
                a, b = base.get(node, rest(node)), other.get(node, rest(node))
                off = min(max(abs(x - y) for x, y in zip(a, b)), max(abs(x + y) for x, y in zip(a, b)))
                assert off < 2e-3, "%s: %s starts %s at %s, %s at %s" % (
                    name, gltf["nodes"][node].get("name"), loop, other.get(node), family[0], base.get(node))
    return name


def check_rocketbox(folder, figure, textures):
    """110.1: the baked poses of one Rocketbox figure. The game dresses it by slot name (WLRoadLife PackMaterial):
    Atlas_<texture> with <texture>_N as its normal map, Hair_<texture> cut out by its alpha; a slot without its texture
    is a grey figure."""
    slots = None
    for lod, (low, high) in ROCKETBOX_TRIS.items():
        for pose in POSES:
            name = "people_%s_%s_%s" % (figure, pose, lod)
            path = os.path.join(folder, name + ".glb")
            assert os.path.exists(path), name + " missing"
            per_slot, _, names, uvs, lo, hi, _ = summary(*read_gltf(path))
            tris = sum(per_slot.values())
            assert low <= tris <= high, "%s has %d triangles, expected %d..%d" % (name, tris, low, high)
            assert slots in (None, sorted(names)), name + " has other slots than its sisters"
            slots = sorted(names)
            assert uvs and abs(lo[1]) < 0.002, name + ": no UVs or not on the ground"
            assert hi[0] - lo[0] < SPREAD and hi[2] - lo[2] < SPREAD, "%s spreads %.2f x %.2f m" % (
                name, hi[0] - lo[0], hi[2] - lo[2])
    for slot in slots:
        kind, _, tex = slot.partition("_")
        assert kind in ("Atlas", "Hair"), "%s: slot %s" % (figure, slot)
        need = {tex} if kind == "Hair" else {tex, tex + "_N"}
        assert need <= textures, "%s: textures missing for %s" % (figure, slot)


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "RawAssets", "Models", "People")
    if not os.path.isdir(folder):
        print("people LODs: not built yet, skipped")
        return
    heights = {}
    for figure in FIGURES:
        for lod in LEVELS:
            for pose in POSES:
                name = "people_%s_%s_%s" % (figure, pose, lod)
                path = os.path.join(folder, name + ".glb")
                assert os.path.exists(path), "%s missing in %s; build all figures, poses and levels" % (name, folder)
                gltf, blob = read_gltf(path)
                per_slot, face, slots, uvs, lo, hi, wear = summary(gltf, blob)
                tris = sum(per_slot.values())
                height = hi[1] - lo[1]
                heights[(figure, lod, pose)] = (lo, hi)
                print("%-28s %5d tris  head %5d  height %.2f m  slots %d  UVs %s"
                      % (name, tris, face, height, len(slots), uvs))
                low, high = TRI_RANGES[lod]
                assert low <= tris <= high, "%s has %d triangles, expected %d..%d" % (name, tris, low, high)
                assert face >= FACE_MIN_TRIS[lod], (
                    "%s keeps %d triangles above %.2f m; the head needs its own budget, not just a share of "
                    "the whole mesh" % (name, face, FACE_Z))
                assert slots == SLOTS, "%s slots are %s, want %s" % (name, slots, SLOTS)
                missing = [slot for slot in SLOTS if not per_slot.get(slot)]
                assert not missing, "%s has no triangles in %s; a slot without faces is dropped on import" % (
                    name, ", ".join(missing))
                check_wear(name, wear)
                assert uvs, name + " has a primitive without UVs"
                # The build puts the feet on the ground and scales to the rider's leg length
                assert abs(lo[1]) < 0.002, "%s stands %.3f m off the ground" % (name, lo[1])
                # Only the standing pose shows the figure's height; raised arms stand above the head
                if pose == "stand":
                    assert HEIGHT[0] < height < HEIGHT[1], "%s is %.2f m tall, expected %.2f..%.2f m" % (
                        name, height, *HEIGHT)
                else:
                    assert HEIGHT[0] < height < 2.4, "%s is %.2f m tall, expected %.2f..2.4 m" % (
                        name, height, *HEIGHT)
                # Width and depth stay inside one footprint tile, otherwise the figures overlap each other
                assert hi[0] - lo[0] < SPREAD and hi[2] - lo[2] < SPREAD, "%s spreads %.2f x %.2f m" % (
                    name, hi[0] - lo[0], hi[2] - lo[2])
        # Every exported pose must actually be posed: raised arms make the cheering figure taller, a stride
        # makes the walking one longer than the standing one. Without this an unposed copy would pass.
        for lod in LEVELS:
            stand, cheer, walk, signup = (heights[(figure, lod, pose)] for pose in ("stand", "cheer", "walk", "signup"))
            assert cheer[1][1] - stand[1][1] > 0.10, "%s %s: the cheering figure is not taller than the standing one" % (
                figure, lod)
            # 96.3: the raised card is held overhead, not at the chest
            assert signup[1][1] - stand[1][1] >= 0.15, "%s %s: the card is not raised over the head" % (figure, lod)
            assert (walk[1][2] - walk[0][2]) - (stand[1][2] - stand[0][2]) > 0.03, (
                "%s %s: the walking figure has no stride" % (figure, lod))
    # 96.2: every animated figure the game loads, the Sketchfab and Rocketbox ones included, not only the own two
    anims = sorted(glob.glob(os.path.join(folder, "people_*_anim.glb")))
    assert anims, "no people_*_anim.glb in %s; build them with --anim" % folder
    for path in anims:
        check_anim(folder, os.path.basename(path)[len("people_"):-len("_anim.glb")])
    rocketbox = [os.path.basename(p)[len("people_"):-len("_anim.glb")] for p in anims if "people_rb_" in p]
    if rocketbox:
        textures = {os.path.splitext(n)[0] for n in os.listdir(os.path.join(folder, "Textures"))}
        for figure in rocketbox:
            check_rocketbox(folder, figure, textures)
    print("people LODs: ok (%d animated figures, %d of them Rocketbox)" % (len(anims), len(rocketbox)))


if __name__ == "__main__":
    main()
