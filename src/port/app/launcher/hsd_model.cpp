// Melee's 3D models drawn by the launcher (hsd_model.h). Layouts are the HSD descriptors as the
// game's archives store them (sysdolphin/baselib: jobj.h, dobj.h, mobj.h, tobj.h, pobj.h); register
// layouts are the ones gx_core decodes (Dolphin's BPMemory / CPMemory / XFMemory).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "hsd_model.h"
#include "hsd_anim.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>

namespace launcher {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr uint32_t kFormat = 1;               // VAT slot for models (the 2D canvas uses 0)
constexpr uint32_t kIdentityTexMtx = 60;      // GX_IDENTITY
constexpr uint32_t kClamp = 1u << 19;

// HSD flags.
constexpr uint32_t JOBJ_SKELETON = 1u << 3, JOBJ_SKELETON_ROOT = 1u << 2, JOBJ_HIDDEN = 1u << 4, JOBJ_PTCL = 1u << 5,
                   JOBJ_SPLINE = 1u << 14, JOBJ_INSTANCE = 1u << 12;
constexpr uint32_t RENDER_VERTEX = 1u << 1, RENDER_DIFFUSE = 1u << 2, RENDER_XLU = 1u << 30, RENDER_NO_ZUPDATE = 1u << 29, RENDER_ZMODE_ALWAYS = 1u << 27, RENDER_SHADOW = 1u << 26;
constexpr uint16_t POBJ_TYPE_MASK = 0x3000, POBJ_SKIN = 0, POBJ_SHAPEANIM = 0x1000, POBJ_ENVELOPE = 0x2000;
constexpr uint32_t TOBJ_COLORMAP_MASK = 0xF0000, TOBJ_ALPHAMAP_MASK = 0xF00000;
enum ColorMap : uint32_t { CM_NONE = 0, CM_ALPHA_MASK = 1, CM_RGB_MASK = 2, CM_BLEND = 3, CM_MODULATE = 4, CM_REPLACE = 5, CM_PASS = 6,
                           CM_ADD = 7, CM_SUB = 8 };

float f32(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }
uint32_t color_env(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return d | (c << 4) | (b << 8) | (a << 12) | kClamp; }
uint32_t alpha_env(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return (d << 4) | (c << 7) | (b << 10) | (a << 13) | kClamp; }
uint32_t rgba(const uint8_t c[4]) { return (uint32_t)c[0] << 24 | (uint32_t)c[1] << 16 | (uint32_t)c[2] << 8 | c[3]; }

// A 3x4 matrix as the XF takes it (row-major, 12 floats).
// displayfunc.c's billboards (mkBillBoardMtx, mkVBillBoardMtx, mkHBillBoardMtx, mkRBillBoardMtx):
// a view matrix `src` turned to face the camera, keeping its place and its axes' lengths.
Mtx34 position_mtx(const Mtx34& src, uint32_t flags, float rot_z) {
  const uint32_t kind = flags & 0xE00u;
  if (!kind) return src;
  const bool persp = (flags & 0x2000u) != 0;
  auto col = [&](int k) { return std::array<float, 3>{src.m[0][k], src.m[1][k], src.m[2][k]}; };
  auto mag = [](const std::array<float, 3>& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
  auto cross = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return std::array<float, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  };
  Mtx34 dst = src;
  auto set = [&](int k, const std::array<float, 3>& v, float s) { for (int r = 0; r < 3; ++r) dst.m[r][k] = v[(size_t)r] * s; };
  const std::array<float, 3> pos = col(3), z1{0, 0, 1}, y1{0, 1, 0};
  switch (kind) {
    case 0x200: {   // mkBillBoardMtx
      const float sx = mag(col(0)), sz0 = mag(col(2));
      std::array<float, 3> ay = col(1), ax, az;
      const float sy = mag(ay);
      float sz = sz0;
      if (persp) { ax = cross(pos, ay); ay = cross(ax, pos); az = pos; sz /= -mag(az); }
      else { ax = cross(ay, z1); ay = cross(z1, ax); az = z1; }
      const float mx = mag(ax), my = mag(ay);
      if (mx < 1e-12f || my < 1e-12f) return src;
      set(0, ax, sx / mx); set(1, ay, sy / my); set(2, az, sz);
      break;
    }
    case 0x400: {   // mkVBillBoardMtx
      const std::array<float, 3> ay = col(1);
      const float sx = mag(col(0)), sz = mag(col(2));
      const std::array<float, 3> ax = persp ? cross(pos, ay) : cross(ay, z1), az = cross(ax, ay);
      if (mag(ax) < 1e-12f || mag(az) < 1e-12f) return src;
      set(0, ax, sx / mag(ax)); set(1, ay, 1.0f); set(2, az, sz / mag(az));
      break;
    }
    case 0x600: {   // mkHBillBoardMtx
      const std::array<float, 3> ax = col(0);
      const float sy = mag(col(1)), sz = mag(col(2));
      std::array<float, 3> az;
      if (persp) {
        std::array<float, 3> uy;
        uy[1] = std::sqrt(pos[0] * pos[0] + pos[2] * pos[2]);
        if (uy[1] < 1e-12f) return src;
        uy[0] = -pos[1] / uy[1] * pos[0];
        uy[2] = -pos[1] / uy[1] * pos[2];
        az = cross(ax, uy);
      } else {
        az = cross(ax, y1);
      }
      const std::array<float, 3> ay = cross(az, ax);
      if (mag(ay) < 1e-12f || mag(az) < 1e-12f) return src;
      set(0, ax, 1.0f); set(1, ay, sy / mag(ay)); set(2, az, sz / mag(az));
      break;
    }
    case 0x800: {   // mkRBillBoardMtx: its own turn about the view's z, its scale
      const float sx = mag(col(0)), sy = mag(col(1)), sz = mag(col(2));
      const float c = std::cos(rot_z), s = std::sin(rot_z);
      dst.m[0][0] = c * sx; dst.m[0][1] = -s * sy; dst.m[0][2] = 0;
      dst.m[1][0] = s * sx; dst.m[1][1] = c * sy; dst.m[1][2] = 0;
      dst.m[2][0] = 0; dst.m[2][1] = 0; dst.m[2][2] = sz;
      break;
    }
    default: break;
  }
  return dst;
}
void load_pos(Canvas& c, int slot, const Mtx34& m) { c.xff((uint16_t)(slot * 12), &m.m[0][0], 12); }
void load_nrm(Canvas& c, int slot, const Mtx34& m) {
  // Inverse transpose of the upper 3x3.
  const Mtx34 inv = m.inverse();
  float n[9];
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 3; ++k) n[r * 3 + k] = inv.m[k][r];
  c.xff((uint16_t)(0x400 + slot * 9), n, 9);
}
// The same inverse transpose as a texture matrix (3x4, no translation): HSD's normal projection.
void load_nrm_tex(Canvas& c, int row, const Mtx34& m) {
  const Mtx34 inv = m.inverse();
  float n[12];
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 3; ++k) n[r * 4 + k] = inv.m[k][r];
    n[r * 4 + 3] = 0;
  }
  c.xff((uint16_t)(row * 4), n, 12);
}
}  // namespace

// ---------------------------------------------------------------- matrices
Mtx34 Mtx34::srt(const float s[3], const float r[3], const float t[3]) {
  const float sx = std::sin(r[0]), cx = std::cos(r[0]), sy = std::sin(r[1]), cy = std::cos(r[1]), sz = std::sin(r[2]), cz = std::cos(r[2]);
  Mtx34 o;
  o.m[0][0] = cz * (s[0] * cy);
  o.m[1][0] = sz * (s[0] * cy);
  o.m[2][0] = -s[0] * sy;
  o.m[0][1] = s[1] * (cz * sx * sy - cx * sz);
  o.m[1][1] = s[1] * (sz * sx * sy + cx * cz);
  o.m[2][1] = cy * (s[1] * sx);
  o.m[0][2] = s[2] * (cz * cx * sy + sx * sz);
  o.m[1][2] = s[2] * (sz * cx * sy - sx * cz);
  o.m[2][2] = cy * (s[2] * cx);
  o.m[0][3] = t[0]; o.m[1][3] = t[1]; o.m[2][3] = t[2];
  return o;
}

Mtx34 Mtx34::operator*(const Mtx34& b) const {
  Mtx34 o;
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 4; ++k) o.m[r][k] = m[r][0] * b.m[0][k] + m[r][1] * b.m[1][k] + m[r][2] * b.m[2][k];
    o.m[r][3] += m[r][3];
  }
  return o;
}

Mtx34 Mtx34::inverse() const {
  const float a = m[0][0], b = m[0][1], c = m[0][2], d = m[1][0], e = m[1][1], f = m[1][2], g = m[2][0], h = m[2][1], i = m[2][2];
  const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
  Mtx34 o;
  if (std::fabs(det) < 1e-12f) return o;
  const float k = 1.0f / det;
  o.m[0][0] = (e * i - f * h) * k; o.m[0][1] = (c * h - b * i) * k; o.m[0][2] = (b * f - c * e) * k;
  o.m[1][0] = (f * g - d * i) * k; o.m[1][1] = (a * i - c * g) * k; o.m[1][2] = (c * d - a * f) * k;
  o.m[2][0] = (d * h - e * g) * k; o.m[2][1] = (b * g - a * h) * k; o.m[2][2] = (a * e - b * d) * k;
  for (int r = 0; r < 3; ++r) o.m[r][3] = -(o.m[r][0] * m[0][3] + o.m[r][1] * m[1][3] + o.m[r][2] * m[2][3]);
  return o;
}

void Mtx34::apply(const float in[3], float out[3]) const {
  for (int r = 0; r < 3; ++r) out[r] = m[r][0] * in[0] + m[r][1] * in[1] + m[r][2] * in[2] + m[r][3];
}

Mtx34 View3D::look_at(const float eye[3], const float at[3], float roll) {
  float zv[3] = {eye[0] - at[0], eye[1] - at[1], eye[2] - at[2]};
  auto norm = [](float v[3]) { const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-9f) { v[0] /= l; v[1] /= l; v[2] /= l; } };
  norm(zv);
  float up[3] = {-std::sin(roll), std::cos(roll), 0};
  float xv[3] = {up[1] * zv[2] - up[2] * zv[1], up[2] * zv[0] - up[0] * zv[2], up[0] * zv[1] - up[1] * zv[0]};
  norm(xv);
  const float yv[3] = {zv[1] * xv[2] - zv[2] * xv[1], zv[2] * xv[0] - zv[0] * xv[2], zv[0] * xv[1] - zv[1] * xv[0]};
  Mtx34 v;
  for (int k = 0; k < 3; ++k) { v.m[0][k] = xv[k]; v.m[1][k] = yv[k]; v.m[2][k] = zv[k]; }
  v.m[0][3] = -(xv[0] * eye[0] + xv[1] * eye[1] + xv[2] * eye[2]);
  v.m[1][3] = -(yv[0] * eye[0] + yv[1] * eye[1] + yv[2] * eye[2]);
  v.m[2][3] = -(zv[0] * eye[0] + zv[1] * eye[1] + zv[2] * eye[2]);
  return v;
}

// ---------------------------------------------------------------- loading
int HsdModel::joint_at(uint32_t offset) const {
  for (size_t i = 0; i < joints_.size(); ++i) if (joints_[i].offset == offset) return (int)i;
  return -1;
}

void HsdModel::read_joint(const Archive& a, uint32_t at, int parent) {
  // Siblings in a loop, children by recursion (trees are shallow; fighters ~ 100 joints).
  for (int guard = 0; guard < 4096; ++guard) {
    Joint j;
    j.offset = at;
    j.parent = parent;
    uint32_t w = 0;
    a.u32(at + 4, &j.flags);
    for (int k = 0; k < 3; ++k) {
      a.u32(at + 0x14 + 4 * k, &w); j.rot[k] = f32(w);
      a.u32(at + 0x20 + 4 * k, &w); j.scale[k] = f32(w);
      a.u32(at + 0x2C + 4 * k, &w); j.pos[k] = f32(w);
    }
    uint32_t inv = 0;
    if (a.pointer(at + 0x38, &inv)) {
      j.has_inverse_bind = true;
      for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 4; ++k) { a.u32(inv + (uint32_t)(r * 16 + k * 4), &w); j.inverse_bind.m[r][k] = f32(w); }
    }
    j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
    const int index = (int)joints_.size();
    joints_.push_back(j);
    uint32_t dobj = 0;
    if (!(j.flags & (JOBJ_SPLINE | JOBJ_PTCL | JOBJ_INSTANCE)) && a.pointer(at + 0x10, &dobj)) read_dobj(a, dobj, index);
    uint32_t child = 0, next = 0;
    if (a.pointer(at + 0x08, &child)) read_joint(a, child, index);
    if (!a.pointer(at + 0x0C, &next)) break;
    at = next;
  }
}

