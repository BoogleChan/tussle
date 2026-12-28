// Ubershaders: one vertex shader and one pixel shader that read a draw's GX setup (the parts of its
// VSUid and PSUid that choose code) from a constant buffer, so they draw any GX state without a
// compile. A renderer draws with them while the draw's own shaders compile (Dolphin's "Hybrid
// Ubershaders"), so no draw is skipped or drawn wrong. Written to give exactly what
// generate_vertex_shader / generate_pixel_shader give: they follow those line by line, and
// tests/ubershader/ checks every recipe both ways on Direct3D 11's software renderer.
// After Dolphin's UberShaderPixel.cpp / UberShaderVertex.cpp (GPL-2.0-or-later).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

#include "gx_shader.h"

namespace gx {

// register(b2) in both shaders; the uber vertex shader also reads b0 (VSConstants) and the pixel
// shader b1 (PSConstants), as the generated ones do.
struct UberConstants {
  uint32_t vs[6][4];    // [0] components, texgens, colour channels, dual texture; [1] XF 0x0E-0x11;
                        // [2..3] texgen infos (0x40+); [4..5] post-transform infos (0x50+)
  uint32_t ps[3][4];    // [0] genmode, texgens, iref, alpha compare; [1] ztex2, fog param 3, fog range, zcompare;
                        // [2] zmode
  uint32_t env[16][4];  // per TEV stage: colour env, alpha env, indirect command
  uint32_t ref[8][4];   // per stage pair: TEV order (tref), konst select (ksel)
};
static_assert(sizeof(UberConstants) == 33 * 16, "the HLSL cbuffer's layout");

void fill_uber_constants(const VSUid& vs, const PSUid& ps, UberConstants& out);

// The shaders' HLSL (vs_5_0/ps_5_0 for Direct3D 11's compiler, and DXC's 6.0 for Direct3D 12 and
// Vulkan). Their interface: COLOR0, COLOR1, TEXCOORD0-7 (texture generators), TEXCOORD8 (clipPos),
// always all of them, so an uber vertex shader goes only with an uber pixel shader.
// depth_out: the variant that writes SV_Depth, for draws whose depth comes from a texture
// (BP ztex2 with z test on and early z off); the other never writes depth.
const std::string& uber_vertex_shader();
const std::string& uber_pixel_shader(bool depth_out);
// Which pixel shader variant a draw needs.
bool uber_needs_depth_out(const PSUid& ps);

}  // namespace gx
