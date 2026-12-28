// Cosmetics: what a skin can't reach on a fighter's model (docs/cosmetics-2026-12-22.md, "What a skin doesn't reach").
//
// A fighter is given one colour none of its costume has, on everything the editor lets a player colour, and drawn from
// six sides with the launcher's own model code. A pixel that kept another hue is something the skin didn't reach; each
// such pixel is traced to the surface it is of (the model drawn again with every surface in a flat colour of its own).
// Twice: with every texture's every place and every plain colour set ("all"), and with the materials' tones only
// ("materials": what is in no material stays as it was).
//
//   coverage_render <folder of the disc's files> <main.dol> <folder to write> <fighter 0-26> [costume, or "all"] [full|small|none]
//
// Writes <file>.json (the counts, by surface) and the pictures: "full" <file>_<view>_{was,ids,all,mat,allmark,matmark}.ppm
// (1280x960), "small" the same but ids at 640x480, "none" none. tools/cosmetics/
// coverage.py builds this (with the launcher's model code, g++), runs it for every fighter and makes the page.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "canvas.h"
#include "fighter_model.h"
#include "gx_core.h"
#include "gxmini.h"
#include "host.h"
#include "materials.h"
#include "places.h"
#include "skin.h"

using namespace launcher;
using cosmetics::DatFile;
using cosmetics::Edit;
using cosmetics::Part;
using cosmetics::Rgb;
using cosmetics::Skin;
using cosmetics::Surface;

namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }

namespace {
std::string g_dir;
std::vector<uint8_t> g_dol;
bool read_file(const std::string& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
bool dol_read(uint32_t addr, void* dst, uint32_t size) {
  if (g_dol.size() < 0x100) return false;
  const uint8_t* b = g_dol.data();
  for (int i = 0; i < 18; ++i) {
    const uint32_t off = be32(b + 4 * i), a = be32(b + 72 + 4 * i), z = be32(b + 144 + 4 * i);
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) { std::memcpy(dst, b + off + (addr - a), size); return true; }
  }
  return false;
}

constexpr int kW = 640, kH = 480, kTiles = 2;             // each view is 2 by 2 screens: 1280 x 960
constexpr float kPi = 3.14159265f;
struct Look { const char* name; float yaw, pitch; };
constexpr Look kLooks[] = {{"front", 0.0f, 0.1f}, {"right", kPi * 0.5f, 0.1f}, {"back", kPi, 0.1f}, {"left", -kPi * 0.5f, 0.1f}, {"above", 0.3f, 1.15f}, {"below", 0.3f, -1.15f}};
constexpr int kLookCount = (int)(sizeof kLooks / sizeof kLooks[0]);

struct Hsv { float h, s, v; };
Hsv hsv(const uint8_t* c) {
  const float r = c[0] / 255.0f, g = c[1] / 255.0f, b = c[2] / 255.0f, hi = std::max({r, g, b}), lo = std::min({r, g, b}), d = hi - lo;
  float h = 0;
  if (d > 1e-5f) h = hi == r ? std::fmod((g - b) / d + 6.0f, 6.0f) : hi == g ? (b - r) / d + 2.0f : (r - g) / d + 4.0f;
  return {h * 60.0f, hi > 0 ? d / hi : 0.0f, hi};
}
Rgb from_hue(float h) {                                   // strong, and neither light nor dark
  const float s = 0.85f, v = 0.85f, c = v * s, x = c * (1 - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1)), m = v - c;
  float r = 0, g = 0, b = 0;
  switch ((int)(h / 60.0f) % 6) { case 0: r = c; g = x; break; case 1: r = x; g = c; break; case 2: g = c; b = x; break; case 3: g = x; b = c; break; case 4: r = x; b = c; break; default: r = c; b = x; }
  return {(uint8_t)std::lround((r + m) * 255), (uint8_t)std::lround((g + m) * 255), (uint8_t)std::lround((b + m) * 255)};
}
float hue_apart(float a, float b) { const float d = std::fabs(a - b); return std::min(d, 360.0f - d); }

struct Picture { std::vector<uint8_t> rgb; };             // kW*kTiles by kH*kTiles