void HsdModel::read_dobj(const Archive& a, uint32_t at, int joint) {
  for (int guard = 0; guard < 1024; ++guard) {
    DObj d;
    d.joint = joint;
    uint32_t mobj = 0, pobj = 0, w = 0;
    if (a.pointer(at + 0x08, &mobj)) {
      MObj& m = d.material;
      m.desc = mobj;
      a.u32(mobj + 0x04, &m.render_mode);
      d.pass = !(m.render_mode & RENDER_XLU) ? View3D::kSolid : m.render_mode & RENDER_NO_ZUPDATE ? View3D::kClear : View3D::kCutOut;   // HSD_DObjLoad
      uint32_t mat = 0;
      if (a.pointer(mobj + 0x0C, &mat)) {
        m.colours = mat;
        if (const uint8_t* b = a.bytes(mat, 20)) {
          std::memcpy(m.ambient, b, 4); std::memcpy(m.diffuse, b + 4, 4); std::memcpy(m.specular, b + 8, 4);
          a.u32(mat + 0x0C, &w); m.alpha = f32(w);
          a.u32(mat + 0x10, &w); m.shininess = f32(w);
        }
      }
      uint32_t pe = 0;
      if (a.pointer(mobj + 0x14, &pe)) {
        if (const uint8_t* b = a.bytes(pe, 12)) {
          m.has_pe = true;
          m.pe_flags = b[0]; m.alpha_ref0 = b[1]; m.alpha_ref1 = b[2]; m.dst_alpha = b[3]; m.blend_type = b[4];
          m.src_factor = b[5]; m.dst_factor = b[6]; m.logic_op = b[7]; m.z_comp = b[8]; m.alpha_comp0 = b[9]; m.alpha_op = b[10];
          m.alpha_comp1 = b[11];
        }
      }
      uint32_t t = 0;
      for (bool more = a.pointer(mobj + 0x08, &t); more && m.textures.size() < 8; more = a.pointer(t + 0x04, &t)) {
        TObj o;
        a.u32(t + 0x08, &o.texmap);
        a.u32(t + 0x0C, &o.source);
        for (int k = 0; k < 3; ++k) {
          a.u32(t + 0x10 + 4 * k, &w); o.rot[k] = f32(w);
          a.u32(t + 0x1C + 4 * k, &w); o.scale[k] = f32(w);
          a.u32(t + 0x28 + 4 * k, &w); o.trans[k] = f32(w);
        }
        a.u32(t + 0x34, &o.wrap_s);
        a.u32(t + 0x38, &o.wrap_t);
        if (const uint8_t* b = a.bytes(t + 0x3C, 2)) { o.repeat_s = std::max<uint32_t>(1, b[0]); o.repeat_t = std::max<uint32_t>(1, b[1]); }
        a.u32(t + 0x40, &o.flags);
        a.u32(t + 0x44, &w); o.blending = f32(w);
        a.u32(t + 0x48, &o.mag_filter);
        uint32_t img = 0, data = 0, tl = 0, tdata = 0;
        bool have_image = false;   // by the pointer, not its value: an image can sit at offset 0 (GrIz.dat's Asiba2)
        if (a.pointer(t + 0x4C, &img) && a.pointer(img, &data)) {
          have_image = true;
          uint16_t wv = 0, hv = 0;
          a.u16(img + 4, &wv); a.u16(img + 6, &hv);
          o.image = data; o.width = wv; o.height = hv;
          a.u32(img + 8, &o.format);
        }
        if (a.pointer(t + 0x50, &tl) && a.pointer(tl, &tdata)) {
          uint16_t n = 0;
          o.tlut = tdata;
          a.u32(tl + 4, &o.tlut_format);
          a.u16(tl + 0x0C, &n);
          o.tlut_entries = n;
        }
        uint32_t tv = 0;
        if (a.pointer(t + 0x58, &tv)) {
          if (const uint8_t* b = a.bytes(tv, 0x20)) {
            TObj::Tev& e = o.tev;
            e.on = true;
            e.at = tv;
            e.color_op = b[0]; e.alpha_op = b[1]; e.color_bias = b[2]; e.alpha_bias = b[3];
            e.color_scale = b[4]; e.alpha_scale = b[5]; e.color_clamp = b[6]; e.alpha_clamp = b[7];
            for (int k = 0; k < 4; ++k) { e.color_in[k] = b[8 + k]; e.alpha_in[k] = b[12 + k]; e.konst[k] = b[16 + k]; e.tev0[k] = b[20 + k]; e.tev1[k] = b[24 + k]; }
            e.active = (uint32_t)b[28] << 24 | (uint32_t)b[29] << 16 | (uint32_t)b[30] << 8 | b[31];
          }
        }
        if (have_image && o.width && o.height) m.textures.push_back(o);
      }
    }
    for (bool more = a.pointer(at + 0x0C, &pobj); more; more = a.pointer(pobj + 0x04, &pobj)) {
      PObj p;
      a.u16(pobj + 0x0C, &p.flags);
      uint16_t blocks = 0;
      a.u16(pobj + 0x0E, &blocks);
      p.list_size = (uint32_t)blocks * 32;
      a.pointer(pobj + 0x10, &p.list);
      uint32_t attrs = 0;
      if (a.pointer(pobj + 0x08, &attrs)) {
        for (int k = 0; k < 26; ++k) {
          const uint32_t e = attrs + (uint32_t)k * 0x18;
          Attr at2;
          a.u32(e, &at2.attr);
          if (at2.attr == 0xFF) break;
          a.u32(e + 4, &at2.type); a.u32(e + 8, &at2.count); a.u32(e + 12, &at2.comp);
          if (const uint8_t* b = a.bytes(e + 16, 4)) { at2.frac = b[0]; at2.stride = (uint32_t)b[2] << 8 | b[3]; }
          at2.has_data = a.pointer(e + 20, &at2.data);
          p.attrs.push_back(at2);
        }
      }
      const uint16_t type = p.flags & POBJ_TYPE_MASK;
      uint32_t u = 0;
      if (type == POBJ_ENVELOPE && a.pointer(pobj + 0x14, &u)) {
        for (uint32_t k = 0; k < 64; ++k) {
          uint32_t list = 0;
          if (!a.pointer(u + 4 * k, &list)) break;
          Envelope env;
          for (uint32_t n = 0; n < 16; ++n) {
            uint32_t jp = 0, wv = 0;
            if (!a.pointer(list + 8 * n, &jp)) break;
            a.u32(list + 8 * n + 4, &wv);
            env.parts.push_back({(int)jp, f32(wv)});   // joint offsets, turned into indices after the tree is read
          }
          p.envelopes.push_back(env);
        }
      } else if (type == POBJ_SKIN && a.pointer(pobj + 0x14, &u)) {
        p.joint = -(int)u - 1;   // offset, resolved later
      } else if (type == POBJ_SHAPEANIM && a.pointer(pobj + 0x14, &u)) {
        p.shape = u;
      }
      if (p.list && p.list_size) d.pobjs.push_back(std::move(p));
    }
    dobjs_.push_back(std::move(d));
    uint32_t next = 0;
    if (!a.pointer(at + 0x04, &next)) break;
    at = next;
  }
}

bool HsdModel::load(Canvas& canvas, const Archive& archive, const char* root) {
  uint32_t at = 0;
  if (!archive.root(root, &at)) { joints_.clear(); dobjs_.clear(); base_ = 0; return false; }
  return load_at(canvas, archive, at);
}

bool HsdModel::load_at(Canvas& canvas, const Archive& archive, uint32_t at, uint32_t shared_base) {
  joints_.clear();
  dobjs_.clear();
  base_ = 0;
  if (!archive.bytes(at, 0x40)) return false;
  read_joint(archive, at, -1);
  if (joints_.empty()) return false;
  // Joint offsets in envelopes and shared-vertex meshes become indices.
  for (DObj& d : dobjs_)
    for (PObj& p : d.pobjs) {
      for (Envelope& e : p.envelopes)
        for (auto& part : e.parts) part.first = joint_at((uint32_t)part.first);
      if (p.joint < 0) p.joint = joint_at((uint32_t)(-(p.joint + 1)));
    }
  base_ = shared_base ? shared_base : canvas.upload_raw(archive.bytes(0, archive.size()), archive.size());
  // Morphing meshes: their own blended position and normal arrays, at the first shape until animated.
  if (base_)
    for (DObj& d : dobjs_)
      for (PObj& p : d.pobjs) {
        if (!p.shape) continue;
        uint32_t nv = 0, nn = 0, ndesc = 0, nattr = 0;
        archive.u32(p.shape + 4, &nv);
        archive.u32(p.shape + 0x10, &nn);
        if (nv == 0 || nv > 65536) { p.shape = 0; continue; }
        const std::vector<uint8_t> zero((size_t)std::max(nv, nn) * 12, 0);
        p.shape_pos = canvas.upload_raw(zero.data(), (size_t)nv * 12);
        if (nn && nn <= 65536 && archive.pointer(p.shape + 0x14, &ndesc) && archive.u32(ndesc, &nattr) && nattr == 10)
          p.shape_nrm = canvas.upload_raw(zero.data(), (size_t)nn * 12);   // GX_VA_NRM only; NBT keeps the mesh's own
        if (!p.shape_pos) { p.shape = 0; continue; }
        blend_shape(canvas, archive, p);
      }
  reset_pose();
  compute();
  return base_ != 0;
}

// pobj.c get_shape_vertex_xyz / get_shape_normal_xyz: element `i` of shape `shape` of a shape set's
// list (`desc`: an HSD_VtxDescList entry; `lists`: one index list per shape).
static bool shape_xyz(const Archive& a, uint32_t desc, uint32_t lists, uint32_t shape, uint32_t i, float out[3]) {
  uint32_t list = 0, data = 0, type = 0, comp = 0;
  if (!a.pointer(lists + 4 * shape, &list) || !a.pointer(desc + 20, &data)) return false;
  a.u32(desc + 4, &type);
  a.u32(desc + 12, &comp);
  const uint8_t* fs = a.bytes(desc + 16, 4);
  if (!fs) return false;
  const uint32_t frac = fs[0], stride = (uint32_t)fs[2] << 8 | fs[3];
  uint32_t idx = 0;
  if (type == 3) { const uint8_t* b = a.bytes(list + 2 * i, 2); if (!b) return false; idx = (uint32_t)b[0] << 8 | b[1]; }
  else { const uint8_t* b = a.bytes(list + i, 1); if (!b) return false; idx = b[0]; }
  const uint32_t at = data + idx * stride;
  const float scale = (float)(1u << (frac & 31));
  for (int k = 0; k < 3; ++k) {
    switch (comp) {
      case 0: { const uint8_t* b = a.bytes(at + (uint32_t)k, 1); if (!b) return false; out[k] = (float)b[0] / scale; break; }
      case 1: { const uint8_t* b = a.bytes(at + (uint32_t)k, 1); if (!b) return false; out[k] = (float)(int8_t)b[0] / scale; break; }
      case 2: { const uint8_t* b = a.bytes(at + 2 * (uint32_t)k, 2); if (!b) return false; out[k] = (float)(uint16_t)(b[0] << 8 | b[1]) / scale; break; }
      case 3: { const uint8_t* b = a.bytes(at + 2 * (uint32_t)k, 2); if (!b) return false; out[k] = (float)(int16_t)(b[0] << 8 | b[1]) / scale; break; }
      case 4: { uint32_t w = 0; if (!a.u32(at + 4 * (uint32_t)k, &w)) return false; out[k] = f32(w); break; }
      default: return false;
    }
  }
  return true;
}

// pobj.c drawShapeAnim: the blended positions (and normals) into the mesh's own arrays.
void HsdModel::blend_shape(Canvas& canvas, const Archive& a, PObj& p) {
  uint16_t flags = 0, nb_shape = 0;
  uint32_t nv = 0, nn = 0, vdesc = 0, vlists = 0, ndesc = 0, nlists = 0;
  a.u16(p.shape, &flags);
  a.u16(p.shape + 2, &nb_shape);
  a.u32(p.shape + 4, &nv);
  a.u32(p.shape + 0x10, &nn);
  if (!nb_shape || !a.pointer(p.shape + 8, &vdesc) || !a.pointer(p.shape + 0x0C, &vlists)) return;
  const bool additive = (flags & 2) != 0;
  auto blend_list = [&](uint32_t desc, uint32_t lists, uint32_t n, uint32_t into) {
    std::vector<uint8_t> out((size_t)n * 12, 0);
    float bl = p.shape_blend.empty() ? 0.0f : p.shape_blend[0];
    const int id = std::min(std::max(0, (int)bl), (int)nb_shape - 1);
    const float t = std::min(std::max(0.0f, bl - (float)id), 1.0f);
    const uint32_t id1 = (uint32_t)std::min(id + 1, (int)nb_shape - 1);
    for (uint32_t i = 0; i < n; ++i) {
      float v[3] = {}, s[3] = {};
      if (!shape_xyz(a, desc, lists, additive ? 0u : (uint32_t)id, i, v)) continue;
      if (additive) {
        for (uint32_t j = 0; j < nb_shape; ++j) {
          const float b = std::max(0.0f, j < p.shape_blend.size() ? p.shape_blend[j] : 0.0f);
          if (b != 0 && shape_xyz(a, desc, lists, j + 1, i, s)) for (int k = 0; k < 3; ++k) v[k] += s[k] * b;
        }
      } else if (t != 0 && shape_xyz(a, desc, lists, id1, i, s)) {
        for (int k = 0; k < 3; ++k) v[k] = (s[k] - v[k]) * t + v[k];
      }
      for (int k = 0; k < 3; ++k) {
        uint32_t w;
        std::memcpy(&w, &v[k], 4);
        uint8_t* o = &out[(size_t)i * 12 + 4 * (size_t)k];
        o[0] = (uint8_t)(w >> 24); o[1] = (uint8_t)(w >> 16); o[2] = (uint8_t)(w >> 8); o[3] = (uint8_t)w;
      }
    }
    canvas.rewrite(into, out.data(), out.size());
  };
  blend_list(vdesc, vlists, nv, p.shape_pos);
  if (p.shape_nrm && a.pointer(p.shape + 0x14, &ndesc) && a.pointer(p.shape + 0x18, &nlists)) blend_list(ndesc, nlists, nn, p.shape_nrm);
}

void HsdModel::apply_shape_animation(Canvas& canvas, const Archive& a, uint32_t shapeanim_joint, float frame) {
  // The joints in tree order (as read), with the meshes of each; ShapeAnimJoint: child, next,
  // ShapeAnimDObj list (next, ShapeAnim list), ShapeAnim: next, AObjDesc (one per POBJ in order).
  std::vector<std::vector<size_t>> meshes(joints_.size());
  for (size_t i = 0; i < dobjs_.size(); ++i)
    if (dobjs_[i].joint >= 0 && (size_t)dobjs_[i].joint < meshes.size()) meshes[(size_t)dobjs_[i].joint].push_back(i);
  auto f32at = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); return f32(w); };
  int joint = 0;
  std::function<void(uint32_t)> walk = [&](uint32_t sj) {
    for (int guard = 0; guard < 4096 && joint < (int)joints_.size(); ++guard) {
      const int here = joint++;
      uint32_t sd = 0;
      size_t m = 0;
      for (bool more = a.pointer(sj + 8, &sd); more && m < meshes[(size_t)here].size(); more = a.pointer(sd, &sd), ++m) {
        DObj& d = dobjs_[meshes[(size_t)here][m]];
        uint32_t sa = 0;
        size_t k = 0;
        for (bool more2 = a.pointer(sd + 4, &sa); more2 && k < d.pobjs.size(); more2 = a.pointer(sa, &sa), ++k) {
          PObj& p = d.pobjs[k];
          uint32_t aobj = 0, fobj = 0, aflags = 0;
          if (!p.shape || !a.pointer(sa + 4, &aobj)) continue;
          a.u32(aobj, &aflags);
          const float end = f32at(aobj + 4);
          const bool loops = (aflags & 0x20000000u) != 0;   // AOBJ_ANIM_LOOP
          const float t = loops && end > 0 ? std::fmod(std::max(0.0f, frame), end) : std::min(std::max(0.0f, frame), std::max(end, 0.0f));
          bool changed = false;
          for (bool more3 = a.pointer(aobj + 8, &fobj); more3; more3 = a.pointer(fobj, &fobj)) {
            uint32_t length = 0, data = 0;
            a.u32(fobj + 4, &length);
            const uint8_t* h = a.bytes(fobj + 0x0C, 3);
            if (!h || !a.pointer(fobj + 0x10, &data)) continue;
            const uint8_t* b = a.bytes(data, length);
            if (!b || f32at(fobj + 8) + t < 0) continue;   // not begun yet
            const float v = evaluate_track(b, length, (int16_t)f32at(fobj + 8), h[1], h[2], t);
            uint16_t sflags = 0;
            a.u16(p.shape, &sflags);
            const size_t slot = (sflags & 2) ? (size_t)std::max(0, (int)h[0] - 2) : 0;   // ADDITIVE: HSD_A_S_W0 + n
            if (slot >= 64) continue;
            if (p.shape_blend.size() <= slot) p.shape_blend.resize(slot + 1, 0.0f);
            if (p.shape_blend[slot] != v) { p.shape_blend[slot] = v; changed = true; }
          }
          if (changed) blend_shape(canvas, a, p);
        }
      }
      uint32_t child = 0, next = 0;
      if (a.pointer(sj, &child)) walk(child);
      if (!a.pointer(sj + 4, &next)) return;
      sj = next;
    }
  };
  walk(shapeanim_joint);
}

