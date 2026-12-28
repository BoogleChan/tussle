// Cosmetics, module file_check: see file_check.h. HSD's structures as the decomp has them (sysdolphin/baselib:
// jobj.h, dobj.h, mobj.h, tobj.h, pobj.h, aobj.h, fobj.h), offsets in bytes.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "file_check.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cosmetics::check {
namespace {

constexpr int kJointsMost = 512, kMeshesMost = 4096, kTexturesMost = 4096, kTracksMost = 4096;

struct Walk {
  const DatFile& f;
  std::string why;
  std::unordered_set<uint32_t> joints, pictures, palettes;
  std::vector<uint32_t> bones;        // joints the polygons' bone lists name: all must be the model's
  int meshes = 0, textures = 0, tracks = 0;

  explicit Walk(const DatFile& file) : f(file) {}
  bool no(const char* what) { if (why.empty()) why = what; return false; }

  // A pointer field: null, or one the archive's table lists that leads inside the data with `room` bytes after it.
  // A number where a pointer goes is refused: the game would follow it. `*out` 0 is null, so what is at the very
  // start of the file (plain data: a picture, vertices) is told by `there`; a structure is never there.
  bool ptr(uint32_t at, uint32_t room, uint32_t* out, bool* there = nullptr) {
    *out = 0;
    if (there) *there = false;
    if (!f.bytes(at, 4)) return no("a structure runs past the file's end");
    uint32_t to = 0;
    if (!f.pointer(at, &to)) return f.u32(at) == 0 ? true : no("a number stands where the file should point");
    if (!to && there && f.bytes(0, room)) { *there = true; return true; }
    if (!to || !f.bytes(to, room)) return no("a pointer leads outside the file");
    *out = to;
    return true;
  }

  bool archive() {
    const uint32_t size = f.size();
    if (size < 0x40 || size > 16u * 1024 * 1024) return no("the file's size is not a costume's");
    for (uint32_t at : f.pointers()) {
      if (at > size - 4 || (at & 3)) return no("its pointer table names a place outside the file");
      if (f.u32(at) >= size) return no("a pointer leads outside the file");
    }
    for (const auto& r : f.roots()) if (r.second >= size) return no("a root is outside the file");
    return true;
  }

