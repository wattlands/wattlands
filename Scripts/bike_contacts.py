"""38.4: where the rider touches each bike, in one place (Docs/konzept-fahrer.md section 3.5).

Like a bike fit, the bike is set to the rider: the figure has one leg length (LEG_LEN in make_rider_model.py)
and each bike gets the saddle for a 38 degree knee bend with the crank at 6 o'clock, the torso angle of its
kind (Docs/research-fahrer.md) and a stem and bar that put the grips where the arms reach.
make_bike_models.py builds saddle, seatpost, stem and bar from these numbers, the pose reads them from
Source/Wattlands/WLBikeContacts.h.

Bike space as in make_bike_models.py: metres, Y forward, Z up, X to the rider's right, origin on the ground
below the bottom bracket. The header has Unreal's bike space instead: cm, X forward, Y right, Z up.

Usage (plain Python, no Blender):
  python3 Scripts/bike_contacts.py            print the fit of every bike
  python3 Scripts/bike_contacts.py --write    write the header
  python3 Scripts/bike_contacts.py --selftest header current and every fit plausible (check.sh)
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # python3 -I and Blender do not add the script's folder
import bike_bars  # noqa: E402  97.3: the bars the grips are derived from

# The rider (rider_male of 38.3), measured on the bind pose of the GLB. Wattlands.Pose.Fit poses the real
# asset with the header and checks knee, seat and torso, so a figure that drifts from these numbers fails there.
THIGH, CALF = 0.426, 0.414  # hip to knee, knee to ankle joint
FOOT = 0.138                # ankle to ball joint; on the pedal the foot points straight ahead
HIP_X = 0.084               # hip joint to the side of the middle
SIT = (-0.020, -0.088)      # ik_sit from the hip joint (forward, up): the sit bones, upright
TORSO = 0.52                # hip joint to shoulder joint
UPPER_ARM, FOREARM = 0.361, 0.260
# The pose pitches the spine by about PITCH_PER_DEG for each degree the torso leans from upright (the figure's
# spine curve, WLPose::PitchFor), the pelvis takes PELVIS_SHARE of it and tilts the hip forward over the sit bones
PITCH_PER_DEG, PITCH_OFFSET, PELVIS_SHARE = 1.37, -1.5, 0.3

# Drive train and frame, the same on every bike
BB = (0.0, 0.30)            # bottom bracket (Y, Z)
HEAD_TOP = (0.393, 0.88)    # top of the head tube: reach 393, stack 580
SEAT_TUBE = 73.5            # seat tube angle of every frame; the seatpost runs along it
HEAD_ANGLE = math.radians(73.25)  # the steering axis runs down and forward from HEAD_TOP
WHEEL_R = 0.34
REAR_AXLE = (-0.41, 0.34)   # (Y, Z)
CRANK = 0.17
CRANK_X = 0.085             # outer face of the crank arms
FOOT_X = 0.115              # middle of the shoe, beside the crank arm on the pedal
CHAIN_X = 0.05              # chain line, inside the right crank arm and clear of the shoe
CLAMP = 0.04                # seatpost clamp ahead of the sit bones: the middle of the saddle rails
BALL_UP = 0.05              # ball joint above the pedal axle: pedal, cleat and sole
FOOT_DOWN = 30.0            # degrees the ankle-to-ball line points down at 6 o'clock
KNEE_BEND = 38.0            # at 6 o'clock, the middle of 33-43

# Per bar type: half width at the hands, the wrist from the stem end (forward, up) and how far the hands sit
# inside the bar end (hoods on the bar end, flat grips in the middle of the grip). 97.3: the inset only moves the
# wrist target (the arm's pole); the palm point is derived from the bar (grip_row), so the flat-bar insets follow
# the palm onto the grip (the models do not use it)
BARS = {
    "drop": dict(width=0.1975, wrist=(0.040, 0.030), inset=0.0),
    "classic": dict(width=0.1975, wrist=(0.040, 0.030), inset=0.0),
    "tt": dict(width=0.200, wrist=(0.000, 0.035), inset=0.02),  # hands on the bullhorn ends of the base bar
    "riser": dict(width=0.330, wrist=(0.000, 0.065), inset=0.075),
    "trekking": dict(width=0.300, wrist=(0.000, 0.065), inset=0.07),
}

# 97.3: the hand, measured on rider_male_high.glb (the female within 1 mm). ik_grip sits PALM_SKIN under the palm
# skin; across the knuckle line (index side positive) the knuckles of index and little finger sit at INDEX_KNUCKLE
# and PINKY_KNUCKLE, the four fingers span INDEX_EDGE to PINKY_EDGE. Wattlands.Pose.Fit checks the knuckles on the
# imported figures, so a hand that changes in make_rider_model.py shows there
PALM_SKIN = 0.0095
INDEX_KNUCKLE, PINKY_KNUCKLE = 0.023, -0.058
INDEX_EDGE, PINKY_EDGE = 0.032, -0.081  # 128.2: turned in, the little finger ends about 1 cm earlier; kept, it only sits further in
KNUCKLE_MID = 0.5 * (INDEX_EDGE + PINKY_EDGE)  # the middle of the fingers, where the palm's depth is measured
# 97.3 review: every finger's knuckle across the knuckle line, index to little: Wattlands.Pose.Fit measures each
# finger against the bar under its own knuckle (FGrip::Fingers)
KNUCKLES = (INDEX_KNUCKLE, -0.004, -0.033, PINKY_KNUCKLE)
OVERHANG = 0.015  # the little finger's edge may pass a bar end by this much, the way riders hold it

# 38.5: how the hand takes each bar (Docs/konzept-fahrer.md section 3.7), in bike space (right, forward, up).
# 89.1: a bar that runs forward (drop, bullhorn end, extension) is held like a handshake: the back of the hand
# faces out, the palm in, the fingers curl round the bar's own axis. The hood is half way: the palm rests on its top
# and outer side, rolled out, index and middle over the lever. A bar that runs across (tops, flat grips) is held
# palm down.
# 97.3: every grip is derived from the cockpit's own centre line and section (bike_bars.py), one row per bike and
# hold (grip_row). A style only says how the hand sits on the bar:
#   roll    the palm normal about the bar, degrees from palm-on-top towards the inboard side (90 = handshake)
#   back    then about the bar towards the front, degrees: the palm rests behind the bar's top (flat grips: on the
#           ergonomic grip's wing, which is built behind the bar for it)
#   along   where the knuckles point, before it is made square to the palm normal; None = square to the bar
#   fixed   "along": keep along as it is and make the palm normal square to it instead
#   anchor  where along the bar: (finger edge, end of the holdable stretch, offset in metres); the edge is
#           INDEX_EDGE, PINKY_EDGE or 0 (ik_grip itself)
#   palm    the palm point from the wrist target, for the holds whose wrist target follows the palm (EXTRA_POSES)
#   pose    the finger angles in WLPose::Curl, dia the diameter that row of angles was tuned for: it stands where a
#           section is not round (the hood, the aero wing)
#   wrap    97.3 review: degrees added to the two outer joints of the four fingers on this bar, where the one Curl row
#           of the hold does not fit it (Wattlands.Pose.Fit measures every finger against the bar's outline)
# The roll is the palm normal the solver renders (it rolls the palm square to the knuckles, WLPose::Solve), read
# off the 38.5-89.1 frames; the palm now sits on the bar along that normal instead of where one shape for all
# bikes put it
GRIPS = {
    # 97.3 review: the hood keeps its knuckles straight ahead (no sideways part: the forearm comes in from inboard, a
    # knuckle line turned out bends the wrist), pitched 25 deg down between the hood's own slope (11) and the old 32;
    # the palm normal is made square to them instead (fixed="along")
    "hood": dict(roll=46.0, along=(0.0, 0.906, -0.423), fixed="along", anchor=(0.0, "lo", 0.024),
                 palm=(0.012, 0.014, -0.006), pose="Hood", dia=0.028),
    # 129.3: the knuckles 10 deg down (were 15 up): the wrist was bent back by 42-60 deg between forearm and hand
    "flat": dict(roll=0.0, back=-10.0, along=None, anchor=(PINKY_EDGE, "hi", 0.005), palm=(0.0, 0.0, -0.014), pose="Flat", dia=0.031),
    "aeroend": dict(roll=70.0, along=(0.0, 0.55, -0.83), anchor=(INDEX_EDGE, "hi", -0.019), palm=(0.028, -0.026, 0.003),
                    pose="AeroEnd", dia=0.024),
    # 38.6: the other hand positions of the drop bar and the aero extensions (Docs/konzept-fahrer.md 3.8).
    # 97.3: the tops start at the tape, next to the stem clamp, with the little finger on the start of the bend;
    # the drops have the little finger at the bar end, not the palm on the end plug
    "tops": dict(roll=0.0, along=None, anchor=(INDEX_EDGE, "lo", 0.0), palm=(0.0, 0.0, -0.014), pose="Top", dia=0.030),
    "drops": dict(roll=86.0, along=(0.0, 0.55, -0.83), anchor=(PINKY_EDGE, "hi", OVERHANG), palm=(0.014, 0.0, -0.010),
                  pose="Drop", dia=0.030),
    # 97.5: the index edge 2 cm short of the shifter's end (was 1.1): the hand closes on the bend behind the
    # shift paddle, which went through the back of the hand; the knuckles point 23 deg down (were 14) to follow
    # the flatter bar there, or the little finger stood 2 cm off it. 97.6: the paddle leaves the shifter at its end
    # (bike_bars.SHIFT_PADDLE), its centre line level with the thumb's top or above it and clear of the palm (selftest)
    "aero": dict(roll=88.0, along=(0.0, 0.92, -0.39), anchor=(INDEX_EDGE, "hi", -0.020), palm=(0.012, 0.0, -0.015),
                 pose="Aero", dia=0.024),
}
# Per bike, what differs from the hold's style.
# 97.3 review: the fingers close further round the aero wing's leading edge and the ergonomic grip (97.4: the city
# bike's too, the same grip on its swept-back bar)
OVERRIDES = {("aeroad", "tops"): dict(wrap=8.0), ("trekking", "flat"): dict(wrap=3.0),
             ("damen", "flat"): dict(wrap=4.5)}


def style_of(slug, hold):
    return {**GRIPS[hold], **OVERRIDES.get((slug, hold), {})}
POSES = ["Hood", "Flat", "AeroEnd", "Top", "Drop", "Aero"]  # WLBikeContacts::EGripPose
BAR_GRIP = {"drop": "hood", "classic": "hood", "tt": "aeroend", "riser": "flat", "trekking": "flat"}
# 38.6: the further hand positions per bar kind and the key of the torso angle each rides at (BIKES). 97.3: the
# wrist target follows the palm, which grip_row puts on the bar: the tops next to the stem, the drops on their
# bottom, the time trial hand on the extension's ski bend with the index finger just behind the shift paddle
# (97.5; the extension runs on the pad's centre line, 9.5 cm off centre; the pad is 7.6 cm wide)
EXTRA_POSES = {
    "drop": [("tops", "tops_torso"), ("drops", "drops_torso")],
    "classic": [("tops", "tops_torso"), ("drops", "drops_torso")],
    # the pads: bike_bars.PAD_AT, where the elbow rests (Wattlands.Pose.Fit measures it)
    "tt": [("aero", "aero_torso")],
}

# 97.6: the thumb's first bone (its root by the wrist to its knuckle), measured on the solved figures of the time
# trial aero hold (Wattlands.Pose.Fit): the root from ik_grip along the palm normal, the knuckle direction and the
# knuckle line's index side, and the bone's length; thumb() copies its aim from WLPose::Solve. THUMB_R is the
# thumb's radius at the knuckle (thumb_02_r on rider_male_high.glb). 97.7: Wattlands.Pose.Fit logs the solved
# thumb ("aero thumb"); thumb() lands within 0.1 cm of its knuckle. With the level aim the bone crossed the shifter
# 0.6 cm from its axis and passed 0.3 cm off the extension; now it passes behind the extension's steep end, its
# axis 1.0 (shifter) and 1.1 cm (extension) off their surface, 1 mm of skin gap. The two short outer bones bend
# forward round the bar's inner side (WLPose Curl, aero row), measured on the solved figure only
# ponytail: one hold's measurement and a straight bone; a changed thumb aim or length in WLPose::Solve needs them
# measured again. If another hold needs it, export the solved thumb per hold
THUMBS = (((-0.0064, -0.0398, 0.0236), 0.058),  # male
          ((-0.0064, -0.0402, 0.0259), 0.063))  # female
THUMB_R = 0.009
# 97.7: the knuckle at the end of that bone as Wattlands.Pose.Fit logs it ("aero thumb", bike space in cm there): the
# selftest holds thumb() to it, so a changed aim, hand or grip shows here and needs the numbers measured again
THUMB_KNUCKLES = ((0.0696, 0.7614, 0.9871),  # male
                  (0.0665, 0.7636, 0.9887))  # female

# The handlebar turns about the vertical through this point (STEER_PIVOT in bike_mesh.py, as in WLBike.cpp)
STEER_PIVOT = (0.417, 0.80)

# 38.10: the bottle holder on the down tube, one per bike (Docs/konzept-fahrer.md 3.10). The rider carries the
# bottle; its cage stays on the frame. base is the bottom of the bottle (X is always 0: on the centre line, the
# rider's hand reaches it from the side), axis runs from base to cap and out points away from the tube. Metres,
# Blender bike space (Y forward, Z up), read off the middle of each down tube of make_bike_models.py at a
# half-depth offset of 4.3 cm for the cage. make_bike_models.py builds the cage from these numbers, and the
# header puts the rider's bottle here while the hand is off it (WLPose::EBottle::Holder)
HOLDERS = {
    "aeroad": dict(base=(0.0975, 0.5266), axis=(0.6745, 0.7383), out=(-0.7383, 0.6745)),
    "steel": dict(base=(0.1042, 0.5069), axis=(0.6477, 0.7619), out=(-0.7619, 0.6477)),
    "alu": dict(base=(0.0956, 0.5141), axis=(0.6477, 0.7619), out=(-0.7619, 0.6477)),
    "tt": dict(base=(0.0996, 0.5246), axis=(0.6745, 0.7383), out=(-0.7383, 0.6745)),
    "trekking": dict(base=(0.0968, 0.5131), axis=(0.6477, 0.7619), out=(-0.7619, 0.6477)),
    "damen": dict(base=(0.1634, 0.4437), axis=(0.5664, 0.8241), out=(-0.8241, 0.5664)),
    "bmx": dict(base=(0.0991, 0.5112), axis=(0.6477, 0.7619), out=(-0.7619, 0.6477)),
}


def holder(slug):
    """The bottle holder of one bike as 3D points (X, Y, Z) in metres: base, axis, out."""
    h = HOLDERS[slug]
    return (0.0, h["base"][0], h["base"][1]), (0.0, h["axis"][0], h["axis"][1]), (0.0, h["out"][0], h["out"][1])

# 126.1: the lamps (bike_lamp_front/_rear, make_bike_models.build_lamps) as boxes round their origin, the middle of
# the housing (Y from, Y to, half width, half height), and where their arm ends: up and back to the bar, up and forward
# to the post
LAMP_FRONT = dict(box=(-0.014, 0.040, 0.016, 0.016), arm=(-0.030, 0.031), lens=0.039)
LAMP_REAR = dict(box=(-0.011, 0.009, 0.018, 0.013), arm=(0.019, 0.022), lens=-0.011)
POST_BACK = {"aeroad": 0.026, "tt": 0.030, "steel": 0.0136}  # seatpost axis to its back face (make_bike_models._seatpost)
FENDER_R = 0.364  # outside of the mudguards round the axle (make_bike_models._trekking)


def lamps(slug):
    """126.1: the origin (Y, Z) of front and rear lamp of one bike, and whether the front one turns with the bar."""
    b, f = BIKES[slug], fit(slug)
    stem_y, stem_z = f["stem"]
    if slug in ("trekking", "damen"):
        # in front of the head tube, where dynamo lights sit; it stays with the frame
        z = HEAD_TOP[1] - 0.076
        front, steered = (HEAD_TOP[0] + (HEAD_TOP[1] - z) / math.tan(HEAD_ANGLE) + 0.040, z), False
    else:
        # under the middle of the bar, ahead of its clamp (bike_cockpit.py has the clamp at the same points)
        clamp = {"riser": (stem_y - 0.004, stem_z - 0.045), "tt": (stem_y + 0.004, stem_z)}.get(
            b["bars"], (stem_y + 0.004 - bike_bars.TOPS, stem_z))
        front, steered = (clamp[0] + 0.030, clamp[1] - 0.036), True
    if slug == "trekking":
        rear = (-0.604, 0.703)  # its arm on the rack's last cross bar
    elif slug == "damen":
        z = 0.45  # on the steep end of the mudguard
        rear = (REAR_AXLE[0] - math.sqrt(FENDER_R ** 2 - (z - REAR_AXLE[1]) ** 2) - 0.010, z)
    else:
        z = f["sit"][1] - 0.115  # on the seatpost, a hand's width under the saddle
        rear = (BB[0] - (z - BB[1]) / math.tan(math.radians(SEAT_TUBE)) - POST_BACK.get(slug, 0.0158) - 0.013, z)
    return front, steered, rear


# Per bike: seat angle (hip on that line through the bottom bracket), torso to horizontal, elbow bend, wrist
# height over the sit point, bar type and how far the hands sit ahead of the stem end (a swept-back city bar
# brings them closer). Torso and elbow from the research table, the rest chosen for stems of 12-18 cm.
# 38.6: tops_torso, drops_torso and aero_torso are the torso angles of the further holds, from the research
# alternatives (Docs/research-fahrer.md section 2): on the drops the rider leans lower, on the tops a little
# higher. 128.3: on the aero extensions 19 degrees: at 8 the shoulders are so low over this frame's head tube that the
# arms could only reach forwards, not rest under them (research: upper arm near vertical, elbow about 90)
BIKES = {
    "aeroad": dict(seat=73.5, torso=40.0, elbow=25.0, drop=-0.04, bars="drop", sweep=0.0,
                   tops_torso=41.0, drops_torso=28.0),
    "steel": dict(seat=73.0, torso=45.0, elbow=20.0, drop=0.0, bars="classic", sweep=0.0,
                  tops_torso=47.0, drops_torso=35.0),
    "alu": dict(seat=73.5, torso=43.0, elbow=22.0, drop=-0.02, bars="drop", sweep=0.0,
                tops_torso=47.0, drops_torso=33.0),  # 97.3: one degree lower reaches the drops' bottom
    "tt": dict(seat=78.0, torso=32.0, elbow=35.0, drop=-0.083, bars="tt", sweep=0.15, aero_torso=19.0),
    "trekking": dict(seat=71.0, torso=48.0, elbow=18.0, drop=0.02, bars="trekking", sweep=0.0),
    "damen": dict(seat=69.0, torso=65.0, elbow=12.0, drop=0.10, bars="trekking", sweep=-0.12),
    "bmx": dict(seat=72.0, torso=45.0, elbow=35.0, drop=0.02, bars="riser", sweep=0.0),
}

HEADER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "Source", "Wattlands",
                      "WLBikeContacts.h")


def leg_reach(bend):
    """Hip to ankle for a knee bend in degrees."""
    return math.sqrt(THIGH ** 2 + CALF ** 2 + 2 * THIGH * CALF * math.cos(math.radians(bend)))


def ankle_low():
    """The ankle with the crank at 6 o'clock."""
    ball = (BB[0], BB[1] - CRANK + BALL_UP)
    a = math.radians(FOOT_DOWN)
    return (ball[0] - FOOT * math.cos(a), ball[1] + FOOT * math.sin(a))