void HsdModel::apply_texture_animation(const Archive& a, uint32_t matanim_joint, float frame, bool loop, size_t first_joint, bool siblings, bool below) {
  // The joints in tree order (as read), with the k-th mesh of each.
  std::vector<std::vector<size_t>> meshes(joints_.size());
  for (size_t i = 0; i < dobjs_.size(); ++i)
    if (dobjs_[i].joint >= 0 && (size_t)dobjs_[i].joint < meshes.size()) meshes[(size_t)dobjs_[i].joint].push_back(i);
  auto f32at = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); return f32(w); };
  int joint = (int)first_joint;
  std::function<void(uint32_t, bool)> walk = [&](uint32_t mj, bool top) {
    for (int guard = 0; guard < 4096 && joint < (int)joints_.size(); ++guard) {
      const int here = joint++;
      // Its MatAnims, one per mesh of the joint, in order; each with its TexAnims (by texture map).
      uint32_t ma = 0;
      size_t k = 0;
      for (bool more = a.pointer(mj + 8, &ma); more; more = a.pointer(ma, &ma), ++k) {
        if (k >= meshes[(size_t)here].size()) break;
        MObj& m = dobjs_[meshes[(size_t)here][k]].material;
        apply_matanim_colours(a, ma, m, frame, loop);
        uint32_t ta = 0;
        for (bool t = a.pointer(ma + 8, &ta); t; t = a.pointer(ta, &ta)) apply_texanim(a, ta, m, frame, -1, loop);
      }
      uint32_t child = 0, next = 0;
      if (top && !below) break;
      if (a.pointer(mj, &child)) walk(child, false);
      // The joints under this one that have no animation are still there (tree order).
      while (joint < (int)joints_.size()) {
        int p = joints_[(size_t)joint].parent;
        while (p > here) p = joints_[(size_t)p].parent;
        if (p != here) break;
        ++joint;
      }
      if (top && !siblings) break;
      if (!a.pointer(mj + 4, &next)) break;
      mj = next;
    }
  };
  walk(matanim_joint, true);
}

void HsdModel::apply_matanim_colours(const Archive& a, uint32_t ma, MObj& m, float frame, bool loop) {
  auto f32at = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); return f32(w); };
  // The material's own tracks (mobj.c's HSD_A_M_*: ambient, diffuse and specular RGB as 0..1,
  // alpha), held at their last key past the end unless the animation loops.
  uint32_t maobj = 0, mfobj = 0;
  if (a.pointer(ma + 4, &maobj) && a.pointer(maobj + 8, &mfobj)) {
    uint32_t flags = 0;
    a.u32(maobj, &flags);
    const float end = f32at(maobj + 4);
    float at_frame = std::max(0.0f, frame);
    if (end > 0) at_frame = loop || (flags & 0x20000000u) ? std::fmod(at_frame, end) : std::min(at_frame, end);
    for (uint32_t fo = mfobj, n = 0; fo && n < 32; ++n) {
      const uint8_t* h = a.bytes(fo + 0x0C, 3);
      uint32_t length = 0, data = 0;
      a.u32(fo + 4, &length);
      if (h && h[0] >= 1 && h[0] <= 10 && f32at(fo + 8) + at_frame >= 0 && a.pointer(fo + 0x10, &data)) {
        if (const uint8_t* b = a.bytes(data, length)) {
          const float v = evaluate_track(b, length, (int16_t)f32at(fo + 8), h[1], h[2], at_frame);
          const uint8_t c8 = (uint8_t)std::clamp(v * 255.0f, 0.0f, 255.0f);
          switch (h[0]) {
            case 1: case 2: case 3: m.ambient[h[0] - 1] = c8; break;
            case 4: case 5: case 6: m.diffuse[h[0] - 4] = c8; break;
            case 7: case 8: case 9: m.specular[h[0] - 7] = c8; break;
            case 10: m.alpha = std::clamp(1.0f - v, 0.0f, 1.0f); break;   // HSD_A_M_ALPHA is a transparency (MObjUpdateFunc: 1 - value)
            default: break;
          }
        }
      }
      if (!a.pointer(fo, &fo)) break;
    }
  }
}

void HsdModel::apply_texanim(const Archive& a, uint32_t ta, MObj& m, float frame, int only, bool force_loop) {
  auto f32at = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); return f32(w); };
  // One track's value at `frame` (an FObjDesc: next, length, start frame, type, fractions, data).
  auto track = [&](uint32_t fobj, int type, float at, float* out) {
    for (int guard = 0; guard < 32; ++guard) {
      uint32_t length = 0, data = 0;
      a.u32(fobj + 4, &length);
      const uint8_t* h = a.bytes(fobj + 0x0C, 3);
      if (h && h[0] == type && f32at(fobj + 8) + at >= 0 && a.pointer(fobj + 0x10, &data))
        if (const uint8_t* b = a.bytes(data, length)) { *out = evaluate_track(b, length, (int16_t)f32at(fobj + 8), h[1], h[2], at); return true; }
      if (!a.pointer(fobj, &fobj)) break;
    }
    return false;
  };
  uint32_t id = 0, aobj = 0, fobj = 0, images = 0, tluts = 0;
  uint16_t n_img = 0, n_tlut = 0;
  a.u32(ta + 4, &id);
  a.u16(ta + 0x14, &n_img); a.u16(ta + 0x16, &n_tlut);
  if (!a.pointer(ta + 8, &aobj) || !a.pointer(aobj + 8, &fobj)) return;
  // The AObj's end: looped past it when its flags say so (AOBJ_ANIM_LOOP), else held at it.
  uint32_t aflags = 0;
  a.u32(aobj, &aflags);
  const float end = f32at(aobj + 4);
  const bool loop = force_loop || (aflags & 0x20000000u) != 0;
  const float at_frame = end > 0 ? (loop ? std::fmod(std::max(0.0f, frame), end) : std::clamp(frame, 0.0f, end)) : 0.0f;
  for (size_t oi = 0; oi < m.textures.size(); ++oi) {
    TObj& o = m.textures[oi];
    if (o.texmap != id || (only >= 0 && (int)oi != only)) continue;
    float v = 0;
    uint32_t desc = 0, data = 0;
    if (n_img && a.pointer(ta + 0x0C, &images) && track(fobj, 1 /* TIMG */, at_frame, &v)) {
      const uint32_t i = (uint32_t)std::clamp((int)v, 0, n_img - 1);
      if (a.pointer(images + 4 * i, &desc) && a.pointer(desc, &data)) {
        uint16_t w = 0, h = 0;
        a.u16(desc + 4, &w); a.u16(desc + 6, &h);
        o.image = data; o.width = w; o.height = h;
        a.u32(desc + 8, &o.format);
        o.absolute = false;
      }
    }
    if (n_tlut && a.pointer(ta + 0x10, &tluts) && track(fobj, 10 /* TCLT */, at_frame, &v)) {
      const uint32_t i = (uint32_t)std::clamp((int)v, 0, n_tlut - 1);
      if (a.pointer(tluts + 4 * i, &desc) && a.pointer(desc, &data)) {
        uint16_t n = 0;
        o.tlut = data;
        a.u32(desc + 4, &o.tlut_format);
        a.u16(desc + 0x0C, &n);
        o.tlut_entries = n;
      }
    }
    // tobj.c's TObjUpdateFunc, the rest: the texture's own transform, its blending and its TEV
    // stage's konstant and registers (colour tracks are 0..1, stored as bytes).
    auto byte = [](float x) { return (uint8_t)(255.0 * (double)std::clamp(x, 0.0f, 1.0f)); };
    static const int kTypes[] = {2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24};
    for (int type : kTypes) {
      if (!track(fobj, type, at_frame, &v)) continue;
      switch (type) {
        case 2: o.trans[0] = v; break;
        case 3: o.trans[1] = v; break;
        case 4: o.scale[0] = v; break;
        case 5: o.scale[1] = v; break;
        case 6: case 7: case 8: o.rot[type - 6] = v; break;
        case 9: case 24: o.blending = v; break;
        case 12: case 13: case 14: case 15: o.tev.konst[type - 12] = byte(v); break;
        case 16: case 17: case 18: case 19: o.tev.tev0[type - 16] = byte(v); break;
        case 20: case 21: case 22: case 23: o.tev.tev1[type - 20] = byte(v); break;
        default: break;
      }
    }
  }
}

bool HsdModel::apply_texture_animation_of(const Archive& a, uint32_t matanim_joint, int index, float frame) {
  // The texture: its mesh and its place in the mesh's material.
  int dobj = -1, k = -1;
  for (size_t i = 0, n = 0; i < dobjs_.size() && dobj < 0; ++i)
    for (size_t t = 0; t < dobjs_[i].material.textures.size(); ++t, ++n)
      if ((int)n == index) { dobj = (int)i; k = (int)t; break; }
  if (dobj < 0) return false;
  // The mesh's MatAnim: the tree walked beside the joints, one MatAnim a mesh of each joint.
  const int joint = dobjs_[(size_t)dobj].joint;
  int nth = 0;
  for (int i = 0; i < dobj; ++i) if (dobjs_[(size_t)i].joint == joint) ++nth;
  int at = 0;
  uint32_t found = 0;
  std::function<void(uint32_t)> walk = [&](uint32_t mj) {
    for (int guard = 0; guard < 4096 && at < (int)joints_.size() && !found; ++guard) {
      const int here = at++;
      if (here == joint) {
        uint32_t ma = 0;
        int n = 0;
        for (bool more = a.pointer(mj + 8, &ma); more; more = a.pointer(ma, &ma), ++n)
          if (n == nth) { found = ma; break; }
        return;
      }
      uint32_t child = 0, next = 0;
      if (a.pointer(mj, &child)) walk(child);
      if (found || at > joint) return;
      if (!a.pointer(mj + 4, &next)) return;
      mj = next;
    }
  };
  walk(matanim_joint);
  if (!found) return false;
  uint32_t ta = 0;
  bool any = false;
  for (bool t = a.pointer(found + 8, &ta); t; t = a.pointer(ta, &ta)) { apply_texanim(a, ta, dobjs_[(size_t)dobj].material, frame, k); any = true; }
  return any;
}

bool HsdModel::apply_tex_anim(const Archive& a, uint32_t texanim, int joint, float frame) {
  for (DObj& d : dobjs_) {
    if (d.joint != joint) continue;
    // The TexAnims of the list, each on the textures of its texture map.
    for (uint32_t ta = texanim, n = 0; n < 16; ++n) {
      apply_texanim(a, ta, d.material, frame);
      if (!a.pointer(ta, &ta)) break;
    }
    return true;
  }
  return false;
}

int HsdModel::set_projected_texture(uint32_t image_at, const Texture& image) {
  int n = 0;
  for (DObj& d : dobjs_)
    for (TObj& t : d.material.textures) {
      if (t.absolute || t.image != image_at) continue;
      t.image = image.addr; t.width = image.width; t.height = image.height; t.format = image.format;
      t.tlut = 0; t.tlut_entries = 0;
      t.absolute = true;
      t.source = 0; t.wrap_s = 0; t.wrap_t = 0;              // clamped
      if (!t.projected) t.built_flags = t.flags;   // (the material's stages are compiled at load: it stays one of its textures too)
      t.flags = (t.flags & ~0x1FFu) | 0x103u;   // TEX_LIGHTMAP_SHADOW, TEX_COORD_SHADOW (grIzumi_801CBE64)
      t.projected = true;
      ++n;
    }
  return n;
}

bool HsdModel::set_texture_image(int joint, int tobj, const Texture& image) {
  for (DObj& d : dobjs_) {
    if (d.joint != joint || tobj < 0 || (size_t)tobj >= d.material.textures.size()) continue;
    TObj& t = d.material.textures[(size_t)tobj];
    t.image = image.addr; t.width = image.width; t.height = image.height; t.format = image.format;
    t.tlut = 0; t.tlut_entries = 0;
    t.absolute = true;
    return true;
  }
  return false;
}

int HsdModel::mesh_of(int joint, int nth) const {
  for (size_t i = 0; i < dobjs_.size(); ++i)
    if (dobjs_[i].joint == joint && nth-- == 0) return (int)i;
  return -1;
}

Texture HsdModel::mesh_texture(int mesh, int tobj) const {
  Texture t;
  if (!base_ || mesh < 0 || mesh >= (int)dobjs_.size() || tobj < 0 || tobj >= (int)dobjs_[(size_t)mesh].material.textures.size()) return t;
  const TObj& o = dobjs_[(size_t)mesh].material.textures[(size_t)tobj];
  t.addr = (o.absolute ? 0u : base_) + o.image;
  t.width = (uint16_t)o.width; t.height = (uint16_t)o.height; t.format = (uint8_t)o.format;
  if (o.tlut) { t.tlut_addr = base_ + o.tlut; t.tlut_entries = (uint16_t)o.tlut_entries; t.tlut_format = (uint8_t)o.tlut_format; }
  return t;
}

