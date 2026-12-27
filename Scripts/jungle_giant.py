"""119.2: plan of the giant tree of the Jungle, shared by make_jungle_models.py (trunk, Blender) and build_maps.py (crown,
editor), so the crowns sit on the ends of the limbs. No Blender or Unreal in here."""
import math

TRUNK_TOP = 17.0
# Limbs: direction in degrees (Unreal: 0 = +X, 90 = +Y), height where they leave the trunk, length and rise in m
LIMBS = ((20.0, 13.0, 6.5, 2.6), (115.0, 14.2, 5.6, 2.2), (200.0, 13.6, 7.0, 2.8), (290.0, 15.6, 5.2, 2.4))
# Crown: tree_small_02 on every limb end and on the trunk: scale, lean outwards in degrees, how deep its trunk sinks in (m)
CROWN = ((4.0, 32.0, 1.6), (3.6, 30.0, 1.4), (4.2, 34.0, 1.6), (3.6, 28.0, 1.4), (4.4, 0.0, 2.0))


def limb_end(limb):
    """End of a limb in the trunk's frame, metres, Unreal axes."""
    angle, start, length, rise = limb
    reach = math.sqrt(length * length - rise * rise)
    return reach * math.cos(math.radians(angle)), reach * math.sin(math.radians(angle)), start + rise


def limb_point(index, f):
    """Point of limb `index` at share f of its length: it sags a little and is not quite straight."""
    start = LIMBS[index][1] - 0.6
    x, y, z = limb_end(LIMBS[index])
    bend = 0.0 if f >= 1.0 else 0.2 * math.sin(5.0 * f + index) - 0.9 * math.sin(math.pi * f)
    return 0.35 + (x - 0.35) * f, y * f, start + (z - start) * f + bend


def crown():
    """(x, y, z, yaw, lean, scale) of the five trees, metres and degrees in the trunk's frame; lean tips towards yaw."""
    out = []
    for i, (scale, lean, sink) in enumerate(CROWN):
        if i < len(LIMBS):
            x, y, z = limb_end(LIMBS[i])
            yaw = LIMBS[i][0]
        else:
            x, y, z, yaw = 0.0, 0.0, TRUNK_TOP, 40.0
        out.append((x, y, z - sink, yaw, lean, scale))
    return out


def selftest():
    trees = crown()
    assert len(trees) == 5, trees
    for limb in LIMBS:
        x, y, z = limb_end(limb)
        assert 4.5 < math.hypot(x, y) < 7.0 and 15.0 < z < 19.0, (limb, x, y, z)
    assert max(t[2] for t in trees) < TRUNK_TOP + 2.0
    assert all(abs(a - b) < 1e-6 for a, b in zip(limb_point(2, 1.0), limb_end(LIMBS[2])))
    print("WL giant tree selftest: 5 crowns")


if __name__ == "__main__":
    selftest()