  // ---- textures
  static uint32_t picture_bytes(uint32_t w, uint32_t h, uint32_t format) {
    auto up = [](uint32_t v, uint32_t to) { return (v + to - 1) / to * to; };
    switch (format) {
      case 0: case 8: return up(w, 8) * up(h, 8) / 2;                  // I4, CI4
      case 1: case 2: case 9: return up(w, 8) * up(h, 4);              // I8, IA4, CI8
      case 3: case 4: case 5: case 10: return up(w, 4) * up(h, 4) * 2;  // IA8, RGB565, RGB5A3, CI14
      case 6: return up(w, 4) * up(h, 4) * 4;                           // RGBA8
      case 14: return up(w, 8) * up(h, 8) / 2;                          // CMPR
      default: return 0;
    }
  }
  // HSD_ImageDesc: data, width and height (u16), format, mipmap, min and max level. `most`: the highest palette
  // entry its texels name (indexed formats), for its palettes' lengths.
  bool picture(uint32_t at, int* most) {
    *most = -1;
    uint32_t data = 0;
    if (!f.bytes(at, 0x18)) return no("a texture's header runs past the file's end");
    const uint32_t w = f.u16(at + 4), h = f.u16(at + 6), format = f.u32(at + 8);
    uint32_t bytes = picture_bytes(w, h, format);
    if (!w || !h || w > 1024 || h > 1024 || !bytes) return no("a texture has a size or a format the game doesn't draw");
    if (f.u32(at + 0xC)) {            // smaller copies after it: each a quarter
      uint32_t levels = 0;
      const uint32_t raw = f.u32(at + 0x14);
      float top = 0;
      std::memcpy(&top, &raw, 4);
      if (!(top >= 0 && top <= 10)) return no("a texture's smaller copies are not counted right");
      levels = (uint32_t)top;
      for (uint32_t k = 1, lw = w, lh = h; k <= levels; ++k) { lw = std::max(1u, lw / 2); lh = std::max(1u, lh / 2); bytes += picture_bytes(lw, lh, format); }
    }
    bool there = false;
    if (!ptr(at, bytes, &data, &there)) return false;
    if (!data && !there) return no("a texture has no picture");
    if (!pictures.insert(at).second) { *most = -2; return true; }      // read before
    if (++textures > kTexturesMost) return no("the file has too many textures");
    const uint8_t* p = f.bytes(data, picture_bytes(w, h, format));
    const uint32_t n = picture_bytes(w, h, format);
    int high = -1;
    if (format == 8) for (uint32_t i = 0; i < n; ++i) high = std::max(high, std::max(p[i] >> 4, p[i] & 15));
    else if (format == 9) for (uint32_t i = 0; i < n; ++i) high = std::max(high, (int)p[i]);
    else if (format == 10) for (uint32_t i = 0; i + 1 < n; i += 2) high = std::max(high, (p[i] << 8 | p[i + 1]) & 0x3FFF);
    *most = high;
    return true;
  }
  // HSD_TlutDesc: data, format, name, entries (u16). Each entry two bytes.
  bool palette(uint32_t at, int* entries) {
    *entries = 0;
    if (!f.bytes(at, 0x10)) return no("a palette's header runs past the file's end");
    const uint32_t n = f.u16(at + 0xC);
    uint32_t data = 0;
    if (f.u32(at + 4) > 2 || !n || n > 16384) return no("a palette has a format or a length the game doesn't use");
    bool there = false;
    if (!ptr(at, n * 2, &data, &there) || (!data && !there)) return no("a palette's colors run past the file's end");
    palettes.insert(at);
    *entries = (int)n;
    return true;
  }
  // HSD_TObjDesc (0x5C): next at 4, its picture 0x4C, palette 0x50, level settings 0x54, color stage 0x58.
  bool texture(uint32_t at) {
    for (int left = 16; at; --left) {
      if (left <= 0) return no("a material has too many textures");
      uint32_t next = 0, image = 0, tlut = 0, lod = 0, tev = 0;
      if (!f.bytes(at, 0x5C)) return no("a texture's settings run past the file's end");
      if (!ptr(at + 4, 0x5C, &next) || !ptr(at + 0x4C, 0x18, &image) || !ptr(at + 0x50, 0x10, &tlut) || !ptr(at + 0x54, 0x10, &lod) || !ptr(at + 0x58, 0x20, &tev)) return false;
      if (image) {
        int most = -1, entries = 0;
        if (!picture(image, &most)) return false;
        const uint32_t format = f.u32(image + 8);
        const bool indexed = format >= 8 && format <= 10;
        if (indexed && !tlut) return no("a texture of palette colors has no palette");
        if (tlut && !palette(tlut, &entries)) return false;
        if (indexed && most >= entries) return no("a texture names a color its palette hasn't got");
      }
      at = next;
    }
    return true;
  }

