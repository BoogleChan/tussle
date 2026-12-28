#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Takes Melee's own models, pictures and text font from the player's disc and packs them for a mockup page (hsd.js and
kit.js play them in a browser). **General.** Guide: docs/melee-mockup-tool.md; a page to start from: starter/.

    python tools/melee_mockup/pack.py list <source> GmTou1p.usd              what a file holds: scenes, models, last frames
    python tools/melee_mockup/pack.py pack <source> <recipe.json> <folder>   writes pack.js (and pics.js) into the folder
    python tools/melee_mockup/pack.py new  <source> <folder>                 a new mockup: the starter page, player and pack

<source>: a Melee NTSC 1.02 disc image (.iso/.gcm), or --files <folder of extracted disc files> [--dol <main.dol>] in its
place. Needs Python 3.8+, NumPy. What it writes holds the game's own art: keep it in mockups/ (git-ignored), never commit it.

A recipe (JSON):
  "scenes":     name -> {"file": "GmTou1p.usd", "models": [0, 3]}            a *_scene_data file: camera, lights, fog, models
                        {"file": "MnMaAll.usd", "joints": ["MenMainBack_Top"]}   models by symbol (NAME_joint)
                        {"file": "IfAll.usd", "list": "DmgNum_scene_models"}     a list of models ("anim": 2 its third animation)
                        {"file": "MnSlChr.usd", "table": "MnSelectChrDataTable", "camera": "0x0", "lights": ["0x4", "0x8"],
                         "fog": "0xC", "at": {"back": "0x10", "menu": "0x40"}}   models of a data table, by offset
                        {"file": "GrRc.dat", "objects": [1, 4]}                  a stage's map objects by number ("anim" too; tools/stage_pieces.py)
                        {"file": "ItCo.dat", "common": [20, 40]}                 items of every match by kind (the decomp's ItemKind)
                        "keep": {"0": [4]} leaves only those joints' drawing in a model; "scene": a root's name
  "pictures":   name -> {"file": "IfAll.usd", "image": "0x62dc", "palette": "0x0"}   a picture by its descriptor's offset
  "fighters":   name -> {"code": "Fx", "costume": "Nr", "results": ["Win1", "Lose"], "match": ["Wait1"], "parts": {"0": 0}}
                        a fighter with animations by name, for KIT.fighter ("parts": the variant each model part shows)
                        or {"of": "Fox", "code": "Fx", "costume": "Or"}: another costume of a fighter above it: its animations, and only what differs
  "items":      name -> {"file": "GrTMr.dat", "item": 0}   a stage's own item (its itemdata's nth), such as Break the Targets' target
  "effects":    name -> {"file": "EfCoData.dat", "root": "effCommonDataTable", "frames": "break.json"}   one of the game's effects,
                a frame at a time (written beside the recipe by effect/effect_frames)
  "font":       true  the game's menu text font (needs main.dol)
  "characters": true  every costume's portrait and stock icon, the Smash logo, into pics.js (1.6 MB, loaded after the page)
  "extra":      "extra.py"  beside the recipe: def extra(open_archive, add) -> {name: add(rgba array)} for made pictures
