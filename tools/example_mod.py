"""Makes the files of the example mod, examples/mods/colossus: a giant of our own with bones, animations and crystals
that glow, a crate with a picture, and the sounds of its steps and its voice. Needs numpy.

    python tools/example_mod.py
"""
import json
import math
import struct
import zlib
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parent.parent / "examples/mods/colossus"

# bone: parent, where it begins (metres, y up, the front towards +z)
BONES = {
    "hips": (None, (0, 13.0, 0)), "spine": ("hips", (0, 15.5, 0.3)), "chest": ("spine", (0, 19.5, 0.8)),
    "neck": ("chest", (0, 23.0, 1.6)), "head": ("neck", (0, 25.6, 2.9)), "jaw": ("head", (0, 25.0, 3.6)),
    "tail1": ("hips", (0, 12.2, -2.4)), "tail2": ("tail1", (0, 9.6, -6.2)), "tail3": ("tail2", (0, 7.2, -10.4)),
    "tail4": ("tail3", (0, 6.0, -14.6)),
}
for side, x in (("l", 1), ("r", -1)):
    BONES |= {
        f"arm_{side}": ("chest", (3.5 * x, 21.3, 1.0)), f"fore_{side}": (f"arm_{side}", (5.5 * x, 17.2, 1.2)),
        f"hand_{side}": (f"fore_{side}", (5.9 * x, 13.2, 3.4)), f"leg_{side}": ("hips", (2.1 * x, 12.4, 0)),
        f"shin_{side}": (f"leg_{side}", (2.7 * x, 7.0, 1.5)), f"foot_{side}": (f"shin_{side}", (2.7 * x, 1.6, -0.6)),
    }
NAMES = list(BONES)
AT = {n: np.array(b[1], float) for n, b in BONES.items()}

# flesh: the bone that carries it, from, to, how thick at each
FLESH = [
    ("hips", (0, 13, 0), (0, 15, 0), 2.9, 2.8), ("spine", (0, 15, 0.2), (0, 18.5, 0.6), 2.8, 3.1),
    ("chest", (0, 19, 0.7), (0, 21.5, 0.9), 3.3, 2.5), ("chest", (-2.8, 21.4, 0.9), (2.8, 21.4, 0.9), 1.7, 1.7),
    ("neck", (0, 22.6, 1.3), (0, 25.2, 2.5), 2.0, 1.5), ("head", (0, 26.1, 2.6), (0, 26.3, 3.8), 1.55, 1.3),
    ("head", (-0.55, 25.9, 4.4), (-0.4, 25.75, 7.0), 0.85, 0.6), ("head", (0.55, 25.9, 4.4), (0.4, 25.75, 7.0), 0.85, 0.6),
    ("head", (-1.0, 27.05, 3.5), (-0.55, 26.7, 5.1), 0.5, 0.3), ("head", (1.0, 27.05, 3.5), (0.55, 26.7, 5.1), 0.5, 0.3),
    ("jaw", (-0.5, 24.6, 3.3), (-0.3, 24.15, 6.4), 0.75, 0.45), ("jaw", (0.5, 24.6, 3.3), (0.3, 24.15, 6.4), 0.75, 0.45),
    ("tail1", (0, 12.4, -1.5), (0, 9.6, -6.2), 2.5, 1.9), ("tail2", (0, 9.6, -6.2), (0, 7.2, -10.4), 1.9, 1.35),
    ("tail3", (0, 7.2, -10.4), (0, 6.0, -14.6), 1.35, 0.85), ("tail4", (0, 6.0, -14.6), (0, 6.3, -19), 0.85, 0.2),
]
for side, x in (("l", 1), ("r", -1)):
    FLESH += [
        (f"arm_{side}", (3.5 * x, 21.3, 1.0), (5.5 * x, 17.2, 1.2), 1.55, 1.15),
        (f"fore_{side}", (5.5 * x, 17.2, 1.2), (5.9 * x, 13.2, 3.4), 1.3, 0.95),
        (f"hand_{side}", (5.9 * x, 13.0, 3.5), (5.9 * x, 12.0, 4.2), 1.05, 0.8),
        (f"leg_{side}", (2.1 * x, 12.4, 0), (2.7 * x, 7.0, 1.5), 2.3, 1.55),
        (f"shin_{side}", (2.7 * x, 7.0, 1.5), (2.7 * x, 1.6, -0.6), 1.5, 1.05),
        (f"foot_{side}", (2.7 * x, 1.0, -0.8), (2.8 * x, 0.8, 2.6), 1.15, 0.85),
    ]
    for toe in (-0.9, 0, 0.9):
        FLESH.append((f"foot_{side}", (2.8 * x + toe * 0.7, 0.7, 2.2), (2.8 * x + toe * 1.3, 0.45, 4.1), 0.6, 0.35))
        FLESH.append((f"hand_{side}", (5.9 * x + toe * 0.6, 12.0, 4.2), (5.9 * x + toe * 0.9, 10.5, 4.9), 0.45, 0.2))