  // ---- polygons
  // Bytes of one vertex's value of an attribute, in an array or in the draw commands themselves. 0: not one the game has.
  static uint32_t element(uint32_t attr, uint32_t count, uint32_t type) {
    static constexpr uint32_t kBytes[5] = {1, 1, 2, 2, 4}, kColour[6] = {2, 3, 4, 2, 3, 4};
    if (attr == 9) return type <= 4 && count <= 1 ? (count ? 3 : 2) * kBytes[type] : 0;       // position
    if (attr == 10) return type <= 4 && count <= 1 ? (count ? 9 : 3) * kBytes[type] : 0;      // normal, or normal with its two tangents
    if (attr == 25) return type <= 4 ? 9 * kBytes[type] : 0;
    if (attr == 11 || attr == 12) return type <= 5 ? kColour[type] : 0;
    if (attr >= 13 && attr <= 20) return type <= 4 && count <= 1 ? (count ? 2 : 1) * kBytes[type] : 0;
    return 0;
  }
  // HSD_PObjDesc (0x18): next 4, vertex layout 8, flags (u16) 0xC, draw blocks (u16) 0xE, draw commands 0x10, and
  // at 0x14 its bones' lists (flags 0x2000), its shapes (0x1000) or one joint.
  bool polygons(uint32_t at) {
    for (; at;) {
      if (++meshes > kMeshesMost) return no("the model has too many meshes");
      uint32_t next = 0, layout = 0, list = 0, more = 0;
      if (!f.bytes(at, 0x18)) return no("a mesh runs past the file's end");
      const uint32_t flags = f.u16(at + 0xC), blocks = f.u16(at + 0xE), bytes = blocks * 32;
      bool list_there = false;
      if (!ptr(at + 4, 0x18, &next) || !ptr(at + 8, 0x18, &layout) || !ptr(at + 0x10, bytes ? bytes : 1, &list, &list_there) || !ptr(at + 0x14, 4, &more)) return false;
      if (!layout) return no("a mesh has no vertex layout");
      const uint32_t kind = flags & 0x3000;
      int bone_lists = -1;            // how many, when its vertices choose among them
      if (kind == 0x1000 || kind == 0x3000) return no("the model has morphing shapes, which a costume hasn't");
      if (kind == 0x2000) {
        if (!more) return no("a mesh's bones are missing");
        bone_lists = 0;
        for (uint32_t e = more;; e += 4, ++bone_lists) {
          uint32_t one = 0;
          if (bone_lists > 10) return no("a mesh has more bone lists than the game takes");
          if (!ptr(e, 8, &one)) return false;
          if (!one) break;
          for (int k = 0;; ++k, one += 8) {
            uint32_t joint = 0;
            if (k > 64) return no("a bone list has no end");
            if (!ptr(one, 0x40, &joint)) return false;
            if (!joint) break;
            bones.push_back(joint);
            if (!f.bytes(one, 16)) return no("a bone list runs past the file's end");
          }
        }
      } else if (more) {
        if (!f.bytes(more, 0x40)) return no("a mesh's joint is outside the file");
        bones.push_back(more);
      }
      // The layout: what each vertex in the draw commands holds, and each array's reach.
      struct Slot { uint32_t attr, width, data, stride, each; uint32_t highest; bool used, indexed; };
      std::vector<Slot> slots;
      uint32_t vertex = 0;
      for (int k = 0;; ++k) {
        const uint32_t e = layout + 0x18u * (uint32_t)k;
        if (k > 26 || !f.bytes(e, 4)) return no("a mesh's vertex layout has no end");
        const uint32_t attr = f.u32(e);
        if (attr == 0xFF) break;
        if (!f.bytes(e, 0x18)) return no("a mesh's vertex layout runs past the file's end");
        const uint32_t type = f.u32(e + 4), count = f.u32(e + 8), form = f.u32(e + 0xC), stride = f.u16(e + 0x12);
        Slot s{attr, 0, 0, stride, 0, 0, false, false};
        if (type == 0) continue;
        if (attr <= 8) { if (type != 1) return no("a mesh's vertex layout is one the game doesn't use"); s.width = 1; }
        else {
          s.each = element(attr, count, form);
          if (!s.each) return no("a mesh's vertex layout is one the game doesn't use");
          if (type == 1) s.width = s.each;
          else if (type == 2 || type == 3) {
            s.width = type - 1;
            bool there = false;
            if (!ptr(e + 0x14, s.each, &s.data, &there) || (!s.data && !there)) return no("a mesh's vertices are missing");
            s.indexed = true;
          } else return no("a mesh's vertex layout is one the game doesn't use");
        }
        vertex += s.width;
        slots.push_back(s);
      }
      if (blocks) {
        if ((!list && !list_there) || !vertex) return no("a mesh's draw commands are missing");
        const uint8_t* p = f.bytes(list, bytes);
        for (uint32_t i = 0; i < bytes;) {
          const uint8_t op = p[i];
          if (op == 0) { ++i; continue; }                              // padding
          if (op < 0x80 || op >= 0xC0 || (op & 7)) return no("a mesh's draw commands hold something other than polygons");
          if (i + 3 > bytes) return no("a mesh's draw commands are cut short");
          const uint32_t n = (uint32_t)p[i + 1] << 8 | p[i + 2];
          i += 3;
          if ((uint64_t)i + (uint64_t)n * vertex > bytes) return no("a mesh's draw commands are cut short");
          for (uint32_t v = 0; v < n; ++v)
            for (Slot& s : slots) {
              if (s.indexed) { const uint32_t index = s.width == 2 ? (uint32_t)p[i] << 8 | p[i + 1] : p[i]; s.highest = std::max(s.highest, index); s.used = true; }
              else if (s.attr == 0 && bone_lists >= 0 && (p[i] % 3 || p[i] / 3 >= (uint32_t)bone_lists)) return no("a vertex names a bone list its mesh hasn't got");
              i += s.width;
            }
        }
        for (const Slot& s : slots)
          if (s.indexed && s.used && ((uint64_t)s.highest * s.stride + s.each > f.size() || !f.bytes(s.data + s.highest * s.stride, s.each))) return no("a polygon names a vertex its mesh hasn't got");
      }
      at = next;
    }
    return true;
  }