def fit(slug):
    """Hip, sit point, shoulder, wrist and stem end of one bike (Y, Z), plus the wrist's half width."""
    b = BIKES[slug]
    bars = BARS[b["bars"]]
    # Hip on the seat line through the bottom bracket, at the leg's reach from the low ankle (in the side view:
    # the foot stands further out than the hip)
    s = math.radians(b["seat"])
    u = (-math.cos(s), math.sin(s))
    ankle = ankle_low()
    p = (BB[0] - ankle[0], BB[1] - ankle[1])
    half = p[0] * u[0] + p[1] * u[1]
    side = math.sqrt(leg_reach(KNEE_BEND) ** 2 - (FOOT_X - HIP_X) ** 2)
    t = -half + math.sqrt(half ** 2 - (p[0] ** 2 + p[1] ** 2 - side ** 2))
    hip = (BB[0] + t * u[0], BB[1] + t * u[1])
    # The sit bones under the hip, with the pelvis tilted forward by its share of the torso's lean
    tilt = math.radians(PELVIS_SHARE * (PITCH_PER_DEG * (90.0 - b["torso"]) + PITCH_OFFSET))
    sit = (hip[0] + SIT[0] * math.cos(tilt) + SIT[1] * math.sin(tilt), hip[1] + SIT[1] * math.cos(tilt) - SIT[0] * math.sin(tilt))
    a = math.radians(b["torso"])
    shoulder = (hip[0] + TORSO * math.cos(a), hip[1] + TORSO * math.sin(a))
    # The wrist at its height over the saddle, at the arm's reach for the elbow bend
    reach = math.sqrt(UPPER_ARM ** 2 + FOREARM ** 2 + 2 * UPPER_ARM * FOREARM * math.cos(math.radians(b["elbow"])))
    wrist_z = sit[1] + b["drop"]
    wrist = (shoulder[0] + math.sqrt(reach ** 2 - (wrist_z - shoulder[1]) ** 2), wrist_z)
    stem = (wrist[0] - bars["wrist"][0] - b["sweep"], wrist[1] - bars["wrist"][1])
    grip_y = bars["width"] - bars["inset"]
    # 97.4: the city bar sweeps back 33-43 deg at the hand, so the grip under the hand sits ahead of the bar end the
    # sweep is measured at: the bar moves back by that much, and the palm lands at the wrist target like on the others
    # ponytail: only for sweep < 0; the trekking bar (sweep 0) still has its palm ~1.2 cm behind the target, folding
    # it in means rebuilding that model too
    if b["sweep"] < 0.0:
        assert b["bars"] in ("trekking", "riser"), "sweep < 0 pull-back reads the flat_ctrl shape"
        pts = bike_bars.spline(bike_bars.flat_ctrl(b["bars"] == "riser", (0.0, 0.0), bars["width"], b["sweep"])[3],
                               bike_bars.STEP)
        at = min(pts, key=lambda q: abs(q[0] - grip_y))
        stem = (stem[0] - (at[1] - pts[-1][1]), stem[1])
    return dict(hip=hip, sit=sit, shoulder=shoulder, wrist=wrist, stem=stem, grip_y=grip_y)