std::vector<std::array<float, 3>> HsdModel::mesh_positions(const Archive& a, int mesh, int pobj) const {
  std::vector<std::array<float, 3>> out;
  if (mesh < 0 || mesh >= (int)dobjs_.size() || pobj < 0 || pobj >= (int)dobjs_[(size_t)mesh].pobjs.size()) return out;
  const PObj& p = dobjs_[(size_t)mesh].pobjs[(size_t)pobj];
  const Attr* pos = nullptr;
  uint32_t before = 0, size = 0;   // a vertex's bytes ahead of its position index, and all of them
  static const uint32_t comp[8] = {1, 1, 2, 2, 4, 4, 4, 4}, colour[8] = {2, 3, 4, 2, 3, 4, 4, 4};
  for (const Attr& at : p.attrs) {
    const uint32_t kind = at.type & 3;
    if (!kind) continue;
    if (at.attr == 9) { pos = &at; before = size; }
    if (at.attr < 9) size += 1;
    else if (kind == 2) size += 1;
    else if (kind == 3) size += 2;
    else if (at.attr == 11 || at.attr == 12) size += colour[at.comp & 7];
    else size += comp[at.comp & 7] * (at.attr == 9 ? (at.count ? 3u : 2u) : at.attr == 10 ? 3u : at.attr == 25 ? 9u : (at.count ? 2u : 1u));
  }
  if (!pos || (pos->type & 3) < 2 || !pos->has_data || !size) return out;
  const uint8_t* d = a.bytes(p.list, p.list_size);
  if (!d) return out;
  uint32_t most = 0;
  std::vector<bool> used(65536, false);
  int one = -1;
  for (uint32_t q = 0; q + 3 <= p.list_size && d[q] >= 0x80 && d[q] < 0xC0;) {
    const uint32_t n = (uint32_t)d[q + 1] << 8 | d[q + 2];
    q += 3;
    if (q + n * size > p.list_size) return {};
    for (uint32_t i = 0; i < n; ++i, q += size) {
      const uint8_t* v = d + q + before;
      const uint32_t at = (pos->type & 3) == 2 ? (uint32_t)v[0] : (uint32_t)v[0] << 8 | v[1];
      most = std::max(most, at);
      used[at] = true;
      one = (int)at;
    }
  }
  if (one < 0 || most > 4096) return out;
  const float unit = 1.0f / (float)(1u << (pos->frac & 31));
  for (uint32_t i = 0; i <= most; ++i) {
    std::array<float, 3> v{};
    for (uint32_t k = 0; k < (pos->count ? 3u : 2u); ++k) {
      const uint8_t* b = a.bytes(pos->data + i * pos->stride + k * comp[pos->comp & 7], comp[pos->comp & 7]);
      if (!b) return {};
      switch (pos->comp) {
        case 0: v[k] = (float)b[0] * unit; break;
        case 1: v[k] = (float)(int8_t)b[0] * unit; break;
        case 2: v[k] = (float)(uint16_t)(b[0] << 8 | b[1]) * unit; break;
        case 3: v[k] = (float)(int16_t)(b[0] << 8 | b[1]) * unit; break;
        default: v[k] = f32((uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]); break;
      }
    }
    out.push_back(v);
  }
  // Meshes share arrays: an entry this one doesn't use is given one of its own, so the whole stays its outline.
  for (uint32_t i = 0; i <= most; ++i) if (!used[i]) out[i] = out[(size_t)one];
  return out;
}

uint32_t HsdModel::upload_positions(Canvas& canvas, const std::vector<std::array<float, 3>>& positions) {
  std::vector<uint8_t> b;
  b.reserve(positions.size() * 12);
  for (const auto& p : positions)
    for (float x : p) {
      uint32_t w;
      std::memcpy(&w, &x, 4);
      for (int s = 24; s >= 0; s -= 8) b.push_back((uint8_t)(w >> s));
    }
  return canvas.upload_raw(b.data(), b.size());
}

void HsdModel::set_mesh_positions(int mesh, int pobj, uint32_t at) {
  if (mesh < 0 || mesh >= (int)dobjs_.size() || pobj < 0 || pobj >= (int)dobjs_[(size_t)mesh].pobjs.size()) return;
  PObj& p = dobjs_[(size_t)mesh].pobjs[(size_t)pobj];
  if (!p.shape) p.shape_pos = at;   // a morphing mesh keeps its own
}

void HsdModel::apply_material_colours(const Archive& a, uint32_t matanim_joint, int joint, int nth, float frame) {
  uint32_t ma = 0;
  const int mesh = mesh_of(joint, nth);
  if (mesh < 0) return;
  for (bool more = a.pointer(matanim_joint + 8, &ma); more; more = a.pointer(ma, &ma))
    if (nth-- == 0) { apply_matanim_colours(a, ma, dobjs_[(size_t)mesh].material, frame, false); return; }
}

bool HsdModel::set_mesh_diffuse(int joint, int nth, const uint8_t rgb[3]) {
  int k = 0;
  for (DObj& d : dobjs_) {
    if (d.joint != joint) continue;
    if (k++ == nth) { std::memcpy(d.material.diffuse, rgb, 3); return true; }
  }
  return false;
}

bool HsdModel::set_material_mode(int joint, uint32_t set, uint32_t clear, const uint8_t* diffuse) {
  for (DObj& d : dobjs_) {
    if (d.joint != joint || d.material.textures.empty()) continue;
    d.material.render_mode = (d.material.render_mode | set) & ~clear;
    if (diffuse) std::memcpy(d.material.diffuse, diffuse, 3);
    return true;
  }
  return false;
}

void HsdModel::set_material_flags(int joint, uint32_t set, uint32_t clear) {
  for (DObj& d : dobjs_) {
    int j = d.joint;
    while (j >= 0 && j != joint) j = joints_[(size_t)j].parent;
    if (j == joint) d.material.render_mode = (d.material.render_mode | set) & ~clear;
  }
}

int HsdModel::set_shadow_receivers(const std::vector<uint32_t>& mobj_descs) {
  int n = 0;
  for (DObj& d : dobjs_)
    if (d.material.desc && std::find(mobj_descs.begin(), mobj_descs.end(), d.material.desc) != mobj_descs.end()) {
      d.material.render_mode |= RENDER_SHADOW;
      ++n;
    }
  return n;
}

void HsdModel::draw_silhouette(Canvas& c, const View3D& v, uint8_t grey) const {
  silhouette_ = grey;
  draw(c, v);
  silhouette_ = -1;
}

bool HsdModel::set_texture_tev(int joint, int tobj, const uint8_t* konst_rgb, const uint8_t* tev0_rgb, int konst_alpha) {
  for (DObj& d : dobjs_) {
    if (d.joint != joint) continue;
    if (tobj < 0 || (size_t)tobj >= d.material.textures.size()) return false;
    TObj::Tev& e = d.material.textures[(size_t)tobj].tev;
    if (!e.on) return false;
    if (konst_rgb) std::memcpy(e.konst, konst_rgb, 3);
    if (tev0_rgb) std::memcpy(e.tev0, tev0_rgb, 3);
    if (konst_alpha >= 0) e.konst[3] = (uint8_t)std::min(255, konst_alpha);
    return true;
  }
  return false;
}

void HsdModel::reset_pose() {
  pose_.resize(joints_.size());
  for (size_t i = 0; i < joints_.size(); ++i) {
    std::memcpy(pose_[i].rot, joints_[i].rot, sizeof pose_[i].rot);
    std::memcpy(pose_[i].scale, joints_[i].scale, sizeof pose_[i].scale);
    std::memcpy(pose_[i].pos, joints_[i].pos, sizeof pose_[i].pos);
  }
}

// HSD_JObjMakeMatrix: under a joint stretched more one way than another, a turned child is not skewed by it: its
// matrix takes the parents' scale (scl) out around its own turn. A joint marked 8 leaves its own scale out of that.
Mtx34 HsdModel::local_matrix(size_t i) {
  const Srt& s = pose_[i];
  Mtx34 local = Mtx34::srt(s.scale, s.rot, s.pos);
  Joint& j = joints_[i];
  static constexpr float one[3] = {1, 1, 1};
  const float* up = j.parent >= 0 ? joints_[(size_t)j.parent].scl : one;
  if (up[0] != up[1] || up[1] != up[2])
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) if (r != c) local.m[r][c] *= up[c] * (1.0f / up[r]);
  for (int k = 0; k < 3; ++k) j.scl[k] = (j.flags & 8) ? up[k] : up[k] * s.scale[k];
  return local;
}

void HsdModel::compute(const Mtx34& root_in) {
  Mtx34 root = root_in;
  if (mirrored_) for (int k = 0; k < 4; ++k) root.m[0][k] = -root.m[0][k];
  for (size_t i = 0; i < joints_.size(); ++i) {
    const Mtx34 local = local_matrix(i);
    const int p = joints_[i].parent;
    joints_[i].world = (p >= 0 ? joints_[(size_t)p].world : root) * local;
  }
}

void HsdModel::compute_pinned(const Mtx34& root_in, int pinned, const Mtx34& world) {
  Mtx34 root = root_in;
  if (mirrored_) for (int k = 0; k < 4; ++k) root.m[0][k] = -root.m[0][k];
  for (size_t i = 0; i < joints_.size(); ++i) {
    const Mtx34 local = local_matrix(i);
    if ((int)i == pinned) { joints_[i].world = world; continue; }
    const int p = joints_[i].parent;
    joints_[i].world = (p >= 0 ? joints_[(size_t)p].world : root) * local;
  }
}

void HsdModel::compute_below(int j) {
  if (j < 0 || (size_t)j >= joints_.size()) return;
  std::vector<uint8_t> under(joints_.size(), 0);
  under[(size_t)j] = 1;
  for (size_t i = (size_t)j; i < joints_.size(); ++i) {
    const int p = joints_[i].parent;
    if (p >= 0 && under[(size_t)p]) under[i] = 1;
    if (!under[i]) continue;
    const Mtx34 local = local_matrix(i);
    joints_[i].world = p >= 0 ? joints_[(size_t)p].world * local : local;
  }
}

int HsdModel::skeleton_of(int j) const {
  for (int k = j; k >= 0; k = joints_[(size_t)k].parent)
    if (joints_[(size_t)k].flags & (JOBJ_SKELETON | JOBJ_SKELETON_ROOT)) return k;
  return -1;
}

void HsdModel::bounds(float lo[3], float hi[3]) const {
  for (int k = 0; k < 3; ++k) { lo[k] = 1e30f; hi[k] = -1e30f; }
  for (const Joint& j : joints_)
    for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], j.world.m[k][3]); hi[k] = std::max(hi[k], j.world.m[k][3]); }
}

// ---------------------------------------------------------------- drawing
namespace {
// A float as the fog registers hold it: 11 bits of mantissa, 8 of exponent, a sign (the top of an
// IEEE single).
uint32_t fog_float(float x) {
  uint32_t u;
  std::memcpy(&u, &x, 4);
  return ((u >> 12) & 0x7FFu) | (((u >> 23) & 0xFFu) << 11) | ((u >> 31) << 19);
}
}  // namespace

// The fog registers for a fog between `start` and `end` (view distance) with this projection's
// near and far planes, as GXSetFog works them out: the hardware turns depth back into distance
// with a / (b - z) for a perspective projection (b kept as a mantissa and a shift).
void set_fog_3d(Canvas& c, const Fog3D* fog, float n, float f) {
  if (!fog || (fog->type & 7) == 0) { c.bp(0xF1, 0); return; }
  const bool ortho = (fog->type >> 3) & 1;
  float a = 0, b = 0.5f, cc = 0;
  uint32_t b_mant = 0, b_shift = 0;
  if (ortho) {
    if (f != n && fog->end != fog->start) {
      a = (f - n) / (fog->end - fog->start);
      cc = (fog->start - n) / (fog->end - fog->start);
    }
  } else {
    if (f != n && fog->end != fog->start) {
      a = (f * n) / ((f - n) * (fog->end - fog->start));
      b = f / (f - n);
      cc = fog->start / (fog->end - fog->start);
    }
    // b as a mantissa in [0.5, 1) and a shift; a scaled down by the same shift.
    float m = b;
    int e = 1;
    while (m > 1.0f) { m *= 0.5f; ++e; }
    while (m > 0 && m < 0.5f) { m *= 2.0f; --e; }
    a = a / std::ldexp(1.0f, e);
    b_mant = (uint32_t)(m * 8388638.0f);
    b_shift = (uint32_t)e;
  }
  c.bp(0xEE, fog_float(a));
  c.bp(0xEF, b_mant & 0xFFFFFFu);
  c.bp(0xF0, b_shift & 0x1Fu);
  c.bp(0xF1, fog_float(cc) | ((uint32_t)ortho << 20) | ((uint32_t)(fog->type & 7) << 21));
  c.bp(0xF2, (uint32_t)fog->color[0] << 16 | (uint32_t)fog->color[1] << 8 | fog->color[2]);
  c.bp(0xE8, 0);   // no range adjustment
}

void setup_view_3d(Canvas& c, const View3D& v) {
  {
    const float n = v.near_z, f = v.far_z;
    float p[6];
    if (v.ortho) {
      // GXSetProjection(GX_ORTHOGRAPHIC): x and y straight to -1..1, z by the near and far planes.
      p[0] = 2.0f / (v.right - v.left); p[1] = -(v.right + v.left) / (v.right - v.left);
      p[2] = 2.0f / (v.top - v.bottom); p[3] = -(v.top + v.bottom) / (v.top - v.bottom);
      p[4] = -1.0f / (f - n); p[5] = -f / (f - n);
      c.xff(0x1020, p, 6);
      c.xf1(0x1026, 1);
    } else if (v.windowed) {
      // An off-centre frustum: the part of the camera's view between these edges (at unit distance).
      p[0] = 2.0f / (v.right - v.left); p[1] = (v.right + v.left) / (v.right - v.left);
      p[2] = 2.0f / (v.top - v.bottom); p[3] = (v.top + v.bottom) / (v.top - v.bottom);
    } else {
      const float t = std::tan(v.fov_y * kPi / 360.0f), cot = t > 1e-6f ? 1.0f / t : 1.0f;
      p[0] = cot / v.aspect; p[1] = 0; p[2] = cot; p[3] = 0;
    }
    if (!v.ortho) {
      p[4] = -n / (f - n); p[5] = -(f * n) / (f - n);
      c.xff(0x1020, p, 6);
      c.xf1(0x1026, 0);   // perspective
    }
    const float vp[6] = {v.w * 0.5f, -v.h * 0.5f, 16777215.0f, v.x + v.w * 0.5f + 342.0f, v.y + v.h * 0.5f + 342.0f, 16777215.0f};
    c.xff(0x101A, vp, 6);
    // The scissor: the viewport, kept inside the canvas's clip (Canvas::set_clip; the replay list's
    // preview window cuts the match off at its edges this way).
    const uint32_t x0 = (uint32_t)std::max((float)c.clip_x0(), v.x), y0 = (uint32_t)std::max((float)c.clip_y0(), v.y);
    const uint32_t x1 = (uint32_t)std::min((float)c.clip_x1(), v.x + v.w - 1), y1 = (uint32_t)std::min((float)c.clip_y1(), v.y + v.h - 1);
    c.bp(0x20, (y0 + 342u) | ((x0 + 342u) << 12));
    c.bp(0x21, (y1 + 342u) | ((x1 + 342u) << 12));
    set_fog_3d(c, v.fog, n, f);
  }
}

