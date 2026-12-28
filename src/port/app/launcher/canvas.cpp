// GX command stream for the launcher's 2D drawing. Register layouts are the ones gx_core decodes
// (Dolphin's BPMemory / CPMemory / XFMemory); values are what the GX SDK writes for an orthographic
// 2D pass, set in full at the start of every frame so nothing depends on earlier state.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "canvas.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "gx_core.h"
#include "host.h"
#include "ppc.h"

namespace launcher {

Color mix(Color a, Color b, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  auto m = [t](uint8_t x, uint8_t y) { return (uint8_t)(x + (y - x) * t + 0.5f); };
  return Color(m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a));
}

namespace {
// The guest addresses 0x80000000 + physical; the registers take physical addresses >> 5.
constexpr uint32_t kVertexFormat = 0;   // VAT slot used for every launcher draw
// Vertex: position xyz f32 (direct), colour 0 RGBA8 (direct), texture coordinate 0 st f32 (direct).
constexpr uint32_t kVcdLo = (1u << 9) | (1u << 13);
constexpr uint32_t kVcdHi = 1u;
constexpr uint32_t kVatA = 1u /*xyz*/ | (4u << 1) /*f32*/ | (1u << 13) /*rgba*/ | (5u << 14) /*rgba8888*/ |
                           (1u << 21) /*st*/ | (4u << 22) /*f32*/;
constexpr uint32_t kIdentityTexMtx = 60;   // GX_IDENTITY: texture matrix rows 60*4..
constexpr float kZ = -0.5f;                // inside the orthographic depth range below
constexpr uint32_t kTlutTmem = 0x100;      // palette slot in TMEM (512-byte units)

// TEV stage 0 for each blend. Colour inputs: 8 texc, 10 rasc, 15 zero. Alpha: 4 texa, 5 rasa, 7 zero.
// Colour env: d 0-3, c 4-7, b 8-11, a 12-15, clamp 19. Alpha env: swaps 0-3, d 4-6, c 7-9, b 10-12, a 13-15, clamp 19.
constexpr uint32_t kClamp = 1u << 19;
constexpr uint32_t color_env(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return d | (c << 4) | (b << 8) | (a << 12) | kClamp; }
constexpr uint32_t alpha_env(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return (d << 4) | (c << 7) | (b << 10) | (a << 13) | kClamp; }
}  // namespace

Canvas::Canvas() {
  // The game's memory is allocated by boot_setup; until then the launcher has its own, which it
  // frees again, so the game starts from calloc'd memory exactly as it does without the launcher.
  if (!host::ram) {
    host::ram = (uint8_t*)std::calloc(ppc::LAUNCHER_RAM_END + 64, 1);
    saved_ram_ = host::ram;
  } else {
    borrowed_ = true;
  }
  fifo_.reserve(1 << 16);
}

Canvas::Canvas(size_t bytes) : own_((bytes + 63) & ~(size_t)31, 0) {
  borrowed_ = true;                                // (nothing of the game's is taken or freed)
  first_ = next_ = kOwnFirst;
  high_first_ = high_next_ = 0;
  palette_next_ = 0;
  fifo_.reserve(1 << 16);
}

uint8_t* Canvas::mem() const { return own_.empty() ? host::ram : const_cast<uint8_t*>(own_.data()); }
void Canvas::wrote(uint32_t at, uint32_t bytes) { if (own_.empty()) host::mark_ram_write(0x80000000u | at, bytes); }
void Canvas::send() {
  if (own_.empty()) gx::write_fifo_bytes(fifo_.data(), fifo_.size());
  else kept_.insert(kept_.end(), fifo_.begin(), fifo_.end());
  fifo_.clear();
}

Canvas::~Canvas() {
  if (saved_ram_ && host::ram == saved_ram_) {
    std::free(host::ram);
    host::ram = nullptr;
  }
}

void Canvas::put32(uint32_t v) {
  const uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
  fifo_.insert(fifo_.end(), b, b + 4);
}
void Canvas::put16(uint16_t v) { fifo_.push_back((uint8_t)(v >> 8)); fifo_.push_back((uint8_t)v); }
void Canvas::putf(float f) { uint32_t u; std::memcpy(&u, &f, 4); put32(u); }

