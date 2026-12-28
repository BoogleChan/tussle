// The CRT beam simulator: Blur Busters' rolling-scan CRT simulation for sample-and-hold displays
// (LCD, OLED) with refresh to spare. Each game frame is shown over N display refreshes (N = refresh /
// game rate, 5 on a 300 Hz panel): a band of the picture lights up as a simulated electron beam
// passes it, and each pixel's light is spent as early as it can be, so a dim pixel is lit for one
// refresh and a bright one for several (Timothy Lottes' variable per-pixel persistence). Motion blur
// falls with the time each pixel stays lit, as on a real tube.
//
// Ported from Blur Busters' crt-beam-simulator (crt-simulator.glsl, commit 734786a, and RetroArch's
// subframe-bfi/shaders/crt-beam-simulator.slang) to the port's HLSL. One source for every renderer:
// Vulkan compiles it with DXC and BEAM_VULKAN defined (push constants, bindings 0-1); Direct3D 11 and 12
// with D3DCompile as vs_5_0 / ps_5_0 (cbuffer b0: a constant buffer, or root constants; t0-t1). The
// vertex shader is the same source with VERTEX defined, entry point main. What differs from the
// originals, and why:
//  - Real frame history. Both originals sample one texture for every refresh cycle (the Shadertoy
//    demo fakes motion by shifting it; RetroArch passes the same Source frame to all three). Here the
//    current cycle's frame and the previous one are separate images, so a bright pixel's light that
//    runs past the end of its cycle (the top of the next one) shows the previous frame, as a tube's
//    phosphor would, not the new one.
//  - The newest frame is scanned in the cycle it arrives in (the originals' "prev1" slot), so the
//    simulator adds no frame of delay. Their third slot (a frame newer than the scan) can only
//    overlap with a fractional frames-per-Hz or a raster offset; the port runs whole N only
//    (the game is locked to refresh / N), so that slot is always empty and left out.
//  - The scan position is measured over the picture, not the window, so black bars beside or above a
//    73:60 picture do not stretch the scan. Pixels are read 1:1 (Load), as the pass runs at the
//    window's own size after the port's present pass (scaling, box filter).
//  - The screen's response is a plain power curve (gamma 2.2 by default), not the sRGB curve with its
//    exponent changed as in the originals. Most monitors follow a power curve; the sRGB curve's straight
//    piece near black made dark colours up to 1.6 times too bright there while whites were at the gain's 0.7
//    (washed out), by an amount that changed down the picture (bars). Gamma 0 keeps the sRGB curve, for a
//    screen in its sRGB mode.
//  - LCD anti-retention is not a slew added to an even N here: the scan would drift against the game's frames.
//    A cycle is made a refresh longer or shorter now and then instead (BeamHistory::swap_due).
//
// Constants (BeamConstants): pic = the picture's rectangle in window pixels (x, y, width, height); beam =
// frames per Hz (N), this refresh's place in the cycle (0..N-1), gain (brightness vs clarity), the
// display's gamma; mode.x = scan direction (0 no scan, 1 top to bottom, 2 bottom to top, 3 left to right,
// 4 right to left); mode.y = 1 for a held refresh (the game's next frame is late:
// not used since beam_presenter.h), beam.y then counting them from 0; mode.z = how many were held between the previous cycle and this
// one; mode.w unused; scan = x unused, y where
// the previous frame's scan started, in refreshes from this cycle's start (-its N), w the previous cycle's N (a cycle
// is now and then a refresh longer or shorter), z where the scan starts in the picture (0..1, RetroArch's POS_MOD).
// Textures: 0 this cycle's frame, 1 the previous cycle's (read 1:1 with Load, no sampler).
//
// SPDX-License-Identifier: MIT
/*********************************************************************************************************************/
//
//                     Blur Busters CRT Beam Simulator BFI
//                       With Seamless Gamma Correction
//
//         From Blur Busters Area 51 Display Science, Research & Engineering
//                      https://www.blurbusters.com/area51
//
// CREDIT: Teamwork of Mark Rejhon @BlurBusters & Timothy Lottes @NOTimothyLottes
// - @NOTimothyLottes provided the algorithm for per-pixel BFI (Variable MPRT, higher MPRT for bright pixels)
// - @BlurBusters provided the algorithm for the CRT electron beam (2022, publicly released for first time)
//
// MIT License
//
// Copyright 2024 Mark Rejhon (@BlurBusters) & Timothy Lottes (@NOTimothyLottes)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
/*********************************************************************************************************************/
#pragma once
#include <cstdint>