def _add(a, b, k=1.0):
    return tuple(x + y * k for x, y in zip(a, b))


def _dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def _unit(v):
    n = math.sqrt(_dot(v, v))
    return tuple(c / n for c in v)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _square(v, t):
    """v without its component along the unit vector t."""
    return _add(v, t, -_dot(v, t))


def _seg_dist(p, a, b):
    """Distance from point p to the segment a-b."""
    ab = _add(b, a, -1.0)
    f = max(0.0, min(1.0, _dot(_add(p, a, -1.0), ab) / _dot(ab, ab)))
    return math.dist(p, _add(a, ab, f))


def thumb(g, root, length):
    """97.6: the thumb's first bone (root, knuckle) of the right hand on the time trial aero hold, aimed the way
    WLPose::Solve aims it there (97.7, ThumbRound): 0.4 of the knuckle direction, a quarter of the palm normal, half
    of inboard."""
    n, a = g["inward"], g["along"]
    k = _unit(_cross(a, n))
    base = _add(_add(_add(g["grip"], n, root[0]), a, root[1]), k, root[2])
    aim = _unit(_add(_add(tuple(0.4 * c for c in a), n, 0.25), (-1.0, 0.0, 0.0), 0.5))
    return base, _add(base, aim, length)


def bar_parts(slug):
    """The parts of this bike's cockpit a hand holds, by hold (bike_bars.parts with the bike's fit)."""
    b = BIKES[slug]
    return bike_bars.parts(b["bars"], fit(slug)["stem"], BARS[b["bars"]]["width"], b["sweep"], aero=slug == "aeroad")


