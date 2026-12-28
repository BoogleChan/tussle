// A software GX for pictures made off the screen (soft_gx.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "soft_gx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <tuple>

#include "gx_texture.h"

namespace {
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
float bef(const uint8_t* p) { uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return f; }
int32_t s11(uint32_t v) { v &= 0x7FF; return (v & 0x400) ? (int32_t)v - 0x800 : (int32_t)v; }
}  // namespace

namespace launcher {

void SoftGx::clear(float r, float g, float b) {
  fb.assign((size_t)w * h * 3, 0);
  zb.assign((size_t)w * h, 1e30f);
  for (size_t i = 0; i < fb.size(); i += 3) { fb[i] = r; fb[i + 1] = g; fb[i + 2] = b; }
}

// GXCopyTex: part of the picture into guest memory, RGB565 or RGBA8 tiles (the shadows', the practice window's), then
// cleared when asked. The other formats are left alone.
void SoftGx::copy_out(uint32_t trigger) {
  const uint32_t tpf = trigger >> 3 & 15, format = tpf / 2 + (tpf & 1) * 8;
  const int x0 = bp[0x49] & 0x3FF, y0 = bp[0x49] >> 10 & 0x3FF, cw = (int)(bp[0x4A] & 0x3FF) + 1, ch = (int)(bp[0x4A] >> 10 & 0x3FF) + 1;
  uint8_t* out = const_cast<uint8_t*>(ram) + ((bp[0x4B] & 0xFFFFFF) << 5);
  const size_t row = (size_t)(bp[0x4D] & 0x3FF) << 5;
  if (format == 4 || format == 6)
    for (int y = 0; y < ch; ++y)
      for (int x = 0; x < cw; ++x) {
        const int px = std::min(x0 + x, w - 1), py = std::min(y0 + y, h - 1);
        int c[3];
        for (int q = 0; q < 3; ++q) c[q] = (int)(std::min(1.0f, std::max(0.0f, fb[(size_t)(py * w + px) * 3 + q])) * 255 + 0.5f);
        uint8_t* tile = out + row * (size_t)(y / 4) + (size_t)(x / 4) * (format == 6 ? 64 : 32);
        const int at = ((y & 3) * 4 + (x & 3)) * 2;
        if (format == 6) { tile[at] = 255; tile[at + 1] = (uint8_t)c[0]; tile[32 + at] = (uint8_t)c[1]; tile[33 + at] = (uint8_t)c[2]; }
        else { const int v = c[0] >> 3 << 11 | c[1] >> 2 << 5 | c[2] >> 3; tile[at] = (uint8_t)(v >> 8); tile[at + 1] = (uint8_t)v; }
      }
  if (trigger >> 11 & 1)
    for (int y = y0; y < std::min(y0 + ch, h); ++y)
      for (int x = x0; x < std::min(x0 + cw, w); ++x) {
        const size_t i = (size_t)(y * w + x);
        fb[i * 3] = (float)(bp[0x4F] & 255) / 255; fb[i * 3 + 1] = (float)(bp[0x50] >> 8 & 255) / 255; fb[i * 3 + 2] = (float)(bp[0x50] & 255) / 255;
        zb[i] = 1e30f;
      }
}

void SoftGx::bp_write(uint32_t v) {
  const uint32_t r = v >> 24;
  uint32_t val = v & 0xFFFFFF;
  bp[r] = val;
  if (r == 0x52 && ram && !(val >> 14 & 1)) copy_out(val);
  if (r >= 0xE0 && r <= 0xE7) {
    const int idx = (int)(r - 0xE0) / 2;
    const bool konst = (val >> 23) & 1;
    Tev& t = konst ? konst_ : regs_;
    if (!(r & 1)) { t.c[idx][0] = s11(val); t.c[idx][3] = s11(val >> 12); }
    else { t.c[idx][2] = s11(val); t.c[idx][1] = s11(val >> 12); }
  }
  if (r == 0x65 && ram) {
    const uint32_t addr = (bp[0x64] & 0x1FFFFF) << 5;   // 21 bits, as gx_core reads it
    const uint32_t tmem = (val & 0x3FF) * 512, bytes = ((val >> 10) & 0x7FF) * 16 * 2;
    if (tmem + bytes <= tlut_.size()) std::memcpy(&tlut_[tmem], ram + addr, bytes);
  }
}

void SoftGx::run(const std::vector<uint8_t>& fifo) {
  run_bytes(fifo.data(), fifo.data() + fifo.size(), 0);
}

void SoftGx::run_bytes(const uint8_t* p, const uint8_t* end, int depth) {
  while (p && p < end) {
    const uint8_t op = *p++;
    if (op == 0x00) continue;
    if (op == 0x08) { const uint8_t reg = p[0]; cp[reg] = be32(p + 1); p += 5; continue; }
    if (op == 0x10) {
      const int n = be16(p) + 1; const uint16_t addr = be16(p + 2); p += 4;
      for (int i = 0; i < n; ++i) {
        const uint32_t a = addr + (uint32_t)i;
        const uint32_t u = be32(p); p += 4;
        if (a < 0x680) { float f; std::memcpy(&f, &u, 4); xfmem[a] = f; }
        else if (a >= 0x1000 && a < 0x1100) xfreg[a - 0x1000] = u;
      }
      continue;
    }
    if (op == 0x61) { bp_write(be32(p)); p += 4; continue; }
    if (op == 0x40) {   // call a display list in guest memory
      const uint32_t addr = be32(p) & 0x3FFFFFFF, size = be32(p + 4);
      p += 8;
      if (ram && depth < 2 && size < (1u << 22)) { ++lists; run_bytes(ram + addr, ram + addr + size, depth + 1); }
      else ++skipped_lists;
      continue;
    }
    if (op == 0x48) continue;
    if ((op & 0xE7) == 0x20) { p += 4; continue; }
    if (op >= 0x80 && op < 0xC0) {
      const int n = be16(p); p += 2;
      draw((uint8_t)(op & 0xF8), op & 7, n, p);
      continue;
    }
    std::fprintf(stderr, "soft gx: unknown opcode %02X\n", op);
    return;
  }
}

void SoftGx::draw(uint8_t op, int vat, int n, const uint8_t*& p) {
  ++prims;
  const uint32_t lo = cp[0x50], hi = cp[0x60], va = cp[0x70 + vat], vb = cp[0x80 + vat];
  struct V { float x, y, z, w; float c[4]; float c1[4]; float st[8][3]; };
  const uint32_t ngen = std::min<uint32_t>(xfreg[0x3F] & 15, 8);
  std::vector<V> vs((size_t)n);
  const uint32_t mi = cp[0x30];
  const float* P = reinterpret_cast<const float*>(&xfreg[0x20]);
  const float* VP = reinterpret_cast<const float*>(&xfreg[0x1A]);
  const uint32_t pos_mode = (lo >> 9) & 3, nrm_mode = (lo >> 11) & 3, c0_mode = (lo >> 13) & 3, c1_mode = (lo >> 15) & 3;
  const uint32_t pos_fmt = (va >> 1) & 7, pos_shift = (va >> 4) & 31, pos_cnt = va & 1;
  const uint32_t nrm_fmt = (va >> 10) & 7, nrm_cnt = (va >> 9) & 1;
  const uint32_t c0_fmt = (va >> 14) & 7, c1_fmt = (va >> 18) & 7;
  uint32_t tex_mode[8], tex_fmt[8], tex_shift[8], tex_cnt[8];
  for (int i = 0; i < 8; ++i) tex_mode[i] = (hi >> (2 * i)) & 3;
  tex_cnt[0] = (va >> 21) & 1; tex_fmt[0] = (va >> 22) & 7; tex_shift[0] = (va >> 25) & 31;
  for (int i = 1; i < 4; ++i) { const uint32_t b = vb >> (9 * (i - 1)); tex_cnt[i] = b & 1; tex_fmt[i] = (b >> 1) & 7; tex_shift[i] = (b >> 4) & 31; }
  for (int i = 4; i < 8; ++i) { tex_cnt[i] = 1; tex_fmt[i] = 4; tex_shift[i] = 0; }
  const bool dequant = (va >> 30) & 1;
  auto comp_size = [](uint32_t fmt) -> uint32_t { return fmt == 0 || fmt == 1 ? 1 : fmt == 2 || fmt == 3 ? 2 : 4; };
  auto comp = [&](const uint8_t* q, uint32_t fmt, uint32_t shift, bool apply) -> float {
    float v;
    switch (fmt) {
      case 0: v = q[0]; break;
      case 1: v = (int8_t)q[0]; break;
      case 2: v = be16(q); break;
      case 3: v = (int16_t)be16(q); break;
      default: return bef(q);
    }
    return apply ? v / (float)(1u << shift) : v;
  };
  auto color_size = [](uint32_t fmt) -> uint32_t { return fmt == 0 || fmt == 3 ? 2 : fmt == 1 || fmt == 4 ? 3 : 4; };
  auto read_color = [&](const uint8_t* q, uint32_t fmt, float o[4]) {
    switch (fmt) {
      case 0: { const uint16_t c = be16(q); o[0] = ((c >> 11) & 31) / 31.0f; o[1] = ((c >> 5) & 63) / 63.0f; o[2] = (c & 31) / 31.0f; o[3] = 1; break; }
      case 1: case 2: o[0] = q[0] / 255.0f; o[1] = q[1] / 255.0f; o[2] = q[2] / 255.0f; o[3] = 1; break;
      case 3: { const uint16_t c = be16(q); o[0] = ((c >> 12) & 15) / 15.0f; o[1] = ((c >> 8) & 15) / 15.0f; o[2] = ((c >> 4) & 15) / 15.0f; o[3] = (c & 15) / 15.0f; break; }
      case 4: { const uint32_t c = (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2]; o[0] = ((c >> 18) & 63) / 63.0f; o[1] = ((c >> 12) & 63) / 63.0f; o[2] = ((c >> 6) & 63) / 63.0f; o[3] = (c & 63) / 63.0f; break; }
      default: o[0] = q[0] / 255.0f; o[1] = q[1] / 255.0f; o[2] = q[2] / 255.0f; o[3] = q[3] / 255.0f; break;
    }
  };
  // An attribute's data: right there, or by index into its array (CP 0xA0 + n bases, 0xB0 + n strides).
  auto fetch = [&](uint32_t mode, int array, uint32_t bytes) -> const uint8_t* {
    if (mode == 1) { const uint8_t* q = p; p += bytes; return q; }
    uint32_t idx;
    if (mode == 2) { idx = p[0]; p += 1; } else { idx = be16(p); p += 2; }
    if (!ram) return nullptr;
    const uint32_t base = cp[0xA0 + array] & 0x3FFFFFFF, stride = cp[0xB0 + array] & 0xFF;
    return ram + base + idx * stride;
  };
  const uint32_t pos_bytes = comp_size(pos_fmt) * (pos_cnt ? 3 : 2);
  const uint32_t nrm_bytes = comp_size(nrm_fmt) * (nrm_cnt ? 9 : 3);
  for (int i = 0; i < n; ++i) {
    V& v = vs[(size_t)i];
    const uint32_t mi2 = cp[0x40];
    uint32_t pmi = mi & 0x3F, tm[8];
    for (int k = 0; k < 8; ++k) tm[k] = (k < 4 ? mi >> (6 + 6 * k) : mi2 >> (6 * (k - 4))) & 0x3F;
    if (lo & 1) { pmi = p[0] & 0x3F; p += 1; }
    for (int k = 0; k < 8; ++k) if ((lo >> (1 + k)) & 1) { tm[k] = p[0] & 0x3F; p += 1; }
    float x = 0, y = 0, z = 0;
    if (pos_mode) {
      const uint8_t* q = fetch(pos_mode, 0, pos_bytes);
      if (q) {
        const uint32_t cs = comp_size(pos_fmt);
        x = comp(q, pos_fmt, pos_shift, true); y = comp(q + cs, pos_fmt, pos_shift, true);
        z = pos_cnt ? comp(q + 2 * cs, pos_fmt, pos_shift, true) : 0;
      }
    }
    float nx = 0, ny = 0, nz = 0;
    if (nrm_mode) {
      if (const uint8_t* q = fetch(nrm_mode, 1, nrm_bytes)) {
        const uint32_t cs = comp_size(nrm_fmt), sh = nrm_fmt == 1 ? 6u : nrm_fmt == 3 ? 14u : 0u;
        nx = comp(q, nrm_fmt, sh, true); ny = comp(q + cs, nrm_fmt, sh, true); nz = comp(q + 2 * cs, nrm_fmt, sh, true);
      }
    }
    const uint32_t m = xfreg[0x0C];
    v.c[0] = (m >> 24) / 255.0f; v.c[1] = ((m >> 16) & 255) / 255.0f; v.c[2] = ((m >> 8) & 255) / 255.0f; v.c[3] = (m & 255) / 255.0f;
    if (c0_mode) {
      const uint8_t* q = fetch(c0_mode, 2, color_size(c0_fmt));
      if (q) {
        float cc[4];
        read_color(q, c0_fmt, cc);
        if (xfreg[0x0E] & 1) for (int k = 0; k < 3; ++k) v.c[k] = cc[k];
        if (xfreg[0x10] & 1) v.c[3] = cc[3];
      }
    }
    if (c1_mode) fetch(c1_mode, 3, color_size(c1_fmt));
    float uv[8][2] = {};
    for (int k = 0; k < 8; ++k) {
      if (!tex_mode[k]) continue;
      const uint32_t cs = comp_size(tex_fmt[k]);
      const uint8_t* q = fetch(tex_mode[k], 4 + k, cs * (tex_cnt[k] ? 2 : 1));
      if (q) { uv[k][0] = comp(q, tex_fmt[k], tex_shift[k], dequant || tex_fmt[k] != 4); uv[k][1] = tex_cnt[k] ? comp(q + cs, tex_fmt[k], tex_shift[k], true) : 0; }
    }
    const float* M = &xfmem[pmi * 4];
    const float vx = M[0] * x + M[1] * y + M[2] * z + M[3];
    const float vy = M[4] * x + M[5] * y + M[6] * z + M[7];
    const float vz = M[8] * x + M[9] * y + M[10] * z + M[11];
    const float* N = &xfmem[0x400 + (pmi & 31) * 3];
    float en[3] = {N[0] * nx + N[1] * ny + N[2] * nz, N[3] * nx + N[4] * ny + N[5] * nz, N[6] * nx + N[7] * ny + N[8] * nz};
    { const float l = std::sqrt(en[0] * en[0] + en[1] * en[1] + en[2] * en[2]); if (l > 1e-6f) for (float& e : en) e /= l; }
    // The channels' lights (XF 0x100A.. ambient, 0x100E.. controls; the lights at 0x600, 0x10 each).
    const float eye[3] = {vx, vy, vz};
    auto light = [&](uint32_t ctrl, uint32_t amb, float col[4], int from, int to) {
      if (!((ctrl >> 1) & 1)) return;
      const uint32_t mask = ((ctrl >> 2) & 15) | (((ctrl >> 11) & 15) << 4), fn = (ctrl >> 7) & 3;
      float sum[4];
      for (int k = 0; k < 4; ++k) sum[k] = (float)((amb >> (24 - 8 * k)) & 255) / 255.0f;
      for (int li = 0; li < 8; ++li) {
        if (!((mask >> li) & 1)) continue;
        const float* L = &xfmem[0x600 + 0x10 * li];
        uint32_t lc; std::memcpy(&lc, &L[3], 4);
        float d[3] = {L[10] - eye[0], L[11] - eye[1], L[12] - eye[2]};
        const float dl = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (dl > 1e-6f) for (float& e : d) e /= dl;
        const float nl = en[0] * d[0] + en[1] * d[1] + en[2] * d[2];
        float a = 1;
        if (((ctrl >> 9) & 1) && !((ctrl >> 10) & 1)) {   // specular
          const float c = nl > 0 ? std::max(0.0f, en[0] * L[13] + en[1] * L[14] + en[2] * L[15]) : 0.0f;
          const float k = L[7] + L[8] * c + L[9] * c * c;
          a = nl > 0 && std::fabs(k) > 1e-9f ? std::max(0.0f, L[4] + L[5] * c + L[6] * c * c) / k : 0.0f;
        } else if (((ctrl >> 9) & 1) && ((ctrl >> 10) & 1)) {   // a lamp or a spot: by the angle from its way and by the distance
          const float c = std::max(0.0f, d[0] * L[13] + d[1] * L[14] + d[2] * L[15]);
          const float k = L[7] + L[8] * dl + L[9] * dl * dl;
          a = std::fabs(k) > 1e-12f ? std::max(0.0f, L[4] + L[5] * c + L[6] * c * c) / k : 0.0f;
        }
        const float w = a * (fn == 0 ? 1.0f : fn == 1 ? nl : std::max(0.0f, nl));
        for (int k = 0; k < 4; ++k) sum[k] += w * (float)((lc >> (24 - 8 * k)) & 255) / 255.0f;
      }
      for (int k = from; k < to; ++k) col[k] *= std::clamp(sum[k], 0.0f, 1.0f);
    };
    light(xfreg[0x0E], xfreg[0x0A], v.c, 0, 3);
    light(xfreg[0x10], xfreg[0x0A], v.c, 3, 4);
    for (int k = 0; k < 4; ++k) v.c1[k] = (xfreg[0x09] & 3) > 1 ? (float)((xfreg[0x0D] >> (24 - 8 * k)) & 255) / 255.0f : 0.0f;
    light(xfreg[0x0F], xfreg[0x0B], v.c1, 0, 3);
    light(xfreg[0x11], xfreg[0x0B], v.c1, 3, 4);
    // The texture coordinates (XF 0x1040.., post-transform 0x1050.. when 0x1012 says so).
    for (uint32_t g = 0; g < ngen; ++g) {
      const uint32_t gen = xfreg[0x40 + g], post = xfreg[0x50 + g], row = (gen >> 7) & 31;
      float in[3] = {x, y, z};
      if (row == 1) { in[0] = nx; in[1] = ny; in[2] = nz; }
      else if (row >= 5 && row <= 12) { in[0] = uv[row - 5][0]; in[1] = uv[row - 5][1]; in[2] = 1; }
      const float* T = &xfmem[tm[g] * 4];
      float o[3] = {T[0] * in[0] + T[1] * in[1] + T[2] * in[2] + T[3], T[4] * in[0] + T[5] * in[1] + T[6] * in[2] + T[7], 1};
      if ((gen >> 1) & 1) o[2] = T[8] * in[0] + T[9] * in[1] + T[10] * in[2] + T[11];
      if (xfreg[0x12] & 1) {
        if ((post >> 8) & 1) { const float l = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]); if (l > 1e-9f) for (float& e : o) e /= l; }
        const float* Q = &xfmem[0x500 + (post & 63) * 4];
        const float r[3] = {o[0], o[1], o[2]};
        if ((post & 63) <= 61) for (int k = 0; k < 3; ++k) o[k] = Q[4 * k] * r[0] + Q[4 * k + 1] * r[1] + Q[4 * k + 2] * r[2] + Q[4 * k + 3];
      }
      for (int k = 0; k < 3; ++k) v.st[g][k] = o[k];
    }
    // XF 0x1026: 0 perspective, 1 orthographic (the launcher's 2D: GXSetProjection's ortho layout).
    const bool ortho = xfreg[0x26] & 1;
    const float cx = ortho ? P[0] * vx + P[1] : P[0] * vx + P[1] * vz, cy = ortho ? P[2] * vy + P[3] : P[2] * vy + P[3] * vz;
    const float cw = ortho ? 1.0f : -vz;
    if (cw <= 1e-4f) { v.w = -1; continue; }
    v.x = cx / cw * VP[0] + (VP[3] - 342.0f);
    v.y = cy / cw * VP[1] + (VP[4] - 342.0f);
    v.z = vz;
    v.w = cw;
  }
  // Triangles of the primitive.
  std::vector<int> idx;
  if (op == 0x80) for (int i = 0; i + 3 < n; i += 4) { int q[6] = {i, i + 1, i + 2, i, i + 2, i + 3}; idx.insert(idx.end(), q, q + 6); }
  else if (op == 0x90) for (int i = 0; i + 2 < n; i += 3) { idx.push_back(i); idx.push_back(i + 1); idx.push_back(i + 2); }
  else if (op == 0x98) for (int i = 0; i + 2 < n; ++i) { if (i & 1) { idx.push_back(i + 1); idx.push_back(i); } else { idx.push_back(i); idx.push_back(i + 1); } idx.push_back(i + 2); }
  else if (op == 0xA0) for (int i = 1; i + 1 < n; ++i) { idx.push_back(0); idx.push_back(i); idx.push_back(i + 1); }
  else return;   // lines, points: not drawn here
  // Textures: each stage's map and coordinate (BP 0x28..).
  struct Map { const std::vector<uint8_t>* texels = nullptr; uint32_t tw = 0, th = 0, wrap_s = 0, wrap_t = 0; } maps[8];
  const uint32_t ntev = ((bp[0] >> 10) & 15) + 1;
  for (uint32_t s = 0; s < ntev; ++s) {
    const uint32_t order = bp[0x28 + s / 2] >> (12 * (s & 1)), map = order & 7;
    if (!((order >> 6) & 1) || !ram || maps[map].texels) continue;
    uint32_t &tw = maps[map].tw, &th = maps[map].th;
    const uint32_t bank = (map < 4 ? 0 : 0x20) + (map & 3);
    const uint32_t img = bp[0x88 + bank];
    tw = (img & 0x3FF) + 1; th = ((img >> 10) & 0x3FF) + 1;
    const uint32_t fmt = (img >> 20) & 15, addr = (bp[0x94 + bank] & 0xFFFFFF) << 5, tl = bp[0x98 + bank];
    maps[map].wrap_s = bp[0x80 + bank] & 3; maps[map].wrap_t = (bp[0x80 + bank] >> 2) & 3;
    auto key = std::make_tuple(addr, fmt, tw, th, (fmt == 8 || fmt == 9) ? tl : 0u);
    auto it = tex_.find(key);
    if (it == tex_.end()) {
      std::vector<uint8_t> out;
      gx::decode_texture(ram + addr, tw, th, fmt, &tlut_[(tl & 0x3FF) * 512], (tl >> 10) & 3, out);
      it = tex_.emplace(key, std::move(out)).first;
    }
    maps[map].texels = &it->second;
  }
  auto sample = [&](const Map& m, float s, float t, float out[4]) {
    const std::vector<uint8_t>* texels = m.texels;
    const uint32_t tw = m.tw, th = m.th, wrap_s = m.wrap_s, wrap_t = m.wrap_t;
    if (!texels) { out[0] = out[1] = out[2] = out[3] = 1; return; }
    auto wrap = [](float u, uint32_t mode) {
      if (mode == 0) return std::clamp(u, 0.0f, 0.99999f);
      if (mode == 1) return u - std::floor(u);
      float f = std::fmod(std::fabs(u), 2.0f); return f > 1 ? 2 - f : f;
    };
    if (smooth) {   // between the four texels around it, each wrapped as the map says
      const float fx = s * (float)tw - 0.5f, fy = t * (float)th - 0.5f, x0 = std::floor(fx), y0 = std::floor(fy), ax = fx - x0, ay = fy - y0;
      auto at = [&](float i, uint32_t n, uint32_t mode) { return std::min(n - 1, (uint32_t)(wrap((i + 0.5f) / (float)n, mode) * (float)n)); };
      const uint32_t xa = at(x0, tw, wrap_s), xb = at(x0 + 1, tw, wrap_s), ya = at(y0, th, wrap_t), yb = at(y0 + 1, th, wrap_t);
      const uint8_t* p00 = &(*texels)[(ya * tw + xa) * 4]; const uint8_t* p10 = &(*texels)[(ya * tw + xb) * 4];
      const uint8_t* p01 = &(*texels)[(yb * tw + xa) * 4]; const uint8_t* p11 = &(*texels)[(yb * tw + xb) * 4];
      for (int k = 0; k < 4; ++k) out[k] = ((p00[k] * (1 - ax) + p10[k] * ax) * (1 - ay) + (p01[k] * (1 - ax) + p11[k] * ax) * ay) / 255.0f;
      return;
    }
    s = wrap(s, wrap_s); t = wrap(t, wrap_t);
    const uint32_t x = std::min(tw - 1, (uint32_t)(s * tw)), y = std::min(th - 1, (uint32_t)(t * th));
    const uint8_t* px = &(*texels)[(y * tw + x) * 4];
    for (int k = 0; k < 4; ++k) out[k] = px[k] / 255.0f;
  };
  const uint32_t blend = bp[0x41], acmp = bp[0xF3];
  auto compare = [](int f, int a, int ref) {
    switch (f) { case 0: return false; case 1: return a < ref; case 2: return a == ref; case 3: return a <= ref; case 4: return a > ref; case 5: return a != ref; case 6: return a >= ref; default: return true; }
  };
  const uint32_t cull = (bp[0] >> 14) & 3;
  // A TEV stage's bias (0, a half up, a half down) and scale (1, 2, 4, a half).
  auto tev_out = [](float v, uint32_t env) {
    const uint32_t bias = (env >> 16) & 3, scale = (env >> 20) & 3;
    v += bias == 1 ? 0.5f : bias == 2 ? -0.5f : 0.0f;
    return v * (scale == 1 ? 2.0f : scale == 2 ? 4.0f : scale == 3 ? 0.5f : 1.0f);
  };
  for (size_t k = 0; k + 2 < idx.size(); k += 3) {
    const V& a = vs[(size_t)idx[k]]; const V& b = vs[(size_t)idx[k + 1]]; const V& c = vs[(size_t)idx[k + 2]];
    if (a.w <= 0 || b.w <= 0 || c.w <= 0) continue;
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 1e-9f) continue;
    // GX: front faces are clockwise on screen (y down: area > 0).
    const bool front = area > 0;
    if ((cull == 1 && !front) || (cull == 2 && front) || cull == 3) continue;
    ++tris;
    const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, c.x}))), x1 = std::min(w - 1, (int)std::ceil(std::max({a.x, b.x, c.x})));
    const int y0 = std::max(0, (int)std::floor(std::min({a.y, b.y, c.y}))), y1 = std::min(h - 1, (int)std::ceil(std::max({a.y, b.y, c.y})));
    // Scissor.
    const int sx0 = (int)((bp[0x20] >> 12) & 0x7FF) - 342, sy0 = (int)(bp[0x20] & 0x7FF) - 342;
    const int sx1 = (int)((bp[0x21] >> 12) & 0x7FF) - 342, sy1 = (int)(bp[0x21] & 0x7FF) - 342;
    for (int y = std::max(y0, sy0); y <= std::min(y1, sy1); ++y)
      for (int x = std::max(x0, sx0); x <= std::min(x1, sx1); ++x) {
        const float px = x + 0.5f, py = y + 0.5f;
        float l0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
        float l1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
        float l2 = 1 - l0 - l1;
        if (l0 < 0 || l1 < 0 || l2 < 0) continue;
        // Perspective-correct attributes.
        const float iw = l0 / a.w + l1 / b.w + l2 / c.w;
        auto lerp = [&](float fa, float fb, float fc) { return (l0 * fa / a.w + l1 * fb / b.w + l2 * fc / c.w) / iw; };
        float ras0[4], ras1[4];
        for (int q = 0; q < 4; ++q) { ras0[q] = lerp(a.c[q], b.c[q], c.c[q]); ras1[q] = lerp(a.c1[q], b.c1[q], c.c1[q]); }
        // TEV.
        float reg[4][4];
        for (int r = 0; r < 4; ++r) for (int q = 0; q < 4; ++q) reg[r][q] = regs_.c[r][q] / 255.0f;
        for (uint32_t s = 0; s < ntev; ++s) {
          const uint32_t ce = bp[0xC0 + 2 * s], ae = bp[0xC1 + 2 * s];
          const uint32_t order = bp[0x28 + s / 2] >> (12 * (s & 1)), chan = (order >> 7) & 7, cg = (order >> 3) & 7;
          static const float kBlack[4] = {0, 0, 0, 0};
          const float* ras = chan == 0 ? ras0 : chan == 1 ? ras1 : kBlack;
          float tx[4] = {1, 1, 1, 1};
          if ((order >> 6) & 1) {
            const float tq = lerp(a.st[cg][2], b.st[cg][2], c.st[cg][2]), iq = std::fabs(tq) > 1e-9f ? 1.0f / tq : 1.0f;
            sample(maps[order & 7], lerp(a.st[cg][0], b.st[cg][0], c.st[cg][0]) * iq, lerp(a.st[cg][1], b.st[cg][1], c.st[cg][1]) * iq, tx);
            if (const uint32_t sw = (ae >> 2) & 3) {   // the texture's swap table
              const float was[4] = {tx[0], tx[1], tx[2], tx[3]};
              const uint32_t rg = bp[0xF6 + 2 * sw], ba = bp[0xF7 + 2 * sw];
              tx[0] = was[rg & 3]; tx[1] = was[(rg >> 2) & 3]; tx[2] = was[ba & 3]; tx[3] = was[(ba >> 2) & 3];
            }
          }
          // The stage's konstant (GXSetTevKColorSel / KAlphaSel).
          const uint32_t ksel = bp[0xF6 + s / 2] >> ((s & 1) ? 14 : 4);
          auto kval = [&](uint32_t sel, float o[3]) {
            if (sel < 8) { for (int q = 0; q < 3; ++q) o[q] = (8 - sel) / 8.0f; return; }
            if (sel >= 0x0C && sel <= 0x0F) { for (int q = 0; q < 3; ++q) o[q] = konst_.c[sel - 0x0C][q] / 255.0f; return; }
            const uint32_t k = (sel - 0x10) & 3, ch = (sel - 0x10) >> 2;
            for (int q = 0; q < 3; ++q) o[q] = konst_.c[k][std::min<uint32_t>(ch, 3)] / 255.0f;
          };
          float kc[3], ka3[3];
          kval(ksel & 31, kc);
          kval((ksel >> 5) & 31, ka3);
          auto cin = [&](uint32_t i, float o[3]) {
            switch (i) {
              case 0: for (int q = 0; q < 3; ++q) o[q] = reg[0][q]; break;
              case 1: for (int q = 0; q < 3; ++q) o[q] = reg[0][3]; break;
              case 2: case 4: case 6: for (int q = 0; q < 3; ++q) o[q] = reg[i / 2][q]; break;
              case 3: case 5: case 7: for (int q = 0; q < 3; ++q) o[q] = reg[i / 2][3]; break;
              case 8: for (int q = 0; q < 3; ++q) o[q] = tx[q]; break;
              case 9: for (int q = 0; q < 3; ++q) o[q] = tx[3]; break;
              case 10: for (int q = 0; q < 3; ++q) o[q] = ras[q]; break;
              case 11: for (int q = 0; q < 3; ++q) o[q] = ras[3]; break;
              case 12: for (int q = 0; q < 3; ++q) o[q] = 1; break;
              case 13: for (int q = 0; q < 3; ++q) o[q] = 0.5f; break;
              case 14: for (int q = 0; q < 3; ++q) o[q] = kc[q]; break;
              default: for (int q = 0; q < 3; ++q) o[q] = 0; break;
            }
          };
          auto ain = [&](uint32_t i) -> float {
            switch (i) { case 0: return reg[0][3]; case 1: return reg[1][3]; case 2: return reg[2][3]; case 3: return reg[3][3]; case 4: return tx[3]; case 5: return ras[3]; case 6: return ka3[0]; default: return 0; }
          };
          float A[3], B[3], C[3], D[3];
          cin((ce >> 12) & 15, A); cin((ce >> 8) & 15, B); cin((ce >> 4) & 15, C); cin(ce & 15, D);
          const bool csub = (ce >> 18) & 1;
          const uint32_t cdst = (ce >> 22) & 3;
          float outc[3];
          for (int q = 0; q < 3; ++q) {
            float v = (1 - C[q]) * A[q] + C[q] * B[q];
            v = csub ? D[q] - v : D[q] + v;
            v = tev_out(v, ce);
            outc[q] = (ce >> 19) & 1 ? std::clamp(v, 0.0f, 1.0f) : std::clamp(v, -4.0f, 4.0f);
          }
          const float aA = ain((ae >> 13) & 7), aB = ain((ae >> 10) & 7), aC = ain((ae >> 7) & 7), aD = ain((ae >> 4) & 7);
          float av = (1 - aC) * aA + aC * aB;
          av = ((ae >> 18) & 1) ? aD - av : aD + av;
          av = tev_out(av, ae);
          av = (ae >> 19) & 1 ? std::clamp(av, 0.0f, 1.0f) : std::clamp(av, -4.0f, 4.0f);
          const uint32_t adst = (ae >> 22) & 3;
          for (int q = 0; q < 3; ++q) reg[cdst][q] = outc[q];
          reg[adst][3] = av;
        }
        // Fog (BP 0xEE-0xF2, GXSetFog): linear, by the distance the depth stands for.
        if (((bp[0xF1] >> 21) & 7) == 2 && !(xfreg[0x26] & 1)) {
          auto fogf = [](uint32_t v) { const uint32_t u = ((v & 0x7FF) << 12) | (((v >> 11) & 0xFF) << 23) | (((v >> 19) & 1) << 31); float f; std::memcpy(&f, &u, 4); return f; };
          // a / (b - z) is the view distance over (end - start): worked back from the projection's own near and far.
          const float fa = fogf(bp[0xEE]) * std::ldexp(1.0f, (int)(bp[0xF0] & 31)), fc = fogf(bp[0xF1] & 0xFFFFF);
          const float p5 = std::fabs(P[5]), dist = 1.0f / iw;   // f n / (f - n)
          const float k = p5 > 1e-6f ? std::clamp(dist * fa / p5 - fc, 0.0f, 1.0f) : 0.0f;
          for (int q = 0; q < 3; ++q) reg[0][q] += ((float)((bp[0xF2] >> (16 - 8 * q)) & 255) / 255.0f - reg[0][q]) * k;
        }
        const float sr = std::clamp(reg[0][0], 0.0f, 1.0f), sg = std::clamp(reg[0][1], 0.0f, 1.0f), sb = std::clamp(reg[0][2], 0.0f, 1.0f), sa = std::clamp(reg[0][3], 0.0f, 1.0f);
        const int ai = (int)std::lround(sa * 255);
        const bool t0 = compare((int)((acmp >> 16) & 7), ai, (int)(acmp & 255)), t1 = compare((int)((acmp >> 19) & 7), ai, (int)((acmp >> 8) & 255));
        bool pass;
        switch ((acmp >> 22) & 3) { case 0: pass = t0 && t1; break; case 1: pass = t0 || t1; break; case 2: pass = t0 != t1; break; default: pass = t0 == t1; }
        if (!pass) continue;
        const uint32_t zm = bp[0x40];
        float& zd = zb[(size_t)y * w + x];
        // The view distance; an orthographic draw (the launcher's 2D, which never tests depth) writes
        // the far plane (Canvas::clear_depth).
        const float depth = (xfreg[0x26] & 1) ? 1e30f : 1.0f / iw;
        if (zm & 1) {
          bool zpass;
          switch ((zm >> 1) & 7) { case 0: zpass = false; break; case 1: zpass = depth < zd; break; case 2: zpass = depth == zd; break;
            case 3: zpass = depth <= zd + 1e-3f; break; case 4: zpass = depth > zd; break; case 5: zpass = depth != zd; break;
            case 6: zpass = depth >= zd; break; default: zpass = true; }
          if (!zpass) continue;
          if ((zm >> 4) & 1) zd = depth;
        }
        if (!((blend >> 3) & 1)) continue;   // colour not written
        float* d = &fb[((size_t)y * w + x) * 3];
        if ((blend & 1) && (blend >> 11 & 1)) {   // GX_BM_SUBTRACT
          d[0] = std::max(0.0f, d[0] - sr); d[1] = std::max(0.0f, d[1] - sg); d[2] = std::max(0.0f, d[2] - sb);
        } else if (blend & 1) {
          auto fac = [&](uint32_t f, bool src, int q) -> float {
            switch (f) {
              case 0: return 0; case 1: return 1;
              case 2: return src ? d[q] : (q == 0 ? sr : q == 1 ? sg : sb);
              case 3: return 1 - (src ? d[q] : (q == 0 ? sr : q == 1 ? sg : sb));
              case 4: return sa; case 5: return 1 - sa; default: return 1;
            }
          };
          const uint32_t sf = (blend >> 8) & 7, df = (blend >> 5) & 7;
          const float s3[3] = {sr, sg, sb};
          for (int q = 0; q < 3; ++q) d[q] = std::clamp(s3[q] * fac(sf, true, q) + d[q] * fac(df, false, q), 0.0f, 1.0f);
        } else {
          d[0] = sr; d[1] = sg; d[2] = sb;
        }
      }
  }
}

}  // namespace launcher
