// A software GX for pictures made off the screen (a skin's portrait: portrait_studio.h): it reads the commands a canvas
// of its own memory kept (Canvas::take_commands) and draws them into a picture in plain memory, on any thread, without
// the renderer. Grown from the checks' tests/hit_effects/gxmini.* (which stays the checks' own): BP, CP and XF loads,
// display lists run from the canvas's memory with indexed and direct attributes and a matrix a vertex, both colour
// channels lit (diffuse, with a highlight's attenuation or a lamp's by distance and angle), all eight texture maps with the TEV, blending, the alpha test and a
// depth test. Its tables are its own (nothing shared between two of them); textures can be smoothed.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace launcher {

struct SoftGx {
  int w = 640, h = 480;
  std::vector<float> fb;   // rgb
  const uint8_t* ram = nullptr;
  bool smooth = false;     // textures taken between their texels (bilinear) instead of at the nearest
  uint32_t bp[256] = {}, cp[256] = {};
  float xfmem[0x680] = {};
  uint32_t xfreg[0x100] = {};
  int prims = 0, tris = 0, skipped_lists = 0, lists = 0;
  std::vector<float> zb;   // view depth, nearer smaller; 1e30 where nothing was drawn
  void clear(float r, float g, float b);
  void run(const std::vector<uint8_t>& fifo);
  void forget() { tex_.clear(); }   // the memory's textures changed: decoded again when next drawn
private:
  struct Tev { int c[4][4] = {}; };   // regs 0 PREV, 1..3 REG0..2: r g b a
  void bp_write(uint32_t v);
  void copy_out(uint32_t trigger);
  void draw(uint8_t op, int vat, int n, const uint8_t*& p);
  void run_bytes(const uint8_t* p, const uint8_t* end, int depth);
  std::vector<uint8_t> tlut_ = std::vector<uint8_t>(1 << 21);
  Tev regs_, konst_;
  std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t>, std::vector<uint8_t>> tex_;
};

}  // namespace launcher