  // HSD_MObjDesc (0x18): textures 8, material 0xC (0x14 bytes), render settings 0x10, pixel settings 0x14 (0xC).
  bool material(uint32_t at) {
    uint32_t tobj = 0, mat = 0, render = 0, pixel = 0;
    if (!f.bytes(at, 0x18)) return no("a material runs past the file's end");
    if (!ptr(at + 8, 0x5C, &tobj) || !ptr(at + 0xC, 0x14, &mat) || !ptr(at + 0x10, 4, &render) || !ptr(at + 0x14, 0xC, &pixel)) return false;
    if (!mat) return no("a material has no colors");
    return texture(tobj);
  }
  // HSD_DObjDesc (0x10): next 4, material 8, polygons 0xC.
  bool meshes_of(uint32_t at) {
    for (int left = 1024; at; --left) {
      if (left <= 0) return no("a joint has too many meshes");
      uint32_t next = 0, mobj = 0, pobj = 0;
      if (!f.bytes(at, 0x10)) return no("a mesh runs past the file's end");
      if (!ptr(at + 4, 0x10, &next) || !ptr(at + 8, 0x18, &mobj) || !ptr(at + 0xC, 0x18, &pobj)) return false;
      if (mobj && !material(mobj)) return false;
      if (!polygons(pobj)) return false;
      at = next;
    }
    return true;
  }
  // HSD_JObjDesc (0x40): flags 4, child 8, next 0xC, meshes 0x10 (a curve with flag 0x4000, particles with 0x20),
  // its turn, size and place at 0x14, the bind matrix 0x38 (0x30 bytes), constraints 0x3C.
  bool tree(uint32_t root) {
    std::vector<uint32_t> left{root};
    while (!left.empty()) {
      const uint32_t at = left.back();
      left.pop_back();
      if (!f.bytes(at, 0x40)) return no("a joint runs past the file's end");
      if (!joints.insert(at).second) return no("the skeleton loops back on itself");
      if ((int)joints.size() > kJointsMost) return no("the model has more joints than any fighter");
      const uint32_t flags = f.u32(at + 4);
      uint32_t child = 0, next = 0, dobj = 0, bind = 0, robj = 0;
      if (!ptr(at + 8, 0x40, &child) || !ptr(at + 0xC, 0x40, &next) || !ptr(at + 0x10, 0x10, &dobj) || !ptr(at + 0x38, 0x30, &bind) || !ptr(at + 0x3C, 4, &robj)) return false;
      if (flags & 0x4020) { if (dobj) return no("a joint holds a curve or particles, which a costume hasn't"); }
      else if (!meshes_of(dobj)) return false;
      if (robj) return no("a joint has constraints, which a costume hasn't");
      if (next) left.push_back(next);
      if (child) left.push_back(child);
    }
    for (uint32_t b : bones) if (!joints.count(b)) return no("a mesh hangs on a joint that isn't the model's");
    return true;
  }