void HsdModel::draw(Canvas& c, const View3D& v) const {
  if (!base_) return;
  auto shown = [&](const DObj& d) { return d.visible && d.joint >= 0 && !joints_[(size_t)d.joint].hidden; };
  if (v.passes != View3D::kEveryPass) {
    bool any = false;
    for (const DObj& d : dobjs_) if ((d.pass & v.passes) && shown(d)) { any = true; break; }
    if (!any) return;
  }
  c.begin_3d();
  // ---- the frame's state: projection, viewport, scissor, fog.
  setup_view_3d(c, v);
  // ---- lights, as HSD's lobj.c sets them up: the first ambient light (the diffuse channel's ambient
  // colour is the material's ambient times it), infinite lights far away along their position
  // (position x 2^20 in view space), each also a specular light when it says so (its direction set
  // per mesh: the half vector of the light and the view).
  Lighting lighting;
  auto view_dir = [&](const float d[3], float out[3]) {
    for (int r = 0; r < 3; ++r) out[r] = v.view.m[r][0] * d[0] + v.view.m[r][1] * d[1] + v.view.m[r][2] * d[2];
  };
  if (v.lights && !v.lights->empty()) {
    float amb[3] = {0, 0, 0};
    bool any_ambient = false;
    for (const Light3D& l : *v.lights) {
      if (l.type == 0) { if (l.diffuse && !any_ambient) { any_ambient = true; for (int k = 0; k < 3; ++k) amb[k] = l.color[k]; } continue; }   // the first one only (HSD_LObjSetActive)
      if (lighting.diffuse_count >= 4 || !l.diffuse) continue;
      if (l.type >= 2) {   // a point or spot light: at its place, with its falloff
        Lighting::Light& out = lighting.lights[lighting.diffuse_count++];
        std::memcpy(out.color, l.color, 4);
        view_dir(l.pos, out.pos);
        for (int k = 0; k < 3; ++k) out.pos[k] += v.view.m[k][3];
        if (l.type == 3) {
          const float to[3] = {l.interest[0] - l.pos[0], l.interest[1] - l.pos[1], l.interest[2] - l.pos[2]};
          view_dir(to, out.vec);
          const float n = std::sqrt(out.vec[0] * out.vec[0] + out.vec[1] * out.vec[1] + out.vec[2] * out.vec[2]);
          if (n > 1e-6f) for (float& x : out.vec) x /= n;
        }
        std::memcpy(out.angle, l.angle, sizeof out.angle);
        std::memcpy(out.distance, l.distance, sizeof out.distance);
        out.specular = l.specular; out.is_near = true;
        lighting.falloff = true;
        continue;
      }
      // The light's vector (where it travels): towards its interest, or from its position to the origin.
      float lv[3] = {l.interest[0] - l.pos[0], l.interest[1] - l.pos[1], l.interest[2] - l.pos[2]};
      float lvv[3];
      view_dir(lv, lvv);
      const float len = std::sqrt(lvv[0] * lvv[0] + lvv[1] * lvv[1] + lvv[2] * lvv[2]);
      if (len < 1e-6f) continue;
      for (float& x : lvv) x /= len;
      Lighting::Light& out = lighting.lights[lighting.diffuse_count++];
      std::memcpy(out.color, l.color, 4);
      for (int k = 0; k < 3; ++k) { out.vec[k] = lvv[k]; out.pos[k] = -lvv[k] * 1048576.0f; }
      out.specular = l.specular;
    }
    if (any_ambient) for (int k = 0; k < 3; ++k) lighting.ambient[k] = (uint8_t)std::clamp(amb[k], 0.0f, 255.0f);
    else for (int k = 0; k < 3; ++k) lighting.ambient[k] = 0;
  } else {
    // No scene: one white light from the camera's upper left, a grey ambient.
    Lighting::Light& out = lighting.lights[lighting.diffuse_count++];
    const float dv[3] = {0.45f, -0.6f, -0.66f};
    for (int k = 0; k < 3; ++k) { out.vec[k] = dv[k]; out.pos[k] = -dv[k] * 1048576.0f; }
    out.specular = true;
  }
  // A colour animation's light (ftCo_8009F5AC): one more diffuse light, or one lighting the alpha.
  if (coloverlay_.light && layer_ == Layer::Body) {
    float lv[3] = {-coloverlay_.light_from[0], -coloverlay_.light_from[1], -coloverlay_.light_from[2]}, lvv[3];
    view_dir(lv, lvv);
    const float len = std::sqrt(lvv[0] * lvv[0] + lvv[1] * lvv[1] + lvv[2] * lvv[2]);
    if (len > 1e-6f) {
      for (float& x : lvv) x /= len;
      if (coloverlay_.light_alpha) {
        lighting.alpha_light = true;
        for (int k = 0; k < 3; ++k) { lighting.alpha_vec[k] = lvv[k]; lighting.alpha_pos[k] = -lvv[k] * 1048576.0f; }
      } else if (lighting.diffuse_count < 4) {
        Lighting::Light& out = lighting.lights[lighting.diffuse_count++];
        std::memcpy(out.color, coloverlay_.light_rgba, 4);
        for (int k = 0; k < 3; ++k) { out.vec[k] = lvv[k]; out.pos[k] = -lvv[k] * 1048576.0f; }
        out.specular = false;
      }
    }
  }
  for (int i = 0; i < lighting.diffuse_count; ++i) {
    const Lighting::Light& l = lighting.lights[i];
    const uint16_t at = (uint16_t)(0x0600 + 0x10 * i);
    c.xf1((uint16_t)(at + 3), rgba(l.color));
    const float atten[6] = {l.angle[0], l.angle[1], l.angle[2], l.distance[0], l.distance[1], l.distance[2]};
    c.xff((uint16_t)(at + 4), atten, 6);
    c.xff((uint16_t)(at + 10), l.pos, 3);
    const float dir[3] = {-l.vec[0], -l.vec[1], -l.vec[2]};
    c.xff((uint16_t)(at + 13), dir, 3);
  }
  const bool tree = tree_order_ && overlay_;
  for (int pass = 0; pass < (tree ? 1 : 3); ++pass) {
    if (!tree && !(v.passes >> pass & 1)) continue;
    for (const DObj& d : dobjs_) {
      if (!shown(d)) continue;
      if (!tree && d.pass != (1u << pass)) continue;
      if (d.pass != View3D::kSolid && silhouette_ >= 0) continue;   // a shadow's picture: opaque and texture-edged only
      draw_dobj(c, v, d, lighting);
    }
  }
  c.end_3d();
}

namespace {
// One TEV stage as the material builder lays it out.
struct Stage {
  uint32_t cenv = 0, aenv = 0;
  int tex = -1;            // texture (map and coordinate of that index), or none
  uint32_t channel = 7;    // 0 COLOR0A0, 1 COLOR1A1, 7 none
  uint32_t kc = 0x0C, ka = 0x1C;   // konst selections (K0, K0's alpha)
};
constexpr uint32_t CC_CPREV = 0, CC_APREV = 1, CC_TEXC = 8, CC_TEXA = 9, CC_RASC = 10, CC_RASA = 11, CC_ONE = 12, CC_KONST = 14, CC_ZERO = 15;
constexpr uint32_t CA_APREV = 0, CA_TEXA = 4, CA_RASA = 5, CA_KONST = 6, CA_ZERO = 7;
constexpr uint32_t KC_K0 = 0x0C, KC_K1 = 0x0D, KA_K0 = 0x1C;
constexpr uint32_t LIGHTMAP_DIFFUSE = 1u << 4, LIGHTMAP_SPECULAR = 1u << 5, LIGHTMAP_AMBIENT = 1u << 6, LIGHTMAP_EXT = 1u << 7,
                   LIGHTMAP_SHADOW = 1u << 8;
constexpr uint32_t RENDER_SPECULAR = 1u << 3;
constexpr uint32_t COORD_REFLECTION = 1, COORD_SHADOW = 3;
uint32_t color_env_op(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool sub) { return color_env(a, b, c, d) | (sub ? 1u << 18 : 0u); }
uint32_t alpha_env_op(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool sub) { return alpha_env(a, b, c, d) | (sub ? 1u << 18 : 0u); }
}  // namespace

