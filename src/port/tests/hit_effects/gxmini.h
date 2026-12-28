// A small software GX for the hit effects check: decodes the FIFO the launcher writes (BP, CP, XF
// loads, direct-vertex primitives) and rasterises triangles and quads with the TEV, the texture
// (gx_texture.cpp's decoder), blending, the alpha test and a depth test. Display lists (models) run
// from guest memory with indexed and direct attributes and per-vertex matrices. Both colour channels are
// lit (diffuse and specular attenuation), all eight texture maps are sampled (coordinates from the vertex,
// its position or its normal, with their post-transform matrices), nearest texel, no mipmaps, linear fog.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <vector>

struct GxMini {
  int w = 640, h = 480;
  std::vector<float> fb;   // rgb
  const uint8_t* ram = nullptr;
  uint32_t bp[256] = {}, cp[256] = {};
  float xfmem[0x680] = {};
  uint32_t xfreg[0x100] = {};
  uint8_t tmem_tlut[0x10000] = {};
  int prims = 0, tris = 0, skipped_lists = 0, lists = 0;
  std::vector<float> zb;   // view depth, nearer smaller
  void clear(float r, float g, float b);
  void run(const std::vector<uint8_t>& fifo);
  bool save_ppm(const char* path) const;
private:
  void bp_write(uint32_t v);
  void copy_out(uint32_t trigger);
  void draw(uint8_t op, int vat, int n, const uint8_t*& p);
  void run_bytes(const uint8_t* p, const uint8_t* end, int depth);
};