def parts_of(points):
    """How far each point is from each piece of flesh."""
    out = []
    for _, a, b, ra, rb in FLESH:
        a, b = np.array(a, float), np.array(b, float)
        t = np.clip(((points - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
        out.append(np.linalg.norm(points - a - t[:, None] * (b - a), axis=1) - (ra + (rb - ra) * t))
    return np.stack(out, 1)


def solid(points):
    k = 0.28  # how softly the pieces run into one another
    d = parts_of(points)
    low = d.min(1)
    d = low - k * np.log(np.exp(-(d - low[:, None]) / k).sum(1))
    d += 0.10 * np.sin(points[:, 1] * 3.1) * np.sin(points[:, 2] * 2.7 + points[:, 0] * 2.3)  # knotty skin
    return np.maximum(d, -points[:, 1])  # flat soles


def surface(step):
    """The surface as a mesh: a corner in each cell that it goes through, a square across each edge that it cuts."""
    low, high = np.array([-9, -0.6, -21]), np.array([9, 29.5, 8])
    size = np.ceil((high - low) / step).astype(int) + 1
    axes = [low[i] + np.arange(size[i]) * step for i in range(3)]
    grid = np.stack(np.meshgrid(*axes, indexing="ij"), -1).reshape(-1, 3)
    value = np.concatenate([solid(part) for part in np.array_split(grid, 40)]).reshape(size)
    inside = value < 0
    total, count = np.zeros((*(size - 1), 3)), np.zeros(size - 1)
    for axis in range(3):
        one = np.roll(np.eye(3, dtype=int), 0, 0)[axis]
        a = value[tuple(slice(0, size[i] - one[i]) for i in range(3))]
        b = value[tuple(slice(one[i], size[i]) for i in range(3))]
        cut = np.argwhere((a < 0) != (b < 0))
        t = (a / np.where(a == b, 1, a - b))[tuple(cut.T)]
        at = low + (cut + t[:, None] * one) * step
        others = [i for i in range(3) if i != axis]
        for u in (0, 1):
            for v in (0, 1):
                cell = cut.copy()
                cell[:, others[0]] -= u
                cell[:, others[1]] -= v
                ok = ((cell >= 0) & (cell < size - 1)).all(1)
                np.add.at(total, tuple(cell[ok].T), at[ok])
                np.add.at(count, tuple(cell[ok].T), 1)
    used = count > 0
    number = np.full(size - 1, -1)
    number[used] = np.arange(used.sum())
    corners = total[used] / count[used][:, None]
    faces = []
    for axis in range(3):
        one = np.eye(3, dtype=int)[axis]
        a = inside[tuple(slice(0, size[i] - one[i]) for i in range(3))]
        b = inside[tuple(slice(one[i], size[i]) for i in range(3))]
        u, v = np.eye(3, dtype=int)[(axis + 1) % 3], np.eye(3, dtype=int)[(axis + 2) % 3]
        for first in (True, False):
            at = np.argwhere(a & ~b if first else ~a & b)
            at = at[((at - u - v) >= 0).all(1) & (at < size - 1).all(1)]
            four = [number[tuple((at - u * i - v * j).T)] for i, j in ((0, 0), (1, 0), (1, 1), (0, 1))]
            if not first:
                four.reverse()
            faces += [np.stack([four[0], four[1], four[2]], 1), np.stack([four[0], four[2], four[3]], 1)]
    return corners, np.concatenate(faces)


def normals_of(points):
    e, out = 0.05, np.zeros_like(points)
    for i in range(3):
        off = np.zeros(3)
        off[i] = e
        out[:, i] = solid(points + off) - solid(points - off)
    return out / np.linalg.norm(out, axis=1)[:, None]


def crystals():
    """Shards along the back, each of one bone."""
    places, faces, bones = [], [], []
    rows = [("neck", 24.0, 0.3, 1.5), ("chest", 21.8, -1.4, 2.6), ("chest", 19.4, -2.4, 3.3), ("spine", 16.9, -2.5, 3.0),
            ("hips", 14.4, -2.7, 2.4), ("tail1", 11.6, -4.9, 2.1), ("tail2", 9.9, -8.0, 1.7), ("tail3", 7.8, -12.2, 1.2)]
    for bone, y, z, tall in rows:
        for x in (-1, 1) if tall > 1.3 else (0,):
            root = np.array([x * tall * 0.28, y, z])
            way = np.array([x * 0.35, 0.75, -0.75])
            way /= np.linalg.norm(way)
            side = np.cross(way, [0, 1, 0.3])
            side /= np.linalg.norm(side)
            over = np.cross(side, way)
            ring = [root + way * tall * 0.35 + (side * math.cos(a) * 0.5 + over * math.sin(a)) * tall * 0.34
                    for a in np.arange(5) * 2 * math.pi / 5]
            tip, foot = root + way * tall * 1.35, root - way * tall * 0.3
            for i in range(5):
                a, b = ring[i], ring[(i + 1) % 5]
                for three in ((a, b, tip), (b, a, foot)):
                    n = np.cross(three[1] - three[0], three[2] - three[0])
                    if n @ (sum(three) / 3 - root - way * tall * 0.35) < 0:
                        three = (three[1], three[0], three[2])
                    faces.append([len(places) + k for k in range(3)])
                    places += three
                    bones += [bone] * 3
    for x in (-1, 1):  # horns, in three lengths that bend forwards
        path = [np.array(p, float) for p in ((0.95, 27.0, 2.4), (2.5, 28.2, 1.9), (3.5, 29.9, 2.9), (3.4, 31.4, 4.6))]
        thick = [0.62, 0.5, 0.33, 0.02]
        rings = []
        for p, wide in zip(path, thick):
            p = p * [x, 1, 1]
            rings.append([p + wide * np.array([0, math.sin(a), math.cos(a)]) + wide * np.array([math.cos(a) * 0.5, 0, 0])
                          for a in np.arange(6) * math.pi / 3])
        for j in range(3):
            middle = (path[j] + path[j + 1]) / 2 * [x, 1, 1]
            for i in range(6):
                a, b, c, e = rings[j][i], rings[j][(i + 1) % 6], rings[j + 1][(i + 1) % 6], rings[j + 1][i]
                for three in ([a, b, c], [a, c, e]):
                    if np.cross(three[1] - three[0], three[2] - three[0]) @ (sum(three) / 3 - middle) < 0:
                        three[1], three[2] = three[2], three[1]
                    faces.append([len(places) + k for k in range(3)])
                    places += three
                    bones += ["head"] * 3
    for x in (-1, 1):  # eyes
        middle = np.array([0, 26.5, 4.3])
        while solid(middle[None])[0] < -0.02:  # out to the skin
            middle = middle + np.array([x * 0.02, 0, 0])
        for a, b in ((0, 1), (1, 2), (2, 3), (3, 0)):
            ring = [middle + np.array([x * 0.05, 0.34 * math.sin(t), 0.6 * math.cos(t)]) for t in np.arange(4) * math.pi / 2]
            three = [middle + np.array([x * 0.2, 0, 0.1]), ring[a], ring[b]]
            if np.cross(three[1] - three[0], three[2] - three[0])[0] * x < 0:
                three[1], three[2] = three[2], three[1]
            faces.append([len(places) + k for k in range(3)])
            places += three
            bones += ["head"] * 3
    places = np.array(places)
    n = np.zeros_like(places)
    for f in faces:
        v = np.cross(places[f[1]] - places[f[0]], places[f[2]] - places[f[0]])
        n[f] = v / max(np.linalg.norm(v), 1e-9)
    return places, np.array(faces), n, bones


def turn(x=0.0, y=0.0, z=0.0):
    """Degrees about each axis, as x, y, z, w."""
    a, b, c = (math.radians(d) / 2 for d in (x, y, z))
    qx, qy, qz = ((math.sin(a), 0, 0, math.cos(a)), (0, math.sin(b), 0, math.cos(b)), (0, 0, math.sin(c), math.cos(c)))

    def times(p, q):
        return (p[3] * q[0] + p[0] * q[3] + p[1] * q[2] - p[2] * q[1], p[3] * q[1] - p[0] * q[2] + p[1] * q[3] + p[2] * q[0],
                p[3] * q[2] + p[0] * q[1] - p[1] * q[0] + p[2] * q[3], p[3] * q[3] - p[0] * q[0] - p[1] * q[1] - p[2] * q[2])

    return times(qy, times(qx, qz))


def walk(t):
    """One stride, t from 0 to 1."""
    w, out = 2 * math.pi * t, {}
    for side, s in (("l", 0.0), ("r", math.pi)):
        swing = math.sin(w + s)
        lift = max(0.0, math.cos(w + s))
        out[f"leg_{side}"] = turn(-24 * swing - 10 * lift)
        out[f"shin_{side}"] = turn(8 + 34 * lift)
        out[f"foot_{side}"] = turn(-4 + 14 * swing - 12 * lift)
        out[f"arm_{side}"] = turn(20 * swing, 0, 6 if side == "l" else -6)
        out[f"fore_{side}"] = turn(-14 - 10 * max(0.0, swing))
    out["hips"] = turn(3, 5 * math.sin(w), 3.5 * math.cos(w))
    out["spine"] = turn(3, -5 * math.sin(w), -3 * math.cos(w))
    out["chest"] = turn(0, -4 * math.sin(w), 0)
    out["head"] = turn(-4 + 2 * math.cos(2 * w), 3 * math.sin(w), 0)
    for i in range(4):
        out[f"tail{i + 1}"] = turn(0, 9 * math.sin(w - 0.8 * (i + 1)), 0)
    return out, (0, -0.5 + 0.45 * math.cos(2 * w + 0.6), 0)


def idle(t):
    w, out = 2 * math.pi * t, {}
    breath = math.sin(w)
    out["spine"], out["chest"] = turn(1.5 * breath), turn(-2.5 * breath)
    out["head"] = turn(2 * breath, 14 * math.sin(w), 0)
    for side, x in (("l", 1), ("r", -1)):
        out[f"arm_{side}"] = turn(2 * breath, 0, (4 + 2 * breath) * x)
        out[f"fore_{side}"] = turn(-12 - 3 * breath)
    for i in range(4):
        out[f"tail{i + 1}"] = turn(0, 12 * math.sin(w - 0.7 * i), 0)
    return out, (0, 0.12 * breath, 0)


def roar(t):
    up = math.sin(math.pi * min(t * 1.35, 1.0)) ** 0.6 if t < 0.74 else 0.0
    shake = up * math.sin(t * 60)
    out = {"spine": turn(-9 * up), "chest": turn(-13 * up), "neck": turn(-10 * up), "head": turn(-16 * up, 2.5 * shake),
           "jaw": turn(34 * up + 2 * shake)}
    for side, x in (("l", 1), ("r", -1)):
        out[f"arm_{side}"] = turn(18 * up, 0, 34 * up * x)
        out[f"fore_{side}"] = turn(-12 - 42 * up)
    for i in range(4):
        out[f"tail{i + 1}"] = turn(7 * up, 8 * math.sin(t * 9 - i), 0)
    return out, (0, 0, 0)


class Glb:
    def __init__(self):
        self.bytes, self.views, self.accessors = b"", [], []

    def view(self, data, target=None):
        self.bytes += b"\0" * (-len(self.bytes) % 4)
        self.views.append({"buffer": 0, "byteOffset": len(self.bytes), "byteLength": len(data)} | ({"target": target} if target else {}))
        self.bytes += data
        return len(self.views) - 1

    def add(self, array, kind, normalized=False, target=None):
        kinds = {"f": 5126, "I": 5125, "B": 5121, "H": 5123}
        array = np.ascontiguousarray(array)
        out = {"bufferView": self.view(array.tobytes(), target), "componentType": kinds[{"L": "I"}.get(array.dtype.char, array.dtype.char)], "count": len(array),
               "type": kind}
        if normalized:
            out["normalized"] = True
        if kind == "VEC3" or kind == "SCALAR":
            flat = array.reshape(len(array), -1)
            out |= {"min": [float(v) for v in flat.min(0)], "max": [float(v) for v in flat.max(0)]}
        self.accessors.append(out)
        return len(self.accessors) - 1

    def write(self, path, document):
        document |= {"asset": {"version": "2.0", "generator": "tools/example_mod.py"}, "bufferViews": self.views,
                     "accessors": self.accessors, "buffers": [{"byteLength": len(self.bytes)}]}
        text = json.dumps(document, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        data = self.bytes + b"\0" * (-len(self.bytes) % 4)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(data)) + struct.pack("<I4s", len(text), b"JSON") +
                         text + struct.pack("<I4s", len(data), b"BIN\0") + data)


def colossus():
    glb = Glb()
    corners, faces = surface(0.3)
    normals = normals_of(corners)
    near = parts_of(corners)
    weight = np.zeros((len(corners), len(NAMES)))
    share = np.exp(-(near - near.min(1)[:, None]) / 0.35)
    for i, piece in enumerate(FLESH):
        weight[:, NAMES.index(piece[0])] += share[:, i]
    order = np.argsort(-weight, 1)[:, :4]
    four = np.take_along_axis(weight, order, 1)
    four = np.round(four / four.sum(1)[:, None] * 255).astype(int)
    four[:, 0] += 255 - four.sum(1)
    back = np.clip(normals[:, 1] * 0.45 - normals[:, 2] * 0.6 + 0.35, 0, 1)[:, None]
    spots = (0.5 + 0.5 * np.sin(corners[:, 0] * 1.9 + np.sin(corners[:, 1] * 1.3) * 2) * np.sin(corners[:, 1] * 1.6 + corners[:, 2] * 1.1))[:, None]
    colour = np.array([0.17, 0.125, 0.075]) * (1 - back) + np.array([0.018, 0.035, 0.040]) * back  # as light
    colour = np.clip(colour * (0.72 + 0.5 * spots), 0, 1)
    colour = np.concatenate([np.round(colour * 255), np.full((len(colour), 1), 255)], 1).astype(np.uint8)
    # the winding by what the surface faces
    a, b, c = (corners[faces[:, i]] for i in range(3))
    wrong = (np.cross(b - a, c - a) * normals[faces[:, 0]]).sum(1) < 0
    faces[wrong] = faces[wrong][:, ::-1]
    body = {"attributes": {"POSITION": glb.add(corners.astype("f"), "VEC3", target=34962),
                           "NORMAL": glb.add(normals.astype("f"), "VEC3", target=34962),
                           "COLOR_0": glb.add(colour, "VEC4", True, 34962),
                           "JOINTS_0": glb.add(order.astype(np.uint8), "VEC4", target=34962),
                           "WEIGHTS_0": glb.add(four.astype(np.uint8), "VEC4", True, 34962)},
            "indices": glb.add(faces.astype(np.uint32).reshape(-1), "SCALAR", target=34963), "material": 0}
    places, shards, flat, bones = crystals()
    only = np.zeros((len(places), 4), np.uint8)
    only[:, 0] = [NAMES.index(b) for b in bones]
    whole = np.zeros((len(places), 4), np.uint8)
    whole[:, 0] = 255
    glow = {"attributes": {"POSITION": glb.add(places.astype("f"), "VEC3", target=34962),
                           "NORMAL": glb.add(flat.astype("f"), "VEC3", target=34962),
                           "JOINTS_0": glb.add(only, "VEC4", target=34962),
                           "WEIGHTS_0": glb.add(whole, "VEC4", True, 34962)},
            "indices": glb.add(shards.astype(np.uint32).reshape(-1), "SCALAR", target=34963), "material": 1}
    nodes = [{"name": n, "translation": [float(v) for v in AT[n] - (AT[BONES[n][0]] if BONES[n][0] else 0)],
              "children": [NAMES.index(c) for c in NAMES if BONES[c][0] == n]} for n in NAMES]
    for node in nodes:
        if not node["children"]:
            del node["children"]
    nodes += [{"name": "colossus", "mesh": 0, "skin": 0}]
    bind = np.zeros((len(NAMES), 16), "f")
    for i, n in enumerate(NAMES):
        bind[i] = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *-AT[n], 1]
    animations = []
    for name, pose, seconds, frames in (("walk", walk, 2.4, 24), ("idle", idle, 5.0, 20), ("roar", roar, 3.0, 60)):
        times = np.linspace(0, seconds, frames + 1).astype("f")
        poses = [pose(i / frames) for i in range(frames + 1)]
        at = glb.add(times, "SCALAR")
        samplers, channels = [], []
        for bone in poses[0][0]:
            samplers.append({"input": at, "output": glb.add(np.array([p[0][bone] for p in poses], "f"), "VEC4")})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": NAMES.index(bone), "path": "rotation"}})
        samplers.append({"input": at, "output": glb.add(np.array([np.array(p[1]) + AT["hips"] for p in poses], "f"), "VEC3")})
        channels.append({"sampler": len(samplers) - 1, "target": {"node": 0, "path": "translation"}})
        animations.append({"name": name, "samplers": samplers, "channels": channels})
    glb.write(OUT / "models/colossus.glb", {
        "scene": 0, "scenes": [{"nodes": [0, len(nodes) - 1]}], "nodes": nodes, "meshes": [{"primitives": [body, glow]}],
        "skins": [{"joints": list(range(len(NAMES))), "inverseBindMatrices": glb.add(bind, "MAT4")}],
        "materials": [{"name": "skin", "pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.8}},
                      {"name": "crystal", "pbrMetallicRoughness": {"baseColorFactor": [0.02, 0.25, 0.3, 1], "metallicFactor": 0},
                       "emissiveFactor": [0.1, 0.85, 1.0]}],
        "animations": animations})
    print(f"colossus: {len(corners)} corners, {len(faces)} triangles")


def png(pixels):
    h, w = pixels.shape[:2]

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = b"".join(b"\0" + pixels[y].tobytes() for y in range(h))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + \
        chunk(b"IEND", b"")


def crate():
    """Planks with a frame and a sign, two metres on a side."""
    glb, n = Glb(), 256
    y, x = np.mgrid[0:n, 0:n]
    grain = 0.06 * np.sin(y * 0.9 + 3 * np.sin(x * 0.03 + y // 43)) + 0.05 * np.sin((y // 43) * 7.3)
    shade = 0.62 + grain - 0.35 * (y % 43 < 3)
    frame = (np.minimum(np.minimum(x, y), np.minimum(n - 1 - x, n - 1 - y)) < 26) | (abs(x - y) < 15)
    shade = np.where(frame, 0.5 + 0.05 * np.sin(x * 0.4 + y * 0.35), shade)
    picture = np.stack([shade, shade * 0.72, shade * 0.42], -1)
    sign = ((x - 190) ** 2 + (y - 66) ** 2) < 30 ** 2
    picture[sign] = (0.98, 0.64, 0.13)
    picture = (np.clip(picture, 0, 1) * 255).astype(np.uint8)
    places, normals, uvs, faces = [], [], [], []
    for axis in range(3):
        for s in (-1, 1):
            normal, u, v = np.eye(3)[axis] * s, np.eye(3)[(axis + 1) % 3], np.eye(3)[(axis + 2) % 3]
            if axis == 0:
                u, v = v, u
            first = len(places)
            for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                places.append(normal + u * a + v * b + np.array([0, 1, 0]))
                normals.append(normal)
                uvs.append((0.5 + a / 2, 0.5 - b / 2))
            order = (0, 1, 2, 0, 2, 3) if np.cross(u, v) @ normal > 0 else (0, 2, 1, 0, 3, 2)
            faces += [first + i for i in order]
    mesh = {"attributes": {"POSITION": glb.add(np.array(places, "f"), "VEC3", target=34962),
                           "NORMAL": glb.add(np.array(normals, "f"), "VEC3", target=34962),
                           "TEXCOORD_0": glb.add(np.array(uvs, "f"), "VEC2", target=34962)},
            "indices": glb.add(np.array(faces, np.uint32), "SCALAR", target=34963), "material": 0}
    image = {"bufferView": glb.view(png(picture)), "mimeType": "image/png"}
    glb.write(OUT / "models/crate.glb", {
        "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": "crate", "mesh": 0}], "meshes": [{"primitives": [mesh]}],
        "materials": [{"name": "planks", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0}}],
        "textures": [{"source": 0}], "images": [image]})


RATE = 22050


# a way up of amber and dark bars, to be solid as it is drawn
def ramp(wide=4.5, long=11.0, high=2.0, steps=22):
    places, normals, colours, faces = [], [], [], []

    def quad(corners, colour):
        a, b, c = (np.array(v, float) for v in corners[:3])
        n = np.cross(b - a, c - a)
        faces.extend(len(places) + i for i in (0, 1, 2, 0, 2, 3))
        places.extend(corners)
        normals.extend([n / np.linalg.norm(n)] * 4)
        colours.extend([(*(round(255 * (c / 255) ** 2.2) for c in colour), 255)] * 4)  # light, as glTF wants it

    # flat where it begins, so that no wheel finds an edge, and straight at its end
    rise = [high * (t * t * (2 - t)) for t in np.linspace(0, 1, steps + 1)]
    z, w = np.linspace(0, long, steps + 1), wide / 2
    for i in range(steps):
        (y0, y1), (z0, z1) = rise[i:i + 2], z[i:i + 2]
        quad([(-w, y0, z0), (-w, y1, z1), (w, y1, z1), (w, y0, z0)], (235, 150, 20) if i // 2 % 2 else (38, 38, 42))
        quad([(w, -1, z0), (w, y0, z0), (w, y1, z1), (w, -1, z1)], (70, 72, 78))
        quad([(-w, -1, z1), (-w, y1, z1), (-w, y0, z0), (-w, -1, z0)], (70, 72, 78))
    quad([(-w, -1, long), (w, -1, long), (w, high, long), (-w, high, long)], (70, 72, 78))
    glb = Glb()
    mesh = {"attributes": {"POSITION": glb.add(np.array(places, "f"), "VEC3", target=34962),
                           "NORMAL": glb.add(np.array(normals, "f"), "VEC3", target=34962),
                           "COLOR_0": glb.add(np.array(colours, np.uint8), "VEC4", True, 34962)},
            "indices": glb.add(np.array(faces, np.uint32), "SCALAR", target=34963), "material": 0}
    glb.write(OUT / "models/ramp.glb", {
        "scenes": [{"nodes": [0]}], "nodes": [{"name": "ramp", "mesh": 0}], "meshes": [{"primitives": [mesh]}],
        "materials": [{"name": "paint", "pbrMetallicRoughness": {"roughnessFactor": 0.6, "metallicFactor": 0}}]})


def wav(name, sound):
    sound = np.tanh(sound / np.abs(sound).max() * 1.6)
    data = (sound / np.abs(sound).max() * 30000).astype("<i2").tobytes()
    path = OUT / "sounds" / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16, 1, 1, RATE, RATE * 2, 2, 16,
                                 b"data", len(data)) + data)