void HsdModel::draw_dobj(Canvas& c, const View3D& v, const DObj& d, const Lighting& lighting) const {
  const MObj& m = d.material;
  const Joint& owner = joints_[(size_t)d.joint];
  const bool studio_flat = studio_ >= 2;   // a picture lit afterwards: the light alone, or which materials take it (set_studio_pass)
  const bool flat = silhouette_ >= 0 || studio_flat;   // a shadow's picture (draw_silhouette)
  // (A picture lit afterwards, its colours: a lit material as an unlit one, white from its channel, and no highlight.)
  const uint32_t rm = flat ? 0u : studio_ == 1 ? (m.render_mode & ~RENDER_SPECULAR & ((m.render_mode & 7) == 4 ? ~4u : ~0u)) : m.render_mode;
  const bool specular = (rm & RENDER_SPECULAR) != 0;
  // ---- colour channels, as HSD_SetupChannelMode: by the render mode's diffuse kind.
  const uint8_t white[4] = {255, 255, 255, 255};
  c.xf1(0x100C, rgba(white));     // material colour 0: white (the material's colours are TEV constants)
  switch (rm & 7) {
    case 2:   // vertex colours, unlit (colour and alpha)
      c.xf1(0x100E, 1u);
      c.xf1(0x1010, 1u);
      break;
    case 4: { // lit: white material, ambient = the material's ambient x the ambient light
      const uint8_t amb[4] = {(uint8_t)(m.ambient[0] * lighting.ambient[0] / 255), (uint8_t)(m.ambient[1] * lighting.ambient[1] / 255),
                              (uint8_t)(m.ambient[2] * lighting.ambient[2] / 255), 0};
      c.xf1(0x100A, rgba(amb));
      uint32_t mask = 0;
      for (int i = 0; i < lighting.diffuse_count; ++i) mask |= 1u << i;
      // (GX_AF_SPOT when a point or spot light is active, for all of them: lightmask_attnfunc.)
      c.xf1(0x100E, (1u << 1) | ((mask & 0xF) << 2) | (2u << 7) | (lighting.falloff ? 3u << 9 : 0u) | (((mask >> 4) & 0xF) << 11));
      c.xf1(0x1010, 0u);          // alpha: the material register's (opaque)
      break;
    }
    default:  // constant: white
      c.xf1(0x100E, 0u);
      c.xf1(0x1010, 0u);
      break;
  }
  if (studio_ == 2) {   // the light alone: white, lit by the lights, nothing from everywhere
    const uint8_t black[4] = {0, 0, 0, 0};
    c.xf1(0x100A, rgba(black));
    uint32_t mask = 0;
    for (int i = 0; i < lighting.diffuse_count; ++i) mask |= 1u << i;
    c.xf1(0x100E, (1u << 1) | ((mask & 0xF) << 2) | (2u << 7) | (lighting.falloff ? 3u << 9 : 0u) | (((mask >> 4) & 0xF) << 11));
  } else if (studio_ == 3) {   // white where the material takes light
    const uint8_t v8 = (m.render_mode & 7) == 4 ? 255 : 0;
    const uint8_t grey[4] = {v8, v8, v8, 255};
    c.xf1(0x100C, rgba(grey));
  } else if (flat) {   // the shadow's grey, opaque
    const uint8_t grey[4] = {(uint8_t)silhouette_, (uint8_t)silhouette_, (uint8_t)silhouette_, 255};
    c.xf1(0x100C, rgba(grey));
  }
  if (specular) {
    // Colour 1: the specular lights, white material, no ambient, specular attenuation.
    const uint8_t black[4] = {0, 0, 0, 0};
    c.xf1(0x100B, rgba(black));
    c.xf1(0x100D, rgba(white));
    uint32_t mask = 0;
    // Each specular light's direction: the half vector of its travel and the view towards this mesh.
    const Mtx34 pm = v.view * owner.world;
    float cdir[3] = {pm.m[0][3], pm.m[1][3], pm.m[2][3]};
    const float cl = std::sqrt(cdir[0] * cdir[0] + cdir[1] * cdir[1] + cdir[2] * cdir[2]);
    if (cl > 1e-6f) for (float& x : cdir) x /= cl;
    const float k0 = m.shininess * 0.5f;
    for (int i = 0; i < lighting.diffuse_count; ++i) {
      const Lighting::Light& l = lighting.lights[i];
      if (!l.specular) continue;
      const int slot = 4 + i;
      float travel[3] = {l.vec[0], l.vec[1], l.vec[2]};
      if (l.is_near) {   // from the light to this mesh (HSD_LObjSetupSpecularInit)
        for (int k = 0; k < 3; ++k) travel[k] = pm.m[k][3] - l.pos[k];
        const float tl = std::sqrt(travel[0] * travel[0] + travel[1] * travel[1] + travel[2] * travel[2]);
        if (tl > 1e-6f) for (float& x : travel) x /= tl;
      }
      float half[3] = {travel[0] + cdir[0], travel[1] + cdir[1], travel[2] + cdir[2]};
      const float hl = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);
      if (hl > 1e-6f) for (float& x : half) x /= hl;
      const uint16_t at = (uint16_t)(0x0600 + 0x10 * slot);
      c.xf1((uint16_t)(at + 3), rgba(l.color));
      const float atten[6] = {0, 0, 1, k0, 0, 1 - k0};
      c.xff((uint16_t)(at + 4), atten, 6);
      c.xff((uint16_t)(at + 10), l.pos, 3);
      const float dir[3] = {-half[0], -half[1], -half[2]};   // GXInitLightDir stores it negated
      c.xff((uint16_t)(at + 13), dir, 3);
      mask |= 1u << slot;
    }
    // Diffuse function none: GXSetChanCtrl itself turns HSD's GX_DF_CLAMP into GX_DF_NONE when the
    // attenuation is GX_AF_SPEC (with a diffuse function the hardware normalises the distance
    // attenuation, and HSD's shininess terms would blow the highlights out).
    c.xf1(0x100F, (1u << 1) | ((mask & 0xF) << 2) | (0u << 7) | (1u << 9) | (((mask >> 4) & 0xF) << 11));
    c.xf1(0x1011, 0u);
  }
  // The colour animation's alpha light (opaque materials): channel 1's alpha lit by light 7 alone,
  // which the TEV adds as the light's colour (ftMaterial_800BF534).
  // (Its registers are a texture's own TEV's too, but only one that is active: most fighters'
  // textures carry a TEV description with neither part switched on.)
  const bool regs_free = [&] { for (const TObj& t : m.textures) if (t.tev.on && (t.tev.active & 0xC0000000u)) return false; return true; }();
  const bool alpha_light = !flat && lighting.alpha_light && !(rm & RENDER_XLU) && regs_free;
  if (alpha_light) {
    if (!specular) {
      const uint8_t black[4] = {0, 0, 0, 0};
      c.xf1(0x100B, rgba(black));
      c.xf1(0x100D, rgba(white));
      c.xf1(0x100F, 0u);
    }
    const uint16_t at = (uint16_t)(0x0600 + 0x10 * 7);
    const uint8_t col[4] = {255, 255, 255, coloverlay_.light_rgba[3]};
    c.xf1((uint16_t)(at + 3), rgba(col));
    const float atten[6] = {1, 0, 0, 1, 0, 0};
    c.xff((uint16_t)(at + 4), atten, 6);
    c.xff((uint16_t)(at + 10), lighting.alpha_pos, 3);
    const float dir[3] = {-lighting.alpha_vec[0], -lighting.alpha_vec[1], -lighting.alpha_vec[2]};
    c.xff((uint16_t)(at + 13), dir, 3);
    c.xf1(0x1011, (1u << 1) | (2u << 7) | (8u << 11));   // lit, clamped, light 7
  }
  const uint32_t nchans = specular || alpha_light ? 2u : 1u;
  c.xf1(0x1009, nchans);
  // ---- textures: one coordinate each (HSD's texture matrices are post-transform ones: a UV
  // coordinate passes through the identity, then the texture's matrix; a reflection takes the normal
  // through the normal matrix, normalised, then the reflection's matrix).
  const size_t nt = flat ? 0 : std::min<size_t>(m.textures.size(), 8);
  bool reflection = false;
  uint32_t matidx = 0, matidx_b = 0;
  for (size_t i = 0; i < nt; ++i) {
    const TObj& t = m.textures[i];
    const bool refl = (t.flags & 0xF) == COORD_REFLECTION;
    reflection |= refl;
    // MakeTextureMtx: translate, rotate, scale (by repeat/scale).
    const float sx = std::fabs(t.scale[0]) < 1e-6f ? 0.0f : (float)t.repeat_s / t.scale[0];
    const float sy = std::fabs(t.scale[1]) < 1e-6f ? 0.0f : (float)t.repeat_t / t.scale[1];
    const float tx = -t.trans[0], ty = -(t.trans[1] + (t.wrap_t == 2 ? 1.0f / std::max(1e-6f, sy) : 0.0f));
    const float rot[3] = {t.rot[0], t.rot[1], -t.rot[2]}, one[3] = {1, 1, 1}, zero[3] = {0, 0, 0};
    const Mtx34 r = Mtx34::srt(one, rot, zero);
    Mtx34 tm;   // scale * rot * trans
    const float tr[3] = {tx, ty, t.trans[2]};
    for (int row = 0; row < 3; ++row) {
      const float s = row == 0 ? sx : row == 1 ? sy : t.scale[2];
      for (int k = 0; k < 3; ++k) tm.m[row][k] = s * r.m[row][k];
      tm.m[row][3] = s * (r.m[row][0] * tr[0] + r.m[row][1] * tr[1] + r.m[row][2] * tr[2]);
    }
    if (refl) {
      Mtx34 e;
      for (int row = 0; row < 3; ++row) {
        e.m[row][0] = 0.5f * tm.m[row][0];
        e.m[row][1] = -0.5f * tm.m[row][1];
        e.m[row][2] = 0;
        e.m[row][3] = 0.5f * tm.m[row][0] + 0.5f * tm.m[row][1] + tm.m[row][2] + tm.m[row][3];
      }
      tm = e;
    }
    // A texture projected from the world (TEX_COORD_SHADOW, set_projected_texture): the position
    // (GX_TG_POS through the position matrix) back to the world, then into the texture (HSD: the
    // TObj's matrix times the camera's inverse), divided by q.
    const bool projected = t.projected && (t.flags & 0xF) == COORD_SHADOW;
    if (projected) tm = projection_ * v.view.inverse();
    c.xff((uint16_t)(0x500 + 12 * i), &tm.m[0][0], 12);   // post-transform matrix i
    if (projected) {
      c.xf1((uint16_t)(0x1040 + i), (1u << 1) | (1u << 2));   // STQ from the position (ABC1)
      c.xf1((uint16_t)(0x1050 + i), 3u * (uint32_t)i);         // post matrix i
    } else if (refl) {
      c.xf1((uint16_t)(0x1040 + i), (1u << 1) | (1u << 2) | (1u << 7));   // STQ from the normal (ABC1)
      c.xf1((uint16_t)(0x1050 + i), (3u * (uint32_t)i) | (1u << 8));       // normalised, post matrix i
    } else {
      const uint32_t row = t.source >= 4 && t.source <= 11 ? t.source + 1 : 5;   // GX_TG_TEXn -> TEXn's row
      c.xf1((uint16_t)(0x1040 + i), row << 7);                            // ST from the coordinate (AB11)
      c.xf1((uint16_t)(0x1050 + i), 3u * (uint32_t)i);
    }
    const uint32_t first = projected ? 0u : refl ? 30u : kIdentityTexMtx;   // the position matrix for a projected one
    if (i < 4) matidx |= first << (6 + 6 * i); else matidx_b |= first << (6 * (i - 4));
    // Sampler i.
    const uint32_t base = i < 4 ? 0 : 0x20, k = (uint32_t)(i & 3);
    const uint32_t wrap = (std::min<uint32_t>(t.wrap_s, 2)) | (std::min<uint32_t>(t.wrap_t, 2) << 2);
    c.bp(0x80 + base + k, wrap | (1u << 4) | (4u << 5));
    c.bp(0x84 + base + k, 0);
    c.bp(0x88 + base + k, (t.width - 1) | ((t.height - 1) << 10) | (t.format << 20));
    c.bp(0x8C + base + k, (3u << 15) | (3u << 18));
    c.bp(0x90 + base + k, 0x4000u | (3u << 15) | (3u << 18));
    c.bp(0x94 + base + k, ((t.absolute ? 0u : base_) + t.image) >> 5);
    if (t.tlut) {
      const uint32_t tmem = 0x100 + 0x10 * (uint32_t)i;
      c.bp(0x64, c.palette_address(base_ + t.tlut, t.tlut_entries) >> 5);
      c.bp(0x65, tmem | (((t.tlut_entries + 15) / 16) << 10));
      c.bp(0x98 + base + k, tmem | (t.tlut_format << 10));
    }
    c.bp(0x30 + 2 * (uint32_t)i, t.width - 1);
    c.bp(0x31 + 2 * (uint32_t)i, t.height - 1);
  }
  // The fighters' shadows on a material that takes them: a coordinate each from the position
  // (GX_TG_POS through the position matrix, then the shadow's matrix as the post-transform one, set
  // with the mesh's matrices below), its picture sampled clamped.
  size_t nshadow = 0;
  const Shadow3D* cast[8];   // the ones that fall on it
  if (!flat && (m.render_mode & RENDER_SHADOW) && v.shadows)
    for (const Shadow3D& sh : *v.shadows) {
      const size_t i = nt + nshadow;
      if (i >= 8 || !sh.image) break;
      if (shadow_rule_ && !shadow_rule_(sh.from, d.joint)) continue;
      cast[nshadow] = &sh;
      c.xf1((uint16_t)(0x1040 + i), (1u << 1) | (1u << 2));   // STQ from the position (ABC1)
      c.xf1((uint16_t)(0x1050 + i), 3u * (uint32_t)i);         // post matrix i
      const uint32_t base = i < 4 ? 0 : 0x20, k = (uint32_t)(i & 3);
      c.bp(0x80 + base + k, 0u | (1u << 4) | (4u << 5));       // clamped, bilinear
      c.bp(0x84 + base + k, 0);
      c.bp(0x88 + base + k, (uint32_t)(sh.image.width - 1) | ((uint32_t)(sh.image.height - 1) << 10) | ((uint32_t)sh.image.format << 20));
      c.bp(0x8C + base + k, (3u << 15) | (3u << 18));
      c.bp(0x90 + base + k, 0x4000u | (3u << 15) | (3u << 18));
      c.bp(0x94 + base + k, sh.image.addr >> 5);
      c.bp(0x30 + 2 * (uint32_t)i, (uint32_t)sh.image.width - 1);
      c.bp(0x31 + 2 * (uint32_t)i, (uint32_t)sh.image.height - 1);
      ++nshadow;   // (first matrix: the position matrix, index 0 in matidx already)
    }
  const size_t ntex = nt + nshadow;
  if (ntex == 0) { c.xf1(0x1040, 5u << 7); c.xf1(0x1050, 61); }
  c.xf1(0x103F, (uint32_t)std::max<size_t>(ntex, 1));   // as many coordinates as textures (the 2D setup leaves one)
  c.xf1(0x1012, 1);   // post-transform matrices on
  // ---- TEV, as MObjMakeTExp builds it: the material's diffuse colour (or the vertex colour), the
  // textures lit by the diffuse light, times the diffuse light, plus the specular colour times the
  // specular light, then the "extension" textures (reflections and such).
  std::vector<Stage> st;
  st.reserve(12);
  {
    Stage s;
    if (rm & RENDER_VERTEX) { s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC); s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA); s.channel = 0; }
    else { s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_KONST); s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST); s.kc = KC_K0; s.ka = KA_K0; }
    st.push_back(s);
  }
  // Each blended texture its own factor (Marth's cape blends two textures at 1 and 0.25): an eighth
  // the TEV has as a fixed konstant when no channel of K2 or K3 is left (eight to share, four when a
  // texture's own TEV takes K3). Cut to a byte, as HSD_TExpSetReg does.
  uint8_t kslots[8] = {};
  int nslots = 0;
  auto blend_sel = [&](float f) -> uint32_t {
    const float e = std::clamp(f, 0.0f, 1.0f) * 8.0f;
    const float r = std::round(e);
    if (f >= 1.0f) return 0;   // KCSEL_1
    const uint8_t v = (uint8_t)(std::clamp(f, 0.0f, 1.0f) * 255.0f);
    for (int j = 0; j < nslots; ++j) if (kslots[j] == v) return 0x10u + (uint32_t)(j % 4) * 4u + 2u + (uint32_t)(j / 4);
    if (nslots >= (regs_free ? 8 : 4)) return (uint32_t)std::clamp(8 - (int)r, 0, 7);   // KCSEL_1 .. KCSEL_1_8
    kslots[nslots] = v;
    const int j = nslots++;
    return 0x10u + (uint32_t)(j % 4) * 4u + 2u + (uint32_t)(j / 4);   // K2/K3, channel R, G, B or A
  };
  // A texture's own TEV stage (MakeColorGenTExp), computed into REG2 for its colour map to read in
  // place of the texture: its konstant in K3, its two colours in REG0 and REG1.
  bool tev_used = false;
  uint8_t tev_konst[4] = {}, tev_reg0[4] = {}, tev_reg1[4] = {};
  auto tobj_tev_stage = [&](const TObj& t, int i, bool& color_on, bool& alpha_on) {
    color_on = alpha_on = false;
    const TObj::Tev& e = t.tev;
    if (!e.on || !(e.active & 0xC0000000u)) return;
    color_on = (e.active & 0x40000000u) != 0;
    alpha_on = (e.active & 0x80000000u) != 0;
    tev_used = true;
    std::memcpy(tev_konst, e.konst, 4);
    std::memcpy(tev_reg0, e.tev0, 4);
    std::memcpy(tev_reg1, e.tev1, 4);
    Stage s;
    s.tex = i;
    s.kc = 0x0F;   // K3
    s.ka = 0x1F;   // K3's alpha
    uint32_t cin[4] = {CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC}, ain[4] = {CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA};
    if (color_on) {
      for (int k = 0; k < 4; ++k) {
        const uint8_t v = e.color_in[k];
        switch (v) {
          case 0x80: cin[k] = CC_KONST; s.kc = 0x0F; break;   // K3 RGB
          case 0x81: cin[k] = CC_KONST; s.kc = 0x13; break;   // K3 R
          case 0x82: cin[k] = CC_KONST; s.kc = 0x17; break;   // K3 G
          case 0x83: cin[k] = CC_KONST; s.kc = 0x1B; break;   // K3 B
          case 0x84: cin[k] = CC_KONST; s.kc = 0x1F; break;   // K3 A
          case 0x85: cin[k] = 2; break;    // REG0 rgb
          case 0x86: cin[k] = 3; break;    // REG0 alpha
          case 0x87: cin[k] = 4; break;    // REG1 rgb
          case 0x88: cin[k] = 5; break;    // REG1 alpha
          default: cin[k] = v & 15; break;   // GX_CC_ZERO, ONE, HALF, TEXC, TEXA
        }
      }
    }
    if (alpha_on) {
      for (int k = 0; k < 4; ++k) {
        const uint8_t v = e.alpha_in[k];
        switch (v) {
          case 0x40: ain[k] = CA_KONST; s.ka = 0x13; break;
          case 0x41: ain[k] = CA_KONST; s.ka = 0x17; break;
          case 0x42: ain[k] = CA_KONST; s.ka = 0x1B; break;
          case 0x43: ain[k] = CA_KONST; s.ka = 0x1F; break;
          case 0x44: ain[k] = 1; break;   // REG0 alpha
          case 0x45: ain[k] = 2; break;   // REG1 alpha
          default: ain[k] = v & 7; break;   // GX_CA_ZERO, TEXA
        }
      }
    }
    const uint32_t dest = 3u << 22;   // GX_TEVREG2
    s.cenv = cin[3] | (cin[2] << 4) | (cin[1] << 8) | (cin[0] << 12) | dest;
    s.aenv = (ain[3] << 4) | (ain[2] << 7) | (ain[1] << 10) | (ain[0] << 13) | dest;
    if (color_on) s.cenv |= ((uint32_t)(e.color_bias & 3) << 16) | ((uint32_t)(e.color_op & 1) << 18) | ((e.color_clamp ? 1u : 0u) << 19) | ((uint32_t)(e.color_scale & 3) << 20);
    else s.cenv |= 1u << 19;
    if (alpha_on) s.aenv |= ((uint32_t)(e.alpha_bias & 3) << 16) | ((uint32_t)(e.alpha_op & 1) << 18) | ((e.alpha_clamp ? 1u : 0u) << 19) | ((uint32_t)(e.alpha_scale & 3) << 20);
    else s.aenv |= 1u << 19;
    st.push_back(s);
  };
  // A texture's flags as its material's stages were built with them; one lit both ways has a stage in
  // each part (TObjMakeTExp), its alpha worked in only once (`again`).
  auto built = [&](size_t i) { const TObj& t = m.textures[i]; return t.projected ? t.built_flags : t.flags; };
  auto alpha_stage = [&](const TObj& t, Stage& s) {
    switch ((t.flags & TOBJ_ALPHAMAP_MASK) >> 20) {   // TEX_ALPHAMAP_*: none, alpha mask, blend, modulate, replace, pass, add, sub
      case 1: s.aenv = alpha_env(CA_APREV, CA_TEXA, CA_TEXA, CA_ZERO); break;
      case 2: s.aenv = alpha_env(CA_APREV, CA_TEXA, CA_KONST, CA_ZERO); s.ka = blend_sel(t.blending); break;
      case 3: s.aenv = alpha_env(CA_ZERO, CA_APREV, CA_TEXA, CA_ZERO); break;
      case 4: s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA); break;
      case 6: s.aenv = alpha_env(CA_TEXA, CA_ZERO, CA_ZERO, CA_APREV); break;
      case 7: s.aenv = alpha_env_op(CA_TEXA, CA_ZERO, CA_ZERO, CA_APREV, true); break;
      default: s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV); break;
    }
  };
  auto texture_stage = [&](size_t i, bool again) {
    const TObj& t = m.textures[i];
    bool color_tev = false, alpha_tev = false;
    tobj_tev_stage(t, (int)i, color_tev, alpha_tev);
    Stage s;
    s.tex = (int)i;
    const uint32_t cm = (t.flags & TOBJ_COLORMAP_MASK) >> 16;
    switch (cm) {
      case CM_ALPHA_MASK: s.cenv = color_env(CC_CPREV, CC_TEXC, CC_TEXA, CC_ZERO); break;
      case CM_RGB_MASK: s.cenv = color_env(CC_CPREV, CC_TEXC, CC_TEXC, CC_ZERO); break;
      case CM_BLEND: s.cenv = color_env(CC_CPREV, CC_TEXC, CC_KONST, CC_ZERO); s.kc = blend_sel(t.blending); break;
      case CM_MODULATE: s.cenv = color_env(CC_ZERO, CC_CPREV, CC_TEXC, CC_ZERO); break;
      case CM_REPLACE: s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC); break;
      case CM_ADD: s.cenv = color_env(CC_TEXC, CC_ZERO, CC_ZERO, CC_CPREV); break;
      case CM_SUB: s.cenv = color_env_op(CC_TEXC, CC_ZERO, CC_ZERO, CC_CPREV, true); break;
      default: s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_CPREV); break;   // none, pass
    }
    if (again) s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
    else alpha_stage(t, s);
    // Its own TEV stage's result (REG2) in place of the texture's colour and alpha.
    if (color_tev || alpha_tev) {
      auto swap_c = [&](uint32_t env) {
        for (int k = 0; k < 4; ++k) {
          const uint32_t shift = (uint32_t)(4 * k), v = (env >> shift) & 15;
          uint32_t r = v;
          if (color_tev && v == CC_TEXC) r = 6;        // C2
          else if (alpha_tev && v == CC_TEXA) r = 7;   // A2
          env = (env & ~(15u << shift)) | (r << shift);
        }
        return env;
      };
      auto swap_a = [&](uint32_t env) {
        if (!alpha_tev) return env;
        for (int k = 0; k < 4; ++k) {
          const uint32_t shift = (uint32_t)(4 + 3 * k), v = (env >> shift) & 7;
          if (v == CA_TEXA) env = (env & ~(7u << shift)) | (3u << shift);   // A2
        }
        return env;
      };
      s.cenv = swap_c(s.cenv);
      s.aenv = swap_a(s.aenv);
    }
    st.push_back(s);
  };
  for (size_t i = 0; i < nt; ++i)
    if (built(i) & (LIGHTMAP_DIFFUSE | LIGHTMAP_AMBIENT)) texture_stage(i, false);
  if (rm & RENDER_DIFFUSE) {
    Stage s;
    s.cenv = color_env(CC_ZERO, CC_CPREV, CC_RASC, CC_ZERO);
    s.aenv = alpha_env(CA_ZERO, CA_APREV, CA_RASA, CA_ZERO);
    s.channel = 0;
    st.push_back(s);
  }
  if (specular) {
    // MObjMakeTExp: the specular colour, then each specular light map (TEX_LIGHTMAP_SPECULAR) by its
    // colour map (Marth's: the colour times the map), times the specular light (colour 1), added to
    // what is drawn so far. The game keeps the specular colour in REG2 as it goes (TExp compile);
    // so does this. Without a map: the colour times the light in one stage.
    bool spec_map = false;
    for (size_t i = 0; i < nt; ++i)
      if (built(i) & LIGHTMAP_SPECULAR) spec_map = true;
    if (!spec_map) {
      Stage s;
      s.cenv = color_env(CC_ZERO, CC_KONST, CC_RASC, CC_CPREV);
      s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
      s.kc = KC_K1;
      s.channel = 1;
      st.push_back(s);
    } else {
      constexpr uint32_t kC2 = 6, kToC2 = 3u << 22;
      Stage s0;
      s0.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_KONST) | kToC2;
      s0.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV) | kToC2;
      s0.kc = KC_K1;
      st.push_back(s0);
      for (size_t i = 0; i < nt; ++i) {
        const TObj& t = m.textures[i];
        if (!(built(i) & LIGHTMAP_SPECULAR)) continue;
        Stage s;
        s.tex = (int)i;
        const uint32_t cm = (t.flags & TOBJ_COLORMAP_MASK) >> 16;
        switch (cm) {
          case CM_ALPHA_MASK: s.cenv = color_env(kC2, CC_TEXC, CC_TEXA, CC_ZERO); break;
          case CM_RGB_MASK: s.cenv = color_env(kC2, CC_TEXC, CC_TEXC, CC_ZERO); break;
          case CM_BLEND: s.cenv = color_env(kC2, CC_TEXC, CC_KONST, CC_ZERO); s.kc = blend_sel(t.blending); break;
          case CM_REPLACE: s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC); break;
          case CM_ADD: s.cenv = color_env(CC_TEXC, CC_ZERO, CC_ZERO, kC2); break;
          case CM_SUB: s.cenv = color_env_op(CC_TEXC, CC_ZERO, CC_ZERO, kC2, true); break;
          case CM_MODULATE: s.cenv = color_env(CC_ZERO, kC2, CC_TEXC, CC_ZERO); break;
          default: s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, kC2); break;
        }
        s.cenv |= kToC2;
        if (built(i) & (LIGHTMAP_DIFFUSE | LIGHTMAP_AMBIENT)) s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
        else alpha_stage(t, s);   // (the alpha goes on in PREV)
        st.push_back(s);
      }
      Stage s;
      s.cenv = color_env(CC_ZERO, kC2, CC_RASC, CC_CPREV);
      s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
      s.channel = 1;
      st.push_back(s);
    }
  }
  for (size_t i = 0; i < nt; ++i)
    if (built(i) & LIGHTMAP_EXT) texture_stage(i, (built(i) & (LIGHTMAP_DIFFUSE | LIGHTMAP_AMBIENT | (specular ? LIGHTMAP_SPECULAR : 0u))) != 0);
  // The shadows (TObjSetupTevModulateShadow): what is drawn so far times each one's picture; first
  // the material's own projected ones (TEX_LIGHTMAP_SHADOW: Fountain of Dreams' reflection).
  for (size_t i = 0; i < nt; ++i) {
    if (!m.textures[i].projected || (m.textures[i].flags & 0xF) != COORD_SHADOW || !(m.textures[i].flags & LIGHTMAP_SHADOW)) continue;
    Stage s;
    s.tex = (int)i;
    s.cenv = color_env(CC_ZERO, CC_CPREV, CC_TEXC, CC_ZERO);
    s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
    st.push_back(s);
  }
  for (size_t k = 0; k < nshadow; ++k) {
    Stage s;
    s.tex = (int)(nt + k);
    s.cenv = color_env(CC_ZERO, CC_CPREV, CC_TEXC, CC_ZERO);
    s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
    st.push_back(s);
  }
  // The colour animation (ftMaterial_800BF534 and _800BF6BC): its light's colour added where the
  // alpha light falls (REG0), then its colour mixed in by its alpha (REG1 the colour, REG2 the mix).
  constexpr uint32_t CC_C0 = 2, CC_C1 = 4, CC_C2 = 6;
  auto tev_reg = [&](uint32_t reg, const uint8_t col[3], uint8_t alpha) {
    c.bp(0xE0 + 2 * reg, col[0] | ((uint32_t)alpha << 12));
    c.bp(0xE1 + 2 * reg, col[2] | ((uint32_t)col[1] << 12));
  };
  if (alpha_light && st.size() < 15) {
    Stage s;
    s.cenv = color_env(CC_ZERO, CC_C0, CC_RASA, CC_CPREV);
    s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
    s.channel = 1;
    st.push_back(s);
    tev_reg(1, coloverlay_.light_rgba, 0);
  }
  const uint8_t* mixed = layer_ == Layer::Outline ? layer_rgba_ : layer_ == Layer::Body && coloverlay_.color ? coloverlay_.rgba : nullptr;
  if (mixed && regs_free && st.size() < 16) {
    Stage s;
    // (Its mix in REG1's alpha: REG2 is the specular colour's while the specular is worked out.)
    constexpr uint32_t CC_A1 = 5;
    s.cenv = color_env(CC_CPREV, CC_C1, CC_A1, CC_ZERO);
    s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
    st.push_back(s);
    tev_reg(2, mixed, mixed[3]);
  }
  // A texture with a TEV of its own has the registers: K1 instead (free without a specular colour), in two steps.
  const bool mix_konst = mixed && !regs_free && !specular && !tinted_ && !flat && st.size() < 15;
  if (mix_konst) {
    Stage s;
    s.cenv = color_env(CC_CPREV, CC_ZERO, CC_KONST, CC_ZERO);
    s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_APREV);
    s.kc = 0x1D;   // K1's alpha: what is left of the material
    st.push_back(s);
    s.cenv = color_env(CC_KONST, CC_ZERO, CC_ZERO, CC_CPREV);
    s.kc = KC_K1;   // and the colour, already times it
    st.push_back(s);
  }
  // set_tint: what is drawn times K1 (free without a specular colour), doubled when it brightens.
  const bool tinted = tinted_ && !flat && !specular && st.size() < 16;
  const bool tint_twice = tinted && std::max({tint_[0], tint_[1], tint_[2], tint_[3]}) > 1.0f;
  if (tinted) {
    Stage s;
    s.cenv = color_env(CC_ZERO, CC_CPREV, CC_KONST, CC_ZERO) | (tint_twice ? 1u << 20 : 0u);
    s.aenv = alpha_env(CA_ZERO, CA_APREV, CA_KONST, CA_ZERO) | (tint_twice ? 1u << 20 : 0u);
    s.kc = KC_K1;
    s.ka = 0x1D;   // K1's alpha
    st.push_back(s);
  }
  if (flat) {   // the shadow's picture: the channel's grey alone
    st.clear();
    Stage s;
    s.cenv = color_env(CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    s.aenv = alpha_env(CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA);
    s.channel = 0;
    st.push_back(s);
  }
  if (st.size() > 16) st.resize(16);
  const uint32_t stages = (uint32_t)st.size();
  for (uint32_t s = 0; s < stages; ++s) {
    c.bp(0xC0 + 2 * s, st[s].cenv);
    c.bp(0xC1 + 2 * s, st[s].aenv);
    c.bp(0x10 + s, 0);   // no indirect
  }
  for (uint32_t s = 0; s < stages; s += 2) {
    auto order = [&](uint32_t k) -> uint32_t {
      if (k >= stages) return 7u << 7;
      const Stage& x = st[k];
      const bool tex = x.tex >= 0;
      const uint32_t i = tex ? (uint32_t)x.tex : 7u;
      return (tex ? i : 7u) | ((tex ? i : 0u) << 3) | ((tex ? 1u : 0u) << 6) | (x.channel << 7);
    };
    c.bp(0x28 + s / 2, order(s) | (order(s + 1) << 12));
  }
  // Konstants: K0 the diffuse colour and alpha, K1 the specular colour, K2 a texture's blending.
  {
    auto konst = [&](uint32_t reg, const uint8_t col[4]) {
      c.bp(0xE0 + 2 * reg, col[0] | ((uint32_t)col[3] << 12) | (1u << 23));
      c.bp(0xE1 + 2 * reg, col[2] | ((uint32_t)col[1] << 12) | (1u << 23));
    };
    const uint8_t k0[4] = {m.diffuse[0], m.diffuse[1], m.diffuse[2], (uint8_t)std::clamp(m.alpha * 255.0f, 0.0f, 255.0f)};
    konst(0, k0);
    uint8_t k1[4] = {m.specular[0], m.specular[1], m.specular[2], m.specular[3]};
    if (tinted) for (int k = 0; k < 4; ++k) k1[k] = (uint8_t)std::lround(std::clamp(tint_[k] * (tint_twice ? 0.5f : 1.0f), 0.0f, 1.0f) * 255.0f);
    if (mix_konst) { for (int k = 0; k < 3; ++k) k1[k] = (uint8_t)((mixed[k] * mixed[3] + 127) / 255); k1[3] = mixed[3]; }
    konst(1, k1);
    const uint8_t k2[4] = {kslots[0], kslots[1], kslots[2], kslots[3]}, k3[4] = {kslots[4], kslots[5], kslots[6], kslots[7]};
    konst(2, k2);
    konst(3, tev_used ? tev_konst : k3);   // (a texture's own TEV takes K3: few materials blend five textures)
    if (tev_used) {
      auto reg = [&](uint32_t r, const uint8_t col[4]) {   // GX_TEVREG0/1: colour registers, not konstants
        c.bp(0xE0 + 2 * r, col[0] | ((uint32_t)col[3] << 12));
        c.bp(0xE1 + 2 * r, col[2] | ((uint32_t)col[1] << 12));
        c.bp(0xE1 + 2 * r, col[2] | ((uint32_t)col[1] << 12));   // (written twice, as GXSetTevColor does)
        c.bp(0xE1 + 2 * r, col[2] | ((uint32_t)col[1] << 12));
      };
      reg(1, tev_reg0);
      reg(2, tev_reg1);
    }
    for (uint32_t i = 0; i < 8; ++i) {
      const uint32_t swap = (i & 1) ? (2u | (3u << 2)) : (0u | (1u << 2));
      const uint32_t s0 = 2 * i, s1 = 2 * i + 1;
      const uint32_t kc0 = s0 < stages ? st[s0].kc : KC_K0, ka0 = s0 < stages ? st[s0].ka : KA_K0;
      const uint32_t kc1 = s1 < stages ? st[s1].kc : KC_K0, ka1 = s1 < stages ? st[s1].ka : KA_K0;
      c.bp(0xF6 + i, swap | (kc0 << 4) | (ka0 << 9) | (kc1 << 14) | (ka1 << 19));
    }
  }
  // Pixel engine (HSD_SetupPEMode): the material's own settings, or the defaults: translucent blends, and
  // where it writes depth too leaves out what is fully clear.
  const bool xlu = (m.render_mode & RENDER_XLU) != 0;
  if (layer_ == Layer::OutlineDepth) {
    c.bp(0xF3, (7u << 16) | (7u << 19));
    c.bp(0x41, (5u << 5) | (4u << 8));
    c.bp(0x40, 1u | (3u << 1) | (1u << 4));
  } else if (m.has_pe) {
    c.bp(0xF3, m.alpha_ref0 | ((uint32_t)m.alpha_ref1 << 8) | ((uint32_t)(m.alpha_comp0 & 7) << 16) | ((uint32_t)(m.alpha_comp1 & 7) << 19) |
                   ((uint32_t)(m.alpha_op & 3) << 22));
    const bool subtract = m.blend_type == 3;
    c.bp(0x41, (m.blend_type == 1 || subtract ? 1u : 0u) | (m.blend_type == 2 ? 1u << 1 : 0u) | ((m.pe_flags & 1) ? 1u << 3 : 0u) | ((uint32_t)(m.dst_factor & 7) << 5) |
                   ((uint32_t)(m.src_factor & 7) << 8) | (subtract ? 1u << 11 : 0u) | ((uint32_t)(m.logic_op & 15) << 12));
    c.bp(0x40, ((m.pe_flags & 0x10) ? 1u : 0u) | ((uint32_t)(m.z_comp & 7) << 1) | ((m.pe_flags & 0x20) ? (1u << 4) : 0u));
  } else {
    const bool writes = !(m.render_mode & RENDER_NO_ZUPDATE) && layer_ != Layer::Outline;
    c.bp(0xF3, xlu && writes ? (4u << 16) | (4u << 19) : (7u << 16) | (7u << 19));
    c.bp(0x41, (xlu ? 1u : 0u) | (1u << 3) | (5u << 5) | (4u << 8));
    c.bp(0x40, 1u | ((m.render_mode & RENDER_ZMODE_ALWAYS ? 7u : 3u) << 1) | (writes ? 1u << 4 : 0u));
  }
  if (overlay_) c.bp(0x40, 0);   // no depth test, no depth written: over what is there
  if (studio_flat) {   // solid, in front of what is behind it
    c.bp(0xF3, (7u << 16) | (7u << 19));
    c.bp(0x41, (1u << 3));
    c.bp(0x40, 1u | (3u << 1) | (1u << 4));
  } else if (flat) {   // HSD_ShadowStartRender's PE: no blending, no depth
    c.bp(0xF3, (7u << 16) | (7u << 19));
    c.bp(0x41, (1u << 3));
    c.bp(0x40, 0);
  }
  // HSD_JObjMakePositionMtx: the joint's view matrix, turned to face the camera for billboards.
  const Mtx34 pmtx_owner = position_mtx(v.view * owner.world, owner.flags, (size_t)d.joint < pose_.size() ? pose_[(size_t)d.joint].rot[2] : 0.0f);
  // The shadows' post-transform matrices: from the view-space position back to the world
  // (HSD's TEX_COORD_SHADOW: the shadow's matrix times the camera's inverse), then into the shadow.
  if (nshadow) {
    const Mtx34 back = v.view.inverse();
    size_t k = 0;
    while (k < nshadow) {
      const Mtx34 post = cast[k]->project * back;
      c.xff((uint16_t)(0x500 + 12 * (nt + k)), &post.m[0][0], 12);
      ++k;
    }
  }
  for (const PObj& p : d.pobjs) {
    // ---- matrices, as SetupRigidModelMtx / SetupSharedVtxModelMtx / SetupEnvelopeModelMtx.
    const uint16_t type = p.flags & POBJ_TYPE_MASK;
    const Mtx34& pmtx = pmtx_owner;
    if (type == POBJ_ENVELOPE) {
      // The model node matrix: none at a skeleton root; else back into the skeleton's space.
      bool have_right = false;
      Mtx34 right;
      if (!(owner.flags & JOBJ_SKELETON_ROOT)) {
        const int sk = skeleton_of(d.joint);
        if (sk >= 0) {
          have_right = true;
          const Joint& x = joints_[(size_t)sk];
          if (sk == d.joint) right = x.inverse_bind.inverse();
          else if (x.flags & JOBJ_SKELETON_ROOT) right = x.world.inverse() * owner.world;
          else right = (x.world * x.inverse_bind).inverse() * owner.world;
        }
      }
      for (size_t e = 0; e < p.envelopes.size() && e < 10; ++e) {
        const Envelope& env = p.envelopes[e];
        Mtx34 mm;
        if (env.parts.size() == 1 && env.parts[0].second >= 1.0f - 1e-6f && env.parts[0].first >= 0) {
          const Joint& j = joints_[(size_t)env.parts[0].first];
          mm = have_right ? j.world * j.inverse_bind : j.world;
        } else {
          for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) mm.m[r][k] = 0;
          for (const auto& part : env.parts) {
            if (part.first < 0) continue;
            const Joint& j = joints_[(size_t)part.first];
            const Mtx34 t = j.world * j.inverse_bind;
            for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) mm.m[r][k] += t.m[r][k] * part.second;
          }
        }
        if (have_right) mm = mm * right;
        const Mtx34 full = v.view * mm;
        load_pos(c, (int)e, full);
        load_nrm(c, (int)e, full);
        if (reflection) load_nrm_tex(c, 30 + 3 * (int)e, full);
      }
    } else if (type == POBJ_SKIN && p.joint >= 0) {
      load_pos(c, 0, pmtx);
      load_nrm(c, 0, pmtx);
      if (reflection) load_nrm_tex(c, 30, pmtx);
      const Mtx34 second = v.view * joints_[(size_t)p.joint].world;
      load_pos(c, 1, second);
      load_nrm(c, 1, second);
    } else {
      load_pos(c, 0, pmtx);
      load_nrm(c, 0, pmtx);
      if (reflection) load_nrm_tex(c, 30, pmtx);
    }
    c.cp(0x30, matidx | 0u);
    c.cp(0x40, matidx_b);
    c.xf1(0x1018, matidx);
    c.xf1(0x1019, matidx_b);
    // ---- vertex descriptor, attribute formats and arrays.
    uint32_t vcd_lo = 0, vcd_hi = 0, vat_a = (1u << 30), vat_b = (1u << 31), vat_c = 0;
    for (const Attr& at : p.attrs) {
      const uint32_t type2 = at.type & 3;
      if (at.attr == 0) { vcd_lo |= type2 ? 1u : 0u; continue; }                          // PNMTXIDX (direct)
      if (at.attr >= 1 && at.attr <= 8) { vcd_lo |= (type2 ? 1u : 0u) << at.attr; continue; } // texture matrix indices
      if (at.attr == 9 && p.shape_pos) {   // a morphing mesh's blended positions: f32 xyz, indexed as its own
        vcd_lo |= type2 << 9; vat_a |= 1u | (4u << 1);
        if (type2 == 2 || type2 == 3) { c.cp(0xA0, p.shape_pos); c.cp(0xB0, 12); }
        continue;
      }
      if (at.attr == 10 && p.shape_nrm) {
        vcd_lo |= type2 << 11; vat_a |= 4u << 10;
        if (type2 == 2 || type2 == 3) { c.cp(0xA1, p.shape_nrm); c.cp(0xB1, 12); }
        continue;
      }
      if (at.attr == 9) { vcd_lo |= type2 << 9; vat_a |= (at.count & 1) | ((at.comp & 7) << 1) | ((at.frac & 31) << 4); }
      else if (at.attr == 10 || at.attr == 25) {   // normals, or normal-binormal-tangent (bump mapped meshes)
        vcd_lo |= type2 << 11;
        vat_a |= ((at.attr == 25 || at.count == 1 || at.count == 2) ? 1u : 0u) << 9 | ((at.comp & 7) << 10);
        if (at.count == 2) vat_a |= 1u << 31;
      } else if (at.attr == 11) { vcd_lo |= type2 << 13; vat_a |= (at.count & 1) << 13 | ((at.comp & 7) << 14); }
      else if (at.attr == 12) { vcd_lo |= type2 << 15; vat_a |= (at.count & 1) << 17 | ((at.comp & 7) << 18); }
      else if (at.attr >= 13 && at.attr <= 20) {
        const uint32_t t = at.attr - 13;
        vcd_hi |= type2 << (2 * t);
        const uint32_t f = (at.count & 1) | ((at.comp & 7) << 1) | ((at.frac & 31) << 4);
        switch (t) {
          case 0: vat_a |= f << 21; break;
          case 1: vat_b |= f; break;
          case 2: vat_b |= f << 9; break;
          case 3: vat_b |= f << 18; break;
          case 4: vat_b |= (f & 0xF) << 27; vat_c |= (at.frac & 31); break;
          case 5: vat_c |= f << 5; break;
          case 6: vat_c |= f << 14; break;
          case 7: vat_c |= f << 23; break;
        }
      } else {
        continue;
      }
      if ((type2 == 2 || type2 == 3) && at.has_data) {
        const uint32_t array = (at.attr == 25 ? 10u : at.attr) - 9;
        c.cp((uint8_t)(0xA0 + array), base_ + at.data);
        c.cp((uint8_t)(0xB0 + array), at.stride);
      }
    }
    c.cp(0x50, vcd_lo);
    c.cp(0x60, vcd_hi);
    c.cp((uint8_t)(0x70 + kFormat), vat_a);
    c.cp((uint8_t)(0x80 + kFormat), vat_b);
    c.cp((uint8_t)(0x90 + kFormat), vat_c);
    // Gen mode: textures, one colour channel, the TEV stages, culling as the mesh asks.
    uint32_t cull = 0;
    if ((p.flags & 0x4000) && (p.flags & 0x8000)) cull = 3;
    else if (p.flags & 0x8000) cull = mirrored_ ? 2 : 1;   // back faces (front, seen in a mirror)
    else if (p.flags & 0x4000) cull = mirrored_ ? 1 : 2;   // front faces
    c.bp(0x00, (uint32_t)std::max<size_t>(ntex, 1) | (nchans << 4) | ((stages - 1) << 10) | (cull << 14));
    // The display list: its primitives carry the vertex format in their opcode (VAT slot as the
    // archive wrote it). Melee's lists use slot 0; ours is kFormat: set slot 0 the same.
    c.cp(0x70, vat_a);
    c.cp(0x80, vat_b);
    c.cp(0x90, vat_c);
    const uint32_t addr = base_ + p.list;
    const uint8_t call[9] = {0x40, (uint8_t)(addr >> 24), (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr,
                             (uint8_t)(p.list_size >> 24), (uint8_t)(p.list_size >> 16), (uint8_t)(p.list_size >> 8), (uint8_t)p.list_size};
    c.raw(call, sizeof call);
  }
}

}  // namespace launcher