namespace gx {

inline constexpr const char* kBeamShader = R"(
struct BeamPC { float4 pic; float4 beam; int4 mode; float4 scan; };
#ifdef BEAM_VULKAN
[[vk::push_constant]] BeamPC pc;
[[vk::binding(0)]] Texture2D cur;
[[vk::binding(1)]] Texture2D prev;
#else
cbuffer BeamCB : register(b0) { BeamPC pc; };
Texture2D cur : register(t0);
Texture2D prev : register(t1);
#endif
struct V { float4 pos : SV_Position; };
#ifdef VERTEX
V main(uint id : SV_VertexID) {
  float2 p = float2((id << 1) & 2, id & 2);
  V o; o.pos = float4(p * 2 - 1, 0, 1); return o;
}
#else
// The sRGB curve with the display's gamma as its exponent, as RetroArch's shader. linear2srgb keeps the originals'
// clamp(x, lo, hi) form, written as GLSL defines clamp (min(max(x, lo), hi)), since lo can exceed hi there.
float3 srgb2linear(float3 c, float g) {
  // c > 0.04045: the power curve (no 8-bit value sits on the edge itself, 10/255 and 11/255 straddle it).
  return lerp(c / 12.92, pow(c / 1.055 + 0.055 / 1.055, g), step(0.04045, c));
}
float3 linear2srgb(float3 c, float g) {
  return min(max(0.0031308 * 12.92, c * 12.92), pow(max(c, 0.0), 1.0 / g) * 1.055 - 0.055);
}
// Length of the overlap of [a0, a1] and [b0, b1] (INTERVAL_OVERLAP).
float3 overlap(float3 a0, float3 a1, float b0, float b1) { return max(0.0, min(a1, b1) - max(a0, b0)); }
float4 main(V i) : SV_Target {
  const int2 px = int2(i.pos.xy);
  const float3 c_now = cur.Load(int3(px, 0)).rgb, c_old = prev.Load(int3(px, 0)).rgb;
  const float frames_per_hz = pc.beam.x, k = pc.beam.y, gain = pc.beam.z, gamma = pc.beam.w;
  if (frames_per_hz < 1.0) return float4(c_now, 1);   // a cycle of one refresh still spends its light by the scan
  // Where the beam crosses this pixel, 0 at the start of the scan and 1 at its end (pixel centres,
  // so the last row is crossed inside the cycle, not at its very end).
  const float2 t2 = (i.pos.xy - pc.pic.xy) / max(pc.pic.zw, 1.0);
  // Scan direction 0 (RetroArch's "No Scan"): every pixel at the scan's start, so the whole picture lights at
  // once each cycle and each pixel fades as its light runs out (variable persistence, no rolling band).
  float tube = pc.mode.x == 0 ? 0.0 : pc.mode.x == 2 ? 1.0 - t2.y : pc.mode.x == 3 ? t2.x : pc.mode.x == 4 ? 1.0 - t2.x : t2.y;
  tube = saturate(tube);
  // RetroArch's raster position (POS_MOD): the scan starts this far into the picture and wraps round.
  // 0 leaves tube as it is (frac of a value in [0, 1) is itself).
  tube = frac(tube + pc.scan.z);
  // In units of refreshes: this refresh covers [k, k + 1); the beam reaches the pixel at tube * N.
  const float tube_frame = tube * frames_per_hz, f_start = k, f_end = k + 1.0;
  // The light each frame owes the pixel, in refreshes at full brightness ("photon budget").
  // The previous frame's by its own cycle's length, so what is left of it is exactly what that cycle did not show.
  const float old_n = pc.scan.w;
  const float3 r_now = srgb2linear(c_now, gamma) * gain, r_old = srgb2linear(c_old, gamma) * gain;   // a refresh
  const float3 l_now = r_now * frames_per_hz, l_old = r_old * old_n;
  // Held: the scan is over and the next frame is late. What the scan still owes first, then every refresh its
  // even share, so the light is whole wherever this ends. Nothing is sent as a pulse, so nothing is lost.
  if (pc.mode.y != 0) {
    const float3 owed = max(0.0, tube_frame - frames_per_hz + l_now);
    const float3 held = min(k + 1.0, owed + r_now * (k + 1.0)) - min(k, owed + r_now * k);
    return float4(saturate(linear2srgb(max(held, 0.0), gamma)), 1);
  }
  // This cycle's frame is emitted from the moment the beam passes; the previous cycle's frame from
  // one cycle earlier, so its tail (bright pixels low on the screen) runs into this cycle's start. Refreshes held
  // in between have shown some or all of that tail already.
  const float held_n = (float)pc.mode.z;
  const float3 left = max(0.0, max(0.0, tube * old_n + pc.scan.y + l_old) + held_n * (r_old - 1.0));
  const float3 lit = overlap(tube_frame.xxx, tube_frame + l_now, f_start, f_end) + overlap(float3(0, 0, 0), left, f_start, f_end);
  // No light gives -0.055 from the curve: clamped here, not left to the swapchain's format.
  return float4(saturate(linear2srgb(lit, gamma)), 1);
}
#endif
)";

struct BeamConstants { float pic[4]; float beam[4]; int32_t mode[4]; float scan[4]; };
static_assert(sizeof(BeamConstants) == 64, "16 dwords: Direct3D 12's root constants, Vulkan's push constants");

// Whole refreshes per game frame for a display at `hz` showing `game_hz` frames: N when hz is within
// 1.5% of a multiple N >= 2 of the game's rate, else 0 (the simulator stays off: a fractional N would
// let the scan drift against the frames, which the locked game cannot follow).
inline int beam_frames_per_hz(double hz, double game_hz = 60.0) {
  if (!(hz > 0) || !(game_hz > 0)) return 0;
  const double ratio = hz / game_hz;
  const int n = (int)(ratio + 0.5);
  if (n < 2 || n > 16) return 0;
  return ratio / n > 0.985 && ratio / n < 1.015 ? n : 0;
}

}  // namespace gx