"""
import argparse, base64, importlib.util, json, os, shutil, struct, sys, unicodedata, zlib
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np
from hsd_archive import Archive
from gx_textures import decode


class Files:
    """The disc's files, from the image itself or from a folder of them."""
    def __init__(self, disc=None, folder=None, dol=None):
        self.folder, self.dol_path, self.disc, self.toc, self.open_ = folder, dol, None, {}, {}
        if disc:
            self.disc = open(disc, "rb")
            if self.read(0, 6) != b"GALE01":
                sys.exit("That is not a Melee (GALE01) .iso or .gcm image. Compressed images (.rvz, .ciso) must be turned into .iso first.")
            fst, = struct.unpack(">I", self.read(0x424, 4))
            n, = struct.unpack(">I", self.read(fst + 8, 4))
            names = fst + n * 12
            for i in range(1, n):
                a, off, size = struct.unpack(">III", self.read(fst + i * 12, 12))
                if a >> 24: continue   # a folder
                self.toc[self.read(names + (a & 0xFFFFFF), 64).split(b"\0")[0].decode("latin1").lower()] = (off, size)

    def read(self, off, n):
        self.disc.seek(off)
        return self.disc.read(n)

    def get(self, name):
        if self.disc:
            if name.lower() not in self.toc: sys.exit(name + " is not on that disc.")
            return self.read(*self.toc[name.lower()])
        path = os.path.join(self.folder, name)
        if not os.path.isfile(path): sys.exit(name + " is not in " + self.folder + ".")
        with open(path, "rb") as f: return f.read()

    def dol(self):
        if self.dol_path:
            with open(self.dol_path, "rb") as f: return f.read()
        if not self.disc: sys.exit("The text font needs main.dol: give --dol <main.dol>, or the disc image.")
        at, = struct.unpack(">I", self.read(0x420, 4))
        head = self.read(at, 0x100)
        u = lambda o: struct.unpack_from(">I", head, o)[0]
        return self.read(at, max(u(4 * k) + u(0x90 + 4 * k) for k in range(18)))

    def archive(self, name):
        if name not in self.open_: self.open_[name] = Archive(self.get(name))
        return self.open_[name]


# what fighters hold on the results screen (ft_0BEC.c): code -> which article of their own (ftData +0x48), its size, and in which
# poses; "at": it follows a bone of the hand, else it stands where the fighter does and plays its own animations (one item each)
HELD = {"Fx": {"item": 1, "size": 1, "in": ["Win1", "Win2"], "at": 49}, "Ns": {"item": 9, "size": .8, "in": ["Win3"], "at": 49},
        "Dr": {"item": 1, "size": .71428, "in": ["Win2"], "plays": [4, 3]}}
WORDS = [5, 5, 1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 1, 1, 1, 7, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 3, 2, 1, 4]   # ftAction_803C0870


def script(a, p):
    """What an animation's script does to the model: {"part": [frame, part, variant], "item": [frame, seen], "hand": [frame, slot, pose]}."""
    out, frame, back, loops = {"part": [], "item": [], "hand": []}, 0, [], []
    signed = lambda v, bits: v - (1 << bits) if v >> (bits - 1) else v
    for _ in range(4000):
        if not p: break
        w = a.u32(p); op, n = w >> 26, w & 0x3FFFFFF
        if op == 0: break
        elif op == 1: frame += n; p += 4
        elif op == 2: frame = n; p += 4
        elif op == 3: loops.append([p + 4, n]); p += 4
        elif op == 4:
            loops[-1][1] -= 1
            if loops[-1][1] > 0: p = loops[-1][0]
            else: loops.pop(); p += 4
        elif op == 5: back.append(p + 8); p = a.u32(p + 4)
        elif op == 6: p = back.pop() if back else 0
        elif op == 7: p = a.u32(p + 4)
        elif op < 10: p += 4
        else:
            if op == 31: out["part"].append([frame, n >> 19, signed(n & 0x7FFFF, 19)])
            if op == 35: out["item"].append([frame, n & 1])
            if op == 41: out["hand"].append([frame, n >> 19, n >> 12 & 127])
            p += 4 * WORDS[op - 10]
    return {k: v for k, v in out.items() if v}


def end_of(model):
    e = 0
    for j in model:
        for x in [j.get("an")] + [d.get("an") for d in j["d"]] + [t.get("an") for d in j["d"] for t in d["tex"]]:
            if x: e = max(e, x["end"])
    return e


