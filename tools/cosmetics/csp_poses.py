#!/usr/bin/env python3
"""Cosmetics: the poses of the vanilla character select portraits, for portraits drawn from a skin's own model
(docs/cosmetics-2026-12-22.md, "Portraits posed from the model"), written to
src/port/runtime/cosmetics/portrait_poses.inc.

The poses are AeonSSB's Melee CSProject's (https://github.com/AeonSSB/Melee-CSProject): every vanilla portrait rebuilt
in Blender on the game's own models, one scene a fighter in "Scenes, Models, and Textures/<fighter>/Melee pose". Its
armatures keep the game's joints by number (JOBJ_0, JOBJ_1...) as the game's models are bound, so a pose is, for every
joint, where the scene has it; the scene's CSP_SD camera is the portrait's, its lamps the portrait's light, and another
armature of the game's joints is what the fighter holds (Fox's blaster).

  python tools/cosmetics/csp_poses.py <folder of the project (or of its Melee pose .blend files)>

The scenes are read as files, without Blender and with nothing run from them. The project carries no license. Its
poses are published with this repository as numbers, credited to it in NOTICE (the user's decision, 2026-12-26); none of
its scenes, models or pictures is.

SPDX-License-Identifier: GPL-2.0-or-later
"""
import math
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "..", "src", "port", "runtime", "cosmetics", "portrait_poses.inc"))
# The fighter (as cosmetics numbers them; 26 Nana), the scene's file, its armature. Not Mr. Game & Watch (3): the game
# draws him flat, in a colour that is a value of his file, and his portrait follows that already. Not Sheik (19): the disc
# has no portrait of hers to pose like, and hers is made by runtime/cosmetics/sheik_portrait.*.
SCENES = [(0, "Captain_Falcon_Standard", "Armature"), (1, "Donkey_Kong_Standard", "Armature"), (2, "Fox_Standard", "Armature"),
          (4, "Kirby_Standard", "Armature"), (5, "Bowser_Standard", "Armature"),
          (6, "Link_Standard", "Armature"), (7, "Luigi_Standard", "Armature"), (8, "Mario_Standard", "Armature"), (9, "Marth_Standard", "Armature"),
          (10, "Mewtwo_Standard", "Armature"), (11, "Ness_Standard", "Armature"), (12, "Peach_Standard", "Armature"), (13, "Pikachu_Standard", "Armature"),
          (14, "Ice_Climbers_Standard", "ArmatureP"), (26, "Ice_Climbers_Standard", "ArmatureN"), (15, "Jigglypuff_Standard", "Armature"),
          (16, "Samus_Standard", "Armature"), (17, "Yoshi_Standard", "Armature"), (18, "Zelda_Standard", "Zelda"),
          (20, "Falco_Standard", "Armature"), (21, "Young_Link_Standard", "Armature"), (22, "Dr._Mario_Standard", "Armature"), (23, "Roy_Standard", "Armature"),
          (24, "Pichu_Standard", "Armature"), (25, "Ganondorf_Standard", "Armature")]




