// Offline check of runtime/cosmetics/png_file.*: pictures written by another program (Pillow) of every kind read here,
// each beside its pixels, and broken copies of them. From src/port:
//   g++ -std=c++17 -O2 -Iruntime/cosmetics tests/cosmetics/png_file_test.cpp runtime/cosmetics/png_file.cpp -o png_file_test
//   ./png_file_test <a folder of x.png with x.rgba beside each>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "png_file.h"

namespace fs = std::filesystem;
static std::vector<uint8_t> read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}); }

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  int failed = 0, files = 0, broken = 0, still = 0;
  uint32_t seed = 99;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
  for (const auto& e : fs::directory_iterator(argv[1])) {
    if (e.path().extension() != ".png") continue;
    const std::vector<uint8_t> png = read(e.path()), want = read(fs::path(e.path()).replace_extension(".rgba"));
    cosmetics::PngPicture p;
    std::string why;
    const bool ok = cosmetics::read_png(png.data(), png.size(), p, &why) && p.rgba == want;
    std::printf("%s %s %dx%d %s\n", ok ? "ok  " : "FAIL", e.path().filename().string().c_str(), p.width, p.height, why.c_str());
    failed += !ok;
    ++files;
    for (int k = 0; k < 400; ++k, ++broken) {   // damaged and cut copies: refused or read, never a crash
      std::vector<uint8_t> b = png;
      if (k % 4 == 0) b.resize(rnd() % b.size());
      else for (int i = 0; i < 1 + (int)(rnd() % 3); ++i) b[rnd() % b.size()] = (uint8_t)rnd();
      cosmetics::PngPicture q;
      still += cosmetics::read_png(b.data(), b.size(), q);
    }
  }
  std::printf("%d pictures, %d failed; %d broken copies read without a crash (%d still a picture)\n", files, failed, broken, still);
  return failed || !files;
}