void Canvas::bp(uint32_t reg, uint32_t value) { fifo_.push_back(0x61); put32((reg << 24) | (value & 0xFFFFFF)); }
void Canvas::cp(uint8_t reg, uint32_t value) { fifo_.push_back(0x08); fifo_.push_back(reg); put32(value); }
void Canvas::xf(uint16_t address, const uint32_t* values, int count) {
  while (count > 0) {
    const int n = std::min(count, 16);   // gx_core takes at most 16 words per XF load
    fifo_.push_back(0x10);
    put16((uint16_t)(n - 1));
    put16(address);
    for (int i = 0; i < n; ++i) put32(values[i]);
    address = (uint16_t)(address + n); values += n; count -= n;
  }
}
void Canvas::xff(uint16_t address, const float* values, int count) {
  uint32_t words[16];
  while (count > 0) {
    const int n = std::min(count, 16);
    std::memcpy(words, values, (size_t)n * 4);
    xf(address, words, n);
    address = (uint16_t)(address + n); values += n; count -= n;
  }
}

Texture Canvas::upload(const uint8_t* texels, size_t bytes, int width, int height, uint8_t format,
                       const uint8_t* palette, int palette_entries, uint8_t palette_format) {
  Texture t;
  if (!mem() || !texels || width < 1 || height < 1 || width > 1024 || height > 1024) return t;
  const uint32_t palette_bytes = palette ? (uint32_t)palette_entries * 2 : 0;
  const uint32_t texel_room = ((uint32_t)bytes + 31) & ~31u, palette_room = (palette_bytes + 31) & ~31u, need = texel_room + palette_room;
  std::lock_guard<std::mutex> lock(memory_);
  const bool apart = palettes_apart();   // the palette straight to where the palette register reaches
  if (apart ? texel_room > low_limit() - next_ || palette_room > kPaletteLimit - palette_next_ : need > low_limit() - next_) {
    host::log("launcher: out of texture memory (%u bytes wanted)", need);
    return t;
  }
  t.addr = next_;
  std::memcpy(mem() + next_, texels, bytes);
  wrote(next_, (uint32_t)bytes);
  next_ += texel_room;
  if (palette_bytes) {
    uint32_t& to = apart ? palette_next_ : next_;
    t.tlut_addr = to;
    std::memcpy(mem() + to, palette, palette_bytes);
    wrote(to, palette_bytes);
    to += palette_room;
    t.tlut_entries = (uint16_t)palette_entries;
    t.tlut_format = palette_format;
  }
  t.width = (uint16_t)width; t.height = (uint16_t)height; t.format = format;
  return t;
}

Texture Canvas::game_picture() {
  Texture t;
  t.addr = kGamePicture; t.width = 640; t.height = 480; t.format = RGBA8;
  return t;
}

void Canvas::begin_frame() {
  pending_.clear();
  set_2d_state();
}

uint32_t Canvas::upload_raw(const uint8_t* bytes, size_t size) {
  if (!mem() || !bytes || !size) return 0;
  if (size > 0x10000000u) return 0;
  const uint32_t need = ((uint32_t)size + 31) & ~31u;
  std::lock_guard<std::mutex> lock(memory_);
  const bool high = high_limit() > high_next_ && need <= high_limit() - high_next_;
  if (!high && need > low_limit() - next_) {
    host::log("launcher: out of model memory (%u KB wanted, %u KB used)", need / 1024, memory_used() / 1024);
    return 0;
  }
  uint32_t& next = high ? high_next_ : next_;
  const uint32_t at = next;
  std::memcpy(mem() + at, bytes, size);
  wrote(at, (uint32_t)size);
  next += need;
  return at;
}

void Canvas::memory_release(const Mark& mark) {
  std::lock_guard<std::mutex> lock(memory_);
  if (mark.low >= low_first() && mark.low <= next_) next_ = mark.low;
  if (mark.high >= high_first() && mark.high <= high_next_) high_next_ = mark.high;
  const bool apart = palettes_apart();
  if (apart && mark.palette >= kPaletteFirst && mark.palette <= palette_next_) palette_next_ = mark.palette;
  // The palettes that were there, and the copies made since (one still wanted is copied again).
  const auto freed = [&](uint32_t at) {
    return (at >= next_ && at < low_limit()) || (at >= high_next_ && at < high_limit());
  };
  for (auto i = palettes_.begin(); i != palettes_.end();)
    if (freed(i->first) || i->second.low >= (apart ? palette_next_ : next_)) i = palettes_.erase(i);
    else ++i;
  palettes_full_ = false;
}

