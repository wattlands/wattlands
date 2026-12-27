"""Merges the parts of a Poly Haven kit model into one mesh (78.1).

Most Poly Haven models are a single mesh. The street furniture of the city is not: a litter bin ships body,
lid and handles as separate nodes, a covered car has four wheels next to the cover, the bench kit and the café
set are assemblies. The scatter places one mesh per spot, so every part on its own would stand there alone.
This script bakes the chosen parts together with their node transforms into <model>/<output>.gltf, which
import_assets.py then imports as its own asset (`<output>`).

Usage:
  python3 Scripts/merge_gltf_parts.py            merge every model below
  python3 Scripts/merge_gltf_parts.py <model>…   merge only these
  python3 Scripts/merge_gltf_parts.py --selftest tiny model, merged and checked
"""
import json
import math
import os
import struct
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "RawAssets", "PolyHaven", "Models")

# model: (output asset name, parts). The parts are node names of the glTF; all of them are baked into one mesh,
# centred on the ground under its middle. The rest of the file (the same bin in its rusty version, the spare
# bench kits, the loose connectors) stays out.
MERGES = {
    "metal_trash_can": ("metal_trash_can_merged", [
        "metal_trash_can", "metal_trash_can_lid",
        "metal_trash_can_handle_left", "metal_trash_can_handle_right"]),
    "covered_car": ("covered_car_merged", [
        "covered_car", "covered_car_wheel_01", "covered_car_wheel_02",
        "covered_car_wheel_03", "covered_car_wheel_04"]),
    # The bench kit: two leg frames, the seat plate and the two arm rests make one bench 2 m long. The file shows
    # the kit exploded: the legs stand 20 cm too far out for the seat and the arm rests 10 cm above the legs
    # (113.1: both hung in the air until then). Here the seat lies on the ledges, the arm rests on the leg tops
    "modular_street_seating": ("modular_street_seating_merged", [
        ("legs_double", {"translation": [-0.2, 0.0, 0.0]}), ("legs_single", {"translation": [-2.12, 0.0, 0.0]}), "seat",
        ("arm_rest_01", {"translation": [-2.12, 0.45, 0.0]}), ("arm_rest_02", {"translation": [-0.2, 0.45, 0.0]})]),
    # The café set: the table and both folding chairs; the chairs are modelled around the table's pivot
    "outdoor_table_chair_set_01": ("outdoor_table_chair_set_01_merged", [
        "outdoor_table_chair_set_01_table", "outdoor_table_chair_set_01_chair_01",
        "outdoor_table_chair_set_01_chair_02"]),
    # 87.4: the manhole's cast-iron frame and its cover
    "water_manhole_cover": ("water_manhole_cover_merged", ["water_manhole_cover_frame", "water_manhole_cover"]),
    # 87.5: two of the kit's three assembled poles, one with a transformer and fuses, one with a plain cross arm
    "modular_electricity_poles": [("pole_transformer_merged", ["preset_01_*"]),
                                  ("pole_crossarm_merged", ["preset_02_*"])],
}

# model: yaw in degrees applied to the merged geometry. The car is modelled with its length along the file's
# Z axis; the bench, barrier and fence panel lie along X. One turn keeps every long piece across the road's
# X axis, so the scatter can line them all up with the road (WLRoad's bAlongRoad).
ROTATE = {"covered_car": 90.0}

COMPONENTS = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def read_accessor(gltf, blob, index):
    """The values of an accessor as tuples."""
    accessor = gltf["accessors"][index]
    view = gltf["bufferViews"][accessor["bufferView"]]
    code, size = COMPONENTS[accessor["componentType"]]
    width = WIDTHS[accessor["type"]]
    stride = view.get("byteStride", size * width)
    base = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    fmt = "<" + code * width
    return [struct.unpack_from(fmt, blob, base + i * stride) for i in range(accessor["count"])]


def node_matrix(node):
    """Translation, rotation and scale of a node as a 4x4 matrix (rows)."""
    tx, ty, tz = node.get("translation", (0.0, 0.0, 0.0))
    qx, qy, qz, qw = node.get("rotation", (0.0, 0.0, 0.0, 1.0))
    sx, sy, sz = node.get("scale", (1.0, 1.0, 1.0))
    xx, yy, zz = qx * qx, qy * qy, qz * qz
    xy, xz, yz, wx, wy, wz = qx * qy, qx * qz, qy * qz, qw * qx, qw * qy, qw * qz
    rot = ((1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy)),
           (2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx)),
           (2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)))
    scale = (sx, sy, sz)
    return tuple(tuple(rot[r][c] * scale[c] for c in range(3)) for r in range(3)), (tx, ty, tz)