namespace launcher {
bool load_scene_lights(const Archive& a, const char* scene_root, std::vector<Light3D>& out) {
  out.clear();
  uint32_t scene = 0, lists = 0;
  if (!a.root(scene_root, &scene) || !a.pointer(scene + 8, &lists)) return false;
  return load_light_lists(a, lists, out);
}

void read_light_falloff(const Archive& a, uint32_t desc, Light3D& l) {
  uint16_t raw = 0;
  uint32_t u = 0;
  if (l.type < 2 || !a.pointer(desc + 0x18, &u)) return;
  a.u16(desc + 0x0A, &raw);
  auto f = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float x; std::memcpy(&x, &w, 4); return std::isfinite(x) ? x : 0.0f; };
  if (l.type == 2 ? (raw & 1) != 0 : raw != 0) {   // GX's own numbers
    if (l.type == 3) for (uint32_t k = 0; k < 3; ++k) l.angle[k] = f(u + 4 * k);
    for (uint32_t k = 0; k < 3; ++k) l.distance[k] = f(u + 0x0C + 4 * k);
    return;
  }
  if (l.type == 3) {   // GXInitLightSpot
    const float cutoff = f(u);
    uint32_t fn = 0;
    a.u32(u + 4, &fn);
    const float cr = std::cos(3.1415927f * cutoff / 180.0f), n = 1.0f - cr, d = n * n;
    float* o = l.angle;
    auto set = [&](float x, float y, float z) { o[0] = x; o[1] = y; o[2] = z; };
    if (cutoff > 0.0f && cutoff <= 90.0f) switch (fn) {
      case 1: set(-1000.0f * cr, 1000.0f, 0.0f); break;
      case 2: set(-cr / n, 1.0f / n, 0.0f); break;
      case 3: set(0.0f, -cr / n, 1.0f / n); break;
      case 4: set(cr * (cr - 2.0f) / d, 2.0f / d, -1.0f / d); break;
      case 5: set(-4.0f * cr / d, 4.0f * (1.0f + cr) / d, -4.0f / d); break;
      case 6: set(1.0f - 2.0f * cr * cr / d, 4.0f * cr / d, -2.0f / d); break;
      default: break;
    }
    u += 8;
  }
  // GXInitLightDistAttn: this bright at this distance.
  const float br = f(u), dist = f(u + 4);
  uint32_t fn = 0;
  a.u32(u + 8, &fn);
  if (dist <= 0.0f || br <= 0.0f || br >= 1.0f) return;
  const float far = (1.0f - br) / (br * dist);
  if (fn == 1) l.distance[1] = far;
  else if (fn == 2) { l.distance[1] = 0.5f * far; l.distance[2] = 0.5f * far / dist; }
  else if (fn == 3) l.distance[2] = far / dist;
}

