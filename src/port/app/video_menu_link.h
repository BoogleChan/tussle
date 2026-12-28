// The settings behind Native's Options > Video (runtime/hle/video_menu.h): each one's value as the menu counts it, as the rows
// of Settings > Video and CRT (launcher.cpp) set them.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "crt_mode.h"
#include "settings.h"
#include "video_choices.h"
#include "video_menu.h"

namespace app {

inline constexpr const char* kMonitors[] = {"generic_15", "arcade_15", "ntsc"};
inline constexpr double kBudgets[] = {0.95, 0.98, 0.99, 0.995};
inline constexpr int kRooms[] = {1, 3, 5, 8};

inline int video_value(const Settings& s, int k) {
  using namespace mu_video;
  const gx::RenderOptions& v = s.video;
  const CrtSettings& c = s.crt;
  auto nearest = [](auto& list, double x) {
    int best = 0;
    for (int i = 0; i < (int)std::size(list); ++i) if (std::fabs(list[i] - x) < std::fabs(list[best] - x)) best = i;
    return best;
  };
  switch (k) {
    case Output: return !c.enabled ? 0 : c.output == "mister" ? 2 : 1;
    case Mister: return c.mister_host.empty() ? 0 : 1;
    case Lz4: return c.mister_lz4;
    case Lines: return !c.interlaced;
    case TvType: for (int i = 0; i < 3; ++i) if (c.monitor == kMonitors[i]) return i; return 0;
    case Clock: return c.super_width ? 0 : 1;
    case Display: return v.exclusive_fullscreen ? 2 : v.fullscreen ? 1 : 0;
    case Window: return window_size_index(v);
    case Sync: return s.display_pacing == 1 ? 2 : s.display_pacing == 2 ? 3 : v.vsync ? 1 : 0;
    case VrrDelay: return s.vrr_frame_delay;
    case Flip: return std::clamp(v.beam_flip_us / 50, -20, 10);
    case Reflex: return std::clamp(s.reflex, 0, 2);
    case Top: return std::clamp(c.top_overscan, 0, 20);
    case Bottom: return std::clamp(c.bottom_overscan, 0, 20);
    case Wait: return std::clamp(c.flip_delay, 0, 12);
    case Budget: return nearest(kBudgets, c.quantile);
    case Room: return nearest(kRooms, c.online_reserve);
    case Aspect: return std::clamp((int)v.aspect, 0, 4);
    case Width: return std::clamp((int)std::lround(c.h_size * 50.0) * 2, 80, 120);
    case Wide: return v.widescreen;
    case HPos: return std::clamp(c.h_shift, -40, 40);
    case VPos: return std::clamp(c.v_shift, -20, 20);
    case Resolution: return std::clamp(v.efb_scale, 0, 6);
    case Aa: return v.msaa >= 8 ? 3 : v.msaa >= 4 ? 2 : v.msaa >= 2 ? 1 : 0;
    case Textures: { int i = 0; while (i < 4 && (1 << (i + 1)) <= v.anisotropy) ++i; return i; }
    case Shaders: return std::clamp(v.shader_mode, 0, 2);
    case Renderer: return v.api == gx::RenderApi::Vulkan ? 0 : v.api == gx::RenderApi::D3D12 ? 1 : 2;
    case Deflicker: return v.deflicker;
    case Beam: return v.beam_sim;
    case Bright: return std::clamp(v.beam_gain_pct, 10, 100);
    case Gamma: return std::clamp((int)std::lround(v.beam_gamma * 10.0f), 18, 28);
    case Scan: return std::clamp(v.beam_scan, 0, 4);
    case Start: return std::clamp(v.beam_pos_pct, 0, 95);
    case Lcd: return v.beam_lcd;
    case Timing: return v.beam_timing == 1;
    default: return 0;   // Tear and Load are the menu's own
  }
}

inline void set_video_value(Settings& s, int k, int n) {
  using namespace mu_video;
  gx::RenderOptions& v = s.video;
  CrtSettings& c = s.crt;
  switch (k) {
    case Output: c.enabled = n > 0; if (n > 0) c.output = n == 2 ? "mister" : "emudriver"; break;
    case Lz4: c.mister_lz4 = n != 0; break;
    case Lines: c.interlaced = n == 0; break;
    case TvType: c.monitor = kMonitors[std::clamp(n, 0, 2)]; break;
    case Clock: c.super_width = n ? 0 : 2560; break;
    case Display: v.fullscreen = n >= 1; v.exclusive_fullscreen = n == 2; break;
    case Window: set_window_size(v, n); break;
    case Sync: s.display_pacing = n == 2 ? 1 : n == 3 ? 2 : 0; if (n <= 1) v.vsync = n == 1; break;
    case VrrDelay: s.vrr_frame_delay = n != 0; break;
    case Flip: v.beam_flip_us = std::clamp(n, -20, 10) * 50; break;
    case Reflex: s.reflex = std::clamp(n, 0, 2); break;
    case Top: c.top_overscan = std::clamp(n, 0, 20); break;
    case Bottom: c.bottom_overscan = std::clamp(n, 0, 20); break;
    case Wait: c.flip_delay = std::clamp(n, 0, 12); break;
    case Budget: c.quantile = kBudgets[std::clamp(n, 0, 3)]; break;
    case Room: c.online_reserve = kRooms[std::clamp(n, 0, 3)]; break;
    case Aspect: v.aspect = (gx::AspectMode)std::clamp(n, 0, 4); refit_window(v); break;
    case Width: c.h_size = std::clamp(n, 80, 120) / 100.0; break;
    case Wide: v.widescreen = n != 0; refit_window(v); break;
    case HPos: c.h_shift = std::clamp(n, -40, 40); break;
    case VPos: c.v_shift = std::clamp(n, -20, 20); break;
    case Resolution: v.efb_scale = std::clamp(n, 0, 6); break;
    case Aa: v.msaa = n <= 0 ? 1 : 1 << std::min(n, 3); break;
    case Textures: v.anisotropy = 1 << std::clamp(n, 0, 4); break;
    case Shaders: v.shader_mode = std::clamp(n, 0, 2); break;
    case Renderer: v.api = n == 0 ? gx::RenderApi::Vulkan : n == 1 ? gx::RenderApi::D3D12 : gx::RenderApi::D3D11; break;
    case Deflicker: v.deflicker = n != 0; break;
    case Beam: v.beam_sim = n != 0; break;
    case Bright: v.beam_gain_pct = std::clamp(n, 10, 100); break;
    case Gamma: v.beam_gamma = std::clamp(n, 18, 28) / 10.0f; break;
    case Scan: v.beam_scan = std::clamp(n, 0, 4); break;
    case Start: v.beam_pos_pct = std::clamp(n, 0, 95); break;
    case Lcd: v.beam_lcd = n != 0; break;
    case Timing: v.beam_timing = n != 0; break;
    default: break;
  }
}

// All the settings above, as they are now: called, it puts them back.
inline std::function<void()> remember_video(Settings& s) {
  return [&s, video = s.video, crt = s.crt, pacing = s.display_pacing, vrr = s.vrr_frame_delay, reflex = s.reflex] {
    s.video = video; s.crt = crt; s.display_pacing = pacing; s.vrr_frame_delay = vrr; s.reflex = reflex;
  };
}

}  // namespace app
