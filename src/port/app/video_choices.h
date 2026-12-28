// The window sizes offered (Settings > Video, and Native's Options > Video): sizes of the picture's own shape (the user,
// 2026-12-20: 16:9 should offer 1280x720), so the window has no bars. Auto is 73:60, or 16:9 with Widescreen on
// (gx::presented_aspect); Stretch fills any window, so both.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>
#include "../runtime/gx/render_options.h"

namespace app {

inline std::vector<std::pair<int, int>> window_sizes(const gx::RenderOptions& v) {
  static const std::vector<std::pair<int, int>> s73 = {{584, 480}, {876, 720}, {1168, 960}, {1460, 1200}, {1752, 1440}, {2336, 1920}};
  static const std::vector<std::pair<int, int>> s43 = {{640, 480}, {960, 720}, {1280, 960}, {1600, 1200}, {1920, 1440}, {2560, 1920}};
  static const std::vector<std::pair<int, int>> s169 = {{960, 540}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
  switch (v.aspect) {
    case gx::AspectMode::Native: return s73;
    case gx::AspectMode::Force4_3: return s43;
    case gx::AspectMode::Force16_9: return s169;
    case gx::AspectMode::Stretch: {
      std::vector<std::pair<int, int>> all = s43;
      all.insert(all.end(), s169.begin(), s169.end());
      std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.second != b.second ? a.second < b.second : a.first < b.first; });
      return all;
    }
    default: return v.widescreen ? s169 : s73;
  }
}

// The one the window has, or the nearest in height.
inline int window_size_index(const gx::RenderOptions& v) {
  const auto s = window_sizes(v);
  int best = 0;
  for (int i = 0; i < (int)s.size(); ++i) {
    if (s[(size_t)i].first == v.window_w && s[(size_t)i].second == v.window_h) return i;
    if (std::abs(s[(size_t)i].second - v.window_h) < std::abs(s[(size_t)best].second - v.window_h)) best = i;
  }
  return best;
}

inline void set_window_size(gx::RenderOptions& v, int i) {
  const auto s = window_sizes(v);
  if (i < 0 || i >= (int)s.size()) return;
  v.window_w = s[(size_t)i].first;
  v.window_h = s[(size_t)i].second;
}

// After the shape changed: the size nearest in height.
inline void refit_window(gx::RenderOptions& v) { set_window_size(v, window_size_index(v)); }

}  // namespace app
