// Offline check of runtime/cosmetics/webp_file.*: pictures written by another program (Pillow), each beside its pixels
// (as Pillow's own libwebp reads them back: a lossy one's colors, and nothing under a fully clear pixel), and broken copies. From src/port, with libwebp's decoder built:
//   g++ -std=c++17 -O2 -Iruntime/cosmetics -Ithird_party tests/cosmetics/webp_file_test.cpp
//       runtime/cosmetics/{webp_file,png_file}.cpp libwebpdec.a -o webp_file_test && ./webp_file_test <folder of x.webp with x.rgba>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "webp_file.h"

namespace fs = std::filesystem;
static std::vector<uint8_t> read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}); }

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  int failed = 0, files = 0, broken = 0;
  uint32_t seed = 5;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
  for (const auto& e : fs::directory_iterator(argv[1])) {
    if (e.path().extension() != ".webp") continue;
    const std::vector<uint8_t> webp = read(e.path()), want = read(fs::path(e.path()).replace_extension(".rgba"));
    cosmetics::PngPicture p;
    bool ok = cosmetics::read_picture(webp.data(), webp.size(), p) && p.rgba.size() == want.size();
    int worst = 0;
    for (size_t i = 0; ok && i < want.size(); ++i) worst = std::max(worst, std::abs((int)p.rgba[i] - (int)want[i]));
    ok = ok && worst <= 2;            // (two builds of the decoder may round a lossy picture's colors differently)
    std::printf("%s %s %dx%d, off by at most %d\n", ok ? "ok  " : "FAIL", e.path().filename().string().c_str(), p.width, p.height, worst);
    failed += !ok;
    ++files;
    for (int k = 0; k < 300; ++k, ++broken) {
      std::vector<uint8_t> b = webp;
      if (k % 4 == 0) b.resize(rnd() % b.size());
      else for (int i = 0; i < 1 + (int)(rnd() % 3); ++i) b[rnd() % b.size()] = (uint8_t)rnd();
      cosmetics::PngPicture q;
      cosmetics::read_picture(b.data(), b.size(), q);
    }
  }
  std::printf("%d pictures, %d failed; %d broken copies read without a crash\n", files, failed, broken);
  return failed || !files;
}