// A mesh group: one flat colour in the pass that says which surface a pixel is of.
struct Group { int part = -1, surface = -1; bool worn = false; std::vector<int> meshes; };
Rgb id_colour(int i) { return {(uint8_t)(35 + i % 6 * 44), (uint8_t)(35 + i / 6 % 6 * 44), (uint8_t)(35 + i / 36 % 6 * 44)}; }
int id_of(const uint8_t* c) {
  int k[3];
  for (int j = 0; j < 3; ++j) { k[j] = (int)std::lround((c[j] - 35) / 44.0f); if (k[j] < 0 || k[j] > 5 || std::abs(c[j] - (35 + k[j] * 44)) > 6) return -1; }
  return k[0] + k[1] * 6 + k[2] * 36;
}

struct Fighter {
  Canvas& canvas;
  GxMini& gx_;
  FighterFiles files;
  FighterModel model;
  int subject = 0, costume = 0;
  std::map<std::string, DatFile> dats;
  std::map<std::string, uint32_t> bases;
  std::vector<Part> parts;
  std::vector<HsdModel*> models;                          // one a part
  float centre[3] = {0, 0, 0}, radius = 10;
  std::vector<Group> groups;

  bool load() {
    if (!model.load(canvas, files, subject, costume)) return false;
    const int kind = FighterModel::internal_kind(subject);
    std::vector<uint8_t> bytes;
    if (kind != 24) {
      // The file the model itself was loaded from: the US language's first (lbFileGetFullName), as FighterModel::load.
      std::string file;
      const char* suffix = FighterModel::costume_code(subject, costume);
      for (const char* ending : {".usd", ".dat"}) {
        if (!suffix || !file.empty()) break;
        const std::string name = std::string("Pl") + FighterModel::file_code(subject) + suffix + ending;
        bytes.clear();
        if (files.disc_file(name.c_str(), bytes) && !bytes.empty()) file = name;
      }
      if (file.empty() || !dats[file].load(std::move(bytes))) return false;
      bases[file] = model.model().base();
      for (Part& p : cosmetics::scan_costume(dats[file], file)) {
        HsdModel* m = p.kind == Part::Headgear ? &model.worn() : &model.model();
        if (m->loaded()) { parts.push_back(std::move(p)); models.push_back(m); }
      }
    }
    const std::string own = std::string("Pl") + FighterModel::file_code(subject) + ".dat";
    bytes.clear();
    if (files.disc_file(own.c_str(), bytes) && dats[own].load(std::move(bytes))) {
      bases[own] = model.data_base();
      for (Part& p : cosmetics::scan_fighter(dats[own], own, kind, costume)) if (p.kind == Part::Costume) { parts.push_back(std::move(p)); models.push_back(&model.model()); }   // Mr. Game & Watch's colours
    }
    model.pose_action(14, 0);
    model.place_turned(0, 0, 0);
    float lo[3], hi[3];
    model.model().bounds(lo, hi);
    float far2 = 0;
    for (int i = 0; i < 3; ++i) { centre[i] = (lo[i] + hi[i]) * 0.5f; far2 += (hi[i] - lo[i]) * (hi[i] - lo[i]); }
    radius = std::max(1.0f, std::sqrt(far2) * 0.5f * 1.12f);
    // Which surface each mesh is of: its first that isn't a shine, else its first; none: a group of their own.
    const std::vector<bool> seen = model.model().mesh_visibility(), seen_worn = model.worn().loaded() ? model.worn().mesh_visibility() : std::vector<bool>();
    for (int w = 0; w < 2; ++w) {
      HsdModel* m = w ? &model.worn() : &model.model();
      if (!m->loaded()) continue;
      std::map<std::pair<int, int>, int> at;
      for (int mesh = 0; mesh < m->mesh_count(); ++mesh) {
        if (!(w ? seen_worn : seen)[(size_t)mesh]) continue;
        int part = -1, surface = -1;
        for (int pass = 0; pass < 2 && surface < 0; ++pass)
          for (size_t p = 0; p < parts.size() && surface < 0; ++p) {
            if (models[p] != m) continue;
            for (size_t s = 0; s < parts[p].surfaces.size() && surface < 0; ++s) {
              const Surface& x = parts[p].surfaces[s];
              if ((pass || !x.shine) && std::find(x.meshes.begin(), x.meshes.end(), mesh) != x.meshes.end()) { part = (int)p; surface = (int)s; }
            }
          }
        const auto key = std::make_pair(part, surface);
        if (!at.count(key)) { at[key] = (int)groups.size(); Group g; g.part = part; g.surface = surface; g.worn = w != 0; groups.push_back(g); }
        groups[(size_t)at[key]].meshes.push_back(mesh);
      }
    }
    return true;
  }