def hand_frame(t, style):
    """97.3: palm normal n (square to the bar tangent t, rolled from palm-on-top towards inboard) and knuckle
    direction a (square to n), right hand; plus the index side of the knuckle line, a x n."""
    down, inboard = _square((0.0, 0.0, -1.0), t), _square((-1.0, 0.0, 0.0), t)
    r = math.radians(style["roll"])
    n = _unit(_square(_add(_add((0.0, 0.0, 0.0), down, math.cos(r)), inboard, math.sin(r)), t))
    b = math.radians(style.get("back", 0.0))
    n = _unit(_add(_add((0.0, 0.0, 0.0), n, math.cos(b)), _cross(t, n), math.sin(b)))  # about t, n square to t
    if style.get("fixed") == "along":
        a = _unit(style["along"])
        n = _unit(_square(n, a))
    else:
        a = _unit(_square(style["along"], n)) if style["along"] else _unit(_cross(t, n))
    return n, a, _unit(_cross(a, n))


def section_reach(part, s):
    """97.3 review: how far the section at s reaches from the centre line, every 45 deg from the front over the top:
    front is the side square to the bar that faces forward, up the one square to it and the bar. The distance along
    each ray to the section's outline, which Wattlands.Pose.Fit interpolates (the aero wing reaches 2.5 cm forward,
    the ergonomic grip's wing 3.6 cm back)."""
    q, t, nm, b = part.frame(s)
    if b[1] < 0.0:
        b = tuple(-c for c in b)
    ring = [(_dot(o, b), _dot(o, nm)) for o in part.ring(s, q, t)]
    reach = []
    for j in range(8):
        d = (math.cos(math.pi * j / 4), math.sin(math.pi * j / 4))
        best = 0.0
        for p0, p1 in zip(ring, ring[1:] + ring[:1]):
            e = (p1[0] - p0[0], p1[1] - p0[1])
            den = e[0] * d[1] - d[0] * e[1]
            if abs(den) < 1e-12:
                continue
            r, u = (e[0] * p0[1] - p0[0] * e[1]) / den, (d[0] * p0[1] - d[1] * p0[0]) / den
            if -1e-9 <= u <= 1.0 + 1e-9 and r > best:
                best = r
        reach.append(best)
    # a bar that runs forward has no front side: only a section that is the same both ways is safe there
    assert abs(b[1]) > 0.3 or all(abs(reach[i] - reach[4 - i]) < 0.001 for i in (0, 1)) and abs(reach[5] - reach[7]) < 0.001, (s, b, reach)
    return reach


