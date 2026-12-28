// Cosmetics: grouping a picture's colours into the few it is drawn in. Shared by pictures.cpp (icons, portraits) and
// places.cpp (the models' textures). SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace cosmetics::groups {

inline float lum(const float* c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }
inline uint8_t to8(float v) { return (uint8_t)std::clamp((int)std::lround(v), 0, 255); }

// How unlike two colours are as materials: their hue and how strong it is count, their light little (a drawing's shading).
// a, b: 0-255. The scale is roughly that of a distance in RGB.
inline float unlike(const float* a, const float* b, float light) {
  const float la = lum(a), lb = lum(b);
  // The colour's part, as a share of its light, damped where it is dark (there a hue says little).
  float d = 0;
  for (int k = 0; k < 3; ++k) {
    const float ca = (a[k] - la) / (la + 40.0f), cb = (b[k] - lb) / (lb + 40.0f), e = (ca - cb) * 110.0f * std::min(1.0f, (std::min(la, lb) + 30.0f) / 90.0f);
    d += e * e;
  }
  const float dl = light * (la - lb);
  return std::sqrt(d + dl * dl);
}

struct Cluster { float c[3] = {0, 0, 0}; double w = 0; };

// The picture's colours: from every colour in it, the two most alike joined again and again until none are alike.
inline std::vector<Cluster> clusters(const std::map<uint32_t, double>& counted, float apart, float light, size_t most) {
  std::vector<Cluster> v;
  for (const auto& e : counted) {
    Cluster c;
    c.c[0] = (float)(e.first >> 16 & 255); c.c[1] = (float)(e.first >> 8 & 255); c.c[2] = (float)(e.first & 255);
    c.w = e.second;
    v.push_back(c);
  }
  while (v.size() > 1) {
    size_t p = 0, q = 0;
    float best = 1e9f;
    for (size_t i = 0; i < v.size(); ++i)
      for (size_t k = i + 1; k < v.size(); ++k) {
        // A little of a colour joins its neighbour sooner than a lot of one.
        const float d = unlike(v[i].c, v[k].c, light) * (float)std::pow(std::min(v[i].w, v[k].w) + 1.0, 0.08);
        if (d < best) { best = d; p = i; q = k; }
      }
    if (best > apart && v.size() <= most) break;
    const double w = v[p].w + v[q].w;
    for (int k = 0; k < 3; ++k) v[p].c[k] = (float)((v[p].c[k] * v[p].w + v[q].c[k] * v[q].w) / w);
    v[p].w = w;
    v.erase(v.begin() + (long)q);
  }
  std::stable_sort(v.begin(), v.end(), [](const Cluster& a, const Cluster& b) { return a.w > b.w; });
  return v;
}

}  // namespace cosmetics::groups
