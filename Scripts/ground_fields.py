#!/usr/bin/env python3
"""121.2: the field pattern of the Villages for the ground material, the HLSL twin of Source/Wattlands/WLFields.h.

setup_materials.py takes FIELDS from here. The selftest runs a Python port of the same steps against the points in
Source/Wattlands/Tests/WLFieldsTest.cpp, which the automation test Wattlands.Fields checks in C++, and compares the
numbers written in the HLSL text with those of the header.

Self-test: python3 -I Scripts/ground_fields.py --selftest
"""
import math
import os
import re
import sys

# World in cm, Lawn the weight of the baked layer, Leaf from MPC_Season, Paddy the middle of the rice in cm (xy).
# Returns the share of soil (layer B); Green and Soil are factors on the colours of the layers A and B, Wet the share
# of standing water. ponytail: furrows and rows by colour only, no relief
FIELDS = """
float2 m = World.xy * 0.01;
float2 px = fwidth(m);
float fine = saturate(1.6 - max(px.x, px.y) * 8.0); // rows and furrows end before they get smaller than the pixels
int2 cell = int2(floor(m / 220.0));
uint h = uint(cell.x) * 374761393u + uint(cell.y) * 668265263u;
h = (h ^ (h >> 13)) * 1274126177u;
h = h ^ (h >> 16);
float a = float(h & 255u) / 255.0 * 3.14159265;
float2 l = m - (float2(cell) + 0.5) * 220.0;
float u = l.x * cos(a) + l.y * sin(a);
float v = l.y * cos(a) - l.x * sin(a);
float w = 34.0 + 24.0 * float((h >> 8) & 255u) / 255.0;
float len = 90.0 + 70.0 * float((h >> 16) & 255u) / 255.0;
float2 s = float2(u / w, v / len);
float2 plot = floor(s);
uint k = h + uint(int(plot.x)) * 374761393u + uint(int(plot.y)) * 668265263u;
k = (k ^ (k >> 13)) * 1274126177u;
k = (k ^ (k >> 16)) % 100u;
float2 e = (0.5 - abs(s - plot - 0.5)) * float2(w, len);
float edge = min(min(e.x, e.y), 110.0 - max(abs(l.x), abs(l.y)));
float inside = smoothstep(2.0, 2.4, edge) * (1.0 - Lawn);
bool ploughed = k >= 46u && k < 64u, young = k >= 64u && k < 82u, harvested = k >= 82u && k < 92u, maize = k >= 92u;
float cut = young ? saturate((Leaf - 0.5) * 4.0) : 0.0; // in autumn the young crop is harvested ground
float furrow = 1.0 + 0.12 * fine * cos(u * 6.2831853 / 0.75);
float row = lerp(0.55, saturate(1.1 - 1.1 * cos(u * 6.2831853 / 0.5)), fine);
float paddy = young ? step(distance(World.xy, Paddy.xy), 50000.0) * (1.0 - cut) : 0.0;
float3 stubble = float3(1.75, 1.65, 1.55);
Green = lerp(float3(1, 1, 1), float3(0.62, 0.80, 0.62), young ? inside : 0.0);
Soil = ploughed ? furrow.xxx : harvested ? stubble : lerp(float3(1, 1, 1), stubble, cut) * lerp(1.0, 0.55, paddy);
Wet = paddy * inside * row;
return inside * (ploughed || harvested ? 1.0 : maize ? 0.8 : young ? lerp(row, 1.0, cut) : 0.0);
"""

KINDS = ("Meadow", "Ploughed", "Young", "Harvested", "Maize")
MASK = 0xFFFFFFFF


def mix(h):
    h = ((h ^ (h >> 13)) * 1274126177) & MASK
    return h ^ (h >> 16)


def plot_at(x_m, y_m):
    """(kind, metres to the edge of the plot): the steps of FIELDS."""
    ix, iy = math.floor(x_m / 220.0), math.floor(y_m / 220.0)
    h = mix((ix * 374761393 + iy * 668265263) & MASK)
    a = (h & 255) / 255.0 * math.pi
    lx, ly = x_m - (ix + 0.5) * 220.0, y_m - (iy + 0.5) * 220.0
    u, v = lx * math.cos(a) + ly * math.sin(a), ly * math.cos(a) - lx * math.sin(a)
    w, length = 34.0 + 24.0 * ((h >> 8) & 255) / 255.0, 90.0 + 70.0 * ((h >> 16) & 255) / 255.0
    strip, part = math.floor(u / w), math.floor(v / length)
    k = mix((h + strip * 374761393 + part * 668265263) & MASK) % 100
    kind = 0 if k < 46 else 1 if k < 64 else 2 if k < 82 else 3 if k < 92 else 4
    edge = min((0.5 - abs(u / w - strip - 0.5)) * w, (0.5 - abs(v / length - part - 0.5)) * length,
               110.0 - max(abs(lx), abs(ly)))
    return kind, edge


def selftest():
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Source", "Wattlands")
    with open(os.path.join(source, "Tests", "WLFieldsTest.cpp"), encoding="utf-8") as f:
        rows = re.findall(r"\{ (-?[\d.]+)f, (-?[\d.]+)f, EKind::(\w+), ([\d.]+)f \}", f.read())
    assert len(rows) == 20, "20 points expected in WLFieldsTest.cpp, found %d" % len(rows)
    for x, y, kind, edge in rows:
        got, got_edge = plot_at(float(x), float(y))
        assert KINDS[got] == kind and abs(got_edge - float(edge)) < 0.05, (x, y, kind, edge, KINDS[got], got_edge)
    assert {r[2] for r in rows} == set(KINDS), "a kind is missing in the points"
    # the HLSL text cannot run here: its numbers have to be those of the header
    with open(os.path.join(source, "WLFields.h"), encoding="utf-8") as f:
        header = f.read()
    for number in ("374761393u", "668265263u", "1274126177u", "46u", "64u", "82u", "92u", "255u", "100u", ">> 13", ">> 16", ">> 8"):
        assert number in header and number in FIELDS, number
    for cpp, hlsl in (("34.f + 24.f", "34.0 + 24.0"), ("90.f + 70.f", "90.0 + 70.0"), ("EstateM = 220.f", "m / 220.0"),
                      ("BorderM = 2.f", "smoothstep(2.0,"), ("RowM = 0.5f", "6.2831853 / 0.5")):
        assert cpp in header and hlsl in FIELDS, (cpp, hlsl)
    print("ground_fields selftest OK (%d points)" % len(rows))


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        selftest()
    else:
        for i in range(400):  # candidates for the table of the test
            x, y = (i * 137.31) % 4000 - 2000, (i * 291.7) % 4400 - 2200
            kind, edge = plot_at(x, y)
            print("\t\t{ %.1ff, %.1ff, EKind::%s, %.2ff }," % (round(x, 1), round(y, 1), KINDS[kind], plot_at(round(x, 1), round(y, 1))[1]))