uint32_t Canvas::palette_address(uint32_t at, uint32_t entries) {
  const uint32_t bytes = ((entries + 15) & ~15u) * 2;   // what the load command reads: 16 entries at a time
  if (at + bytes <= kPaletteReach || !mem() || !bytes) return at;
  std::lock_guard<std::mutex> lock(memory_);
  Palette& p = palettes_[at];
  if (p.bytes >= bytes) return p.low;
  const uint32_t from = at & ~31u, need = (bytes + 31) & ~31u;
  const bool apart = palettes_apart();   // the palettes' own range, or among the pictures
  uint32_t& next = apart ? palette_next_ : next_;
  if (need > (apart ? kPaletteLimit : low_limit()) - next) {
    if (!palettes_full_) host::log("launcher: out of palette memory (%u bytes wanted)", need);
    palettes_full_ = true;
    return apart ? kPaletteFirst : low_first();   // wrong colours, not a wild address
  }
  p.low = next;
  p.bytes = bytes;
  std::memcpy(mem() + next, mem() + from, bytes);
  wrote(next, bytes);
  next += need;
  return p.low;
}

void Canvas::rewrite(uint32_t at, const uint8_t* bytes, size_t size) {
  if (!mem() || !bytes || !size) return;
  if (!(at >= low_first() && at + size <= next_) && !(at >= high_first() && at + size <= high_next_) &&
      !(palettes_apart() && at >= kPaletteFirst && at + size <= palette_next_)) return;
  std::memcpy(mem() + at, bytes, size);
  wrote(at, (uint32_t)size);
  // A palette that was copied to where the palette register reaches: its copy too.
  std::lock_guard<std::mutex> lock(memory_);
  for (const auto& p : palettes_) {
    if (p.first + p.second.bytes <= at || p.first >= at + size) continue;
    std::memcpy(mem() + p.second.low, mem() + (p.first & ~31u), p.second.bytes);
    wrote(p.second.low, p.second.bytes);
  }
}

void Canvas::copy_picture(int x, int y, int w, int h, const Texture& into, bool clear) {
  if (!into || w < 2 || h < 2) return;
  flush();
  x = std::clamp(x & ~1, 0, 638); y = std::clamp(y & ~1, 0, 526);
  w = std::clamp(w & ~1, 2, 640 - x); h = std::clamp(h & ~1, 2, 528 - y);
  bp(0x49, (uint32_t)x | (uint32_t)y << 10);                     // EFB_TL
  bp(0x4A, (uint32_t)(w - 1) | (uint32_t)(h - 1) << 10);         // EFB_BR (sizes - 1)
  bp(0x4B, (into.addr >> 5) & 0xFFFFFFu);                        // the texture's address
  const bool whole = into.format == RGBA8;
  bp(0x4D, (uint32_t)((w + 3) / 4) * (whole ? 2 : 1));           // a row of 4x4 tiles: 32 bytes a tile (RGBA8 64)
  if (clear) { bp(0x4F, 0); bp(0x50, 0); bp(0x51, 0xFFFFFF); }
  // GX_TF_RGB565 (4 << 4) or RGBA8 (6 << 4), clamped top and bottom, cleared or not, not to the display.
  bp(0x52, ((whole ? 6u : 4u) << 4) | 3u | (clear ? 1u << 11 : 0u));
}

void Canvas::clear_depth() {
  flush();
  // A quad over the whole picture at the far plane (the orthographic projection's far end), depth
  // always passing and written, colour not written. Then the 2D state as it was.
  bp(0x40, 1u | (7u << 1) | (1u << 4));
  bp(0x41, 0);
  no_color_ = true;
  state_sent_ = false;
  const Vertex2D v[4] = {{0, 0, 0, 0, Color()}, {640, 0, 0, 0, Color()}, {640, 480, 0, 0, Color()}, {0, 480, 0, 0, Color()}};
  set_state(nullptr, Blend::Solid);
  pending_.insert(pending_.end(), v, v + 4);
  z_ = -0.9999f;   // just inside the far end (0 would be clipped)
  flush();
  z_ = kZ;
  no_color_ = false;
  bp(0x40, 0);
  bp(0x41, 1u | (1u << 3) | (5u << 5) | (4u << 8));
  state_sent_ = false;   // the next batch sends its blending again
}

void Canvas::raw(const uint8_t* bytes, size_t size) { fifo_.insert(fifo_.end(), bytes, bytes + size); }

void Canvas::begin_3d() { flush(); }

void Canvas::end_3d() { set_2d_state(); }

