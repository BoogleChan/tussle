// Cosmetics: every fighter's textures, their places and the material each place went to, for looking at
// (tools/cosmetics/mask_viewer.py builds this and makes the page). One file a costume:
//
//   mask_dump <folder of the disc's files> <folder to write> [first last]
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

#include "materials.h"

using namespace cosmetics;

static FILE* out;
static void u32(uint32_t v) { std::fwrite(&v, 4, 1, out); }
static void u8(uint8_t v) { std::fwrite(&v, 1, 1, out); }
static void rgb(Rgb c) { u8(c.r); u8(c.g); u8(c.b); }
static void str(const std::string& s) { u32((uint32_t)s.size()); std::fwrite(s.data(), 1, s.size(), out); }

static bool load(const std::string& folder, const std::string& name, DatFile& f) {
  std::ifstream in(folder + "/" + name, std::ios::binary);
  std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
  return !b.empty() && f.load(std::move(b));
}

int main(int argc, char** argv) {
  if (argc < 3) { std::printf("mask_dump <folder of the disc's files> <folder to write> [first last]\n"); return 2; }
  const std::string folder = argv[1], to = argv[2];
  const int first = argc > 4 ? std::atoi(argv[3]) : 0, last = argc > 4 ? std::atoi(argv[4]) : 26;
  for (int subject = first; subject <= last; ++subject) {
    if (subject == 3) continue;                         // Mr. Game & Watch: two flat colours, no textures
    const int n = costumes_of(subject);
    std::vector<DatFile> files((size_t)n);
    std::vector<std::vector<Part>> parts((size_t)n);
    std::vector<CostumeFile> list((size_t)n);
    for (int k = 0; k < n; ++k) {
      const std::string name = costume_file(subject, k);
      if (!load(folder, name, files[(size_t)k])) { std::printf("%s: not read\n", name.c_str()); continue; }
      parts[(size_t)k] = scan_costume(files[(size_t)k], name);
      if (!parts[(size_t)k].empty() && parts[(size_t)k][0].kind == Part::Costume) list[(size_t)k] = {&files[(size_t)k], &parts[(size_t)k][0]};
    }
    for (int which = 0; which < n; ++which) {
      if (!list[(size_t)which].file) continue;
      const std::string name = costume_file(subject, which);
      const DatFile& f = files[(size_t)which];
      const Part& part = parts[(size_t)which][0];
      const Materials m = materials_of(subject, which, list);
      out = std::fopen((to + "/" + name.substr(0, name.size() - 4) + ".bin").c_str(), "wb");
      if (!out) { std::printf("%s: can't write\n", name.c_str()); return 1; }
      u32((uint32_t)subject); u32((uint32_t)which); u32((uint32_t)n);
      for (int k = 0; k < n; ++k) str(costume_file(subject, k));
      std::map<std::pair<int, int>, std::pair<int, int>> of;   // surface, place (1000 + colour) -> material, tone
      u32((uint32_t)m.list.size());
      for (size_t i = 0; i < m.list.size(); ++i) {
        const Material& mat = m.list[i];
        str(mat.name); str(stuff_name(mat.stuff)); u8(mat.varies);
        u32((uint32_t)mat.tones.size());
        for (size_t t = 0; t < mat.tones.size(); ++t) {
          const Material::Tone& tone = mat.tones[t];
          rgb(tone.colour); u8(tone.varies); u32((uint32_t)tone.pixels);
          u32((uint32_t)tone.vanilla.size());
          for (size_t k = 0; k < tone.vanilla.size(); ++k) { rgb(tone.vanilla[k]); u8(tone.found[k]); }
          u32((uint32_t)tone.units.size());
          for (const Material::Unit& u : tone.units) { u32((uint32_t)u.surface); u32((uint32_t)(u.place >= 0 ? u.place : 1000 + u.colour)); of[{u.surface, u.place >= 0 ? u.place : 1000 + u.colour}] = {(int)i, (int)t}; }
        }
      }
      uint32_t count = 0;
      for (const Surface& s : part.surfaces) count += s.kind != Surface::Flat;
      u32(count);
      for (size_t i = 0; i < part.surfaces.size(); ++i) {
        const Surface& s = part.surfaces[i];
        if (s.kind == Surface::Flat) continue;
        u32((uint32_t)i); str(i < m.names.size() ? m.names[i] : std::string()); u8((uint8_t)s.kind); u8(s.shine); u32((uint32_t)s.joint); u32(s.at);
        const std::shared_ptr<const PlaceMap> pm = s.kind == Surface::Texture ? places_of(f, s) : nullptr;
        const bool split = pm && !pm->places.empty();
        u32((uint32_t)s.pictures.size());
        for (size_t q = 0; q < s.pictures.size(); ++q) {
          const Picture& p = s.pictures[q];
          const std::vector<uint8_t> px = decode(f, p, s.palettes.empty() ? nullptr : &s.palettes[s.palettes.size() == s.pictures.size() ? q : 0]);
          u32(p.width); u32(p.height); u32(p.format);
          std::fwrite(px.data(), 1, px.size(), out);
          u8(split);
          if (split) {                                    // 254: a texel no mesh shows
            std::vector<uint8_t> sheet = pm->sheets[q].place;
            if (s.drawn && s.drawn->size() == sheet.size()) for (size_t j = 0; j < sheet.size(); ++j) if (!(*s.drawn)[j]) sheet[j] = 254;
            std::fwrite(sheet.data(), 1, sheet.size(), out);
          }
        }
        // What can be given a colour in it: its places, else its main colours.
        const std::vector<Rgb> own = split ? std::vector<Rgb>{} : colours_of(f, s);
        const size_t units = split ? pm->places.size() : own.size();
        u32((uint32_t)units);
        for (size_t q = 0; q < units; ++q) {
          rgb(split ? pm->places[q].colour : own[q]);
          u32(split ? (uint32_t)pm->places[q].pixels : 0);
          const auto it = of.find({(int)i, split ? (int)q : 1000 + (int)q});
          u32(it == of.end() ? 0xFFFFFFFFu : (uint32_t)it->second.first);
          u32(it == of.end() ? 0xFFFFFFFFu : (uint32_t)it->second.second);
        }
      }
      std::fclose(out);
      std::printf("%s: %zu materials, %u surfaces\n", name.c_str(), m.list.size(), count);
    }
  }
  return 0;
}