def dull(noise, hertz):
    """What a low-pass filter leaves, by the spectrum."""
    f = np.fft.rfft(noise)
    f /= 1 + (np.fft.rfftfreq(len(noise), 1 / RATE) / hertz) ** 2
    return np.fft.irfft(f, len(noise))


def sounds():
    rng = np.random.default_rng(3)
    t = np.arange(int(RATE * 1.1)) / RATE
    thud = np.sin(2 * math.pi * (34 * t + 46 * (1 - np.exp(-t * 14)) / 14)) * np.exp(-t * 5.5)
    rubble = dull(rng.standard_normal(len(t)), 260)
    wav("step.wav", thud + rubble / np.abs(rubble).max() * np.exp(-t * 7) * 0.7)
    t = np.arange(int(RATE * 2.9)) / RATE
    swell = np.clip(t / 0.25, 0, 1) * np.clip((2.9 - t) / 1.1, 0, 1)
    pitch = 62 + 58 * np.sin(math.pi * np.clip(t / 2.5, 0, 1)) ** 1.5 + 4 * np.sin(2 * math.pi * 23 * t)
    phase = 2 * math.pi * np.cumsum(pitch) / RATE
    voice = sum(np.sin(phase * k + 0.8 * np.sin(phase * 0.5)) / k ** 0.8 for k in range(1, 15))
    breath = dull(rng.standard_normal(len(t)), 900)
    wav("roar.wav", (voice * (0.75 + 0.25 * np.sin(2 * math.pi * 31 * t)) + breath / np.abs(breath).max() * 2.5) * swell)


if __name__ == "__main__":
    colossus()
    crate()
    ramp()
    sounds()