def command_list(files, name):
    a = files.archive(name)
    def line(label, m):
        tris = sum(len(q["tri"]) // 3 for j in m for d in j["d"] for q in d["mesh"])
        print("  %-34s joints %3d  draws %3d  triangles %5d  last frame %g" % (label, len(m), sum(len(j["d"]) for j in m), tris, end_of(m)))
    for n in a.scene_names():
        try: s = a.scene(n)
        except Exception as e: print("scene %s: not readable (%s)" % (n, e)); continue
        print("scene %s: camera %s at %s, %g degrees%s" % (n, s["cam"]["eye"], s["cam"]["at"], s["cam"]["p"][0], ", fog" if s["fog"] else ""))
        for i, m in enumerate(s["models"]): line("model %d" % i, m)
    for n in a.list_names():
        try:
            for i, m in enumerate(a.models_of(n)): line("%s %d" % (n, i), m)
        except Exception as e: print("  %s: not readable (%s)" % (n, e))
    for n in a.joint_names():
        try: line(n, a.joint(n))
        except Exception as e: print("  %s: not readable (%s)" % (n, e))
    rest = [n for n in a.roots if not n.endswith(("_scene_data", "_scene_models", "_scemdls", "joint"))]
    if rest: print("other symbols:", ", ".join(rest))


class Pack:
    def __init__(self): self.js, self.blob, self.off, self.known = {"tex": [], "scenes": {}}, [], 0, {}

    def add(self, rgba):   # a picture; one byte a pixel where all four channels are the same (I4 and I8)
        rgba = np.ascontiguousarray(rgba).astype(np.uint8)
        h, w = rgba.shape[:2]
        grey = all((rgba[..., 0] == rgba[..., k]).all() for k in (1, 2, 3))
        data = (rgba[..., 0] if grey else rgba).tobytes()
        same = (w, h, grey, zlib.crc32(data), len(data))   # the costumes of a fighter share most of their pictures
        for k, there in self.known.get(same, []):
            if there == data: return k
        self.known.setdefault(same, []).append((len(self.js["tex"]), data))
        self.js["tex"].append([w, h, 1 if grey else 4, self.off])
        self.blob.append(data)
        self.off += len(data)
        return len(self.js["tex"]) - 1

    def scene(self, files, name, want):
        a, ids = files.archive(want["file"]), {}
        def picture(k):
            if k < 0: return k
            if k not in ids: ids[k] = self.add(a.imgs[k]["rgba"])
            return ids[k]
        if "joints" in want: s = {"models": {n: a.joint(n) for n in want["joints"]}}
        if "joints" in want and "camera" in want:   # the camera, the lights' list and the fog by their symbols, as MnMaAll keeps them
            p, lights = a.roots[want["lights"]], []
            while a.u32(p): lights.append(a.u32(a.u32(p))); p += 4
            s = {**a.setting(a.roots[want["camera"]], lights, a.roots.get(want.get("fog"), 0)), **s}
        elif "joints" in want: pass
        elif "list" in want: s = {"models": a.models_of(want["list"], want.get("anim", 0))}
        elif "objects" in want: s = {"models": {str(i): a.model(a.u32(a.roots["map_head"] + 8) + 0x34 * i, want.get("anim", 0)) for i in want["objects"]}}
        elif "common" in want: s = {"models": {str(k): a.tree(a.u32(a.u32(self.common(a, k) + 16))) for k in want["common"]}}
        elif "table" in want: s = a.table(want["table"], {**want, "models": want["at"]})
        else: s = a.scene(want.get("scene"), want.get("anim", 0))
        picked = want.get("models")
        if picked is not None: s["models"] = [m if i in picked else None for i, m in enumerate(s["models"])]
        for k, joints in want.get("keep", {}).items():
            m = s["models"][int(k) if isinstance(s["models"], list) else k]
            for i, j in enumerate(m):
                if i not in joints: j["d"] = []
        for m in (s["models"].values() if isinstance(s["models"], dict) else s["models"]):
            for j in m or []:
                for d in j["d"]:
                    for t in d["tex"]:
                        t["im"] = picture(t["im"])
                        if "tb" in t: t["tb"] = {k: picture(v) for k, v in t["tb"].items()}
        self.js["scenes"][name] = s

    @staticmethod
    def common(a, kind):   # an item's article in ItCo.dat (it/iteffect.c it_8027870C): the plain items, then the enemies from 43 on
        top = a.roots["itPublicData"]
        return a.u32(a.u32(top + 4) + 4 * kind) if kind < 43 else a.u32(a.u32(top + 8) + 4 * (kind - 43))

    def item(self, files, want):
        """An item a stage brings in its own file (Ground: itemdata, a list of kind and article): its model at rest."""
        a, ids = files.archive(want["file"]), {}
        article = a.u32(a.u32(a.roots["itemdata"] + 4 * want.get("item", 0)) + 4)
        def picture(k):
            if k < 0: return k
            if k not in ids: ids[k] = self.add(a.imgs[k]["rgba"])
            return ids[k]
        model = a.tree(a.u32(a.u32(article + 16)))
        for j in model:
            for d in j["d"]:
                for t in d["tex"]:
                    t["im"] = picture(t["im"])
                    if "tb" in t: t["tb"] = {k: picture(v) for k, v in t["tb"].items()}
        return {"model": model, "scale": a.f(a.u32(article) + 0x60)}

    def effect(self, files, want, folder):
        """One of the game's effects: "frames", the particles effect/effect_frames.cpp wrote, with their pictures, and its models."""
        a, out, ids = files.archive(want["file"]), {}, {}
        def picture(k):
            if k < 0: return k
            if k not in ids: ids[k] = self.add(a.imgs[k]["rgba"])
            return ids[k]
        with open(os.path.join(folder, want["frames"]), encoding="utf-8") as f: rec = json.load(f)
        tex = {key: self.add(decode(fmt, a.d[at:at + w * h * 4], w, h, a.d[pal:pal + 512] if pal else None, pfmt)) for key, (fmt, w, h, at, pfmt, pal) in rec["tex"].items()}
        for p in (p for s in rec["seeds"] for f in s for p in f):
            if p[0] & 0xC0000000 or not p[1]: sys.exit("effect: a lit, point or plain particle, which the kit does not draw yet")
            p[1] = tex[p[1]]
        out["seeds"], out["uses"], out["models"] = rec["seeds"], rec["models"], {}
        for k in {k for u in rec["models"] for k in u}:   # EF_EffectDesc: its life, then a model and its three animations
            e = a.roots[want["root"]] + 8 + 20 * k
            model = a.tree(*[a.u32(e + 4 + 4 * i) for i in range(4)])
            for t in (t for j in model for d in j["d"] for t in d["tex"]):
                t["im"] = picture(t["im"])
                if "tb" in t: t["tb"] = {n: picture(v) for n, v in t["tb"].items()}
            out["models"][k] = {"life": a.f(e), "model": model}
        return out

    KINDS = "Mr Fx Ca Dk Kb Kp Lk Sk Ns Pe Pp Nn Pk Ss Ys Pr Mt Lg Ms Zd Cl Dr Fc Pc Gw Gn Fe Mh Ch Bo Gl Gk Sb".split()   # Ft_Kind

    @classmethod
    def bones(cls, files, code):
        """Which joint each common part is (4 the hips, 7 the left thigh, 21 the left hand, 34 the neck, 35 the head, 40 the right hand), -1 where it has none (PlCo.dat)."""
        co = files.archive("PlCo.dat"); top = list(co.roots.values())[0]; kind = cls.KINDS.index(code)
        slot = co.u32(co.u32(top + 16) + 4 * kind); table = co.u32(slot + 4); e = co.u32(co.u32(top + 0x14) + 4 * kind)
        added = [co.d[co.u32(e) + 4 * q] for q in range(co.u32(e + 4))] if e else []   # joints the game adds, not in the file
        return [-1 if b == 255 or b in added else b - sum(q < b for q in added) for b in co.d[table:table + 53]]

    def poses(self, files, code):   # the results screen's animations; Popo's and Nana's share a file, a root each
        a = files.archive("GmRstM%s.dat" % {"Pp": "Pn", "Nn": "Pn"}.get(code, code))
        return a.d[a.roots["ftDemoResultMotionFileNana"]:] if code == "Nn" else a.d

    def fighter(self, files, want):
        """A fighter in a costume, at full detail as it stands at a match's start, with animations of the results screen (or
        of a match, from its Pl<xx>AJ.dat): the model's joints, which draws are hidden, and each animation's tracks by joint."""
        code, data = want["code"], files.archive("Pl%s.dat" % want["code"])
        a = files.archive("Pl%s%s.dat" % (code, want.get("costume", "Nr")))
        joints, ids = a.joint(a.joint_names()[0]), {}
        def picture(k):
            if k < 0: return k
            if k not in ids: ids[k] = self.add(a.imgs[k]["rgba"])
            return ids[k]
        # the costume's part lists (ftData +8): full detail's variants, of which one shows, and low detail's
        root = list(data.roots.values())[0]
        parts = data.u32(root + 8)
        count, table, which, hide, variant = data.u32(parts), data.u32(parts + 4), want.get("parts", {"0": 0}), set(), {}
        for detail in (0, 1):
            look = data.u32(table + 4 * detail)
            for m in range(count) if look else []:
                n, groups = data.u32(look + 8 * m), data.u32(look + 8 * m + 4)
                for g in range(n):
                    k, at = data.u32(groups + 8 * g), data.u32(groups + 8 * g + 4)
                    if detail: hide |= set(data.d[at:at + k])
                    else: variant.update({q: [m, g] for q in data.d[at:at + k]})   # shown while the part is on this variant
        i = 0
        for j in joints:
            j.pop("an", None)
            kept = []
            for d in j["d"]:
                if i in variant: d["v"] = variant[i]; kept.append(d)
                elif i not in hide: kept.append(d)
                i += 1
            j["d"] = kept
            for d in kept:
                d["tex"] = ([t for t in d["tex"] if t["fl"] & 15 == 0] or d["tex"])[:1]   # not a reflection, where there is a choice
                for t in d["tex"]:
                    t["im"] = picture(t["im"]); t.pop("tb", None); t.pop("an", None)
        def tree(blob):
            q = Archive(blob)
            at = list(q.roots.values())[0]
            node, track, tracks = q.u32(at + 12), q.u32(at + 16), []
            while q.d[node] < 128:
                tracks.append([])
                for _ in range(q.d[node]):
                    size, start = struct.unpack_from(">Hh", q.d, track)
                    kind, value, slope = q.d[track + 4], q.d[track + 5], q.d[track + 6]
                    tracks[-1].append({"t": kind, "k": q.fobj(q.u32(track + 8), size, value, slope, start)})
                    track += 12
                node += 1
            return {"end": q.f(at + 8), "tr": tracks}
        def table_of(at, source, names, into):
            for i in range(400):
                name, off, size = (data.u32(at + 0x18 * i + 4 * k) for k in range(3))
                label = bytes(data.d[name:name + 90]).split(b"\0")[0].decode("latin1") if name else ""
                for n in names:
                    if label.endswith("_ACTION_%s_figatree" % n) and n not in into: into[n] = {**tree(source[off:off + size]), **script(data, data.u32(at + 0x18 * i + 12))}
                if len(into) >= len(names): return
        anims = {}
        if want.get("results"): table_of(data.u32(root + 0x14), self.poses(files, code), want["results"], anims)
        if want.get("match"):
            own = {}
            table_of(data.u32(root + 0x0C), files.get("Pl%sAJ.dat" % code), want["match"], own)
            anims.update(own)
        out = {"joints": joints, "anims": anims, "scale": data.f(data.u32(root) + 0x8C), "parts": [which.get(str(m), -1) for m in range(count)]}
        # the hands' (and faces') poses the scripts ask for (ftData +0x1C): slot -> pose -> joint -> what it sets
        hands = {}
        for slot, pose in {(h[1], h[2]) for an in anims.values() for h in an.get("hand", [])}:
            entry = data.u32(data.u32(root + 0x1C) + 4 * slot); at, sets = [data.u16(entry)], {}
            def walk(j):
                while j:
                    if data.u32(j + 8): sets[at[0]] = [[t["t"], t["k"][0][2]] for t in data.aobj(data.u32(j + 8))["tr"] if t["k"]]
                    at[0] += 1
                    walk(data.u32(j)); j = data.u32(j + 4)
            walk(data.u32(data.u32(entry + 8) + 4 * pose))
            hands.setdefault(str(slot), {})[str(pose)] = sets
        if hands: out["hands"] = hands
        if want.get("bones"):   # true, or {"35": 54}: parts the table leaves out
            out["bones"] = self.bones(files, code)
            for k, j in (want["bones"].items() if isinstance(want["bones"], dict) else []): out["bones"][int(k)] = j
        held = HELD.get(code)
        if held and any(n in anims for n in held["in"]):
            art = data.u32(data.u32(root + 0x48) + 4 * held["item"]); desc = data.u32(art + 16); own = {}
            def shown(k):
                if k < 0: return k
                if k not in own: own[k] = self.add(data.imgs[k]["rgba"])
                return own[k]
            models = []
            for state in held.get("plays", [-1]):
                s = data.u32(art + 12) + 16 * state if state >= 0 else 0
                m = data.tree(data.u32(desc), data.u32(s) if s else 0, data.u32(s + 4) if s else 0)
                for j in m:
                    for d in j["d"]:
                        d["tex"] = ([t for t in d["tex"] if t["fl"] & 15 == 0] or d["tex"])[:1]
                        for t in d["tex"]:
                            t["im"] = shown(t["im"])
                            if "tb" in t: t["tb"] = {k: shown(v) for k, v in t["tb"].items()}
                models.append(m)
            out["held"] = {"in": held["in"], "size": held["size"] * data.f(data.u32(art) + 0x60), "models": models}
            if "at" in held:   # PlCo.dat: the part's bone, counted without those the game adds (bone_joint in fighter_model.h)
                co = files.archive("PlCo.dat"); top = list(co.roots.values())[0]; kind = {"Fx": 1, "Ns": 8}[code]
                bone = co.d[co.u32(co.u32(co.u32(top + 16) + 4 * kind) + 4) + held["at"]]; e = co.u32(co.u32(top + 0x14) + 4 * kind)
                added = [co.d[co.u32(e) + 4 * q] for q in range(co.u32(e + 4))] if e else []
                hold, attach = 0, data.u32(desc + 8)
                if data.u32(desc + 4): hold = attach
                else:
                    for _ in range(attach): hold = next(q for q, j in enumerate(models[0]) if j["p"] == hold)
                out["held"].update(hand=bone - sum(b < bone for b in added), hold=hold)
        return out

    def font(self, dol):   # 288 tiles of 32x32 I4 at 8040CD40 (NTSC 1.02), their widths and codes (the decomp's hsd_3A76.c)
        u = lambda o: struct.unpack_from(">I", dol, o)[0]
        def at(adr):
            for k in range(18):
                fo, ad, size = u(4 * k), u(0x48 + 4 * k), u(0x90 + 4 * k)
                if ad <= adr < ad + size: return fo + adr - ad
            sys.exit("That main.dol is not NTSC 1.02's.")
        def table(adr):
            o = at(adr)
            return [(dol[o + 2 * i], dol[o + 2 * i + 1]) for i in range(288)]
        code, sjis, wide = table(0x8040C680), table(0x8040C8C0), table(0x8040CB00)
        tiles, sheet, glyphs = at(0x8040CD40), np.zeros((9 * 32, 32 * 32, 4), np.uint8), {}
        for i in range(288):
            y, x = i // 32 * 32, i % 32 * 32
            sheet[y:y + 32, x:x + 32] = decode(0, dol[tiles + i * 512:tiles + i * 512 + 512], 32, 32)
        plain = {"\u2019": "'", "\u2018": "'", "\u201d": '"', "\u201c": '"', "\u2212": "-", "\uffe3": "~"}
        for k in range(288):
            try: ch = bytes(sjis[k]).decode("shift_jis")
            except UnicodeDecodeError: continue
            ch = plain.get(ch, unicodedata.normalize("NFKC", ch))
            g = (code[k][0] << 8 | code[k][1]) - 0x2000
            if len(ch) == 1 and ch not in glyphs: glyphs[ch] = [g, wide[g][0], wide[g][1]]
        self.js["font"] = {"tex": self.add(sheet), "g": glyphs}

    def write(self, path):
        head = json.dumps(self.js, separators=(",", ":")).encode()
        z = zlib.compress(struct.pack("<I", len(head)) + head + b"".join(self.blob), 9)
        with open(path, "w", newline="\n") as f: f.write('const PACK="' + base64.b64encode(z).decode() + '";')
        print("%s: %d KB, %d pictures" % (os.path.basename(path), os.path.getsize(path) // 1024, len(self.js["tex"])))


# Costumes by the character select's order: Falcon, DK, Fox, Mr. Game & Watch, Kirby, Bowser, Link, Luigi, Mario, Marth,
# Mewtwo, Ness, Peach, Pikachu, Ice Climbers, Jigglypuff, Samus, Yoshi, Zelda, Falco, Young Link, Dr. Mario, Roy, Pichu, Ganondorf.
COSTUMES = [6, 5, 4, 4, 6, 4, 5, 4, 5, 5, 4, 4, 5, 4, 4, 5, 5, 6, 5, 4, 5, 5, 5, 4, 5]


def characters(files, path):
    """pics.js: ["p" portrait 136x188 | "s" stock icon | "m" the logo | "k" the clash effect, character, costume, w, h, colours, offset]"""
    def flips(a, ta):   # a texture animation: the picture shown on a frame
        tracks = {x["t"]: x["k"] for x in a.aobj(a.u32(ta + 8))["tr"]}
        images, palettes, ni, nt = a.u32(ta + 12), a.u32(ta + 16), a.u16(ta + 20), a.u16(ta + 22)
        at = lambda t, f: int(([0] + [k[2] for k in tracks.get(t, []) if k[0] <= f])[-1])
        return lambda f: a.imgs[a.image(a.u32(images + 4 * min(at(1, f), ni - 1)),
                                        a.u32(palettes + 4 * min(at(10, f), nt - 1)) if nt else 0)]["rgba"]
    a, mats = files.archive("MnSlChr.usd"), []
    def walk(j):
        while j:
            mats.append(j)
            walk(a.u32(j))
            j = a.u32(j + 4)
    walk(a.at("MnSelectChrDataTable+0x48"))
    portrait = flips(a, a.u32(a.u32(mats[0x33] + 8) + 8))
    b = files.archive("IfAll.usd")
    node = b.u32(b.u32(b.u32(b.u32(b.roots["Stc_scemdls"]) + 8)))
    stock = flips(b, b.u32(b.u32(node + 8) + 8))
    pics = {}
    for c, n in enumerate(COSTUMES):
        for k in range(n): pics["p", c, k] = portrait(c + 30 * k)
    for c, n in enumerate(COSTUMES):
        for k in range(n): pics["s", c, k] = stock(c + 30 * k)
    for k in range(5): pics["s", 25, k] = stock(25 + 30 * k)  # Sheik (gm_80168B34), in her costumes
    pics["s", -1, 0] = stock(26)                              # no character: the Smash logo
    pics["m", 0, 0] = b.imgs[b.image(0x62DC, 0)]["rgba"]      # the same, 80x64
    ef = files.get("EfCoData.dat")[32:]                       # the clash (generator 0x5D): 6 I4 pictures, mirrored both ways
    for i in range(6):
        q = decode(0, ef[0xB3480 + i * 512:0xB3480 + i * 512 + 512], 32, 32)[..., 0].astype(float) / 255
        q = np.concatenate([q, q[:, ::-1]], 1)
        q = np.concatenate([q[::-1], q], 0)[..., None]
        pics["k", 0, i] = np.dstack([np.array([25, 227, 136]) * (1 - q) + 255 * q, q * 255]).round().astype(np.uint8)
    toc, out = [], b""
    for (kind, c, k), p in pics.items():
        colours, idx = np.unique(p.reshape(-1, 4), axis=0, return_inverse=True)
        toc.append([kind, c, k, p.shape[1], p.shape[0], len(colours), len(out)])
        out += colours.astype(np.uint8).tobytes() + idx.reshape(-1).astype(np.uint8).tobytes()
    head = json.dumps(toc, separators=(",", ":")).encode()
    z = zlib.compress(struct.pack("<I", len(head)) + head + out, 9)
    with open(path, "w", newline="\n") as f: f.write('const PICS="' + base64.b64encode(z).decode() + '";')
    print("%s: %d KB, %d pictures" % (os.path.basename(path), os.path.getsize(path) // 1024, len(toc)))


def costume_of(base, own, name):
    """A costume as what differs from another of the same fighter's (kit.js puts it together): its joints' and draws' own values."""
    if len(base["joints"]) != len(own["joints"]): return {**own, "anims": {}, "of": name}
    diff = lambda a, b: {k: v for k, v in b.items() if a.get(k) != v or k not in a}
    out = []
    for i, (a, b) in enumerate(zip(base["joints"], own["joints"])):
        d = diff({k: v for k, v in a.items() if k != "d"}, {k: v for k, v in b.items() if k != "d"})
        if a["d"] != b["d"]:
            if len(a["d"]) == len(b["d"]) and all(set(x) == set(y) for x, y in zip(a["d"], b["d"])): d["d"] = [diff(x, y) for x, y in zip(a["d"], b["d"])]
            else: d["whole"] = b["d"]
        if d: out.append([i, d])
    return {"of": name, "joints": out, "parts": own["parts"], "scale": own["scale"]}


def command_pack(files, recipe_path, out):
    with open(recipe_path, encoding="utf-8") as f: recipe = json.load(f)
    os.makedirs(out, exist_ok=True)
    p = Pack()
    for name, want in recipe.get("scenes", {}).items(): p.scene(files, name, want)
    if recipe.get("items"): p.js["items"] = {name: p.item(files, want) for name, want in recipe["items"].items()}
    if recipe.get("effects"): p.js["effects"] = {name: p.effect(files, want, os.path.dirname(os.path.abspath(recipe_path))) for name, want in recipe["effects"].items()}
    if recipe.get("fighters"):
        whole = p.js["fighters"] = {}
        for name, want in recipe["fighters"].items(): whole[name] = p.fighter(files, want)
        full = dict(whole)
        for name, want in recipe["fighters"].items():
            if "of" in want: whole[name] = costume_of(full[want["of"]], full[name], want["of"])
    if recipe.get("font"): p.font(files.dol())
    made = {}
    for name, w in recipe.get("pictures", {}).items():
        a = files.archive(w["file"])
        made[name] = p.add(a.imgs[a.image(int(w["image"], 0), int(w.get("palette", "0"), 0))]["rgba"])
    if recipe.get("extra"):
        spec = importlib.util.spec_from_file_location("extra", os.path.join(os.path.dirname(os.path.abspath(recipe_path)), recipe["extra"]))
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        made.update(module.extra(files.archive, p.add))
    p.js["w"] = made
    p.write(os.path.join(out, "pack.js"))
    if recipe.get("characters"): characters(files, os.path.join(out, "pics.js"))


def copy_page(source, out):
    os.makedirs(out, exist_ok=True)
    for folder in (HERE, source):
        for n in sorted(os.listdir(folder)):
            if n.endswith((".js", ".html", ".json")) or (folder == source and n.endswith(".py")):
                if os.path.exists(os.path.join(out, n)): print("kept your", n)
                else: shutil.copyfile(os.path.join(folder, n), os.path.join(out, n))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("command", choices=("list", "pack", "new"))
    p.add_argument("args", nargs="+", metavar="arg")
    p.add_argument("--files", help="a folder of extracted disc files, in place of the disc image")
    p.add_argument("--dol", help="main.dol, with --files")
    p.add_argument("--example", help="new: copy examples/<name> in place of the starter")
    o = p.parse_args()
    rest = list(o.args)
    files = Files(folder=o.files, dol=o.dol) if o.files else Files(disc=rest.pop(0))
    need = {"list": 1, "pack": 2, "new": 1}[o.command]
    if len(rest) != need: p.error("%s takes %d argument(s) after the source" % (o.command, need))
    if o.command == "list": command_list(files, rest[0])
    elif o.command == "pack": command_pack(files, *rest)
    else:
        copy_page(os.path.join(HERE, "examples", o.example) if o.example else os.path.join(HERE, "starter"), rest[0])
        command_pack(files, os.path.join(rest[0], "recipe.json"), rest[0])
        print("Open %s in a browser." % os.path.join(rest[0], "index.html"))


if __name__ == "__main__": main()