  // ---- texture animations
  // HSD_AObjDesc (0x10): its tracks at 8. HSD_FObjDesc (0x14): next 0, bytes of keys 4, kind 0xC, the keys 0x10.
  bool tracks_of(uint32_t aobj, std::vector<std::pair<uint32_t, uint32_t>>* keys) {
    uint32_t fobj = 0;
    if (!f.bytes(aobj, 0x10)) return no("an animation runs past the file's end");
    if (!ptr(aobj + 8, 0x14, &fobj)) return false;
    for (; fobj;) {
      if (++tracks > kTracksMost) return no("the file has too many animation tracks");
      uint32_t next = 0, data = 0;
      const uint32_t bytes = f.u32(fobj + 4);
      if (bytes > f.size()) return no("an animation's keys run past the file's end");
      bool there = false;
      if (!ptr(fobj, 0x14, &next) || !ptr(fobj + 0x10, bytes ? bytes : 1, &data, &there)) return false;
      if (bytes && !data && !there) return no("an animation's keys are missing");
      if (keys) keys->push_back({fobj, bytes});
      fobj = next;
    }
    return true;
  }
  // One texture animation (HSD_TexAnim, 0x18: next 0, its tracks 8, its pictures 0xC and palettes 0x10, how many of
  // each as u16 at 0x14 and 0x16) of each material animation (0x10: next 0, tracks 4, texture animations 8, render
  // animation 0xC) of each joint (0xC: child 0, next 4, material animations 8). Collected in the tree's order.
  struct TexAnim { uint32_t at, pictures, palettes; std::vector<std::pair<uint32_t, uint32_t>> keys; };
  bool animations(uint32_t root, std::vector<TexAnim>& out) {
    std::unordered_set<uint32_t> seen;
    std::vector<uint32_t> left{root};
    while (!left.empty()) {
      const uint32_t at = left.back();
      left.pop_back();
      if (!f.bytes(at, 0xC)) return no("an animation runs past the file's end");
      if (!seen.insert(at).second || seen.size() > (size_t)kJointsMost) return no("the texture animations loop back on themselves");
      uint32_t child = 0, next = 0, mat = 0;
      if (!ptr(at, 0xC, &child) || !ptr(at + 4, 0xC, &next) || !ptr(at + 8, 0x10, &mat)) return false;
      for (int ml = 1024; mat; --ml) {
        if (ml <= 0) return no("a joint has too many animations");
        uint32_t mnext = 0, aobj = 0, tex = 0, render = 0;
        if (!ptr(mat, 0x10, &mnext) || !ptr(mat + 4, 0x10, &aobj) || !ptr(mat + 8, 0x18, &tex) || !ptr(mat + 0xC, 4, &render)) return false;
        if (aobj && !tracks_of(aobj, nullptr)) return false;
        if (render) return no("the file animates render settings, which a costume doesn't");
        for (int tl = 64; tex; --tl) {
          if (tl <= 0) return no("a material has too many texture animations");
          uint32_t tnext = 0, taobj = 0, images = 0, tluts = 0;
          const uint32_t ni = f.u16(tex + 0x14), nt = f.u16(tex + 0x16);
          if (!ptr(tex, 0x18, &tnext) || !ptr(tex + 8, 0x10, &taobj) || !ptr(tex + 0xC, ni ? ni * 4 : 1, &images) || !ptr(tex + 0x10, nt ? nt * 4 : 1, &tluts)) return false;
          if ((ni && !images) || (nt && !tluts) || ni > 256 || nt > 256) return no("a texture animation's pictures are missing");
          TexAnim t{tex, ni, nt, {}};
          for (uint32_t k = 0; k < ni; ++k) {
            uint32_t image = 0;
            int most = 0;
            if (!ptr(images + 4 * k, 0x18, &image) || !image || !picture(image, &most)) return no("a texture animation's picture is missing or not a texture");
          }
          for (uint32_t k = 0; k < nt; ++k) {
            uint32_t tlut = 0;
            int entries = 0;
            if (!ptr(tluts + 4 * k, 0x10, &tlut) || !tlut || !palette(tlut, &entries)) return no("a texture animation's palette is missing or not a palette");
          }
          if (taobj && !tracks_of(taobj, &t.keys)) return false;
          out.push_back(std::move(t));
          tex = tnext;
        }
        mat = mnext;
      }
      if (next) left.push_back(next);
      if (child) left.push_back(child);
    }
    return true;
  }
};

bool ends(const std::string& s, const char* with) {
  const size_t n = std::strlen(with);
  return s.size() >= n && s.compare(s.size() - n, n, with) == 0;
}
// 1: the model, 2: its texture animations, 0: something a costume hasn't.
int root_kind(const std::string& name) {
  if (ends(name, "_matanim_joint")) return 2;
  if (ends(name, "_joint") && name.find("anim") == std::string::npos) return 1;
  return 0;
}

struct Read {
  Walk walk;
  std::vector<uint32_t> models;
  std::vector<Walk::TexAnim> anims;
  bool has_anims = false;
  explicit Read(const DatFile& f) : walk(f) {}
  bool all() {
    if (!walk.archive()) return false;
    uint32_t anim = 0;
    for (const auto& r : walk.f.roots()) {
      const int k = root_kind(r.first);
      if (k == 1) models.push_back(r.second);          // the fighter's, then what it wears (Jigglypuff's and Pichu's headgear)
      else if (k == 2 && !has_anims) { anim = r.second; has_anims = true; }
      else return walk.no("the file holds something other than a costume's models and its texture animations");
    }
    if (models.empty() || models.size() > 4) return walk.no("the file has no model");
    if (root_kind(walk.f.roots()[0].first) != 1) return walk.no("the file's first root is not a model");
    for (uint32_t m : models) if (!walk.tree(m)) return false;
    return !has_anims || walk.animations(anim, anims);
  }
};

}  // namespace

bool opens(const DatFile& file, std::string* why) {
  Read r(file);
  const bool ok = r.all();
  if (why) *why = ok ? std::string() : r.walk.why;
  return ok;
}

