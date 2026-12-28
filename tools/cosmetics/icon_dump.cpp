// Cosmetics: every fighter's stock icon in every vanilla costume, and what each costume's materials are in each of them,
// as text for tools/cosmetics/icon_labels.py (docs/cosmetics-2026-12-22.md, "Stock icons"). Built and run by that tool.
//   icon_dump <folder of the disc's files> [first last [portrait]]
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "materials.h"
#include "pictures.h"

using namespace cosmetics;

static bool load(const std::string& folder, const std::string& name, DatFile& f) {
  std::ifstream in(folder + "/" + name, std::ios::binary);
  std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
  return !b.empty() && f.load(std::move(b));
}

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("icon_dump <folder of the disc's files> [first last [portrait]]\n"); return 2; }
  const Which which = argc > 4 && std::string(argv[4]) == "portrait" ? Which::Portrait : Which::Stock;
  const std::string folder = argv[1];
  const int first = argc > 3 ? std::atoi(argv[2]) : 0, last = argc > 3 ? std::atoi(argv[3]) : 25;
  DatFile pics;
  const std::string stem = picture_file(which);
  if (!load(folder, stem + ".usd", pics) && !load(folder, stem + ".dat", pics)) { std::fprintf(stderr, "%s: not read\n", stem.c_str()); return 1; }
  for (int subject = first; subject <= last; ++subject) {
    const int n = costumes_of(subject);
    std::printf("F %d %d\n", subject, n);
    for (int k = 0; k < n; ++k) {
      const Bitmap b = read_bitmap(pics, which, subject, k);
      std::printf("I %d %d %d ", k, b.width, b.height);
      for (uint8_t v : b.rgba) std::printf("%02X", v);
      std::printf("\n");
    }
    if (subject == 3) continue;                         // Mr. Game & Watch: two flat colours, no materials
    std::vector<DatFile> files((size_t)n);
    std::vector<std::vector<Part>> parts((size_t)n);
    std::vector<CostumeFile> list((size_t)n);
    for (int k = 0; k < n; ++k) {
      const std::string name = costume_file(subject, k);
      if (!load(folder, name, files[(size_t)k])) { std::fprintf(stderr, "%s: not read\n", name.c_str()); continue; }
      parts[(size_t)k] = scan_costume(files[(size_t)k], name);
      if (!parts[(size_t)k].empty()) list[(size_t)k] = {&files[(size_t)k], &parts[(size_t)k][0]};
    }
    for (int k = 0; k < n; ++k) {
      if (!list[(size_t)k].part) continue;
      const Materials ms = materials_of(subject, k, list);
      for (const Material& m : ms.list)
        for (const Material::Tone& t : m.tones) {
          std::string name = m.name;
          for (char& c : name) if (c == ' ') c = '_';
          std::printf("T %d %s %d %d", k, name.c_str(), t.pixels, (int)t.varies);
          for (size_t j = 0; j < t.vanilla.size(); ++j) std::printf(" %s", t.found[j] ? hex(t.vanilla[j]).c_str() : "-");
          std::printf("\n");
        }
    }
  }
  return 0;
}