  // The file's colours by a skin (null: the disc's own), as the editor and the game put them on.
  void wear(const Skin* skin) {
    for (const auto& f : dats) {
      std::vector<Part> mine;
      std::vector<HsdModel*> theirs;
      for (size_t i = 0; i < parts.size(); ++i) if (parts[i].file == f.first) { mine.push_back(parts[i]); theirs.push_back(models[i]); }
      const std::vector<cosmetics::Write> w = cosmetics::file_bytes(f.second, mine, skin);
      const uint32_t base = bases[f.first];
      for (const cosmetics::Write& x : w) {
        if (base) canvas.rewrite(base + x.at, x.bytes.data(), x.bytes.size());
        if (x.bytes.size() == 8) for (HsdModel* m : theirs) m->set_material_colours(x.at, x.bytes.data());
        if (x.bytes.size() == 3) for (HsdModel* m : theirs) m->set_material_rgb(x.at, x.bytes.data());
      }
      for (const Part& p : mine)
        if (p.surfaces.size() == 2 && p.surfaces[0].kind == Surface::Flat) {
          uint8_t rgba[2][4];
          for (int k = 0; k < 2; ++k) { std::memcpy(rgba[k], f.second.bytes(p.surfaces[(size_t)k].at, 4), 4); for (const cosmetics::Write& x : w) if (x.at == p.surfaces[(size_t)k].at && x.bytes.size() == 4) std::memcpy(rgba[k], x.bytes.data(), 4); }
          model.set_flat_colours(rgba[0], rgba[1]);
        }
    }
  }

  // One view, in tiles. ids: every group in its flat colour instead.
  Picture draw(const Look& look, bool ids) {
    Picture out;
    out.rgb.assign((size_t)(kW * kTiles * kH * kTiles * 3), 0);
    const float fov = 30.0f, top = std::tan(fov * 0.5f * kPi / 180.0f), right = top * 4.0f / 3.0f, dist = radius / top * 1.02f;
    const float eye[3] = {centre[0] + dist * std::sin(look.yaw) * std::cos(look.pitch), centre[1] + dist * std::sin(look.pitch), centre[2] + dist * std::cos(look.yaw) * std::cos(look.pitch)};
    const std::vector<bool> keep = model.model().mesh_visibility(), keep_worn = model.worn().loaded() ? model.worn().mesh_visibility() : std::vector<bool>();
    for (int ty = 0; ty < kTiles; ++ty)
      for (int tx = 0; tx < kTiles; ++tx) {
        View3D v;
        v.x = 0; v.y = 0; v.w = kW; v.h = kH;
        v.view = View3D::look_at(eye, centre);
        v.fov_y = fov;
        v.near_z = std::max(dist * 0.02f, 0.1f);
        v.far_z = dist + radius * 6.0f;
        v.windowed = true;
        v.left = -right + 2 * right * (float)tx / kTiles; v.right = -right + 2 * right * (float)(tx + 1) / kTiles;
        v.top = top - 2 * top * (float)ty / kTiles; v.bottom = top - 2 * top * (float)(ty + 1) / kTiles;
        canvas.begin_frame();
        canvas.set_clip(0, 0, kW, kH);
        canvas.clear_depth();
        if (!ids) model.draw(canvas, v);
        else
          for (size_t g = 0; g < groups.size(); ++g) {
            std::vector<bool> only(keep.size(), false), only_worn(keep_worn.size(), false);
            for (int mesh : groups[g].meshes) (groups[g].worn ? only_worn : only)[(size_t)mesh] = true;
            model.model().set_mesh_visibility(only);
            if (model.worn().loaded()) model.worn().set_mesh_visibility(only_worn);
            ColorOverlay3D o;
            o.color = true;
            const Rgb c = id_colour((int)g);
            const uint8_t rgba[4] = {c.r, c.g, c.b, 255};
            std::memcpy(o.rgba, rgba, 4);
            model.model().set_color_overlay(&o);
            if (model.worn().loaded()) model.worn().set_color_overlay(&o);
            model.draw(canvas, v);
          }
        gx::g_fifo.clear();
        canvas.end_frame(Color(0, 0, 0));
        gx_.clear(0, 0, 0);
        gx_.run(gx::g_fifo);
        for (int y = 0; y < kH; ++y)
          for (int x = 0; x < kW; ++x)
            for (int j = 0; j < 3; ++j) out.rgb[(size_t)(((ty * kH + y) * kW * kTiles + tx * kW + x) * 3 + j)] = (uint8_t)std::lround(std::clamp(gx_.fb[(size_t)((y * kW + x) * 3 + j)], 0.0f, 1.0f) * 255);
      }
    if (ids) {
      model.model().set_mesh_visibility(keep);
      model.model().set_color_overlay(nullptr);
      if (model.worn().loaded()) { model.worn().set_mesh_visibility(keep_worn); model.worn().set_color_overlay(nullptr); }
    }
    return out;
  }
};