Costume costume(const DatFile& file, const DatFile& disc) {
  Costume out;
  Read mine(file), theirs(disc);
  if (!mine.all()) { out.why = mine.walk.why; return out; }
  out.joints = (int)mine.walk.joints.size();
  out.meshes = mine.walk.meshes;
  out.textures = mine.walk.textures;
  if (!theirs.all()) { out.why = "the disc's own costume could not be read to compare with"; return out; }
  // The game takes a costume's roots by their place, and plays the disc's blinking and other texture animations on
  // it by number: so the same roots in the same order, and each texture animation with the disc's keys and at least
  // its pictures and palettes (a key names one by its number).
  if (file.roots().size() != disc.roots().size()) { out.why = "the file hasn't the roots the fighter's costume has"; return out; }
  for (size_t i = 0; i < file.roots().size(); ++i)
    if (root_kind(file.roots()[i].first) != root_kind(disc.roots()[i].first)) { out.why = "the file's roots are not in a costume's order"; return out; }
  if (mine.anims.size() != theirs.anims.size()) { out.why = "its texture animations are not the fighter's (eyes and the like)"; return out; }
  for (size_t i = 0; i < mine.anims.size(); ++i) {
    const Walk::TexAnim &a = mine.anims[i], &b = theirs.anims[i];
    bool same = a.pictures >= b.pictures && a.palettes >= b.palettes && a.keys.size() == b.keys.size();
    for (size_t k = 0; same && k < a.keys.size(); ++k) {
      const uint32_t fa = a.keys[k].first, fb = b.keys[k].first, n = a.keys[k].second;
      uint32_t da = 0, db = 0;
      same = n == b.keys[k].second && !std::memcmp(file.bytes(fa + 8, 8), disc.bytes(fb + 8, 8), 8) && (!n || (file.pointer(fa + 0x10, &da) && disc.pointer(fb + 0x10, &db) && !std::memcmp(file.bytes(da, n), disc.bytes(db, n), n)));
    }
    if (!same) { out.why = "its texture animations are not the fighter's (eyes and the like)"; return out; }
  }
  out.opens = true;
  std::vector<Write> moved;
  out.same_tree = mine.walk.joints.size() == theirs.walk.joints.size() && skeleton_of(disc, file, moved);
  out.moved = (int)moved.size();
  if (!out.same_tree) out.why = "its skeleton hasn't the fighter's joints";
  return out;
}