class Blend:
    def __init__(self, path):
        d = self.d = open(path, "rb").read()
        if d[:7] != b"BLENDER":
            raise ValueError("not a .blend (or packed): " + path)
        self.ptr = 8 if d[7:8] == b"-" else 4
        self.e = "<" if d[8:9] == b"v" else ">"
        self.version = int(d[9:12])
        self.blocks = []                # (code, size, old, sdna, count, at)
        at = 12
        head = 16 + self.ptr
        while at + head <= len(d):
            code = d[at:at + 4].rstrip(b"\0")
            size, = struct.unpack_from(self.e + "i", d, at + 4)
            old, = struct.unpack_from(self.e + ("Q" if self.ptr == 8 else "I"), d, at + 8)
            sdna, count = struct.unpack_from(self.e + "ii", d, at + 8 + self.ptr)
            self.blocks.append((code, size, old, sdna, count, at + head))
            at += head + size
            if code == b"ENDB":
                break
        self.by_old = {b[2]: b for b in self.blocks}
        self._dna()

    def _dna(self):
        b = next(b for b in self.blocks if b[0] == b"DNA1")
        d, at = self.d, b[5]
        start = at
        assert d[at:at + 8] == b"SDNANAME"
        n, = struct.unpack_from(self.e + "i", d, at + 8)
        at += 12
        names = []
        for _ in range(n):
            end = d.index(b"\0", at)
            names.append(d[at:end].decode())
            at = end + 1
        at = start + ((at - start + 3) & ~3)
        assert d[at:at + 4] == b"TYPE"
        n, = struct.unpack_from(self.e + "i", d, at + 4)
        at += 8
        types = []
        for _ in range(n):
            end = d.index(b"\0", at)
            types.append(d[at:end].decode())
            at = end + 1
        at = start + ((at - start + 3) & ~3)
        assert d[at:at + 4] == b"TLEN"
        at += 4
        sizes = list(struct.unpack_from(self.e + "%dh" % len(types), d, at))
        at += 2 * len(types)
        at = start + ((at - start + 3) & ~3)
        assert d[at:at + 4] == b"STRC"
        n, = struct.unpack_from(self.e + "i", d, at + 4)
        at += 8
        self.structs = []               # index -> (type name, {field: (offset, type name, dims, pointer)})
        self.struct_of = {}
        for _ in range(n):
            t, count = struct.unpack_from(self.e + "hh", d, at)
            at += 4
            fields, off = {}, 0
            for _ in range(count):
                ft, fn = struct.unpack_from(self.e + "hh", d, at)
                at += 4
                name = names[fn]
                pointer = name.startswith("*") or name.startswith("(*")
                dims = [int(x) for x in __import__("re").findall(r"\[(\d+)\]", name)]
                base = name.lstrip("*(").split("[")[0].rstrip(")(")
                each = self.ptr if pointer else sizes[ft]
                total = each
                for k in dims:
                    total *= k
                fields[base] = (off, types[ft], dims, pointer, each)
                off += total
            self.structs.append((types[t], fields))
            self.struct_of[types[t]] = len(self.structs) - 1
        self.sizes = dict(zip(types, sizes))

    # ---- reading
    def of(self, code):
        return [b for b in self.blocks if b[0] == code]

    def block_at(self, old):
        return self.by_old.get(old)

    def field(self, struct_name, at, path):
        """The value at a path of fields ("id.name", "pose_mat"): a number, a tuple, bytes, or an old pointer."""
        name = struct_name
        for i, part in enumerate(path.split(".")):
            fields = self.structs[self.struct_of[name]][1]
            if part not in fields:
                return None
            off, t, dims, pointer, each = fields[part]
            at += off
            if i + 1 < len(path.split(".")):
                name = t
                continue
            n = 1
            for k in dims:
                n *= k
            if pointer:
                v = struct.unpack_from(self.e + ("%dQ" if self.ptr == 8 else "%dI") % n, self.d, at)
                return v[0] if n == 1 else v
            if t == "char":
                return self.d[at:at + n].split(b"\0")[0].decode("latin-1") if dims else self.d[at]
            code = {"float": "f", "int": "i", "short": "h", "double": "d", "uchar": "B", "ushort": "H", "int64_t": "q", "uint64_t": "Q", "int8_t": "b", "uint8_t": "B", "uint": "I"}.get(t)
            if not code:
                return (t, at)          # a struct inside: its name and place
            v = struct.unpack_from(self.e + "%d%s" % (n, code), self.d, at)
            return v[0] if not dims else v
        return None

    def get(self, block, path):
        return self.field(self.structs[block[3]][0], block[5], path)

    def name(self, block):
        return self.structs[block[3]][0]

    def listed(self, block, path, link="next"):
        """The blocks of a list (ListBase at `path`), in order."""
        first = self.get(block, path + ".first")
        out = []
        while first:
            b = self.block_at(first)
            if not b:
                break
            out.append(b)
            first = self.get(b, link)
        return out


# ---- matrices, four rows of four
def mat(values):
    """A .blend's, kept by columns."""
    return [[values[c * 4 + r] for c in range(4)] for r in range(4)]


def mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def inverse(m):
    """Of a matrix that turns, sizes and moves."""
    a = [row[:3] for row in m[:3]]
    det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0])
    if abs(det) < 1e-20:
        return [[float(r == c) for c in range(4)] for r in range(4)]
    i = [[(a[(c + 1) % 3][(r + 1) % 3] * a[(c + 2) % 3][(r + 2) % 3] - a[(c + 1) % 3][(r + 2) % 3] * a[(c + 2) % 3][(r + 1) % 3]) / det for c in range(3)] for r in range(3)]
    t = [-sum(i[r][k] * m[k][3] for k in range(3)) for r in range(3)]
    return [i[0] + [t[0]], i[1] + [t[1]], i[2] + [t[2]], [0.0, 0.0, 0.0, 1.0]]


def number(v):
    """As C++ writes a float."""
    text = "%.7g" % v
    return (text if "." in text or "e" in text else text + ".0") + "f"


def unit(v):
    n = sum(x * x for x in v) ** 0.5
    return [x / n for x in v] if n else list(v)