int g_pictures = 2;                                      // 2 full, 1 small, 0 none
void save(const std::string& path, const Picture& p) {
  if (!g_pictures) return;
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const int w = kW * kTiles, h = kH * kTiles;
  if (g_pictures == 2) {
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::fwrite(p.rgb.data(), 1, p.rgb.size(), f);
  } else {                                                // half the size; a marked pixel (pure yellow) stays marked
    std::fprintf(f, "P6\n%d %d\n255\n", w / 2, h / 2);
    std::vector<uint8_t> half((size_t)(w / 2 * (h / 2) * 3));
    for (int y = 0; y < h / 2; ++y)
      for (int x = 0; x < w / 2; ++x) {
        int sum[3] = {0, 0, 0};
        bool marked = false;
        for (int k = 0; k < 4; ++k) {
          const uint8_t* q = &p.rgb[(size_t)(((y * 2 + k / 2) * w + x * 2 + k % 2) * 3)];
          marked |= q[0] == 255 && q[1] == 255 && q[2] == 0;
          for (int j = 0; j < 3; ++j) sum[j] += q[j];
        }
        uint8_t* o = &half[(size_t)((y * (w / 2) + x) * 3)];
        if (marked) { o[0] = 255; o[1] = 255; o[2] = 0; } else for (int j = 0; j < 3; ++j) o[j] = (uint8_t)(sum[j] / 4);
      }
    std::fwrite(half.data(), 1, half.size(), f);
  }
  std::fclose(f);
}

// A hue the costume hasn't: the middle of the widest gap between the hues it has much of.
float free_hue(const Fighter& f, std::vector<float>* has) {
  std::vector<double> weight(72, 0);                      // 5 degrees each
  double all = 0;
  for (const Part& p : f.parts)
    for (const Surface& s : p.surfaces) {
      if (s.shine) continue;
      const DatFile& dat = f.dats.at(p.file);
      const auto m = s.kind == Surface::Texture ? cosmetics::places_of(dat, s) : nullptr;
      std::vector<std::pair<Rgb, double>> colours;
      if (m && !m->places.empty()) for (const auto& q : m->places) colours.push_back({q.colour, (double)q.pixels});
      else for (Rgb c : cosmetics::colours_of(dat, s)) colours.push_back({c, 400.0});
      for (const auto& c : colours) {
        const uint8_t rgb[3] = {c.first.r, c.first.g, c.first.b};
        const Hsv h = hsv(rgb);
        if (h.s < 0.2f || h.v < 0.15f) continue;
        weight[(size_t)((int)(h.h / 5.0f) % 72)] += c.second * h.s;
        all += c.second * h.s;
      }
    }
  std::vector<int> taken;
  for (int i = 0; i < 72; ++i) if (weight[(size_t)i] > all * 0.004) { taken.push_back(i); has->push_back((float)i * 5.0f + 2.5f); }
  if (taken.empty()) return 300.0f;
  int best = 0, from = taken[0];
  for (size_t i = 0; i < taken.size(); ++i) {
    const int a = taken[i], b = taken[(i + 1) % taken.size()], gap = (b - a + 72) % 72 ? (b - a + 72) % 72 : 72;
    if (gap > best) { best = gap; from = a; }
  }
  return std::fmod(((float)from + (float)best * 0.5f) * 5.0f + 2.5f, 360.0f);
}

