// Render options shared by both backends and the presentation thread.
// Nothing here belongs to one graphics API: a backend reads what applies to it and ignores the rest.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace gx {

// Which graphics API renders the game. Vulkan is the target; D3D11 is the fallback where Vulkan
// cannot start.
enum class RenderApi { D3D11, Vulkan, D3D12 };

// How the 640x480 image is fitted to the window. Presentation only: it changes nothing the game
// computes, so it cannot desync and two players in one match may pick different values.
//   Auto    73:60 normally, 16:9 with the Slippi widescreen code on (see presented_aspect).
//   Native  73:60, the aspect Melee's own camera asks for (Slippi Dolphin: "Force 73:60 (Melee)").
//   Stretch fills the window edge to edge with no bars.
enum class AspectMode { Auto = 0, Native = 1, Force4_3 = 2, Force16_9 = 3, Stretch = 4 };

struct RenderOptions {
  RenderApi api = RenderApi::D3D12;   // a fresh build's default (the user, 2026-12-20)
  int audio_mode = 1;              // 0 Auto (adaptive, remembered per device), 1 Low latency (fixed), 2 Exclusive
  std::string audio_device;        // output endpoint id; empty = Windows default
  int audio_buffer_ms = 10;        // software output buffer; independent of the game mixer
  bool fullscreen = false;
  bool exclusive_fullscreen = false;
  bool vsync = false;
  // Display latency test (gx_core.h set_latency_test): X + D-pad Down paints the picture black or white.
  bool latency_test = false;
  int efb_scale = 0;               // internal resolution multiplier; 0 = auto (integer scale covering the window)
  int window_w = 1280, window_h = 960;   // initial client size
  bool window_pinned = false;
  AspectMode aspect = AspectMode::Auto;
  bool widescreen = false;         // Slippi's Widescreen 16:9 code on (present at 16:9 and tell the game)
  int anisotropy = 4;              // texture anisotropic filtering 1..16
  int msaa = 1;                    // multisampling: 1 off, 2/4/8 samples
  // The GameCube's own filter for interlaced televisions, in the copy to the window: each of the 480 lines is half itself
  // and a quarter of each neighbour. Off: the picture as the port always showed it.
  bool deflicker = false;
  int ssaa = 1;                    // supersampling factor per side: 1 off, 2/3/4
  std::string shader_cache = "shadercache";   // directory for compiled shader blobs
  // How a draw whose own shaders aren't compiled yet is drawn (Settings > Video > Shaders; settings.ini
  // shaders=original|uber|hybrid; gx_ubershader.h):
  //   0 Original   only its own shaders: Vulkan skips the draw and Direct3D draws a generic stand-in
  //                until they are compiled (the behaviour before ubershaders).
  //   1 Ubershaders every draw uses the ubershaders (Dolphin's "Exclusive"): nothing compiles while
  //                playing, but each draw costs more on the GPU. Z-texture draws still use their own.
  //   2 Hybrid     its own shaders compile in the background and the ubershaders draw it meanwhile.
  int shader_mode = 2;
  // CRT mode (app/crt_mode.cpp): the device goes on the CRT's own GPU (by LUID), and the picture
  // fills the whole Switchres mode (2560 wide) with each pixel kept sharp, no bars.
  bool crt = false;
  bool adapter_luid_set = false;
  uint32_t adapter_luid_low = 0;
  int32_t adapter_luid_high = 0;
  std::string settings_path = "settings.ini";
  // CRT beam simulator (beam_shader.h, beam_sim.h; Vulkan, Direct3D 12 and 11; flat panels of 120 Hz and up): each game frame is shown
  // over N refreshes of a simulated rolling CRT scan, N = the display's refresh / 60 (5 at 300 Hz), and
  // a thread of its own shows them (beam_presenter.h) while the game keeps its own clock. Presentation only: the game computes the
  // same. Never in CRT mode (main.cpp turns it off there: a real tube scans by itself).
  bool beam_sim = false;
  int beam_gain_pct = 70;          // brightness vs clarity, percent (Blur Busters' GAIN_VS_BLUR 0.7; the user's choice of default)
  float beam_gamma = 2.4f;         // the display's gamma (GAMMA): the exponent in the sRGB curve, as RetroArch's shader
  bool beam_lcd = true;            // LCD protection (LCD_ANTI_RETENTION): for an even N; an odd one (300 Hz: 5) needs none
  int beam_scan = 1;               // 0 no scan (the whole picture at once), 1 top to bottom, 2 bottom to top, 3 left to right, 4 right to left (a turned display)
  // 0 steady: every frame's scan N refreshes (beam_schedule.h); 1 stretch: a refresh longer or shorter now and then,
  // for less delay online.
  int beam_timing = 0;
  bool beam_frame_delay = false;   // Sync on Frame delay, or VRR + Frame delay: each frame starts as late as its work allows (main.cpp)
  bool beam_console_rate = false;  // VRR + Frame delay: 59.94 Hz offline too (main.cpp)
  int beam_pos_pct = 0;            // where the scan starts, percent of the picture (RetroArch's POS_MOD): 0 at the top
  // Frame delay on a flat panel: when each flip is sent, on top of what frame delay learns (microseconds;
  // negative earlier, positive later). Moves a strip at the top (flips landing late) or bottom (early). Live.
  int beam_flip_us = 0;
};

inline float presented_aspect(const RenderOptions& options, int client_w, int client_h) {
  switch (options.aspect) {
    case AspectMode::Native:    return 73.0f / 60.0f;
    case AspectMode::Force4_3:  return 4.0f / 3.0f;
    case AspectMode::Force16_9: return 16.0f / 9.0f;
    case AspectMode::Stretch:   return (float)(client_w > 0 ? client_w : 1) / (float)(client_h > 0 ? client_h : 1);
    default: return options.widescreen ? 16.0f / 9.0f : 73.0f / 60.0f;
  }
}

}  // namespace gx