void Canvas::set_clip(float x0, float y0, float x1, float y1) {
  flush();
  clip_[0] = std::max(0, (int)std::floor(x0));
  clip_[1] = std::max(0, (int)std::floor(y0));
  clip_[2] = std::min(639, (int)std::ceil(x1) - 1);
  clip_[3] = std::min(479, (int)std::ceil(y1) - 1);
  bp(0x20, (342u + (uint32_t)clip_[1]) | ((342u + (uint32_t)clip_[0]) << 12));
  bp(0x21, (342u + (uint32_t)clip_[3]) | ((342u + (uint32_t)clip_[2]) << 12));
}

void Canvas::set_2d_state() {
  state_valid_ = false;
  state_sent_ = false;
  // ---- vertex format and matrix indices (CP)
  cp(0x50, kVcdLo);
  cp(0x60, kVcdHi);
  cp(0x70 + kVertexFormat, kVatA);
  cp(0x80 + kVertexFormat, 0x80000000u);
  cp(0x90 + kVertexFormat, 0);
  cp(0x30, kIdentityTexMtx << 6);   // position matrix 0, texture matrix 0 = identity
  cp(0x40, 0);
  // ---- transform (XF)
  xf1(0x1018, kIdentityTexMtx << 6);
  xf1(0x1019, 0);
  static const float identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  xff(0x0000, identity, 12);                      // position matrix 0
  xff(kIdentityTexMtx * 4, identity, 12);         // texture matrix GX_IDENTITY
  // GXSetViewport(0, 0, 640, 480, 0, 1): half sizes, origins offset by 342, depth in 24-bit units.
  const float viewport[6] = {320.0f, -240.0f, 16777215.0f, 342.0f + 320.0f, 342.0f + 240.0f, 16777215.0f};
  xff(0x101A, viewport, 6);
  // C_MTXOrtho(top 0, bottom 480, left 0, right 640, near 0, far 1) as GXSetProjection stores it.
  const float projection[6] = {2.0f / 640.0f, -1.0f, 2.0f / (0.0f - 480.0f), 1.0f, -1.0f, -1.0f};
  xff(0x1020, projection, 6);
  xf1(0x1026, 1);                                 // orthographic
  xf1(0x1009, 1);                                 // one colour channel
  xf1(0x100A, 0xFFFFFFFFu); xf1(0x100B, 0xFFFFFFFFu);   // ambient
  xf1(0x100C, 0xFFFFFFFFu); xf1(0x100D, 0xFFFFFFFFu);   // material
  xf1(0x100E, 1); xf1(0x100F, 0);                 // colour 0 from the vertex, no lighting
  xf1(0x1010, 1); xf1(0x1011, 0);                 // alpha 0 from the vertex
  xf1(0x1012, 0);                                 // no dual texture transform
  xf1(0x103F, 1);                                 // one texture coordinate
  xf1(0x1040, 5u << 7);                           // regular, from TEX0, ST, AB11
  xf1(0x1050, 61);                                // post matrix identity (unused without dual transform)
  // ---- pixel pipeline (BP)
  bp(0x00, 1u | (1u << 4));                       // 1 texgen, 1 colour channel, 1 TEV stage, no culling
  bp(0x20, (342u + (uint32_t)clip_[1]) | ((342u + (uint32_t)clip_[0]) << 12));   // scissor: the clip (all 640x480 by default)
  bp(0x21, (342u + (uint32_t)clip_[3]) | ((342u + (uint32_t)clip_[2]) << 12));
  bp(0x59, (342u >> 1) | ((342u >> 1) << 10));    // scissor offset 0,0
  bp(0x40, 0);                                    // no depth test or update
  // Alpha blending: src alpha / inverse src alpha, colour written, alpha not.
  bp(0x41, 1u | (1u << 3) | (5u << 5) | (4u << 8));
  bp(0x42, 0);
  bp(0x43, 0);                                    // RGB8_Z24
  bp(0xF3, (7u << 16) | (7u << 19));              // alpha test always passes
  bp(0xF1, 0);                                    // no fog
  bp(0x10, 0);                                    // no indirect texturing on stage 0
  bp(0x27, 0);
  // Swap tables all RGBA (0xF6.. pairs: red/green, blue/alpha); konstant selects unused.
  for (uint32_t i = 0; i < 8; ++i) bp(0xF6 + i, (i & 1) ? (2u | (3u << 2)) : (0u | (1u << 2)));
  bp(0xF8, 1u | (1u << 2));                       // table 1: green in all three (Blend::Gray)
  bp(0xF9, 1u | (3u << 2));
  // Texture map 0 sampler defaults; the image is set with the batch's texture.
  bp(0x84, 0);                                    // lod 0..0
  bp(0x8C, (3u << 15) | (3u << 18));              // TMEM cache (unused by the renderer)
  bp(0x90, 0x4000u | (3u << 15) | (3u << 18));
}

