// Cosmetics: does a fighter's stock icon show what its skin does to the model? (docs/cosmetics-2026-12-22.md, "Stock
// icons".) Every material of the costume is given a colour of its own; the model is drawn before and after, and so is
// the stock icon as the game would make it for that skin (runtime/cosmetics/pictures.*).
//   icon_render <folder of the disc's files> <main.dol> <folder to write> <fighter> [costume]
// It writes model_was.ppm, model_new.ppm, icon_was.ppm, icon_new.ppm, portrait_was.ppm, portrait_new.ppm, posed_was.ppm, posed_new.ppm and prints each material's colour and what each
// part of the icon followed. Built and run by tools/cosmetics/icon_labels.py with the coverage check's objects
// (coverage_render.cpp, whose model code this includes). SPDX-License-Identifier: GPL-2.0-or-later
#define main coverage_main
#include "coverage_render.cpp"
#undef main
#include "pictures.h"
#include <cstring>
#include "portrait_studio.h"
// A colour for the i-th of n materials: around the wheel.
static Rgb wheel(int i, int n) { const float h = std::fmod(i * 360.0f / std::max(1, n) * 1.0f, 360.0f) / 60.0f, s = 0.85f, v = 0.9f; const int k = (int)h; const float f = h - k, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f)); float r, g, b; switch (k % 6) { case 0: r = v; g = t; b = p; break; case 1: r = q; g = v; b = p; break; case 2: r = p; g = v; b = t; break; case 3: r = p; g = q; b = v; break; case 4: r = t; g = p; b = v; break; default: r = v; g = p; b = q; } return {(uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255)}; }
static void save_bitmap(const std::string& path, const cosmetics::Bitmap& b) { FILE* o = fopen(path.c_str(), "wb"); fprintf(o, "P6\n%d %d\n255\n", b.width, b.height); for (size_t i = 0; i < b.rgba.size(); i += 4) { const uint8_t a = b.rgba[i + 3]; uint8_t c[3]; for (int k = 0; k < 3; ++k) c[k] = (uint8_t)((b.rgba[i + k] * a + 40 * (255 - a)) / 255); fwrite(c, 1, 3, o); } fclose(o); }
int main(int argc, char** argv) {
  g_dir = std::string(argv[1]) + "/";
  read_file(argv[2], g_dol);
  const std::string out = std::string(argv[3]) + "/";
  const int subject = atoi(argv[4]), costume = argc > 5 ? atoi(argv[5]) : 0;
  Canvas canvas; GxMini g; g.ram = host::ram;
  Fighter f{canvas, g};
  f.files.dol_read = dol_read;
  f.files.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); };
  f.subject = subject; f.costume = costume;
  if (!f.load()) return 1;
  const int n = cosmetics::costumes_of(subject);
  std::vector<DatFile> dats((size_t)n); std::vector<std::vector<Part>> scans((size_t)n); std::vector<cosmetics::CostumeFile> list((size_t)n);
  for (int k = 0; k < n; ++k) {
    if (k == costume) { list[(size_t)k] = {&f.dats.at(f.parts[0].file), &f.parts[0]}; continue; }
    std::vector<uint8_t> bytes; const std::string file = cosmetics::costume_file(subject, k);
    if (!read_file(g_dir + file, bytes) || !dats[(size_t)k].load(std::move(bytes))) continue;
    scans[(size_t)k] = cosmetics::scan_costume(dats[(size_t)k], file);
    if (!scans[(size_t)k].empty()) list[(size_t)k] = {&dats[(size_t)k], &scans[(size_t)k][0]};
  }
  const cosmetics::Materials ms = cosmetics::materials_of(subject, costume, list);
  const Part& p = f.parts[0];
  const DatFile& dat = f.dats.at(p.file);
  Skin skin; skin.subject = subject; skin.costume = costume; skin.id = "0000000000000000"; skin.name = "icons";
  int mi = 0, mn = 0;
  for (const cosmetics::Material& mat : ms.list) mn += mat.name != "Far model";
  std::map<std::string, Rgb> given;
  for (const cosmetics::Material& mat : ms.list) {
    const bool far = mat.name == "Far model";
    const Rgb c = wheel(mi, mn);
    if (!far) { given[mat.name] = c; ++mi; }
    for (const cosmetics::Material::Tone& t : mat.tones)
      for (const cosmetics::Material::Unit& u : t.units) {
        const Surface& s = p.surfaces[(size_t)u.surface];
        Edit* e = skin.find(p.file, p.joint, false, s.at);
        if (!e) { Edit x; x.file = p.file; x.part = p.joint; x.at = s.at; skin.edits.push_back(x); e = &skin.edits.back(); }
        // The far model: as the editor's "All of it" would leave it (its own material's colour here: unchanged).
        if (far) continue;
        const Rgb to = cosmetics::unit_colour(t, u, c);
        if (u.place >= 0) { const auto m = cosmetics::places_of(dat, s); e->places.push_back({m->places[(size_t)u.place].picture, m->places[(size_t)u.place].x, m->places[(size_t)u.place].y, to}); }
        else e->colours.push_back({u.was, to});
      }
  }
  for (const auto& e : given) std::printf("  %-14s -> %s\n", e.first.c_str(), cosmetics::hex(e.second).c_str());
  const Look look{"front", 0.25f, 0.05f};
  f.wear(nullptr); save(out + "model_was.ppm", f.draw(look, false));
  f.wear(&skin); save(out + "model_new.ppm", f.draw(look, false));
  f.wear(nullptr);
  DatFile pics; std::vector<uint8_t> pb;
  if (!(read_file(g_dir + "IfAll.usd", pb) || read_file(g_dir + "IfAll.dat", pb)) || !pics.load(std::move(pb))) return 2;
  const cosmetics::PictureMap m = cosmetics::split(cosmetics::read_bitmap(pics, cosmetics::Which::Stock, subject, costume), cosmetics::Which::Stock, subject, costume);
  const std::vector<cosmetics::SkinColour> colours = cosmetics::tone_colours(dat, p, ms, skin);
  const cosmetics::Vanilla van = cosmetics::read_vanilla(pics, cosmetics::Which::Stock, subject, costume);
  const std::vector<cosmetics::PartLook> l = cosmetics::looks(m, cosmetics::Which::Stock, skin, colours, &van);
  save_bitmap(out + "icon_was.ppm", m.bitmap);
  save_bitmap(out + "icon_new.ppm", cosmetics::paint(m, l));
  for (size_t i = 0; i < l.size(); ++i) std::printf("  part %zu %3dpx at %2d,%2d %s -> %s (%s%s)\n", i, m.parts[i].pixels, m.parts[i].x, m.parts[i].y, cosmetics::hex(m.parts[i].colour).c_str(), cosmetics::hex(l[i].to).c_str(), l[i].match >= 0 ? "like " : "none", l[i].match >= 0 ? colours[(size_t)l[i].match].material.c_str() : "");
  // The portrait, the same way. (Sheik's is made from her model: sheik_portrait.h.)
  DatFile csp;
  pb.clear();
  if (subject != 19 && (read_file(g_dir + "MnSlChr.usd", pb) || read_file(g_dir + "MnSlChr.dat", pb)) && csp.load(std::move(pb))) {
    const cosmetics::PictureMap pm = cosmetics::split(cosmetics::read_bitmap(csp, cosmetics::Which::Portrait, subject, costume), cosmetics::Which::Portrait, subject, costume);
    if (pm.bitmap) {
      const cosmetics::Vanilla pv = cosmetics::read_vanilla(csp, cosmetics::Which::Portrait, subject, costume);
      const std::vector<cosmetics::PartLook> pl = cosmetics::looks(pm, cosmetics::Which::Portrait, skin, colours, &pv);
      save_bitmap(out + "portrait_was.ppm", pm.bitmap);
      save_bitmap(out + "portrait_new.ppm", cosmetics::paint(pm, pl));
      for (size_t i = 0; i < pl.size(); ++i) std::printf("  portrait part %zu %4dpx at %3d,%3d %s -> %s (%s%s)\n", i, pm.parts[i].pixels, pm.parts[i].x, pm.parts[i].y, cosmetics::hex(pm.parts[i].colour).c_str(), cosmetics::hex(pl[i].to).c_str(), pl[i].match >= 0 ? "like " : "none", pl[i].match >= 0 ? colours[(size_t)pl[i].match].material.c_str() : "");
    }
  }
  // The portrait posed from the model (app/launcher/portrait_studio.h): the costume's as the disc has it, and the skin's.
  if (cosmetics::posed_portrait_known(subject)) {
    for (int with = 0; with < 2; ++with) {
      launcher::FighterFiles files = f.files;
      files.disc_file = [&](const char* name, std::vector<uint8_t>& out) {
        if (!read_file(g_dir + name, out)) return false;
        DatFile file;
        std::vector<Part> of;
        for (const Part& q : f.parts) if (q.file == name) of.push_back(q);
        if (with && !of.empty() && file.load(out))
          for (const cosmetics::Write& w : cosmetics::file_bytes(file, of, &skin))
            if (0x20 + (size_t)w.at + w.bytes.size() <= out.size()) std::memcpy(out.data() + 0x20 + w.at, w.bytes.data(), w.bytes.size());
        return true;
      };
      const cosmetics::Bitmap b = launcher::studio_portrait(files, subject, costume);
      if (b) save_bitmap(out + (with ? "posed_new.ppm" : "posed_was.ppm"), b);
    }
  }
  return 0;
}
