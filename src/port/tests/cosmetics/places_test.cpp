// The textures' places (runtime/cosmetics/places.h), on every texture of the disc's fighters and stages: one place at a
// time is given another colour, and the others must stay as they were.
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/places_test.cpp runtime/cosmetics/{skin,places}.cpp
//   places_test <folder of the disc's files> [n of]        the nth of so many shares of the files, to run them side by side
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "places.h"
using namespace cosmetics;

static int fails = 0;
#define CHECK(ok, ...) do { if (!(ok)) { if (++fails <= 40) { std::printf("FAILED: "); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const int share = argc > 3 ? std::atoi(argv[2]) : 0, of = argc > 3 ? std::atoi(argv[3]) : 1;
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::directory_iterator(argv[1])) files.push_back(e.path());
  int number = 0;
  size_t textures = 0, by_colour = 0, places_n = 0, tried = 0, one = 0;
  double spread = 0, worst = 0, slow_split = 0, slow_write = 0;
  std::string where;
  const auto ms = [](auto t0) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
  for (const auto& path : files) {
    const std::string name = path.filename().string();
    const bool stage = name.rfind("Gr", 0) == 0;
    if ((!stage && name.rfind("Pl", 0) != 0) || (name.find(".dat") == std::string::npos && name.find(".usd") == std::string::npos) || (!stage && name.size() != 8 && name.size() != 10)) continue;
    if (number++ % of != share) continue;
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(in), {});
    DatFile f;
    if (!f.load(data)) continue;
    const std::vector<Part> parts = stage ? scan_stage(f, name) : name.size() == 8 ? scan_fighter(f, name, 0, 0) : scan_costume(f, name);
    for (const Part& part : parts)
      for (const Surface& s : part.surfaces) {
        if (s.kind != Surface::Texture) continue;
        ++textures;
        auto t0 = std::chrono::steady_clock::now();
        const auto m = places_of(f, s);
        slow_split = std::max(slow_split, ms(t0));
        if (m->places.empty()) { ++by_colour; continue; }
        const int n = (int)m->places.size();
        places_n += (size_t)n;
        one += n == 1;
        CHECK(n <= (int)kPlacesMax, "%s %x: %d places", name.c_str(), s.at, n);
        std::vector<std::vector<uint8_t>> was;
        const auto pal = [&](size_t i) { return s.palettes.empty() ? nullptr : &s.palettes[s.palettes.size() == 1 ? 0 : i]; };
        for (size_t i = 0; i < s.pictures.size(); ++i) was.push_back(decode(f, s.pictures[i], pal(i)));
        for (int k = 0; k < n; ++k) {
          const PlaceMap::Spot& at = m->places[(size_t)k];
          CHECK(m->at(at.picture, at.x, at.y) == k, "%s %x: place %d is not at its own pixel", name.c_str(), s.at, k);
          std::vector<Write> w;
          surface_bytes(f, s, nullptr, w);
          const size_t plain = w.size() - s.tints.size();   // (its materials' tints are surface_bytes' own: three bytes each)
          w.clear();
          std::vector<Place> same{{at.picture, at.x, at.y, at.colour}};   // the colour it has: nothing changes to look at
          if (k == 0) {
            CHECK(place_bytes(f, s, nullptr, same, w), "%s %x: not written", name.c_str(), s.at);
            DatFile g;
            std::vector<uint8_t> now = data;
            for (const Write& y : w) std::memcpy(now.data() + 0x20 + y.at, y.bytes.data(), y.bytes.size());
            g.load(std::move(now));
            for (size_t i = 0; i < s.pictures.size(); ++i) CHECK(decode(g, s.pictures[i], pal(i)) == was[i], "%s %x: its own colour changed it", name.c_str(), s.at);
            w.clear();
          }
          if (k > 3 && k != n - 1) continue;
          ++tried;
          const float l = 0.299f * at.colour.r + 0.587f * at.colour.g + 0.114f * at.colour.b;
          const Rgb to = at.colour.g > at.colour.r + 30 ? Rgb{(uint8_t)(l > 120 ? 230 : 160), 20, 20} : Rgb{10, (uint8_t)(l > 120 ? 230 : 160), 10};
          t0 = std::chrono::steady_clock::now();
          CHECK(place_bytes(f, s, nullptr, {{at.picture, at.x, at.y, to}}, w), "%s %x: not written", name.c_str(), s.at);
          slow_write = std::max(slow_write, ms(t0));
          CHECK(w.size() == plain, "%s %x: %zu pieces, %zu by colour", name.c_str(), s.at, w.size(), plain);
          std::vector<uint8_t> now = data;
          for (const Write& y : w) { CHECK(f.bytes(y.at, (uint32_t)y.bytes.size()), "outside"); std::memcpy(now.data() + 0x20 + y.at, y.bytes.data(), y.bytes.size()); }
          DatFile g;
          CHECK(g.load(std::move(now)), "loads");
          double off = 0, peak = 0, far = 0;
          size_t others = 0, own = 0, alpha = 0;
          for (size_t i = 0; i < s.pictures.size(); ++i) {
            const std::vector<uint8_t> b = decode(g, s.pictures[i], pal(i));
            for (size_t q = 0; q * 4 < b.size(); ++q) {
              alpha += b[q * 4 + 3] != was[i][q * 4 + 3];
              if (b[q * 4 + 3] < 128) continue;
              double d = 0;
              for (int j = 0; j < 3; ++j) d += std::abs((int)b[q * 4 + (size_t)j] - (int)was[i][q * 4 + (size_t)j]);
              if (m->sheets[i].place[q] == k) { peak = std::max(peak, d / 3); ++own; } else {
                off += d / 3; ++others;
                bool near = s.pictures[i].format != 14;   // CMPR: four by four pixels share two colours, so only a block with both can move
                const int w0 = (int)s.pictures[i].width, h0 = (int)s.pictures[i].height, bx = (int)q % w0 / 4 * 4, by = (int)q / w0 / 4 * 4;
                for (int y = by; y < std::min(h0, by + 4) && !near; ++y) for (int x = bx; x < std::min(w0, bx + 4); ++x) near |= m->sheets[i].place[(size_t)(y * w0 + x)] == k;
                if (!near) far = std::max(far, d / 3);
              }
            }
          }
          CHECK(!alpha, "%s %x: %zu texels' alpha changed", name.c_str(), s.at, alpha);
          CHECK(own && peak > 12, "%s %x place %d %s>%s: hardly changed (%.1f)", name.c_str(), s.at, k, hex(at.colour).c_str(), hex(to).c_str(), peak);
          CHECK(far == 0, "%s %x place %d: moved by %.1f away from it", name.c_str(), s.at, k, far);
          if (others) { const double e = off / (double)others; spread += e; if (e > worst) { worst = e; where = name + " " + std::to_string(s.at) + " place " + std::to_string(k) + " format " + std::to_string(s.pictures[0].format); } CHECK(e < (s.pictures[0].format == 14 ? 24 : 12), "%s %x place %d format %u: the others moved by %.1f", name.c_str(), s.at, k, s.pictures[0].format, e); }
        }
      }
  }
  std::printf("%zu textures (%zu by colour only, %zu all one), %zu places, %zu recoloured; the others moved %.2f of 255 on average, %.2f at worst (%s); slowest split %.0f ms, write %.0f ms; %d failed\n",
              textures, by_colour, one, places_n, tried, tried ? spread / (double)tried : 0, worst, where.c_str(), slow_split, slow_write, fails);
  return fails != 0;
}