void Canvas::set_state(const Texture* texture, Blend blend) {
  const Texture tex = (texture && blend != Blend::Solid && blend != Blend::Glow) ? *texture : Texture{};
  if (blend != Blend::Solid && blend != Blend::Glow && !tex) blend = blend == Blend::Add || blend == Blend::MaskAdd || blend == Blend::GrayAdd ? Blend::Glow : Blend::Solid;
  const bool same = state_valid_ && blend == batch_blend_ && tex.addr == batch_texture_.addr &&
                    tex.tlut_addr == batch_texture_.tlut_addr && tex.wrap == batch_texture_.wrap;
  if (same) return;
  flush();
  batch_texture_ = tex;
  batch_blend_ = blend;
  state_valid_ = true;
}

void Canvas::flush() {
  if (pending_.empty()) return;
  // TEV and texture state for the batch.
  if (!state_sent_ || batch_blend_ != sent_blend_ || batch_texture_.addr != sent_texture_.addr ||
      batch_texture_.tlut_addr != sent_texture_.tlut_addr || batch_texture_.wrap != sent_texture_.wrap) {
    switch (batch_blend_) {
      case Blend::Solid:
      case Blend::Glow:
        bp(0xC0, color_env(15, 15, 15, 10));      // rasc
        bp(0xC1, alpha_env(7, 7, 7, 5));          // rasa
        bp(0x28, 0);                              // no texture on stage 0, colour channel 0
        break;
      case Blend::Modulate:
        bp(0xC0, color_env(15, 8, 10, 15));       // texc * rasc
        bp(0xC1, alpha_env(7, 4, 5, 7));          // texa * rasa
        bp(0x28, (1u << 6));                      // texture map 0, coordinate 0, colour channel 0
        break;
      case Blend::Mask:
      case Blend::MaskAdd:
        bp(0xC0, color_env(15, 15, 15, 10));      // rasc
        bp(0xC1, alpha_env(7, 4, 5, 7));          // texa * rasa
        bp(0x28, (1u << 6));
        break;
      case Blend::Gray:
      case Blend::GrayAdd:
      case Blend::Subtract:
        bp(0xC0, color_env(15, 8, 10, 15));       // texc * rasc, the texture through swap table 1 (GGG)
        bp(0xC1, alpha_env(7, 7, 7, 5) | (1u << 2));
        bp(0x28, (1u << 6));
        break;
      case Blend::Add:
        bp(0xC0, color_env(15, 8, 10, 15));       // texc * rasc
        bp(0xC1, alpha_env(7, 4, 5, 7));          // texa * rasa
        bp(0x28, (1u << 6));
        break;
    }
    // Added (source alpha, one) or blended (source alpha, inverse source alpha); colour written, alpha not.
    // Subtract: the picture less the source, both whole (GXSetBlendMode's GX_BM_SUBTRACT).
    const auto kind = [](Blend b) {
      return b == Blend::Subtract ? 2 : b == Blend::Add || b == Blend::Glow || b == Blend::MaskAdd || b == Blend::GrayAdd ? 1 : 0;
    };
    const int how = kind(batch_blend_);
    if (!state_sent_ || how != kind(sent_blend_))
      bp(0x41, no_color_ ? 0u : how == 2 ? 1u | (1u << 3) | (1u << 5) | (1u << 8) | (1u << 11) : 1u | (1u << 3) | ((how ? 1u : 5u) << 5) | (4u << 8));
    if (batch_blend_ != Blend::Solid && batch_blend_ != Blend::Glow) {
      const Texture& t = batch_texture_;
      const uint32_t wrap = t.wrap ? 1u : 0u;     // 0 clamp, 1 repeat
      bp(0x80, wrap | (wrap << 2) | (1u << 4) | (4u << 5));   // linear magnification and minification, no mips
      bp(0x88, (uint32_t)(t.width - 1) | ((uint32_t)(t.height - 1) << 10) | ((uint32_t)t.format << 20));
      bp(0x94, t.addr >> 5);
      // The coordinate scale the rasterizer applies (GX sets it from the texture before each draw).
      bp(0x30, (uint32_t)(t.width - 1));
      bp(0x31, (uint32_t)(t.height - 1));
      if (t.tlut_addr) {
        bp(0x64, palette_address(t.tlut_addr, t.tlut_entries) >> 5);
        bp(0x65, kTlutTmem | ((uint32_t)((t.tlut_entries + 15) / 16) << 10));
        bp(0x98, kTlutTmem | ((uint32_t)t.tlut_format << 10));
      }
    }
    sent_blend_ = batch_blend_;
    sent_texture_ = batch_texture_;
    state_sent_ = true;
  }
  // Quads, at most 0xFFFF vertices a command.
  size_t at = 0;
  while (at < pending_.size()) {
    const size_t n = std::min<size_t>(pending_.size() - at, 0xFFFC);
    fifo_.push_back((uint8_t)(0x80 | kVertexFormat));   // GX_QUADS
    put16((uint16_t)n);
    for (size_t i = at; i < at + n; ++i) {
      const Vertex2D& v = pending_[i];
      putf(v.x); putf(v.y); putf(z_);
      fifo_.push_back(v.c.r); fifo_.push_back(v.c.g); fifo_.push_back(v.c.b); fifo_.push_back(v.c.a);
      putf(v.u); putf(v.v);
    }
    at += n;
  }
  pending_.clear();
}

