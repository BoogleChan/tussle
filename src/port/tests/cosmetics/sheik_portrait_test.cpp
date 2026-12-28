// Offline check of runtime/cosmetics/sheik_portrait.*: Sheik's five portraits, made from the disc's files and saved as
// pictures to look at. Needs the user's own extracted disc files, so it is not part of ctest. From src/port:
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/sheik_portrait_test.cpp
//       runtime/cosmetics/{sheik_portrait,skin,places}.cpp -o sheik_test && ./sheik_test <model_files folder> <out folder>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "sheik_portrait.h"

using namespace cosmetics;
static DatFile file(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  DatFile d;
  d.load(std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}));
  return d;
}
int main(int argc, char** argv) {
  if (argc < 3) { std::printf("sheik_test <model_files> <out folder>\n"); return 2; }
  const std::string in = std::string(argv[1]) + "/", to = std::string(argv[2]) + "/";
  const DatFile data = file(in + "PlSk.dat"), results = file(in + "GmRstMSk.dat");
  int failed = 0;
  for (const char* c : {"Nr", "Re", "Bu", "Gr", "Wh"}) {
    const DatFile costume = file(in + "PlSk" + c + ".dat");
    const auto t = std::chrono::steady_clock::now();
    const Bitmap b = sheik_portrait(costume, data, results);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    int solid = 0, clear = 0;
    for (size_t i = 3; i < b.rgba.size(); i += 4) { solid += b.rgba[i] == 255; clear += b.rgba[i] == 0; }
    const bool ok = b.width == 136 && b.height == 188 && solid > 4000 && clear > 4000;
    std::printf("%s %s: %d solid, %d clear, %.1f ms\n", ok ? "ok  " : "FAIL", c, solid, clear, ms);
    failed += !ok;
    std::ofstream(to + "sheik_" + c + ".rgba", std::ios::binary).write((const char*)b.rgba.data(), (std::streamsize)b.rgba.size());
  }
  // A file cut short, or one that isn't hers, gives no picture and no crash.
  if (sheik_portrait(data, data, results) || sheik_portrait(file(in + "PlSkNr.dat"), results, data)) { std::printf("FAIL wrong files gave a picture\n"); ++failed; }
  return failed != 0;
}