def armatures(b, objects):
    """Each armature that keeps the game's joints: name -> (object, its joints by number)."""
    out = {}
    for name, o in sorted(objects.items()):
        pose = b.block_at(b.get(o, "pose")) if b.get(o, "type") == 25 else None
        joints = {}
        for c in b.listed(pose, "chanbase") if pose else []:
            m = re.fullmatch(r"JOBJ_(\d+)", b.get(c, "name"))
            if m:
                joints[int(m.group(1))] = mat(b.get(c, "pose_mat"))
        if joints:
            out[name] = (o, joints)
    return out


def posed(b, arm, joints, see):
    """An armature's joints where the scene has them (the armature's own space), the view of that space, and how far
    its joints reach at rest: the game's model reaches as far unless the armature's space is of another size."""
    same = [[float(r == c) for c in range(4)] for r in range(4)]
    rest = {}

    def bones(block, path):
        for bone in b.listed(block, path):
            m = re.fullmatch(r"JOBJ_(\d+)", b.get(bone, "name"))
            if m:
                rest[int(m.group(1))] = mat(b.get(bone, "arm_mat"))
            bones(bone, "childbase")
    bones(b.block_at(b.get(arm, "data")), "bonebase")
    first = rest.get(0, same)
    reach = max((sum((m[r][3] - first[r][3]) ** 2 for r in range(3)) ** 0.5 for m in rest.values()), default=0.0)
    return [joints.get(i, same) for i in range(max(joints) + 1)], mul(see, mat(b.get(arm, "obmat"))), reach