std::string escape(const std::string& s) { std::string o; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; } return o; }
}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) { std::printf("coverage_render <folder of the disc's files> <main.dol> <folder to write> <fighter 0-26> [costume, or \"all\"]\n"); return 2; }
  g_dir = std::string(argv[1]) + "/";
  if (!read_file(argv[2], g_dol)) { std::printf("cannot read %s\n", argv[2]); return 1; }
  const std::string out = std::string(argv[3]) + "/";
  const int subject = std::atoi(argv[4]);
  const bool every = argc > 5 && !std::strcmp(argv[5], "all");
  if (argc > 6) g_pictures = !std::strcmp(argv[6], "none") ? 0 : !std::strcmp(argv[6], "small") ? 1 : 2;
  const int first = argc > 5 && !every ? std::atoi(argv[5]) : 0, last = every ? std::max(1, cosmetics::costumes_of(subject)) - 1 : first;
  int bad = 0;
  for (int costume = first; costume <= last; ++costume) {
    Canvas canvas;
    GxMini g;
    g.ram = host::ram;
    Fighter f{canvas, g};
    f.files.dol_read = dol_read;
    f.files.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); };
    f.subject = subject; f.costume = costume;
    if (!f.load()) { std::printf("fighter %d costume %d: not loaded\n", subject, costume); ++bad; continue; }
    std::string name = subject == 3 ? "PlGw" + std::to_string(costume) : cosmetics::costume_file(subject, costume);
    if (name.size() > 4 && name.substr(name.size() - 4) == ".dat") name.resize(name.size() - 4);
    std::vector<float> has;
    const float hue = free_hue(f, &has);
    const Rgb to = from_hue(hue);
    float nearest = 180.0f;
    for (float x : has) nearest = std::min(nearest, hue_apart(x, hue));
    const float glare = std::clamp(nearest - 12.0f, 30.0f, 70.0f);

    // The two skins: everything the editor reaches, and the materials' tones alone.
    Skin all, mats;
    all.subject = mats.subject = subject; all.costume = mats.costume = costume;
    all.id = mats.id = "0000000000000000"; all.name = mats.name = "coverage";
    const auto edit_of = [](Skin& skin, const Part& p, const Surface& s) -> Edit& {
      if (Edit* e = skin.find(p.file, p.joint, false, s.at)) return *e;
      Edit e;
      e.file = p.file; e.part = p.joint; e.at = s.at;
      skin.edits.push_back(e);
      return skin.edits.back();
    };
    for (const Part& p : f.parts)
      for (const Surface& s : p.surfaces) {
        if (s.shine) continue;                           // a grey that lights the mesh: the editor leaves them out of a whole edit
        const DatFile& dat = f.dats.at(p.file);
        const auto m = s.kind == Surface::Texture ? cosmetics::places_of(dat, s) : nullptr;
        Edit& e = edit_of(all, p, s);
        if (m && !m->places.empty()) for (const auto& q : m->places) e.places.push_back({q.picture, q.x, q.y, to});
        else for (Rgb c : cosmetics::colours_of(dat, s)) e.colours.push_back({c, to});
      }
    size_t in_material = 0, units = 0;
    std::vector<std::string> names;                      // the first part's surfaces', by their labels
    {
      const int n = cosmetics::costumes_of(subject);
      std::vector<DatFile> dats((size_t)n);
      std::vector<std::vector<Part>> scans((size_t)n);
      std::vector<cosmetics::CostumeFile> list((size_t)n);
      for (int k = 0; k < n && subject != 3; ++k) {
        if (k == costume && !f.parts.empty()) { list[(size_t)k] = {&f.dats.at(f.parts[0].file), &f.parts[0]}; continue; }   // the file the model is of (a .usd)
        std::vector<uint8_t> bytes;
        const std::string file = cosmetics::costume_file(subject, k);
        if (!read_file(g_dir + file, bytes) || !dats[(size_t)k].load(std::move(bytes))) continue;
        scans[(size_t)k] = cosmetics::scan_costume(dats[(size_t)k], file);
        if (!scans[(size_t)k].empty() && scans[(size_t)k][0].kind == Part::Costume) list[(size_t)k] = {&dats[(size_t)k], &scans[(size_t)k][0]};
      }
      const cosmetics::Materials ms = subject == 3 || f.parts.empty() ? cosmetics::Materials() : cosmetics::materials_of(subject, costume, list);
      names = ms.names;
      const Part& p = f.parts[0];
      for (const cosmetics::Material& mat : ms.list)
        for (const cosmetics::Material::Tone& t : mat.tones)
          for (const cosmetics::Material::Unit& u : t.units) {
            if (u.surface >= (int)p.surfaces.size()) continue;
            const Surface& s = p.surfaces[(size_t)u.surface];
            const DatFile& dat = f.dats.at(p.file);
            Edit& e = edit_of(mats, p, s);
            ++in_material;
            if (u.place >= 0) { const auto m = cosmetics::places_of(dat, s); if (u.place < (int)m->places.size()) e.places.push_back({m->places[(size_t)u.place].picture, m->places[(size_t)u.place].x, m->places[(size_t)u.place].y, to}); }
            else { if (e.colours.empty()) for (Rgb c : cosmetics::colours_of(dat, s)) e.colours.push_back({c, c}); if (u.colour < (int)e.colours.size()) e.colours[(size_t)u.colour].to = to; }
          }
      for (const Surface& s : p.surfaces) { if (s.shine || s.kind == Surface::Flat) continue; const auto m = s.kind == Surface::Texture ? cosmetics::places_of(f.dats.at(p.file), s) : nullptr; units += m && !m->places.empty() ? m->places.size() : cosmetics::colours_of(f.dats.at(p.file), s).size(); }
      if (subject == 3) mats = all;                       // two flat colours: no materials
      // What is worn (Jigglypuff's hat) is a part of its own in the editor, without materials: all of it here too.
      else for (const Edit& e : all.edits) { bool first = e.file == p.file && e.part == p.joint; if (!first) mats.edits.push_back(e); }
    }

    // Counts by group: [skin][kind]; kinds: shown, left (another hue), same (a black, white or grey that didn't change).
    struct Count { long shown = 0, left[2] = {0, 0}, same[2] = {0, 0}; };
    std::vector<Count> counts(f.groups.size() + 1);       // the last: pixels of no group (an outline, two surfaces' edge)
    long model_px = 0;
    for (int look = 0; look < kLookCount; ++look) {
      f.wear(nullptr);
      const Picture was = f.draw(kLooks[look], false), ids = f.draw(kLooks[look], true);
      Picture shown[2];
      f.wear(&all);
      shown[0] = f.draw(kLooks[look], false);
      f.wear(nullptr);
      f.wear(&mats);
      shown[1] = f.draw(kLooks[look], false);
      f.wear(nullptr);
      Picture marks[2] = {shown[0], shown[1]};
      for (size_t i = 0; i < was.rgb.size(); i += 3) {
        const uint8_t* id = &ids.rgb[i];
        const bool on = id[0] || id[1] || id[2] || was.rgb[i] || was.rgb[i + 1] || was.rgb[i + 2];
        if (!on) continue;
        int g = id_of(id);
        if (g < 0 || g >= (int)f.groups.size()) g = (int)f.groups.size();
        ++counts[(size_t)g].shown;
        ++model_px;
        for (int k = 0; k < 2; ++k) {
          const uint8_t *now = &shown[k].rgb[i], *before = &was.rgb[i];
          const Hsv h = hsv(now);
          const int moved = std::abs(now[0] - before[0]) + std::abs(now[1] - before[1]) + std::abs(now[2] - before[2]);
          int kind = 0;                                   // 0 its colour, 1 left, 2 the same grey
          // (Where the light is strongest a channel is full and the hue drifts: more room there, short of the costume's own hues.)
          const float room = h.v >= 0.9f && h.s < 0.6f ? glare : 30.0f;
          if (h.s >= 0.2f && h.v >= 0.12f) kind = hue_apart(h.h, hue) <= room ? 0 : 1;
          else kind = moved > 30 ? 0 : 2;
          if (kind == 1) ++counts[(size_t)g].left[k];
          if (kind == 2) ++counts[(size_t)g].same[k];
          uint8_t* mk = &marks[k].rgb[i];                 // the page's picture: what was reached dimmed, what was left bright
          if (kind == 0) for (int j = 0; j < 3; ++j) mk[j] = (uint8_t)(now[j] / 4 + 20);
          else if (kind == 1) { mk[0] = 255; mk[1] = 255; mk[2] = 0; }
          else { mk[0] = (uint8_t)(now[0] / 2 + 60); mk[1] = (uint8_t)(now[1] / 2 + 60); mk[2] = (uint8_t)(now[2] / 2 + 110); }
        }
      }
      const std::string at = out + name + "_" + kLooks[look].name;
      save(at + "_was.ppm", was); if (g_pictures == 2) save(at + "_ids.ppm", ids);
      save(at + "_all.ppm", shown[0]); save(at + "_mat.ppm", shown[1]);
      save(at + "_allmark.ppm", marks[0]); save(at + "_matmark.ppm", marks[1]);
    }
    FILE* j = std::fopen((out + name + ".json").c_str(), "w");
    if (!j) { ++bad; continue; }
    std::fprintf(j, "{\"file\":\"%s\",\"subject\":%d,\"costume\":%d,\"colour\":\"%s\",\"hue\":%.0f,\"has\":[", name.c_str(), subject, costume, cosmetics::hex(to).c_str(), hue);
    for (size_t i = 0; i < has.size(); ++i) std::fprintf(j, "%s%.0f", i ? "," : "", has[i]);
    std::fprintf(j, "],\"pixels\":%ld,\"units\":%zu,\"in_material\":%zu,\"looks\":[", model_px, units, in_material);
    for (int look = 0; look < kLookCount; ++look) std::fprintf(j, "%s\"%s\"", look ? "," : "", kLooks[look].name);
    std::fprintf(j, "],\"groups\":[");
    for (size_t g = 0; g < counts.size(); ++g) {
      const bool none = g >= f.groups.size();
      const Group* grp = none ? nullptr : &f.groups[g];
      const Surface* s = grp && grp->surface >= 0 ? &f.parts[(size_t)grp->part].surfaces[(size_t)grp->surface] : nullptr;
      static const char* const kKinds[] = {"texture", "plain", "vertex", "flat"};
      const Rgb idc = id_colour((int)g);
      const std::string label = grp && grp->part == 0 && grp->surface >= 0 && grp->surface < (int)names.size() ? names[(size_t)grp->surface] : std::string();
      std::fprintf(j, "%s{\"part\":%d,\"surface\":%d,\"name\":\"%s\",\"kind\":\"%s\",\"shine\":%d,\"worn\":%d,\"at\":%u,\"meshes\":%zu,\"id\":\"%s\",\"shown\":%ld,\"left\":[%ld,%ld],\"same\":[%ld,%ld]}", g ? "," : "",
                   grp ? grp->part : -1, grp ? grp->surface : -1, escape(label).c_str(), none ? "edge" : s ? kKinds[s->kind] : "none", s ? (int)s->shine : 0, grp ? (int)grp->worn : 0, s ? s->at : 0, grp ? grp->meshes.size() : 0,
                   escape(cosmetics::hex(idc)).c_str(), counts[g].shown, counts[g].left[0], counts[g].left[1], counts[g].same[0], counts[g].same[1]);
    }
    std::fprintf(j, "]}\n");
    std::fclose(j);
    long left[2] = {0, 0};
    for (const Count& c : counts) { left[0] += c.left[0]; left[1] += c.left[1]; }
    std::printf("%s: %s (hue %.0f), %ld pixels of the model; left with everything set %ld (%.2f%%), with the materials %ld (%.2f%%)\n", name.c_str(), cosmetics::hex(to).c_str(), hue, model_px,
                left[0], model_px ? 100.0 * left[0] / model_px : 0.0, left[1], model_px ? 100.0 * left[1] / model_px : 0.0);
  }
  return bad ? 1 : 0;
}