def finger_stations(part, s, k):
    """97.3 review: the bar's centre point and section reach under each finger's knuckle (KNUCKLES), for ik_grip
    at arc length s with the knuckle line's index side k."""
    t = part.at(s)[1]
    return [(part.at(s + kn * _dot(k, t))[0], section_reach(part, s + kn * _dot(k, t))) for kn in KNUCKLES]


def grip_row(slug, hold, part=None):
    """97.3: one grip, derived from the bar: ik_grip at its anchor on the centre line, PALM_SKIN off the section along
    the palm normal, with the depth and the finger diameter taken at the middle of the fingers. Right hand, metres,
    (right, forward, up); the wrist target is the fit's for the default hold and follows the palm for the others."""
    style = style_of(slug, hold)
    part = part or bar_parts(slug)[hold]
    edge, end, offset = style["anchor"]
    target = (part.lo if end == "lo" else part.hi) + offset
    s = target
    for _ in range(3):  # the knuckle line's slant along the bar depends on the tangent where it lands
        n, a, k = hand_frame(part.at(s)[1], style)
        s = target - edge * _dot(k, part.at(s)[1])
    q, t = part.at(s)
    n, a, k = hand_frame(t, style)
    mid = s + KNUCKLE_MID * _dot(k, t)
    depth = part.depth(mid, tuple(-c for c in n))
    grip = _add(q, n, -(depth + PALM_SKIN))
    dia = part.wrap(mid) or style["dia"]
    b = BIKES[slug]
    if hold == BAR_GRIP[b["bars"]]:
        f = fit(slug)
        wrist = (f["grip_y"], f["wrist"][0], f["wrist"][1])
    else:
        wrist = _add(grip, style["palm"], -1.0)
    return dict(hold=hold, grip=grip, wrist=wrist, bar=q, axis=t, along=a, inward=n, dia=dia, pose=style["pose"],
                wrap=style.get("wrap", 0.0), fingers=finger_stations(part, s, k))


def grip_rows():
    """Every (bike, hold) row in header order: per bike the default hold, then its EXTRA_POSES."""
    rows = []
    for slug, b in BIKES.items():
        p = bar_parts(slug)
        for hold in [BAR_GRIP[b["bars"]]] + [h for h, _ in EXTRA_POSES.get(b["bars"], [])]:
            rows.append((slug, grip_row(slug, hold, p[hold])))
    return rows


# 97.3: how far the knuckle line may turn off the bar: square on the bars that run across, a handshake slants
# the hand round a forward bar; the hood is exempt (index and middle finger reach forward to the lever)
HINGE_MAX = {"flat": 10.0, "tops": 10.0, "drops": 35.0, "aero": 35.0, "aeroend": 35.0}


def grip_errors(slug, hold, grip, along, inward, dia, part=None):
    """97.3: what is wrong with one grip on its bar (empty = it holds the bar): the palm skin on the bar's surface
    along the palm normal the solver renders, the fingers' hinge along the bar, the four fingers on the holdable
    stretch (the little finger may pass the outer end by OVERHANG) and the finger diameter of the section."""
    part = part or bar_parts(slug)[hold]
    out = []
    a, n = _unit(along), _unit(inward)
    if abs(_dot(n, a)) >= 0.01:
        out.append("palm normal not square to the knuckles, %.2f" % _dot(n, a))
    ne = _unit(_square(n, a))  # WLPose::Solve rolls the palm square to the knuckles
    k = _unit(_cross(a, ne))  # the index side of the knuckle line
    s = part.project(grip)
    q, t = part.at(s)
    v = _square(_add(q, grip, -1.0), t)  # ik_grip to the bar's axis
    dist = math.sqrt(_dot(v, v))
    mid = s + KNUCKLE_MID * _dot(k, t)
    want = part.depth(mid, tuple(-c / dist for c in v)) + PALM_SKIN
    if abs(dist - want) > 0.003:
        out.append("palm %+.1f mm off the bar's surface" % (1000.0 * (dist - want)))
    roll = math.degrees(math.acos(max(-1.0, min(1.0, _dot(ne, v) / dist))))
    if roll > (12.0 if hold == "hood" else 10.0):
        out.append("palm normal %.0f deg off the bar's axis" % roll)
    hinge = math.degrees(math.acos(min(1.0, abs(_dot(k, t)))))
    style = style_of(slug, hold)
    if hinge > style.get("hinge", HINGE_MAX.get(hold, 180.0)):
        out.append("fingers' hinge %.0f deg off the bar" % hinge)
    if hold != "hood":
        for e in (INDEX_EDGE, PINKY_EDGE):
            se = part.project(_add(grip, k, e))
            if se < part.lo - 0.001 or se > part.hi + style.get("overhang", OVERHANG):
                out.append("finger edge %+.1f cm at %.1f cm, holdable %.1f-%.1f" % (100 * e, 100 * se, 100 * part.lo, 100 * part.hi))
    wrap = part.wrap(mid) or style["dia"]
    if abs(dia - wrap) > 0.002:
        out.append("diameter %.1f cm, the bar %.1f" % (100 * dia, 100 * wrap))
    return out