void load_light_desc(const Archive& a, uint32_t desc, std::vector<Light3D>& out) {
  auto f = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float x; std::memcpy(&x, &w, 4); return std::isfinite(x) ? x : 0.0f; };
  for (int guard = 0; guard < 16; ++guard) {
    Light3D l;
    uint16_t flags = 0;
    a.u16(desc + 8, &flags);
    l.type = flags & 3;
    l.diffuse = (flags & (1u << 2)) != 0;
    l.specular = (flags & (1u << 3)) != 0;
    if (const uint8_t* b = a.bytes(desc + 0x0C, 4)) std::memcpy(l.color, b, 4);
    uint32_t p = 0;
    if (a.pointer(desc + 0x10, &p)) for (int k = 0; k < 3; ++k) l.pos[k] = f(p + 4 + 4 * (uint32_t)k);
    if (a.pointer(desc + 0x14, &p)) for (int k = 0; k < 3; ++k) l.interest[k] = f(p + 4 + 4 * (uint32_t)k);
    read_light_falloff(a, desc, l);
    if (!(flags & (1u << 5))) out.push_back(l);   // not hidden
    if (!a.pointer(desc + 4, &desc)) break;
  }
}

bool load_light_lists(const Archive& a, uint32_t lists, std::vector<Light3D>& out) {
  out.clear();
  for (uint32_t i = 0; i < 16; ++i) {
    uint32_t list = 0, desc = 0;
    if (!a.pointer(lists + 4 * i, &list)) break;
    if (a.pointer(list, &desc)) load_light_desc(a, desc, out);
  }
  return !out.empty();
}
}  // namespace launcher
