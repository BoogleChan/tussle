// Cosmetics: every fighter's every vanilla costume as its materials (runtime/cosmetics/materials.h), on the disc's files.
//
//   g++ -std=c++17 -O2 -Iruntime/cosmetics -Ithird_party tests/cosmetics/materials_test.cpp \
//       runtime/cosmetics/{skin,places,materials}.cpp -o materials_test && ./materials_test <folder of the disc's files> [first last]
//
// Checks: each unit names a real place or colour, once; a tone has 16 units' colours at most to show; giving every tone
// a colour makes a skin that can be saved and read back, and the textures are written with it; the facts the editor
// stands on (Mario's overalls are one thing his costumes change, the skin around his eye is his skin).
// Prints what each fighter's costumes change and keep (docs/cosmetics-2026-12-22.md, "Materials").
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>

#include "materials.h"

using namespace cosmetics;

static int failed = 0;
#define CHECK(ok, ...) do { if (!(ok)) { ++failed; std::printf("FAILED: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static bool load(const std::string& folder, const std::string& name, DatFile& f) {
  std::ifstream in(folder + "/" + name, std::ios::binary);
  std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
  return !b.empty() && f.load(std::move(b));
}

static const Material* find(const Materials& m, const char* name) {
  for (const Material& x : m.list) if (x.name == name) return &x;
  return nullptr;
}

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("materials_test <folder of the disc's files> [first last]\n"); return 2; }
  const std::string folder = argv[1];
  const int first = argc > 3 ? std::atoi(argv[2]) : 0, last = argc > 3 ? std::atoi(argv[3]) : 26;
  size_t costumes_n = 0, materials_n = 0, tones_n = 0, units_n = 0, written = 0, labelled = 0, textures = 0, outside = 0;
  for (int subject = first; subject <= last; ++subject) {
    const int n = costumes_of(subject);
    if (subject == 3) continue;                         // Mr. Game & Watch is two flat colours
    std::vector<DatFile> files((size_t)n);
    std::vector<std::vector<Part>> parts((size_t)n);
    std::vector<CostumeFile> list((size_t)n);
    for (int k = 0; k < n; ++k) {
      const std::string name = costume_file(subject, k);
      if (!load(folder, name, files[(size_t)k])) { CHECK(false, "%s: not read", name.c_str()); continue; }
      parts[(size_t)k] = scan_costume(files[(size_t)k], name);
      if (!parts[(size_t)k].empty() && parts[(size_t)k][0].kind == Part::Costume) list[(size_t)k] = {&files[(size_t)k], &parts[(size_t)k][0]};
    }
    for (int which = 0; which < n; ++which) {
      if (!list[(size_t)which].file) continue;
      const std::string name = costume_file(subject, which);
      const DatFile& f = files[(size_t)which];
      const Part& part = parts[(size_t)which][0];
      const Materials m = materials_of(subject, which, list);
      ++costumes_n;
      CHECK(m.names.size() == part.surfaces.size(), "%s: %zu names for %zu surfaces", name.c_str(), m.names.size(), part.surfaces.size());
      CHECK(m.list.size() >= 3, "%s: only %zu materials", name.c_str(), m.list.size());
      bool varies = false;
      std::set<std::pair<int, int>> seen;
      Skin skin;
      skin.subject = subject; skin.costume = which; skin.name = "test"; skin.id = "0123456789abcdef";
      for (const Material& mat : m.list) {
        ++materials_n;
        varies |= mat.varies;
        CHECK(!mat.tones.empty() && mat.tones.size() <= kPlacesMax, "%s %s: %zu tones", name.c_str(), mat.name.c_str(), mat.tones.size());
        for (const Material::Tone& t : mat.tones) {
          ++tones_n;
          CHECK(!t.units.empty() && t.units[0].was == t.colour, "%s %s: a tone's colour is not its first unit's", name.c_str(), mat.name.c_str());
          CHECK(t.vanilla.size() == (size_t)n, "%s %s: %zu vanilla colours", name.c_str(), mat.name.c_str(), t.vanilla.size());
          // A colour far from its own: green for what is red, else red.
          const Rgb to = t.colour.g > t.colour.r + 30 ? Rgb{200, 30, 30} : Rgb{20, 190, 40};
          for (const Material::Unit& u : t.units) {
            ++units_n;
            CHECK(u.surface >= 0 && u.surface < (int)part.surfaces.size(), "%s %s: surface %d", name.c_str(), mat.name.c_str(), u.surface);
            if (u.surface < 0 || u.surface >= (int)part.surfaces.size()) continue;
            const Surface& s = part.surfaces[(size_t)u.surface];
            CHECK(!s.shine && s.kind != Surface::Flat, "%s %s: a shine or flat surface %d", name.c_str(), mat.name.c_str(), u.surface);
            CHECK(seen.insert({u.surface, u.place >= 0 ? u.place : 1000 + u.colour}).second, "%s %s: unit %d.%d twice", name.c_str(), mat.name.c_str(), u.surface, u.place);
            const Rgb c = unit_colour(t, u, to);
            if (&u == &t.units[0]) CHECK(c == to, "%s %s: the first unit does not take the colour itself", name.c_str(), mat.name.c_str());
            Edit* e = skin.find(part.file, part.joint, false, s.at);
            if (!e) { Edit x; x.file = part.file; x.part = part.joint; x.at = s.at; skin.edits.push_back(x); e = &skin.edits.back(); }
            if (u.place >= 0) {
              const std::shared_ptr<const PlaceMap> pm = places_of(f, s);
              CHECK(u.place < (int)pm->places.size(), "%s %s: place %d of %zu", name.c_str(), mat.name.c_str(), u.place, pm->places.size());
              if (u.place >= (int)pm->places.size()) continue;
              CHECK(pm->places[(size_t)u.place].colour == u.was, "%s %s: a unit's colour is not its place's", name.c_str(), mat.name.c_str());
              e->places.push_back({pm->places[(size_t)u.place].picture, pm->places[(size_t)u.place].x, pm->places[(size_t)u.place].y, c});
            } else {
              const std::vector<Rgb> own = colours_of(f, s);
              CHECK(u.colour >= 0 && u.colour < (int)own.size(), "%s %s: colour %d of %zu", name.c_str(), mat.name.c_str(), u.colour, own.size());
              if (u.colour < 0 || u.colour >= (int)own.size()) continue;
              if (e->colours.empty()) for (Rgb o : own) e->colours.push_back({o, o});
              e->colours[(size_t)u.colour].to = c;
            }
          }
        }
      }
      CHECK(varies || subject == 24, "%s: nothing its vanilla costumes change", name.c_str());   // Pichu's only add things to wear
      // Everything that can be given a colour is in some material: each place of a texture, each colour of the others.
      for (size_t i = 0; i < part.surfaces.size(); ++i) {
        const Surface& s = part.surfaces[i];
        if (s.shine || s.kind == Surface::Flat) continue;
        const std::shared_ptr<const PlaceMap> pm = s.kind == Surface::Texture ? places_of(f, s) : nullptr;
        const size_t units = pm && !pm->places.empty() ? pm->places.size() : colours_of(f, s).size();
        for (size_t q = 0; q < units; ++q) {
          const bool place = pm && !pm->places.empty();
          if (!seen.count({(int)i, place ? (int)q : 1000 + (int)q})) { ++outside; CHECK(false, "%s: surface %zu's %s %zu is in no material", name.c_str(), i, place ? "place" : "colour", q); }
        }
      }
      for (size_t i = 0; i < part.surfaces.size(); ++i) { textures += part.surfaces[i].kind == Surface::Texture && !part.surfaces[i].shine; labelled += part.surfaces[i].kind == Surface::Texture && !part.surfaces[i].shine && !m.names[i].empty(); }
      // Every tone given a colour at once: a skin within what one may be, saved and read back the same, and written.
      CHECK(skin.edits.size() <= kEditsMax, "%s: %zu edits", name.c_str(), skin.edits.size());
      for (const Edit& e : skin.edits) CHECK(e.places.size() <= kPlacesMax, "%s: %zu places in an edit", name.c_str(), e.places.size());
      const std::string json = to_json(skin);
      CHECK(json.size() <= kSkinBytesMax, "%s: a skin of every material is %zu bytes", name.c_str(), json.size());
      Skin back;
      CHECK(from_json(json, back) && to_json(back) == json, "%s: the skin does not read back", name.c_str());
      const std::vector<Write> w = file_bytes(f, parts[(size_t)which], &skin);
      CHECK(!w.empty(), "%s: nothing written", name.c_str());
      for (const Write& x : w) { CHECK(f.bytes(x.at, (uint32_t)x.bytes.size()) != nullptr, "%s: a write outside the file", name.c_str()); written += x.bytes.size(); }
      if (which == 0) {
        std::string a, b;
        for (const Material& mat : m.list) { if (mat.stuff == Stuff::Other) continue; std::string& o = mat.varies ? a : b; o += (o.empty() ? "" : ", ") + mat.name; }
        std::printf("%-12s changes: %s\n             keeps:   %s\n", name.c_str(), a.c_str(), b.c_str());
      }
      // What the editor stands on.
      if (subject == 8) {                               // Mario
        const Material *overalls = find(m, "Overalls"), *skin_m = find(m, "Skin"), *eyes = find(m, "Eyes"), *hat = find(m, "Hat"), *shirt = find(m, "Shirt");
        CHECK(overalls && skin_m && eyes && hat && shirt, "%s: Mario's overalls, hat, shirt, skin and eyes", name.c_str());
        if (!(overalls && skin_m && eyes && hat && shirt)) continue;
        CHECK(overalls->varies && hat->varies && shirt->varies && !skin_m->varies, "%s: what Mario's costumes change", name.c_str());
        std::set<int> on;
        for (const Material::Unit& u : overalls->tones[0].units) on.insert(u.surface);
        CHECK(on.size() >= 4, "%s: his overalls are on %zu textures", name.c_str(), on.size());
        const auto has = [&](const Material* mat, int surface) { for (const Material::Tone& t : mat->tones) for (const Material::Unit& u : t.units) if (u.surface == surface) return true; return false; };
        int eye = -1;                                   // the animated texture: his eye
        for (size_t i = 0; i < part.surfaces.size(); ++i) if (part.surfaces[i].kind == Surface::Texture && part.surfaces[i].pictures.size() > 1 && eye < 0) eye = (int)i;
        CHECK(eye >= 0 && has(skin_m, eye) && has(eyes, eye), "%s: the skin around his eye is his skin", name.c_str());
      }
      if (subject == 1) { const Material* fur = find(m, "Fur"); CHECK(fur && fur->varies, "%s: Donkey Kong's fur changes", name.c_str()); }
      if (subject == 2) { const Material* fur = find(m, "Fur"); CHECK(fur && !fur->varies, "%s: Fox's fur stays", name.c_str()); }
    }
  }
  std::printf("%zu costumes, %zu materials, %zu tones, %zu units (%zu in no material); %zu of %zu textures named; %zu bytes written; %d failed\n", costumes_n, materials_n, tones_n, units_n, outside, labelled, textures, written, failed);
  return failed ? 1 : 0;
}