def header():
    cm = lambda v: "%.1ff" % (v * 100.0)
    cm2 = lambda v: "%.2ff" % (v * 100.0)  # noqa: E731  the grips to 0.1 mm: Wattlands.Pose.Fit measures the fingers on them
    rows = []
    # 97.3: one grip per bike and hold, in header order: the bike's default hold, then its further ones
    grips = grip_rows()
    index = {(slug, g["hold"]): i for i, (slug, g) in enumerate(grips)}
    for slug, b in BIKES.items():
        f = fit(slug)
        # 38.6: the further hand positions, as absolute targets (forward, right, up); the right hand
        extra = EXTRA_POSES.get(b["bars"], [])
        hands = ", ".join("{ %s, %s, %s, %d, %s }" % (
            cm(g["wrist"][1]), cm(g["wrist"][0]), cm(g["wrist"][2]), index[slug, hold], "%.1ff" % b[key])
            for hold, key in extra for g in [grips[index[slug, hold]][1]])
        pad = ("%s, %s, %s" % (cm(f["stem"][0] + bike_bars.PAD_AT[0]), cm(bike_bars.EXT_X), cm(f["stem"][1] + bike_bars.PAD_AT[1]))
               if b["bars"] == "tt" else "0.f, 0.f, 0.f")
        hb, ha, _ = holder(slug)
        dirs = lambda v: "%.3ff, %.3ff, %.3ff" % (v[1], v[0], v[2])  # noqa: E731
        bottle = "%s, %s, %s, %s" % (cm(hb[1]), cm(hb[0]), cm(hb[2]), dirs(ha))
        front, steered, rear = lamps(slug)
        lamp = "%s, %s, %s, %s, %s" % (cm(front[0]), cm(front[1]), str(steered).lower(), cm(rear[0]), cm(rear[1]))
        rows.append("\t\t{ TEXT(\"bike_%s\"), %s, %s, %s, %s, %s, %.1ff, %d, %d, { %s }, %s, %s, %s }," % (
            slug, cm(f["sit"][0]), cm(f["sit"][1]), cm(f["wrist"][0]), cm(f["grip_y"]), cm(f["wrist"][1]), b["torso"],
            index[slug, BAR_GRIP[b["bars"]]], len(extra), hands if hands else "{}", pad, bottle, lamp))

    def vec(v):
        # (right, forward, up) in metres to (forward, right, up) in cm
        return "%s, %s, %s" % (cm2(v[1]), cm2(v[0]), cm2(v[2]))

    def dir_vec(v):
        # a unit direction: axes do not scale with the cm
        return "%.3ff, %.3ff, %.3ff" % (v[1], v[0], v[2])
    def fingers(g):
        return ", ".join("{ %s, { %s } }" % (vec(_add(q, g["wrist"], -1.0)), ", ".join(cm2(r) for r in reach))
                         for q, reach in g["fingers"])
    grip_lines = ["\t\t{ %s, %s, %s, %s, %s, %.1ff, EGripPose::%s, { %s } }, // %s %s" % (
        vec(_add(g["grip"], g["wrist"], -1.0)), dir_vec(g["axis"]), dir_vec(g["along"]), dir_vec(g["inward"]), cm2(g["dia"]),
        g["wrap"], g["pose"], fingers(g), slug, g["hold"])
        for slug, g in grips]
    return "\n".join([
        "// Generated by Scripts/bike_contacts.py --write from the numbers the bike models are built with; do not edit.",
        "#pragma once",
        "",
        "#include \"CoreMinimal.h\"",
        "",
        "// 38.4: where the rider touches each bike. Bike space in cm: X forward, Y right, Z up, origin on the ground",
        "// below the bottom bracket.",
        "namespace WLBikeContacts",
        "{",
        "\tconstexpr float BottomBracketZ = %s;" % cm(BB[1]),
        "\tconstexpr float CrankLength = %s;" % cm(CRANK),
        "\tconstexpr float CrankY = %s; // outer face of the crank arms" % cm(CRANK_X),
        "\tconstexpr float FootY = %s; // middle of the shoe on the pedal" % cm(FOOT_X),
        "\tconstexpr float ChainY = %s; // chain line on the right" % cm(CHAIN_X),
        "\tconstexpr float BallUp = %s; // ball joint above the pedal axle" % cm(BALL_UP),
        "\tconstexpr float FootDownDeg = %.1ff; // ankle-to-ball line below horizontal" % FOOT_DOWN,
        "\tconstexpr float SteerPivotX = %s; // the handlebar turns about the vertical through this point" % cm(STEER_PIVOT[0]),
        "\tconstexpr float SteerPivotZ = %s;" % cm(STEER_PIVOT[1]),
        "\tconstexpr float LampFrontLens = %s; // 126.1: the lens ahead of the front lamp's origin" % cm(LAMP_FRONT["lens"]),
        "\tconstexpr float LampRearLens = %s;" % cm(LAMP_REAR["lens"]),
        "",
        "\t// 38.5: how the hand takes the bar (right hand; the left mirrors sideways)",
        "\tenum class EGripPose : uint8 { %s };" % ", ".join(POSES),
        "",
        "\t// 97.3: the hand the grips are derived for (rider_male_high, cm): the knuckles of index, middle, ring and",
        "\t// little finger across the knuckle line from ik_grip, index side positive, and ik_grip under the palm skin",
        "\tconstexpr float HandKnuckles[4] = { %s };" % ", ".join(cm(k) for k in KNUCKLES),
        "\tconstexpr float PalmSkin = %s;" % cm2(PALM_SKIN),
        "",
        "\t// 97.3 review: the bar under one finger's knuckle: its centre from the wrist target and how far its outline",
        "\t// reaches from it every 45 deg, from the front (square to the bar, facing forward) over the top",
        "\tstruct FBarAt",
        "\t{",
        "\t\tfloat X, Y, Z;",
        "\t\tfloat Reach[8];",
        "\t};",
        "",
        "\t// 97.3: one grip per bike and hold, derived from the bar's centre line and section (bike_bars.py)",
        "\tstruct FGrip",
        "\t{",
        "\t\tfloat PalmX, PalmY, PalmZ; // palm point (ik_grip) from the wrist target",
        "\t\tfloat AxisX, AxisY, AxisZ; // along the bar at the palm, towards its end",
        "\t\tfloat AlongX, AlongY, AlongZ; // where the knuckles point",
        "\t\tfloat InX, InY, InZ; // the palm normal, square to Along: the fingers curl towards it",
        "\t\tfloat Diameter; // the round diameter the fingers close around",
        "\t\tfloat WrapDeg; // 97.3 review: added to the fingers' two outer joints on this bar (WLPose::Curl has one row per hold)",
        "\t\tEGripPose Pose;",
        "\t\tFBarAt Fingers[4]; // index, middle, ring and little finger",
        "\t};",
        "",
        "\tinline constexpr FGrip Grips[] = {",
        *grip_lines,
        "\t};",
        "",
        "\t// 38.6: a hand position that is not the default one: the wrist target (absolute, right hand) and the",
        "\t// grip it takes",
        "\tstruct FHand",
        "\t{",
        "\t\tfloat X, Y, Z; // wrist target, cm; the left mirrors Y",
        "\t\tuint8 Grip; // index into Grips",
        "\t\tfloat TorsoDeg; // the torso angle this hold rides at (0 = the bike's own)",
        "\t};",
        "",
        "\tstruct FBike",
        "\t{",
        "\t\tconst TCHAR* Model; // model stem under /Game/Bikes",
        "\t\tfloat SitX, SitZ; // ik_sit on the saddle",
        "\t\tfloat WristX, WristY, WristZ; // right hand; the left mirrors Y",
        "\t\tfloat TorsoDeg; // hip-to-shoulder line above horizontal, seated",
        "\t\tuint8 Grip; // index into Grips",
        "\t\tuint8 NumExtra; // 38.6: further hand positions (tops and drops, or aero)",
        "\t\tFHand Extra[2];",
        "\t\tfloat PadX, PadY, PadZ; // where the elbow rests on the aero pad (time trial); zero elsewhere",
        "\t\t// 38.10: the bottom of the rider's bottle while it sits in its cage on the down tube, and the",
        "\t\t// direction from base to cap",
        "\t\tfloat BottleX, BottleY, BottleZ;",
        "\t\tfloat BottleDirX, BottleDirY, BottleDirZ;",
        "\t\t// 126.1: the origins of the two lamps, in the middle plane; the front one turns with the bar or stays on",
        "\t\t// the frame",
        "\t\tfloat LampFrontX, LampFrontZ;",
        "\t\tbool bLampSteered;",
        "\t\tfloat LampRearX, LampRearZ;",
        "\t};",
        "",
        "\tinline constexpr FBike Bikes[] = {",
        *rows,
        "\t};",
        "",
        "\t// The fit of a model; a bike without its own model rides the Aeroad's",
        "\tinline const FBike& Find(const FString& Model)",
        "\t{",
        "\t\tfor (const FBike& Bike : Bikes)",
        "\t\t{",
        "\t\t\tif (Model == Bike.Model)",
        "\t\t\t{",
        "\t\t\t\treturn Bike;",
        "\t\t\t}",
        "\t\t}",
        "\t\treturn Bikes[0];",
        "\t}",
        "}",
        "",
    ])