namespace {

uint32_t word(const std::vector<uint8_t>& b, size_t at) { return at + 4 <= b.size() ? (uint32_t)b[at] << 24 | (uint32_t)b[at + 1] << 16 | (uint32_t)b[at + 2] << 8 | b[at + 3] : 0u; }
void put(std::vector<uint8_t>& b, size_t at, uint32_t v) { b[at] = (uint8_t)(v >> 24); b[at + 1] = (uint8_t)(v >> 16); b[at + 2] = (uint8_t)(v >> 8); b[at + 3] = (uint8_t)v; }

// How many of a chain there are (`next` at +4: meshes, textures); -1 for one without an end.
int chain(const DatFile& f, uint32_t at) {
  int n = 0;
  for (; at; ++n) { uint32_t next = 0; if (n > 4096 || !f.bytes(at, 8)) return -1; f.pointer(at + 4, &next); at = next; }
  return n;
}
// Whether the file's joint tree can stand in for the disc's: the same tree, each joint placed and flagged as the
// disc's (but for what says how its meshes are drawn), with at least the disc's meshes and each mesh's textures.
const char* stands_in(const DatFile& disc, uint32_t a, const DatFile& file, uint32_t b, bool placed, bool meshes) {   // null: it can; else why not
  constexpr uint32_t kDrawn = 0x70000000u | 0x001C0000u | 0x00000380u;   // opaque / see-through / cut-out, of itself and below it; lit, textured, shiny
  std::vector<std::pair<uint32_t, uint32_t>> left{{a, b}};
  for (int n = 0; !left.empty(); ++n) {
    if (n > kJointsMost) return "too many joints";
    const auto [x, y] = left.back();
    left.pop_back();
    const uint8_t *p = disc.bytes(x, 0x40), *q = file.bytes(y, 0x40);
    if (!p || !q) return "a joint is outside the file";
    if (placed && std::memcmp(p + 0x14, q + 0x14, 0x24)) return "a joint is placed differently";
    const uint32_t fx = disc.u32(x + 4), fy = file.u32(y + 4);
    // Where the joints need not be where the disc's are, how they are placed in their parents (scaling, skeleton
    // marks) need not be the disc's either: only what the joint holds (meshes, a curve, particles) must be the same.
    if (placed ? (fx & ~kDrawn) != (fy & ~kDrawn) : (fx & 0x4020) != (fy & 0x4020)) return "a joint is of another kind";
    if (meshes && !(fx & 0x4020)) {   // meshes: the stage's code may reach the disc's by number
      uint32_t dx = 0, dy = 0;
      disc.pointer(x + 0x10, &dx); file.pointer(y + 0x10, &dy);
      const int nx = chain(disc, dx), ny = chain(file, dy);
      if (nx < 0 || ny < nx) return "a joint has fewer meshes";
      for (int i = 0; i < nx; ++i) {
        uint32_t mx = 0, my = 0, tx = 0, ty = 0, next = 0;
        disc.pointer(dx + 8, &mx); file.pointer(dy + 8, &my);
        if (mx && !my) return "a mesh has no material";
        if (mx) { disc.pointer(mx + 8, &tx); file.pointer(my + 8, &ty); if (chain(file, ty) < chain(disc, tx)) return "a mesh has fewer textures"; }
        disc.pointer(dx + 4, &next); dx = next;
        file.pointer(dy + 4, &next); dy = next;
      }
    }
    for (uint32_t k : {8u, 0xCu}) {
      uint32_t i = 0, j = 0;
      const bool hi = disc.pointer(x + k, &i), hj = file.pointer(y + k, &j);
      if (hi != hj) return "the joints are another tree";
      if (hi) left.push_back({i, j});
    }
  }
  return nullptr;
}
// A group's texture animations (the list at its +8: pointers, ended by none): each read whole. False: not sound.
bool group_anims(Walk& w, uint32_t list, std::vector<Walk::TexAnim>& out, int* entries) {
  *entries = 0;
  for (int i = 0; i < 33; ++i) {
    uint32_t one = 0;
    if (i == 32 || !w.ptr(list + 4u * (uint32_t)i, 0xC, &one)) return false;
    if (!one) return true;
    if (!w.animations(one, out)) return false;
    ++*entries;
  }
  return true;
}

}  // namespace

// The stages whose own code reaches a mesh, a material or a texture of the model by its number (the decomp's gr/:
// grizumi, grpstadium, grcastle, grcorneria, grrcruise, grinishie1, grpura, grbigblueroute, gricemt), by Slippi's id.
// Elsewhere the game only walks a joint's meshes, however many there are.
bool reaches_meshes(int stage) {
  for (int s : {2, 3, 4, 7, 11, 19, 23, 24, 25}) if (s == stage) return true;
  return stage < 0;                   // not known: as if it did
}

