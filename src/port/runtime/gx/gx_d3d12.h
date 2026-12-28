// D3D12 backend for captured GX frames: Melee Unlocked's Direct3D 12 renderer cut down to the same
// features as gx_d3d11.cpp (no DLSS/XeSS/FSR, ray tracing, HDR, overlays or texture packs).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include "gx_core.h"
#include "render_options.h"

namespace gx {

// Returns nullptr (after logging why) when D3D12 cannot be started, so the caller can fall back.
Backend* create_d3d12_backend(void* hwnd, int client_w, int client_h, const RenderOptions& options);
const RenderOptions& d3d12_options(Backend* backend);
void d3d12_resize(Backend* backend, int w, int h);
void d3d12_stats(Backend* backend, uint32_t* frames_presented, uint32_t* pipelines, uint32_t* textures);
std::string d3d12_profile_line();
// True when an adapter can make a Direct3D 12 device (asked once, without making one). An Intel GPU
// whose highest level is Direct3D 11 says no: its old Direct3D 12 driver path loses the device in a
// match on Melee Unlocked's reports, and Direct3D 11 draws the same picture there.
bool d3d12_usable();

}  // namespace gx