def selftest():
    with open(HEADER, encoding="utf-8") as fh:
        assert fh.read() == header(), "WLBikeContacts.h is out of date: python3 Scripts/bike_contacts.py --write"
    for slug in BIKES:
        f = fit(slug)
        # The knee bend comes back from the hip and ankle
        d = math.hypot(math.dist(f["hip"], ankle_low()), FOOT_X - HIP_X)
        bend = math.degrees(math.acos((d * d - THIGH ** 2 - CALF ** 2) / (2 * THIGH * CALF)))
        assert abs(bend - KNEE_BEND) < 0.01, (slug, bend)
        # A stem a shop would sell: 6-20 cm from the head tube, not below it
        stem = math.dist(f["stem"], HEAD_TOP)
        assert 0.06 <= stem <= 0.20 and f["stem"][1] >= HEAD_TOP[1] - 0.03, (slug, f["stem"], stem)
        # The clamp under the saddle stays near the seat tube line: up to 4 cm ahead (the time trial saddle),
        # up to 10 cm behind on a layback post (the city bikes); make_bike_models.py bridges the gap
        on_line = BB[0] - (f["sit"][1] - BB[1]) / math.tan(math.radians(SEAT_TUBE))
        assert -0.10 <= f["sit"][0] + CLAMP - on_line <= 0.04, (slug, f["sit"], on_line)
    # 97.3: every grip of every bike sits on its own bar (grip_errors), square frames, a sensible diameter, the
    # palm within one hand of its wrist target and no palm pointing upwards
    grips = grip_rows()
    assert len(grips) == sum(1 + len(EXTRA_POSES.get(b["bars"], [])) for b in BIKES.values())
    for slug, g in grips:
        assert not grip_errors(slug, g["hold"], g["grip"], g["along"], g["inward"], g["dia"]), \
            (slug, g["hold"], grip_errors(slug, g["hold"], g["grip"], g["along"], g["inward"], g["dia"]))
        assert math.dist(g["grip"], g["wrist"]) <= 0.05, (slug, g["hold"], g["grip"], g["wrist"])
        assert 0.018 <= g["dia"] <= 0.036, (slug, g["hold"], g["dia"])
        assert all(abs(math.sqrt(_dot(v, v)) - 1.0) < 1e-6 for v in (g["axis"], g["along"], g["inward"])), (slug, g["hold"])
        assert g["inward"][2] < 0.0, (slug, g["hold"], g["inward"])
        # 97.3 review: the hood's knuckles point straight ahead, not out over the hood's side
        assert g["hold"] != "hood" or abs(g["along"][0]) < 0.01, (slug, g["along"])
        # every finger has its station on the bar, the four in a row about one finger apart (on the hood the knuckle
        # line runs across its body)
        gaps = [math.dist(a[0], b[0]) for a, b in zip(g["fingers"], g["fingers"][1:])]
        assert len(g["fingers"]) == 4 and (g["hold"] == "hood" or all(0.02 < d < 0.045 for d in gaps)), (slug, g["hold"], gaps)
    # 38.6: every further hold is within the arm's reach. Whether the arm comes out of the pose right (the
    # elbow on the aero pad) is what Wattlands.Pose.Fit measures on the real skeleton; this fit cannot see it
    for slug, g in grips:
        b, f = BIKES[slug], fit(slug)
        key = dict(EXTRA_POSES.get(b["bars"], [])).get(g["hold"])
        if key is None:
            continue
        a = math.radians(b[key])
        shoulder = (f["hip"][0] + TORSO * math.cos(a), f["hip"][1] + TORSO * math.sin(a))
        reach = math.dist(shoulder, (g["wrist"][1], g["wrist"][2]))
        assert reach <= UPPER_ARM + FOREARM - 0.005, (slug, g["hold"], reach)
        # the hand must not sit outboard of the bar it holds: on the time trial extensions it lands on the
        # pad's centre line, the same 9.5 cm the header's PadY carries, with the palm on its outer side
        if g["hold"] == "aero":
            assert abs(g["wrist"][0] - bike_bars.EXT_X) < 0.015, (slug, g["wrist"])
            # 97.5: the index finger closes behind the shift paddle, which stands out of the shifter at the tip:
            # 0.8 cm behind it, the paddle went through the back of the hand
            part = bar_parts(slug)["aero"]
            tip, t = part.at(part.length)
            paddle = bike_bars.spline(bike_bars.paddle_ctrl(tip, t), 0.002)
            gap = _dot(_add(paddle[0], g["fingers"][0][0], -1.0), t)
            assert gap >= 0.016, (slug, "index finger %.1f cm behind the shift paddle" % (gap * 100))
            # 97.6: thumb and palm against the paddle where it shows, outside the shifter. Out of the shifter's
            # middle its centre line ran 0.3-0.5 cm over the thumb's axis, at the thumb's height, and from above it
            # stood out between thumb and index finger; out of the shifter's end it starts over the thumb's top.
            # 97.7: past the shifter's end dome it starts 1.2 (female) and 1.4 cm (male) over the thumb's axis (the
            # root, the thumb now runs down round the bar), 4.0-4.2 cm from it
            r_sh, l_sh = bike_bars.SHIFTER
            dome, back = bike_bars.SHIFTER_DOME, bike_bars.SHIFTER_BACK

            def shows(p):
                r = _add(p, tip, -1.0)
                s = _dot(r, t)
                # the paddle's root lies on the end cap (SHIFT_PADDLE == SHIFTER[1]): closed with a tolerance, so
                # rounding cannot make it count as shown and measure against the shifter's axis again. 97.7: the
                # dome on the end (bike_cockpit.py) hides the paddle's first 4 mm as well
                across = (_dot(r, r) - s * s) / (r_sh * r_sh)
                if -back <= s <= l_sh + 1e-6:
                    return across >= 1.0
                return s < -back or across + ((s - l_sh) / dome) ** 2 >= 1.0

            shown = [p for p in paddle if shows(p)]
            assert shown, (slug, "shift paddle hidden inside the shifter")
            # 97.7: the bar the thumb passes: the extension and the shifter with its dome, (centre, radius) every mm
            ext = [(part.at(s / 1000.0)[0], bike_bars.EXT_R) for s in range(int(part.length * 1000) + 1)]
            rod = [(_add(tip, t, s / 1000.0), r_sh) for s in range(-int(back * 1000), int(l_sh * 1000) + 1)]
            rod += [(_add(tip, t, l_sh + dome * i / 8), r_sh * math.sqrt(1.0 - (i / 8) ** 2)) for i in range(1, 9)]
            for (root, length), knuckle in zip(THUMBS, THUMB_KNUCKLES):
                t0, t1 = thumb(g, root, length)
                off = math.dist(t1, knuckle)
                assert off < 0.002, (slug, "thumb model %.1f mm off the solved knuckle" % (off * 1000))
                # 97.7: the thumb passes behind the extension just under the shifter, not through either. With the
                # level aim of the other holds its axis ran 0.6 cm from the shifter's axis and 0.3 cm off the extension
                for name, tube in (("shifter", rod), ("extension", ext)):
                    d = min(_seg_dist(c, t0, t1) - r for c, r in tube)
                    assert d >= THUMB_R, (slug, "thumb's axis %.1f cm off the %s" % (d * 100, name))
                d = min(_seg_dist(p, t0, t1) for p in shown)
                assert d >= THUMB_R + bike_bars.PADDLE_SECTION[1], (slug, "thumb %.1f cm from the shift paddle" % (d * 100))
                up = min(p[2] for p in shown) - max(t0[2], t1[2])
                assert up >= THUMB_R, (slug, "shift paddle %.1f cm over the thumb's axis, not over its top" % (up * 100))
            # the palm across its width (index to little finger edge at ik_grip): 2 cm leave its skin (PALM_SKIN), the
            # index finger round the bar and the paddle's half thickness; in the shifter's middle it was 1.6 cm
            k = _unit(_cross(g["along"], g["inward"]))
            palm = (_add(g["grip"], k, INDEX_EDGE), _add(g["grip"], k, PINKY_EDGE))
            d = min(_seg_dist(p, *palm) for p in shown)
            assert d >= 0.02, (slug, "palm %.1f cm from the shift paddle" % (d * 100))
    # 38.10: every bike has its holder, on the down tube with the cap towards the head tube and the cage's
    # outward side across the tube
    assert set(HOLDERS) == set(BIKES), (set(HOLDERS) ^ set(BIKES))
    norm = lambda v: math.sqrt(sum(c * c for c in v))  # noqa: E731
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))  # noqa: E731
    for slug in BIKES:
        base, axis, out = holder(slug)
        assert abs(norm(axis) - 1.0) < 0.01 and abs(norm(out) - 1.0) < 0.01, (slug, axis, out)
        assert abs(dot(axis, out)) < 0.01, (slug, dot(axis, out))
        # base near the bottom of the down tube, cap up towards the head tube, on the frame's centre line
        assert base[0] == 0.0 and BB[1] + 0.10 < base[2] < HEAD_TOP[1] - 0.15, (slug, base)
        assert axis[1] > 0.4 and axis[2] > 0.4 and out[2] > 0.4, (slug, axis, out)
        # the cage's grip point (9 cm up the bottle) must come within the arm's reach when the rider leans
        # forward over it: the pose leans the torso until the shoulder is close enough (WLPose::ActivityPose
        # solves the lean from the solved shoulder, Wattlands.Pose.Continuity checks the finished pose)
        f = fit(slug)
        grip = (base[1] + axis[1] * 0.09, base[2] + axis[2] * 0.09)
        reach = 0.95 * (UPPER_ARM + FOREARM)
        leans = [d for d in range(0, 76) if math.dist(
            (f["hip"][0] + TORSO * math.cos(math.radians(BIKES[slug]["torso"] - d)),
             f["hip"][1] + TORSO * math.sin(math.radians(BIKES[slug]["torso"] - d))), grip) <= reach]
        assert leans and leans[0] <= 60, (slug, leans[:1])
    # 126.1: the lamps: front ahead of the head tube, rear behind the seatpost, both clear of tyres, hands, bottle and
    # saddle, and the end of each arm on the part that carries it
    for slug in BIKES:
        f = fit(slug)
        front, steered, rear = lamps(slug)
        assert steered == (slug not in ("trekking", "damen")), slug
        corners = lambda at, lamp: [(at[0] + y, at[1] + s * lamp["box"][3]) for y in lamp["box"][:2] for s in (-1, 1)]  # noqa: E731
        head_y = lambda z: HEAD_TOP[0] + (HEAD_TOP[1] - z) / math.tan(HEAD_ANGLE)  # noqa: E731
        post_y = lambda z: BB[0] - (z - BB[1]) / math.tan(math.radians(SEAT_TUBE))  # noqa: E731
        for y, z in corners(front, LAMP_FRONT):
            assert y > head_y(z) + 0.02, (slug, "front lamp in the head tube", y, z)
            assert math.dist((y, z), (0.58, 0.34)) > WHEEL_R + 0.03, (slug, "front lamp in the tyre", y, z)
        for y, z in corners(rear, LAMP_REAR):
            assert y < post_y(z) - 0.012, (slug, "rear lamp in the seatpost", y, z)
            assert math.dist((y, z), REAR_AXLE) > WHEEL_R + 0.015, (slug, "rear lamp in the tyre", y, z)
            assert z < f["sit"][1] - 0.09, (slug, "rear lamp in the saddle", y, z)
        base, axis, _ = holder(slug)
        cap = _add(base, axis, 0.22)
        assert math.dist((0.0, *front), cap) > 0.06, (slug, "front lamp at the bottle")
        for s, g in grips:
            if s == slug:
                gap = min(math.dist((0.0, *front), q) for q, _ in g["fingers"])
                assert gap > 0.07, (slug, g["hold"], "front lamp %.1f cm from a finger" % (gap * 100))
    print("bike contacts: ok")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true", help="write Source/Wattlands/WLBikeContacts.h")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args()
    if args.write:
        with open(HEADER, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(header())
        print("wrote", HEADER)
    elif args.selftest:
        selftest()
    else:
        for slug in BIKES:
            f = fit(slug)
            print("%-9s " % slug + "  ".join("%s (%.3f %.3f)" % (k, *f[k]) for k in ("hip", "sit", "shoulder", "wrist", "stem")))


if __name__ == "__main__":
    sys.exit(main())