Xform2D Xform2D::place(float px, float py, float x, float y, float sx, float sy, float radians) {
  const float cs = std::cos(radians), sn = std::sin(radians);
  Xform2D t;
  t.a = cs * sx; t.b = sn * sx; t.c = -sn * sy; t.d = cs * sy;
  t.tx = x - (t.a * px + t.c * py);
  t.ty = y - (t.b * px + t.d * py);
  return t;
}

void Canvas::quad(const Vertex2D v[4], const Texture* texture, Blend blend) {
  set_state(texture, blend);
  const Xform2D& t = xform_;
  if (t.a == 1 && t.b == 0 && t.c == 0 && t.d == 1 && t.tx == 0 && t.ty == 0 && t.alpha >= 1) {
    pending_.insert(pending_.end(), v, v + 4);
    return;
  }
  for (int i = 0; i < 4; ++i) {
    Vertex2D w = v[i];
    t.apply(v[i].x, v[i].y, w.x, w.y);
    if (t.alpha < 1) w.c = w.c.alpha(t.alpha);
    pending_.push_back(w);
  }
}

void Canvas::gradient(float x0, float y0, float x1, float y1, Color top, Color bottom) {
  const Vertex2D v[4] = {{x0, y0, 0, 0, top}, {x1, y0, 0, 0, top}, {x1, y1, 0, 0, bottom}, {x0, y1, 0, 0, bottom}};
  quad(v, nullptr, Blend::Solid);
}

void Canvas::hgradient(float x0, float y0, float x1, float y1, Color left, Color right) {
  const Vertex2D v[4] = {{x0, y0, 0, 0, left}, {x1, y0, 0, 0, right}, {x1, y1, 0, 0, right}, {x0, y1, 0, 0, left}};
  quad(v, nullptr, Blend::Solid);
}

void Canvas::image(const Texture& t, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                   Color tint, Blend blend) {
  const Vertex2D v[4] = {{x0, y0, u0, v0, tint}, {x1, y0, u1, v0, tint}, {x1, y1, u1, v1, tint}, {x0, y1, u0, v1, tint}};
  quad(v, &t, blend);
}

void Canvas::end_overlay() {
  flush();
  send();
}

void Canvas::end_frame(Color clear) {
  flush();
  // GXCopyDisp: the whole picture to the display, clearing the EFB to `clear` after the copy.
  bp(0x49, 0);                                    // source top left 0,0
  bp(0x4A, 639u | (479u << 10));                  // source size 640x480
  bp(0x4B, kXfb >> 5);
  bp(0x4D, (640u * 2u) >> 5);                     // XFB stride (YUV 2 bytes a pixel)
  bp(0x4E, 256);                                  // y scale 1.0
  bp(0x4F, ((uint32_t)clear.a << 8) | clear.r);
  bp(0x50, ((uint32_t)clear.g << 8) | clear.b);
  bp(0x51, 0xFFFFFF);
  bp(0x52, 3u /*clamp*/ | (1u << 11) /*clear*/ | (1u << 14) /*to XFB*/);
  send();
}

}  // namespace launcher
