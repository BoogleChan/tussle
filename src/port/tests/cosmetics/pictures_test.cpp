// Offline check of runtime/cosmetics/pictures.*: every fighter's stock icon and portrait in every costume, split into
// parts, matched to a skin's colours, painted, and given colours of their own. Needs the user's own extracted disc files,
// so it is not part of ctest. From src/port (-static on Windows):
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/pictures_test.cpp
//       runtime/cosmetics/{skin,places,materials,pictures}.cpp -o pictures_test && ./pictures_test <model_files folder>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <fstream>
#include <iterator>

#include "pictures.h"
#include "places.h"

using namespace cosmetics;
static std::string g_folder;
static int g_failed = 0;
#define CHECK(ok, ...) do { if (!(ok)) { ++g_failed; std::printf("FAIL "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static bool load(DatFile& f, const std::string& stem) {
  for (const char* e : {".usd", ".dat"}) {
    std::ifstream in(g_folder + "/" + stem + e, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
    if (!b.empty() && f.load(std::move(b))) return true;
  }
  return false;
}
int main(int argc, char** argv) {
  if (argc < 2) return 2;
  g_folder = argv[1];
  int pictures = 0, parts = 0, matched = 0, moved = 0;
  for (Which w : {Which::Stock, Which::Portrait}) {
    DatFile pics;
    if (!load(pics, picture_file(w))) { std::printf("no %s\n", picture_file(w)); return 2; }
    for (int ch = 0; ch < 26; ++ch)
      for (int costume = 0; costume < costumes_of(ch); ++costume) {
        const PictureMap m = split(read_bitmap(pics, w, ch, costume), w);
        CHECK(m.bitmap && !m.parts.empty() && m.parts.size() <= 20, "%d/%d: %d parts", ch, costume, (int)m.parts.size());
        if (!m.bitmap) continue;
        ++pictures; parts += (int)m.parts.size();
        for (size_t i = 0; i < m.parts.size(); ++i) CHECK(m.part[(size_t)(m.parts[i].y * m.bitmap.width + m.parts[i].x)] == i, "%d/%d: part %d's own pixel isn't its", ch, costume, (int)i);
        DatFile body;
        const bool gw = ch == 3;
        const std::string file = gw ? "PlGw.dat" : costume_file(ch, costume);
        if (!load(body, file.substr(0, file.find('.')))) { std::printf("no %s\n", file.c_str()); continue; }
        const std::vector<Part> of = gw ? scan_fighter(body, file, 24, costume) : scan_costume(body, file);
        Skin s;
        s.id = "abcdefghijkl"; s.name = "T"; s.subject = ch; s.costume = costume;
        const std::vector<SkinColour> plain = skin_colours(body, of, s);
        CHECK(!plain.empty(), "%d/%d: no colours", ch, costume);
        CHECK(!changes(m, looks(m, w, s, plain)) && paint(m, looks(m, w, s, plain)).rgba == m.bitmap.rgba, "%d/%d: an empty skin changes it", ch, costume);
        for (const Part& p : of) {   // every colour to another
          if (p.kind != Part::Costume && p.kind != Part::Headgear) continue;
          Edit e; e.file = p.file; e.part = p.joint; e.whole = true;
          for (Rgb c : colours_of(body, p.surfaces)) e.colours.push_back({c, {c.b, c.r, c.g}});
          s.edits.push_back(e);
        }
        const std::vector<SkinColour> colours = skin_colours(body, of, s);
        const std::vector<PartLook> l = looks(m, w, s, colours);
        for (const PartLook& k : l) matched += k.from == PartLook::Matched;
        const Bitmap b = paint(m, l);
        moved += b.rgba != m.bitmap.rgba;
        for (size_t i = 3; i < b.rgba.size(); i += 4) if (b.rgba[i] != m.bitmap.rgba[i]) { CHECK(false, "%d/%d: its clear pixels moved", ch, costume); break; }
        // One of its own, one picked; saved and read back; matched again.
        const int last = (int)m.parts.size() - 1;
        PartColour own, pick;
        own.colour = {12, 200, 99};
        pick.like = true; pick.colour = colours.back().from;
        set_part_colour(m, w, s, last, &own);
        if (last) set_part_colour(m, w, s, 0, &pick);
        Skin back;
        CHECK(from_json(to_json(s), back), "%d/%d: saved form", ch, costume);
        const std::vector<PartLook> n = looks(m, w, back, colours);
        CHECK(n[(size_t)last].from == PartLook::Own && n[(size_t)last].to == own.colour, "%d/%d: its own colour", ch, costume);
        if (last) CHECK(n[0].from == PartLook::Picked && colours[(size_t)n[0].match].from == pick.colour, "%d/%d: a picked one", ch, costume);
        set_part_colour(m, w, back, last, nullptr); set_part_colour(m, w, back, 0, nullptr);
        CHECK(back.pictures.empty(), "%d/%d: matched again", ch, costume);
        CHECK(direct_texels(b).size() == (size_t)((b.width + 3) / 4 * 4 * ((b.height + 3) / 4 * 4) * 2), "%d/%d: texels", ch, costume);
      }
  }
  // The stock icons and portraits by their labels (icon_labels.inc, portrait_labels.inc): every fighter's in every costume
  // is labelled, an empty skin leaves it as it is, and a skin that gives every material one colour changes every part that
  // shows a material.
  int labelled = 0, shown = 0, followed = 0, lost = 0;
  for (Which w : {Which::Stock, Which::Portrait}) {
    DatFile pics;
    if (!load(pics, picture_file(w))) return 2;
    for (int ch = 0; ch < 26; ++ch) {
      if (ch == 3 || (w == Which::Portrait && ch == 19)) continue;   // Mr. Game & Watch: no materials; Sheik's portrait is made from her model
      const int n = costumes_of(ch);
      std::vector<DatFile> files((size_t)n);
      std::vector<std::vector<Part>> scans((size_t)n);
      std::vector<CostumeFile> list((size_t)n);
      for (int k = 0; k < n; ++k) {
        const std::string file = costume_file(ch, k);
        if (!load(files[(size_t)k], file.substr(0, file.find('.')))) continue;
        scans[(size_t)k] = scan_costume(files[(size_t)k], file);
        if (!scans[(size_t)k].empty() && scans[(size_t)k][0].kind == Part::Costume) list[(size_t)k] = {&files[(size_t)k], &scans[(size_t)k][0]};
      }
      for (int costume = 0; costume < n; ++costume) {
        if (!list[(size_t)costume].part) continue;
        const PictureMap m = split(read_bitmap(pics, w, ch, costume), w, ch, costume);
        bool any = false;
        for (const PicturePart& p : m.parts) any = any || !p.material.empty();
        CHECK(any, "%d/%d: its %s has no labels", ch, costume, picture_file(w));
        CHECK(!m.parts.empty() && m.parts.size() <= 20, "%d/%d: %d labelled parts", ch, costume, (int)m.parts.size());
        for (size_t i = 0; i < m.parts.size(); ++i) CHECK(m.part[(size_t)(m.parts[i].y * m.bitmap.width + m.parts[i].x)] == i, "%d/%d: labelled part %d's own pixel isn't its", ch, costume, (int)i);
        if (!any) continue;
        ++labelled;
        const Part& part = *list[(size_t)costume].part;
        const DatFile& body = files[(size_t)costume];
        const Materials ms = materials_of(ch, costume, list);
        const Vanilla van = read_vanilla(pics, w, ch, costume);
        Skin s;
        s.id = "abcdefghijkl"; s.name = "T"; s.subject = ch; s.costume = costume;
        const std::vector<SkinColour> plain = tone_colours(body, part, ms, s);
        const std::vector<PartLook> same = looks(m, w, s, plain, &van);
        CHECK(!changes(m, same) && paint(m, same).rgba == m.bitmap.rgba, "%d/%d: an empty skin changes its labelled icon", ch, costume);
        for (const Material& mat : ms.list)
          for (const Material::Tone& t : mat.tones)
            for (const Material::Unit& u : t.units) {
              const Surface& x = part.surfaces[(size_t)u.surface];
              Edit* e = s.find(part.file, part.joint, false, x.at);
              if (!e) { Edit made; made.file = part.file; made.part = part.joint; made.at = x.at; s.edits.push_back(made); e = &s.edits.back(); }
              const Rgb to = unit_colour(t, u, {20, 230, 120});
              if (u.place >= 0) { const auto map = places_of(body, x); e->places.push_back({map->places[(size_t)u.place].picture, map->places[(size_t)u.place].x, map->places[(size_t)u.place].y, to}); }
              else e->colours.push_back({u.was, to});
            }
        const std::vector<SkinColour> tones = tone_colours(body, part, ms, s);
        const std::vector<PartLook> l = looks(m, w, s, tones, &van);
        for (size_t i = 0; i < m.parts.size(); ++i) {
          if (m.parts[i].material.empty()) continue;
          ++shown;
          const bool of_it = l[i].match >= 0 && tones[(size_t)l[i].match].material == m.parts[i].material;
          if (!of_it) { ++lost; std::printf("%d/%d: no material %s for a part of its icon\n", ch, costume, m.parts[i].material.c_str()); continue; }
          followed += l[i].to != m.parts[i].colour || tones[(size_t)l[i].match].from == tones[(size_t)l[i].match].to;
        }
      }
    }
  }
  std::printf("%d labelled icons and portraits, %d parts that show a material, %d follow it, %d whose material the costume hasn't\n", labelled, shown, followed, lost);
  std::printf("%d pictures, %d parts, %d matched by themselves, %d pictures changed; %d failed\n", pictures, parts, matched, moved, g_failed);
  return g_failed != 0;
}
