"""74.2 The paving of the Sella pass squares, shared by build_maps.py (stands figures on it) and
check_placement.py (checks that they stand on it): one copy, so the check cannot drift from the build.
No `unreal` import, so it runs and tests outside the editor:
  python3 -I Scripts/terrace.py --selftest
"""
import math
import sys
from types import SimpleNamespace

# The top of a square's bounding box is not the surface feet stand on: the apron's fieldstone kerb stands
# 8 cm over its gravel, the car park's painted bays 2 cm (make_sella_models). Model metres, so the value is
# scaled with the actor.
TERRACE_DROP = {"pass_ground": 0.08, "parking": 0.02}


def top_over(x, y, loc, yaw_deg, origin, extent, scale, mesh_name):
    """Height of one square's paving over (x, y), or None outside its footprint. `loc`, `origin` and
    `extent` are vectors with .x/.y/.z (unreal.Vector): actor location, mesh bounds origin and box extent.
    The imported Sella meshes carry no collision, so a ground ray on a square passes through the gravel and
    finds the slope under the terrace wall; this height is the surface the eye sees."""
    yaw = math.radians(yaw_deg)
    dx, dy = x - loc.x, y - loc.y
    along = dx * math.cos(yaw) + dy * math.sin(yaw)
    across = -dx * math.sin(yaw) + dy * math.cos(yaw)
    if abs(along) > extent.x * scale or abs(across) > extent.y * scale:
        return None
    return loc.z + (origin.z + extent.z - TERRACE_DROP.get(mesh_name, 0.0)) * scale


def selftest():
    v = lambda x, y, z: SimpleNamespace(x=x, y=y, z=z)  # noqa: E731
    loc, origin, extent = v(1000.0, 0.0, 500.0), v(0.0, 0.0, 1.0), v(10.0, 2.0, 1.0)
    # inside, unrotated: top of the box (origin 1 + extent 1) minus the kerb, times the scale
    assert abs(top_over(1500.0, 50.0, loc, 0.0, origin, extent, 100.0, "pass_ground") - (500.0 + 192.0)) < 1e-6
    assert abs(top_over(1500.0, 50.0, loc, 0.0, origin, extent, 100.0, "other") - 700.0) < 1e-6
    assert top_over(1000.0, 300.0, loc, 0.0, origin, extent, 100.0, "parking") is None  # beside the square
    # turned by 90 degrees the long side runs along y
    assert top_over(1000.0, 900.0, loc, 90.0, origin, extent, 100.0, "parking") is not None
    assert top_over(1900.0, 0.0, loc, 90.0, origin, extent, 100.0, "parking") is None
    print("terrace selftest passed")


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