Stage stage(const std::vector<uint8_t>& file_bytes, const std::vector<uint8_t>& disc_bytes, const StageRules& rules, std::vector<uint8_t>* merged, std::vector<std::string>* notes) {
  Stage out;
  DatFile file, disc;
  if (!disc.load(disc_bytes)) { out.why = "the disc's own stage could not be read to compare with"; return out; }
  if (!file.load(file_bytes)) { out.why = "it is not a file the game can open"; return out; }
  { Walk w(file); if (!w.archive()) { out.why = w.why; return out; } }
  uint32_t dh = 0, fh = 0, dg = 0, fg = 0;
  if (!disc.root("map_head", &dh) || !disc.pointer(dh + 8, &dg)) { out.why = "the disc's own stage could not be read to compare with"; return out; }
  if (!file.root("map_head", &fh) || !file.bytes(fh, 0x10) || !file.pointer(fh + 8, &fg)) { out.why = "it is not a stage's file"; return out; }
  const uint32_t dn = std::min(disc.u32(dh + 0xC), 256u), fn = std::min(file.u32(fh + 0xC), 256u);
  if (!disc.bytes(dg, dn * 0x34) || !file.bytes(fg, fn * 0x34)) { out.why = "it is not a stage's file"; return out; }
  out.opens = true;
  out.groups = (int)dn;
  // The disc's file with the other's data after it: where a taken group then points.
  const uint32_t dsize = word(disc_bytes, 4), dreloc = word(disc_bytes, 8), fsize = word(file_bytes, 4), freloc = word(file_bytes, 8);
  const uint32_t base = (dsize + 31u) & ~31u;
  struct Take { uint32_t at, to; };   // a pointer of the disc's data, and where in the file's it leads now
  std::vector<Take> takes;
  for (uint32_t g = 0; g < std::min(dn, fn); ++g) {
    const uint32_t dd = dg + 0x34 * g, fd = fg + 0x34 * g;
    uint32_t dj = 0, fj = 0, shapes = 0, dm = 0, fm = 0;
    if (!disc.pointer(dd, &dj) || !file.pointer(fd, &fj) || disc.pointer(dd + 0xC, &shapes)) continue;   // (a group that morphs stays the disc's)
    Walk w(file);
    const char* no = nullptr;
    if (!w.tree(fj)) { if (notes) notes->push_back("part " + std::to_string(g + 1) + ": " + w.why); continue; }
    // Where its joints are matters when everyone must agree on them (a match with others), and always for a group
    // the stage ties to its floor and walls or lists joints of (its +0x20 and +0x2C tables).
    const bool bound = (int32_t)disc.u32(dd + 0x24) > 0 || (int32_t)disc.u32(dd + 0x30) > 0;
    if ((no = stands_in(disc, dj, file, fj, rules.with_others || bound, reaches_meshes(rules.stage))) != nullptr) { if (notes) notes->push_back("part " + std::to_string(g + 1) + ": " + no); continue; }
    takes.push_back({dd, fj});
    ++out.taken;
    // Its texture animations, where they are sound and keyed as the disc's; else the disc's go on, on the new look.
    if (disc.pointer(dd + 8, &dm) && file.pointer(fd + 8, &fm)) {
      Walk wd(disc), wf(file);
      std::vector<Walk::TexAnim> da, fa;
      int dc = 0, fc = 0;
      bool same = group_anims(wd, dm, da, &dc) && group_anims(wf, fm, fa, &fc) && dc == fc && da.size() == fa.size();
      for (size_t i = 0; same && i < da.size(); ++i) {
        same = fa[i].pictures >= da[i].pictures && fa[i].palettes >= da[i].palettes && fa[i].keys.size() == da[i].keys.size();
        for (size_t k = 0; same && k < da[i].keys.size(); ++k) {
          const uint32_t a = fa[i].keys[k].first, b = da[i].keys[k].first, n = fa[i].keys[k].second;
          uint32_t pa = 0, pb = 0;
          same = n == da[i].keys[k].second && !std::memcmp(file.bytes(a + 8, 8), disc.bytes(b + 8, 8), 8) && (!n || (file.pointer(a + 0x10, &pa) && disc.pointer(b + 0x10, &pb) && !std::memcmp(file.bytes(pa, n), disc.bytes(pb, n), n)));
        }
      }
      if (same) takes.push_back({dd + 8, fm});
    }
  }
  if (!out.taken) { out.why = "none of its parts has the stage's own joints"; return out; }
  if (!merged) return out;
  const size_t dtail = 0x20 + (size_t)dsize + 4 * (size_t)dreloc;   // the disc's roots and names: kept as they are
  std::vector<uint8_t>& m = *merged;
  m.assign(0x20, 0);
  m.insert(m.end(), disc_bytes.begin() + 0x20, disc_bytes.begin() + 0x20 + dsize);
  m.resize(0x20 + (size_t)base, 0);
  m.insert(m.end(), file_bytes.begin() + 0x20, file_bytes.begin() + 0x20 + fsize);
  for (uint32_t i = 0; i < freloc; ++i) {             // the file's own pointers, now further on
    const uint32_t at = word(file_bytes, 0x20 + (size_t)fsize + 4 * (size_t)i);
    put(m, 0x20 + (size_t)base + at, word(file_bytes, 0x20 + (size_t)at) + base);
  }
  for (const Take& t : takes) put(m, 0x20 + (size_t)t.at, base + t.to);
  for (uint32_t i = 0; i < dreloc; ++i) { m.resize(m.size() + 4); put(m, m.size() - 4, word(disc_bytes, 0x20 + (size_t)dsize + 4 * (size_t)i)); }
  for (uint32_t i = 0; i < freloc; ++i) { m.resize(m.size() + 4); put(m, m.size() - 4, word(file_bytes, 0x20 + (size_t)fsize + 4 * (size_t)i) + base); }
  m.insert(m.end(), disc_bytes.begin() + (std::ptrdiff_t)dtail, disc_bytes.end());
  put(m, 0, (uint32_t)m.size());
  put(m, 4, base + fsize);
  put(m, 8, dreloc + freloc);
  put(m, 12, word(disc_bytes, 12));
  put(m, 16, word(disc_bytes, 16));
  return out;
}

}  // namespace cosmetics::check