def merge_model(folder, model, output, parts, reduce=None, extra=None):
    """Bakes the parts of one model into <folder>/<output>.gltf next to the textures. A part is a node name
    (kept where the file puts it) or a (node name, placement) pair: the placement's translation, rotation and
    scale replace the node's own, so one kit piece can stand many times (87.1, make_city_buildings.py).
    113.3: reduce(attributes, triangles) -> triangles thins out each piece once, the vertices it no longer names stay
    out. extra: {material: (attributes, indices)}, geometry of the caller's own on a material of the kit or, under a
    new name, on one without textures (setup_materials.py gives it its texture, so no copies are imported)."""
    with open(os.path.join(folder, model + ".gltf"), encoding="utf-8") as f:
        gltf = json.load(f)
    with open(os.path.join(folder, gltf["buffers"][0]["uri"]), "rb") as f:
        blob = f.read()
    nodes = {n.get("name"): n for n in gltf["nodes"] if "mesh" in n}
    # "prefix_*" stands for every node whose name starts with prefix_ (87.5, the pole kit's presets)
    expanded = []
    for p in parts:
        if isinstance(p, str) and p.endswith("*"):
            found = sorted(k for k in nodes if k.startswith(p[:-1]))
            expanded += found or [p]  # an empty match lands in `missing` below
        else:
            expanded.append(p)
    parts = expanded
    placed = [p if isinstance(p, tuple) else (p, None) for p in parts]
    missing = sorted({name for name, _ in placed if name not in nodes})
    if missing:
        raise SystemExit("%s: no such part: %s" % (model, ", ".join(missing)))

    # One group per material: the merged mesh keeps a primitive per material with its textures
    groups = {}
    cache = {}
    reduced = {}
    for part, placement in placed:
        node = nodes[part]
        basis, translation = node_matrix(placement if placement is not None else node)
        for primitive in gltf["meshes"][node["mesh"]]["primitives"]:
            group = groups.setdefault(primitive.get("material", -1), {"attributes": {}, "count": 0, "indices": []})
            base = group["count"]
            vertices = {}
            thin = None
            if reduce:
                key = primitive["indices"], primitive["attributes"]["POSITION"]
                if key not in reduced:
                    flat = [i[0] for i in read_accessor(gltf, blob, primitive["indices"])]
                    triangles = reduce({n: read_accessor(gltf, blob, a) for n, a in primitive["attributes"].items()},
                                       [flat[i:i + 3] for i in range(0, len(flat), 3)])
                    used = sorted({v for t in triangles for v in t})
                    new = {v: i for i, v in enumerate(used)}
                    reduced[key] = used, [new[v] for t in triangles for v in t]
                thin = reduced[key]
            for name, accessor in primitive["attributes"].items():
                if accessor not in cache:
                    cache[accessor] = read_accessor(gltf, blob, accessor)
                values = [cache[accessor][v] for v in thin[0]] if thin else cache[accessor]
                if name == "POSITION":
                    values = [tuple(basis[r][0] * v[0] + basis[r][1] * v[1] + basis[r][2] * v[2] + translation[r]
                                    for r in range(3)) for v in values]
                elif name in ("NORMAL", "TANGENT"):
                    values = [tuple(basis[r][0] * v[0] + basis[r][1] * v[1] + basis[r][2] * v[2] for r in range(3))
                              + tuple(v[3:]) for v in values]
                group["attributes"].setdefault(name, []).extend(values)
                vertices[name] = len(values)
            group["count"] += vertices["POSITION"]
            if thin:
                group["indices"].extend(base + i for i in thin[1])
                continue
            if primitive["indices"] not in cache:
                cache[primitive["indices"]] = read_accessor(gltf, blob, primitive["indices"])
            group["indices"].extend(base + i[0] for i in cache[primitive["indices"]])

    names = [m.get("name") for m in gltf.get("materials", [])]
    for name, (attributes, indices) in (extra or {}).items():
        if name not in names:
            names.append(name)
            gltf["materials"].append({"name": name, "doubleSided": True,
                                      "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.8}})
        group = groups.setdefault(names.index(name), {"attributes": {n: [] for n in attributes}, "count": 0, "indices": []})
        assert group["attributes"].keys() == attributes.keys(), (name, group["attributes"].keys())
        for n, values in attributes.items():
            group["attributes"][n].extend(values)
        group["indices"].extend(group["count"] + i for i in indices)
        group["count"] += len(attributes["POSITION"])

    # Turn the model to the lay-out the scatter expects (see ROTATE); glTF is Y-up, so the turn is about Y
    yaw = math.radians(ROTATE.get(model, 0.0))
    if yaw:
        c, s = math.cos(yaw), math.sin(yaw)
        spin = lambda v: (v[0] * c + v[2] * s, v[1], -v[0] * s + v[2] * c)  # noqa: E731
        for group in groups.values():
            for name in ("POSITION", "NORMAL", "TANGENT"):
                if name in group["attributes"]:
                    group["attributes"][name] = [spin(v[:3]) + tuple(v[3:]) for v in group["attributes"][name]]

    # Centre on the ground under the middle: the scatter places a mesh by its bounds, a pivot far off the
    # geometry would make the offsets of the layer lie about where the object stands
    positions = [v for group in groups.values() for v in group["attributes"]["POSITION"]]
    low = [min(p[i] for p in positions) for i in range(3)]
    high = [max(p[i] for p in positions) for i in range(3)]
    shift = (-(low[0] + high[0]) * 0.5, -low[1], -(low[2] + high[2]) * 0.5)
    for group in groups.values():
        group["attributes"]["POSITION"] = [tuple(v[i] + shift[i] for i in range(3)) for v in group["attributes"]["POSITION"]]

    out = {"asset": gltf["asset"], "scene": 0, "scenes": [{"nodes": [0]}],
           "nodes": [{"mesh": 0, "name": output}], "meshes": [{"name": output, "primitives": []}]}
    for key in ("extensionsUsed", "extensionsRequired", "materials", "textures", "images", "samplers"):
        if key in gltf:
            out[key] = gltf[key]
    data = bytearray()
    out["bufferViews"], out["accessors"] = [], []

    def store(values, target):
        """One buffer view and accessor for the values, packed."""
        accessor = {"bufferView": len(out["bufferViews"]), "componentType": 5126, "count": len(values), "type": ""}
        if values and isinstance(values[0], tuple):
            accessor["type"] = {2: "VEC2", 3: "VEC3", 4: "VEC4"}[len(values[0])]
            flat = [c for v in values for c in v]
            accessor["min"] = [min(v[i] for v in values) for i in range(len(values[0]))]
            accessor["max"] = [max(v[i] for v in values) for i in range(len(values[0]))]
        else:
            accessor["type"], accessor["componentType"], flat = "SCALAR", 5125, list(values)
        out["bufferViews"].append({"buffer": 0, "byteOffset": len(data), "byteLength": len(flat) * 4, "target": target})
        out["accessors"].append(accessor)
        data.extend(struct.pack("<" + "f" * len(flat), *flat) if accessor["componentType"] == 5126 else struct.pack("<" + "I" * len(flat), *flat))
        return len(out["accessors"]) - 1

    for material in sorted(groups):
        group = groups[material]
        primitive = {"attributes": {name: store(values, 34962) for name, values in group["attributes"].items()},
                     "indices": store(group["indices"], 34963)}
        if material >= 0:
            primitive["material"] = material
        out["meshes"][0]["primitives"].append(primitive)
    out["buffers"] = [{"byteLength": len(data), "uri": output + ".bin"}]
    with open(os.path.join(folder, output + ".gltf"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f)
    with open(os.path.join(folder, output + ".bin"), "wb") as f:
        f.write(data)
    return low, high


def selftest():
    """Two triangles in two parts: the merge must keep both, shifted to the ground under the middle."""
    with tempfile.TemporaryDirectory() as folder:
        vertices, indices = [], []
        for z in (0.0, 2.0):
            vertices += [(-1.0, 0.0, z), (1.0, 0.0, z), (0.0, 1.0, z)]
            indices += [len(indices), len(indices) + 1, len(indices) + 2]
        # One accessor per triangle, as Poly Haven writes one per part
        vertex_views = [{"buffer": 0, "byteOffset": i * 36, "byteLength": 36, "target": 34962} for i in range(2)]
        index_views = [{"buffer": 0, "byteOffset": 72 + i * 12, "byteLength": 12, "target": 34963} for i in range(2)]
        blob = struct.pack("<" + "f" * len(vertices) * 3, *[c for v in vertices for c in v])
        blob += struct.pack("<" + "I" * len(indices), *indices)
        gltf = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0, 1]}],
                "nodes": [{"name": "a", "mesh": 0, "translation": [5.0, 0.0, 0.0]},
                          {"name": "b", "mesh": 1, "translation": [5.0, 0.0, 0.0]}],
                "meshes": [{"name": "tri", "primitives": [{"attributes": {"POSITION": i}, "indices": 2 + i,
                                                           "material": 0}]} for i in range(2)],
                "materials": [{"name": "m"}], "buffers": [{"byteLength": len(blob), "uri": "tri.bin"}],
                "bufferViews": vertex_views + index_views,
                "accessors": [{"bufferView": i, "componentType": 5126, "count": 3, "type": "VEC3",
                               "min": [-1.0, 0.0, 0.0], "max": [1.0, 1.0, 0.0]} for i in range(2)]
                + [{"bufferView": 2 + i, "componentType": 5125, "count": 3, "type": "SCALAR"} for i in range(2)]}
        with open(os.path.join(folder, "tri.gltf"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(gltf, f)
        with open(os.path.join(folder, "tri.bin"), "wb") as f:
            f.write(blob)
        low, high = merge_model(folder, "tri", "tri_merged", ["a", "b"])
        with open(os.path.join(folder, "tri_merged.gltf"), encoding="utf-8") as f:
            merged = json.load(f)
        assert len(merged["meshes"][0]["primitives"]) == 1
        assert merged["meshes"][0]["primitives"][0]["attributes"].keys() == {"POSITION"}
        count = merged["accessors"][merged["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]["count"]
        assert count == 6, count
        # x from 4 to 6 and z 0 to 2 before, after the shift the middle stands on the ground at the origin
        assert abs(low[0] - 4.0) < 1e-4 and abs(high[0] - 6.0) < 1e-4, (low, high)
        low_x = merged["accessors"][0]["min"][0]
        low_z = merged["accessors"][0]["min"][2]
        assert abs(low_x + 1.0) < 1e-4 and abs(low_z + 1.0) < 1e-4, (low_x, low_z)
        # 87.1: a placed part drops the node's own transform (x 5 in the file). "a" (x -1..1 at z 0) turned a
        # quarter about y and moved 4 m along z lies across: x 0, z 3..5
        quarter = [0.0, math.sin(math.pi / 4), 0.0, math.cos(math.pi / 4)]
        low, high = merge_model(folder, "tri", "tri_placed", [("a", {"translation": [0.0, 0.0, 4.0], "rotation": quarter})])
        assert abs(low[0]) < 1e-4 and abs(high[0]) < 1e-4, (low, high)
        assert abs(low[2] - 3.0) < 1e-4 and abs(high[2] - 5.0) < 1e-4, (low, high)
        # 87.5: "prefix*" takes every node with that prefix, here both triangles
        merge_model(folder, "tri", "tri_all", ["*"])
        with open(os.path.join(folder, "tri_all.gltf"), encoding="utf-8") as f:
            assert json.load(f)["accessors"][0]["count"] == 6
        print("merge_gltf_parts selftest ok")


def main(argv):
    if "--selftest" in argv:
        selftest()
        return 0
    wanted = [a for a in argv if not a.startswith("-")]
    for model, entries in MERGES.items():
        if wanted and model not in wanted:
            continue
        folder = os.path.join(ROOT, model)
        if not os.path.exists(os.path.join(folder, model + ".gltf")):
            print("skip %s: not downloaded" % model)
            continue
        # A model gives one merged mesh, or a list of them (87.5)
        for output, parts in (entries if isinstance(entries, list) else [entries]):
            low, high = merge_model(folder, model, output, parts)
            print("%s -> %s (%.2f x %.2f x %.2f m)" % (model, output, high[0] - low[0], high[2] - low[2],
                                                       high[1] - low[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
