// HLSL generation for GX vertex/pixel pipelines (transcribed from Dolphin's shader generators).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include "gx_core.h"

namespace gx {

// Constant buffer layouts shared with the generated HLSL.
// Bytes of VSConstants a draw's shader can actually read: the post-transform matrices at the end
// only when dual-texture transform is on.
size_t vs_constants_bytes(const DrawCall& dc);

struct VSConstants {
  float projection[4][4];
  float depthparams[4];
  float viewparams[4];
  // GX points (0xB8, drawn as quads: gx_core): half the point size in clip units (x, y), and 1 when
  // the draw is points. Vertex::pad[0] says which corner a vertex is (1..4).
  float pointparams[4];
  float materials[4][4];
  float lights[40][4];
  float texmatrices[24][4];
  float transformmatrices[64][4];
  float normalmatrices[32][4];
  float posttransformmatrices[64][4];
};
struct PSConstants {
  int32_t colors[4][4];
  int32_t kcolors[4][4];
  int32_t alpha[4];
  float texdims[8][4];
  int32_t zbias[2][4];
  int32_t indtexscale[2][4];
  int32_t indtexmtx[6][4];
  int32_t fogcolor[4];
  int32_t fogi[4];
  float fogf[2][4];
  float zslope[4];
  int32_t flags[4];
  float efbscale[4];
};

struct VSUid {
  uint32_t components;
  uint32_t numTexGens, numColorChans;
  uint32_t xf_regs[0x58];   // channel controls, texgen infos, dual tex, post infos
  uint64_t hash() const;
  bool operator==(const VSUid& o) const;
};
struct PSUid {
  BPMemory bp;              // full BP image; hash covers the relevant registers only
  uint32_t numTexGens;
  uint64_t hash() const;
  bool operator==(const PSUid& o) const;
};

VSUid make_vs_uid(const DrawCall& dc);
PSUid make_ps_uid(const DrawCall& dc);
std::string generate_vertex_shader(const VSUid& uid);
std::string generate_pixel_shader(const PSUid& uid);

// Fill constants for a draw.
void build_projection(const DrawCall& dc, float m[16]);   // row-major, as dotted in the vertex shader
void fill_vs_constants(const DrawCall& dc, VSConstants& out, int efb_scale);
void fill_ps_constants(const DrawCall& dc, PSConstants& out, int efb_scale);

}  // namespace gx