def scene(path, armature):
    """A fighter's portrait: (its joints, their view, the lens, the shifts, the lamps, what it holds)."""
    b = Blend(path)
    objects = {b.get(o, "id.name")[2:]: o for o in b.of(b"OB")}
    arms = armatures(b, objects)
    # The fighter's: the one named, or the one with the most joints (the others: what it holds).
    name = armature if armature != "Armature" and armature in arms else max(arms, key=lambda n: len(arms[n][1]), default=None)
    camera = objects.get("CSP_SD") or objects.get("CSP_HD")
    if name is None or camera is None:
        raise ValueError("no armature or no CSP camera in " + path)
    # The camera's own space, in the scene's lengths (a camera's size changes nothing it sees).
    cam = mat(b.get(camera, "obmat"))
    axes = [unit([cam[r][c] for r in range(3)]) for c in range(3)]
    for c in range(3):
        for r in range(3):
            cam[r][c] = axes[c][r]
    see = inverse(cam)
    joints, view, reach = posed(b, arms[name][0], arms[name][1], see)
    lens = b.block_at(b.get(camera, "data"))
    if b.get(lens, "type") != 0:
        raise ValueError("the CSP camera of " + path + " has no perspective")
    # The lens over the picture's larger side (136 by 188: its height). Blender fits the sensor's width to the larger side
    # unless told to fit the width (1) or the height (2).
    fit = b.get(lens, "sensor_fit")
    side = 136.0 if fit == 1 else 188.0
    focal = b.get(lens, "lens") / (b.get(lens, "sensor_y") if fit == 2 else b.get(lens, "sensor_x")) * side / 188.0

    # What a render of the portrait's scene holds: the objects of the collections its first view layer ("Render") keeps
    # (a layer collection's flag 16: left out, and all under it; a collection's flag 4: not rendered), less the objects
    # themselves left out of renders (restrictflag's 4).
    inside = set()

    def gather(layer):
        collection = b.block_at(b.get(layer, "collection"))
        if collection is None or b.get(layer, "flag") & 16 or b.get(collection, "flag") & 4:
            return
        for held_object in b.listed(collection, "gobject"):
            inside.add(b.get(held_object, "ob"))
        for child in b.listed(layer, "layer_collections"):
            gather(child)
    for sc in b.of(b"SC"):
        if b.get(sc, "id.name") == "SCScene" or len(b.of(b"SC")) == 1:
            layers = b.listed(sc, "view_layers")
            for top in b.listed(layers[0], "layer_collections") if layers else []:
                gather(top)

    def shown(o):
        return not b.get(o, "restrictflag") & 4 and (not inside or o[2] in inside)

    # The lamps: where each is from the camera (a sun: the way to it), its power, how much of it lights and how much
    # shines, and a spot's cone (the way it points, the cosine of half its angle, how much of the cone fades).
    lamps = []
    for lamp_name, o in sorted(objects.items()):
        if b.get(o, "type") != 10 or not shown(o):
            continue
        data = b.block_at(b.get(o, "data"))
        power = b.get(data, "energy") if data else 0
        if power <= 0:
            continue
        m = mul(see, mat(b.get(o, "obmat")))
        kind = {1: 1, 2: 2}.get(b.get(data, "type"), 0)          # a sun, a spot; anything else lights all around
        back = unit([m[r][2] for r in range(3)])                # a lamp looks down its -z
        at = back if kind == 1 else [m[r][3] for r in range(3)]
        cone = [-v for v in back] + [math.cos(b.get(data, "spotsize") / 2), b.get(data, "spotblend")] if kind == 2 else [0.0, 0.0, 0.0, 0.0, 0.0]
        lamps.append((kind, at, [power * b.get(data, k) for k in "rgb"], b.get(data, "diff_fac"), b.get(data, "spec_fac"), cone))
    # What it holds: another armature of the game's joints with something of it shown (not a second copy of the fighter).
    held = []
    parents = {}
    for o in objects.values():
        parent = b.block_at(b.get(o, "parent")) if b.get(o, "parent") else None
        if parent is not None and b.get(o, "type") == 1 and shown(o):
            parents.setdefault(b.get(parent, "id.name")[2:], []).append(o)
    for other, (o, its) in arms.items():
        if other != name and len(its) != len(arms[name][1]) and shown(o) and parents.get(other):
            held.append(posed(b, o, its, see))
    return joints, view, reach, focal, b.get(lens, "shiftx") * side / 188.0, b.get(lens, "shifty") * side / 188.0, lamps, held


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    found = {}
    for folder, _, files in os.walk(sys.argv[1]):
        if "akaneia" in folder.lower() or "csproject pose" in folder.lower():
            continue
        for f in files:
            if f.lower().endswith(".blend"):
                found[f[:-6]] = os.path.join(folder, f)
    numbers, rows, lamp_rows, held_rows = [], [], [], []

    def keep(joints):
        first = len(numbers) // 12
        for m in joints:
            numbers.extend(m[r][c] for r in range(3) for c in range(4))
        return first

    def twelve(m):
        return "{" + ", ".join(number(m[r][c]) for r in range(3) for c in range(4)) + "}"

    for fighter, name, armature in SCENES:
        if name not in found:
            print("no scene %s.blend" % name)
            continue
        try:
            joints, view, reach, focal, shift_x, shift_y, lamps, held = scene(found[name], armature)
        except Exception as e:                           # a scene made otherwise: that fighter keeps the disc's portrait
            print("%s: %s" % (name, e))
            continue
        rows.append("{%d, %d, %d, %s, %s, %s, %s, %s, %d, %d, %d, %d}," % (fighter, len(joints), keep(joints), number(reach), number(focal), number(shift_x), number(shift_y), twelve(view),
                                                                   len(lamp_rows), len(lamps), len(held_rows), len(held)))
        for kind, at, power, lights, shine, cone in lamps:
            lamp_rows.append("{%d, {%s}, {%s}, %s, %s, {%s}}," % (kind, ", ".join(number(v) for v in at), ", ".join(number(v) for v in power), number(lights), number(shine), ", ".join(number(v) for v in cone)))
        for its, its_view, its_reach in held:
            held_rows.append("{%d, %d, %s, %s}," % (len(its), keep(its), number(its_reach), twelve(its_view)))
        print("%-30s fighter %2d, %3d joints, lens %.3f, %d lamps, holds %s" % (name, fighter, len(joints), focal, len(lamps), [len(h[0]) for h in held]))
    with open(OUT, "w", newline="\n") as o:
        o.write("// Made by tools/cosmetics/csp_poses.py from the scenes of AeonSSB's Melee CSProject (https://github.com/AeonSSB/Melee-CSProject; credited in NOTICE). Do not edit.\n")
        o.write("// Where each joint is in its armature's space, three rows of four.\n")
        o.write("constexpr float kPoseJoints[] = {\n")
        for i in range(0, len(numbers), 12):
            o.write("  " + ", ".join(number(v) for v in numbers[i:i + 12]) + ",\n")
        o.write("};\n// {0 a lamp, 1 a sun, 2 a spot; where it is from the camera (a sun: the way to it); its power in red, green and blue; how much of it lights, how much shines; a spot's way, the cosine of half its cone, how much of the cone fades}\n")
        o.write("constexpr PoseLamp kPoseLamps[] = {\n" + "\n".join("  " + r for r in lamp_rows) + "\n};\n")
        o.write("// {joints, the first of them above, how far they reach at rest, the view of its armature's space}\n")
        o.write("constexpr PoseHeld kPoseHeld[] = {\n" + "\n".join("  " + r for r in held_rows) + ("\n" if held_rows else "  {0, 0, 0.0f, {}},\n") + "};\n")
        o.write("// {fighter, joints, the first of them, how far they reach at rest, the lens over the picture's height, the picture's shift, the view, its lamps, what it holds}\n")
        o.write("constexpr PosedPortrait kPosedPortraits[] = {\n" + "\n".join("  " + r for r in rows) + "\n};\n")
    print("%d poses; %s" % (len(rows), os.path.relpath(OUT)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
