// The Cosmetics menu's preview, editor and keyboard (cosmetics_ui.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "cosmetics_ui.h"

#include "portrait_studio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "downloads.h"
#include "launcher.h"
#include "menu_sounds.h"

namespace launcher {

using cosmetics::Change;
using cosmetics::DatFile;
using cosmetics::Edit;
using cosmetics::Part;
using cosmetics::Rgb;
using cosmetics::Skin;
using cosmetics::Surface;
using cosmetics::Write;

namespace {
constexpr float kPi = 3.14159265f;
constexpr Color kWhite(255, 255, 255), kLabel(214, 214, 240), kValue(255, 214, 90), kBox(179, 179, 179), kInk(20, 12, 0);
constexpr uint32_t kAll = 0xFFFFFFFFu;
constexpr int kGameWatch = 3, kNana = 26;

// The editor's places on the picture: the list, the preview, the panel under them.
constexpr float kListX0 = 28, kListX1 = 256, kTop = 62, kBottom = 330;
constexpr float kViewX0 = 270, kViewX1 = 622;
constexpr float kPanelX0 = 18, kPanelX1 = 622, kPanelY0 = 346, kPanelY1 = 472;
constexpr int kRowsShown = 12;
constexpr float kRowH = 20.0f;
constexpr int kChipsAcross = 6, kChipRows = 4;   // the panel's colours, when there are many

// What a fighter can be seen doing: action states (the ones Slippi records), and the disc's own pose.
struct Motion { const char* name; int state; };
constexpr Motion kMotions[] = {{"None", -1}, {"Standing", 14}, {"Walking", 16}, {"Running", 21}, {"Crouching", 40}, {"Jumping", 25}, {"Jab", 44},
                               {"Forward smash", 60}, {"Up smash", 63}, {"Down smash", 64}, {"Neutral air", 65}, {"Forward air", 66}, {"Back air", 67},
                               {"Up air", 68}, {"Down air", 69}, {"Taunt", 264}};
constexpr int kMotionCount = (int)(sizeof kMotions / sizeof kMotions[0]);

// Each fighter's articles, by its internal kind and their place in its list (ftData +0x48), as its code registers them
// (effects_articles.cpp's kRegs; Fox's, Falco's and Peach's from their OnLoad).
struct ArticleName { int fighter, index; const char* name; };
constexpr ArticleName kArticles[] = {
    {0, 0, "Fireball"}, {0, 2, "Cape"}, {21, 1, "Pill"}, {21, 3, "Sheet"}, {17, 0, "Fireball"},
    {1, 0, "Laser"}, {1, 1, "Blaster"}, {1, 2, "Illusion"}, {22, 0, "Laser"}, {22, 1, "Blaster"}, {22, 2, "Phantasm"}, {22, 3, "Phantasm"},
    {1, 100, "Reflector"}, {1, 101, "Reflector's start"}, {1, 102, "Reflector's flash"},      // (100 and up: the effect file's, skin.h scan_effects)
    {1, 103, "Fire Fox charge"}, {1, 104, "Fire Fox flight"}, {1, 105, "Blaster's flash"},
    {22, 100, "Reflector"}, {22, 101, "Reflector's start"}, {22, 102, "Reflector's flash"},
    {22, 103, "Fire Bird charge"}, {22, 104, "Fire Bird flight"}, {22, 105, "Blaster's flash"},
    {6, 0, "Bomb"}, {6, 1, "Boomerang"}, {6, 2, "Hookshot"}, {6, 3, "Arrow"}, {6, 4, "Bow"},
    {20, 0, "Bomb"}, {20, 1, "Boomerang"}, {20, 2, "Hookshot"}, {20, 3, "Fire arrow"}, {20, 4, "Bow"}, {20, 5, "Milk"},
    {8, 0, "PK Fire"}, {8, 1, "PK Fire's pillar"}, {8, 2, "PK Flash"}, {8, 3, "PK Thunder"}, {8, 4, "PK Thunder's tail 1"}, {8, 5, "PK Thunder's tail 2"},
    {8, 6, "PK Thunder's tail 3"}, {8, 7, "PK Thunder's tail 4"}, {8, 8, "PK Flash's blast"}, {8, 9, "Bat"}, {8, 10, "Yo-yo"},
    {9, 0, "Peach Bomber"}, {9, 1, "Turnip"}, {9, 2, "Parasol"}, {9, 3, "Toad"}, {9, 4, "Toad's spores"},
    {12, 0, "Thunder"}, {12, 1, "Thunder Jolt"}, {12, 2, "Thunder Jolt in the air"}, {23, 0, "Thunder"}, {23, 1, "Thunder Jolt"}, {23, 2, "Thunder Jolt in the air"},
    {10, 0, "Ice Shot"}, {10, 1, "Blizzard"}, {10, 2, "String"}, {11, 0, "Ice Shot"}, {11, 1, "Blizzard"}, {11, 2, "String"},
    {13, 0, "Bomb"}, {13, 1, "Charge Shot"}, {13, 2, "Missile"}, {13, 3, "Grapple beam"},
    {7, 0, "Needle"}, {7, 1, "Held needles"}, {7, 2, "Vanish"}, {7, 3, "Chain"},
    {14, 0, "Egg"}, {14, 1, "Egg Lay"}, {14, 2, "Star"}, {19, 0, "Din's Fire"}, {19, 1, "Din's Fire's blast"},
    {16, 0, "Disable"}, {16, 1, "Shadow Ball"}, {5, 0, "Flame"},
    {4, 0, "Final Cutter"}, {4, 1, "Hammer"}, {4, 2, "Star"}, {4, 3, "Copy star"},
};

uint8_t channel(Rgb c, int k) { return k == 0 ? c.r : k == 1 ? c.g : c.b; }
Rgb with(Rgb c, int k, int v) { (k == 0 ? c.r : k == 1 ? c.g : c.b) = (uint8_t)std::clamp(v, 0, 255); return c; }
Color to_color(Rgb c, uint8_t a = 255) { return Color(c.r, c.g, c.b, a); }
float ease(float from, float to, float k) { return from + (to - from) * k; }

const char* const kKeys[] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789-.!"};
constexpr int kKeyRows = 5, kKeyCols = 13;
const char* const kKeyWords[] = {"Space", "Delete", "Done"};

// A colour in a word or two, for telling a picture's parts apart in the list.
std::string colour_word(Rgb c) {
  const float r = c.r, g = c.g, b = c.b, hi = std::max({r, g, b}), lo = std::min({r, g, b}), light = 0.299f * r + 0.587f * g + 0.114f * b, d = hi - lo;
  if (hi < 40) return "Black";
  if (d < 26 || d < hi * 0.14f) return light > 205 ? "White" : light > 135 ? "Light gray" : light > 60 ? "Gray" : "Black";
  float h = hi == r ? (g - b) / d : hi == g ? 2 + (b - r) / d : 4 + (r - g) / d;
  h = h < 0 ? h * 60 + 360 : h * 60;
  const bool dark = hi < 130, pale = d < hi * 0.45f && hi > 170;
  if (h < 14 || h >= 345) return pale ? "Pink" : dark ? "Dark red" : "Red";
  if (h >= 22 && h < 55 && d < hi * 0.6f && hi > 170 && !pale) return "Tan";
  if (h < 45) return pale ? "Cream" : hi < 185 ? "Brown" : "Orange";
  if (h < 68) return pale ? "Cream" : dark ? "Olive" : "Yellow";
  if (h < 165) return dark ? "Dark green" : pale ? "Light green" : "Green";
  if (h < 200) return dark ? "Teal" : "Light blue";
  if (h < 255) return pale ? "Light blue" : dark ? "Dark blue" : "Blue";
  if (h < 295) return dark ? "Dark purple" : pale ? "Lavender" : "Purple";
  return dark ? "Dark purple" : "Pink";
}

// Text cut to a width with "...".
std::string fit(const MenuPaint& p, std::string s, float px, float room) {
  if (p.width(s, px) <= room) return s;
  while (s.size() > 1 && p.width(s + "...", px) > room) s.pop_back();
  return s + "...";
}
}  // namespace

// ---------------------------------------------------------------- names and files
int CosmeticsUi::costumes(int character) {
  if (character == kGameWatch) return 4;
  int n = 0;
  while (FighterModel::costume_code(character, n)) ++n;
  return n;
}
std::string CosmeticsUi::costume_name(int character, int costume) {
  if (character == kGameWatch) { static const char* const k[] = {"Black", "Red", "Blue", "Green"}; return k[std::clamp(costume, 0, 3)]; }
  const char* code = FighterModel::costume_code(character, costume);
  if (!code) return "?";
  static constexpr struct { const char *code, *name; } k[] = {{"Nr", "Neutral"}, {"Re", "Red"}, {"Bu", "Blue"}, {"Gr", "Green"}, {"Ye", "Yellow"}, {"Bk", "Black"}, {"Wh", "White"},
                                                              {"Pi", "Pink"}, {"Aq", "Light blue"}, {"Or", "Orange"}, {"La", "Lavender"}, {"Gy", "Grey"}};
  for (const auto& e : k) if (!std::strcmp(e.code, code)) return e.name;
  return code;
}
std::string CosmeticsUi::costume_file(const FighterFiles& files, int character, int costume, std::vector<uint8_t>* out) {
  const char* code = FighterModel::file_code(character);
  const char* suffix = FighterModel::costume_code(character, character == kGameWatch ? 0 : costume);
  if (!code || !suffix || !files.disc_file) return {};
  std::vector<uint8_t> bytes;
  for (const char* ending : {".usd", ".dat"}) {   // the US language's first (lbFileGetFullName)
    const std::string name = std::string("Pl") + code + suffix + ending;
    bytes.clear();
    if (files.disc_file(name.c_str(), bytes) && !bytes.empty()) { if (out) *out = std::move(bytes); return name; }
  }
  return {};
}

// ---------------------------------------------------------------- the subject's models
void CosmeticsUi::close(Canvas& c) {
  shown_.reset();
  if (marked_) c.memory_release(mark_);
  marked_ = wanted_ = view_set_ = false;
  view_part_ = -1;
  found_.clear();
  places_.clear();
  place_mark_ = Texture();
  place_marked_.fill(-1);
  blinking_.fill(-1);
  flats_.clear();
  flats_tried_ = false;
}

void CosmeticsUi::load(Canvas& c, bool stage, int subject, int costume) {
  close(c);
  loaded_source_ = source_;
  mark_ = c.memory_mark();
  marked_ = true;
  shown_ = std::make_unique<Shown>();
  materials_tried_ = false;
  Shown& s = *shown_;
  s.stage = stage; s.subject = subject; s.costume = costume;
  std::vector<uint8_t> bytes;
  auto add = [&](Part&& p, HsdModel* model, std::unique_ptr<HsdModel> own, const Archive* a, int layer) {
    Model m;
    m.model = own ? own.get() : model;
    m.own = std::move(own);
    m.base = m.model ? m.model->base() : 0;
    m.archive = a;
    m.layer = layer;
    s.parts.push_back(std::move(p));
    s.models.push_back(std::move(m));
  };
  if (stage) {
    if (!s.ground.load(c, files_, subject)) return;
    const std::string file = s.ground.file();
    if (!files_.disc_file(file.c_str(), bytes) || !s.files[file].load(std::move(bytes))) return;
    s.bases[file] = s.ground.base();
    std::vector<Part> parts = cosmetics::scan_stage(s.files[file], file);
    for (int layer : {0, 1, 2, 3})
      for (size_t i = 0; i < s.ground.layer_count(); ++i) {
        const StageModel::Layer l = s.ground.layer(i);
        if (!l.own || !l.model || l.layer != layer) continue;
        for (Part& p : parts)
          if (p.index == (l.stars ? -1 : l.group) && !p.surfaces.empty()) { add(Part(p), l.model, nullptr, &s.ground.archive(), l.stars ? 2 : layer); p.surfaces.clear(); break; }
      }
    // What the stage's code reaches for beside its layers (skin.h): a model no layer has, drawn alone, and the
    // pictures no model wears. Then its other files (Pokemon Stadium's transformations), every model of theirs alone.
    const auto rest = [&](std::vector<Part>& from, const Archive& archive, uint32_t& base, const std::string& called, bool all) {
      int models = 0;
      for (Part& p : from) {
        if (p.surfaces.empty() || (!all && p.index > cosmetics::kStagePictures)) continue;
        if (!p.joint) {
          add(Part(p), nullptr, nullptr, &archive, 5);
          const bool on_fighters = p.index == cosmetics::kStageFighterLights;
          const std::string what = p.index == cosmetics::kStageFog ? "fog" : p.index == cosmetics::kStageLights ? "lights" : on_fighters ? "fighter lights" : "pictures";
          s.models.back().given = called.empty() ? (p.index == cosmetics::kStageFog ? "Fog" : p.index == cosmetics::kStageLights ? "Lights" : on_fighters ? "Lights on fighters" : "Other pictures") : called + " " + what;
          continue;
        }
        auto m = std::make_unique<HsdModel>();
        if (!m->load_at(c, archive, p.joint, base)) continue;
        base = m->base();
        m->reset_pose();
        m->compute();
        add(Part(p), nullptr, std::move(m), &archive, 4);
        s.models.back().given = (called.empty() ? "Other model" : called) + " " + std::to_string(++models);
      }
    };
    rest(parts, s.ground.archive(), s.bases[file], "", false);
    for (const cosmetics::StageFile& other : cosmetics::stage_more_files(file)) {
      std::vector<uint8_t> more;
      if (!files_.disc_file(other.file, more)) continue;
      std::vector<uint8_t> copy = more;
      if (!s.files[other.file].load(std::move(copy)) || !s.more[other.file].load(std::move(more))) continue;
      std::vector<Part> its = cosmetics::scan_stage(s.files[other.file], other.file);
      uint32_t base = 0;
      rest(its, s.more[other.file], base, other.name, true);
      s.bases[other.file] = base;
    }
    s.ground.update(0);
  } else {
    if (!s.fighter.load(c, files_, subject, costume)) return;
    const int kind = FighterModel::internal_kind(subject);
    if (kind != 24) {   // Mr. Game & Watch's materials all take his one colour
      const std::string file = costume_file(files_, subject, costume, &bytes);
      if (!file.empty() && s.files[file].load(std::move(bytes))) {
        s.bases[file] = s.fighter.model().base();
        for (Part& p : cosmetics::scan_costume(s.files[file], file)) {
          HsdModel* m = p.kind == Part::Headgear ? &s.fighter.worn() : &s.fighter.model();
          if (m->loaded()) add(std::move(p), m, nullptr, &s.fighter.costume_file(), 0);
        }
      }
    }
    const std::string own = std::string("Pl") + FighterModel::file_code(subject) + ".dat";
    bytes.clear();
    if (files_.disc_file(own.c_str(), bytes) && s.files[own].load(std::move(bytes))) {
      uint32_t& base = s.bases[own];
      base = s.fighter.data_base();
      for (Part& p : cosmetics::scan_fighter(s.files[own], own, kind, costume)) {
        if (p.kind == Part::Costume) { add(std::move(p), &s.fighter.model(), nullptr, &s.fighter.data(), 0); continue; }
        if (kind == 24) continue;   // his items take his colours too
        auto m = std::make_unique<HsdModel>();
        if (!m->load_at(c, s.fighter.data(), p.joint, base)) continue;
        base = m->base();
        add(std::move(p), nullptr, std::move(m), &s.fighter.data(), 0);
      }
    }
    // The effects that are the fighter's own to color (Fox's and Falco's Reflector): models of the effect file it shares
    // with others, which each skin keeps its own colors for.
    if (const char* shared = cosmetics::effect_file(subject)) {
      const std::string ef = shared;
      bytes.clear();
      if (files_.disc_file(ef.c_str(), bytes) && s.effects.load(bytes) && s.files[ef].load(std::move(bytes))) {
        uint32_t& base = s.bases[ef];
        base = 0;
        for (Part& p : cosmetics::scan_effects(s.files[ef], ef)) {
          auto m = std::make_unique<HsdModel>();
          if (!m->load_at(c, s.effects, p.joint, base)) continue;
          base = m->base();
          add(std::move(p), nullptr, std::move(m), &s.effects, 0);
        }
      }
    }
  }
  for (size_t i = 0; i < s.parts.size(); ++i) {
    s.models[i].file = &s.files[s.parts[i].file];
    s.seen.push_back(s.models[i].model ? s.models[i].model->mesh_visibility() : std::vector<bool>());
  }
  if (!stage) {   // where the fighter is, standing: its skeleton's reach, and a little for what is on it
    s.fighter.pose_action(14, 0);
    s.fighter.place_turned(0, 0, 0);
    float lo[3], hi[3];
    s.fighter.model().bounds(lo, hi);
    const float w = std::max(std::fabs(lo[0]), std::fabs(hi[0])), h = std::max(1.0f, hi[1] - std::min(0.0f, lo[1]));
    // Some are much rounder than their bones, or have a head far above the last of them (looked at, one by one).
    struct Round { int subject; float wider, higher; };
    static const Round kRound[] = {{1, 1.5f, 0.04f}, {4, 1.2f, 0}, {5, 1.4f, 0.08f}, {13, 1.25f, 0.08f}, {14, 1.8f, 0.28f}, {15, 1.2f, 0}, {24, 1.3f, 0.14f}, {FighterModel::kNana, 1.8f, 0.28f}};
    float wider = 1, higher = 0.06f;
    for (const Round& r : kRound) if (r.subject == subject) { wider = r.wider; higher += r.higher; }
    s.stand.centre[1] = (hi[1] + std::min(0.0f, lo[1])) * 0.5f + h * higher;
    s.stand.radius = std::max(h * 0.66f, w * 0.8f) * wider;
  }
  name_parts();
}

void CosmeticsUi::name_parts() {
  Shown& s = *shown_;
  // Fighters: each surface by the part of the body its joint is on (PlCo's common parts).
  // Left and right mostly share their pictures, so neither is named.
  static const char* const kPlaces[] = {"Head", "Chest", "Arms", "Hands", "Waist", "Hips", "Legs", "Feet", "Body"};
  auto region = [&](int joint) -> int {
    static constexpr struct { int part, place; } kRegions[] = {
        {35, 0}, {34, 0}, {17, 1}, {16, 4}, {4, 5}, {18, 2}, {22, 3}, {36, 2}, {40, 3}, {6, 6}, {9, 7}, {11, 6}, {14, 7}};   // as Fox's skeleton has them
    const auto& joints = s.fighter.model().joints();
    for (int j = joint; j > 0 && j < (int)joints.size(); j = joints[(size_t)j].parent)
      for (const auto& r : kRegions) if (s.fighter.common_bone(r.part) == j) return r.place;
    return 8;
  };
  std::map<int, int> layers;
  for (const Model& m : s.models) ++layers[m.layer];
  std::map<int, int> layer_n;
  s.names.clear();
  s.order.clear();
  for (size_t i = 0; i < s.parts.size(); ++i) {
    const Part& p = s.parts[i];
    Model& m = s.models[i];
    if (p.kind == Part::Costume) m.name = p.surfaces.empty() || p.surfaces[0].kind != Surface::Flat ? "Costume" : "Colors";
    else if (p.kind == Part::Headgear) m.name = "Headgear";
    else if (p.kind == Part::Article) {
      m.name = "Article " + std::to_string(p.index + 1);
      for (const ArticleName& a : kArticles) if (a.fighter == s.fighter.kind() && a.index == p.index) m.name = a.name;
    } else if (!m.given.empty()) m.name = m.given;
    else if (p.index < 0) m.name = "Stars";
    else {
      static const char* const kNames[] = {"Stage", "Scenery", "Background", "Front"};
      m.name = kNames[std::clamp(m.layer, 0, 3)];
      if (layers[m.layer] > 1) m.name += " " + std::to_string(++layer_n[m.layer]);
    }
    std::vector<std::string> names(p.surfaces.size());
    std::vector<int> order, hidden;
    auto in_sight = [&](const Surface& x) {
      for (int mesh : x.meshes) if (mesh < (int)s.seen[i].size() && s.seen[i][(size_t)mesh]) return true;
      return x.kind == Surface::Flat || s.seen[i].empty();
    };
    for (size_t k = 0; k < p.surfaces.size(); ++k) (in_sight(p.surfaces[k]) ? order : hidden).push_back((int)k);
    if (p.kind == Part::Costume)   // from the head down
      std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return region(p.surfaces[(size_t)a].joint) < region(p.surfaces[(size_t)b].joint); });
    std::map<std::string, int> many, now;
    for (int round = 0; round < 2; ++round)
      for (int k : order) {
        const Surface& x = p.surfaces[(size_t)k];
        std::string n = p.kind == Part::Costume && x.kind != Surface::Flat ? std::string(kPlaces[region(x.joint)]) : x.kind == Surface::Texture ? "Texture" : x.kind == Surface::Keys ? "Changing color" : "Plain color";
        if (x.kind == Surface::Flat) n = k == 0 ? "Body" : "Outline";
        else if (x.shine) n += " shine";
        else if (p.kind == Part::Costume && x.kind != Surface::Texture) n += " plain";
        if (!round) { ++many[n]; continue; }
        names[(size_t)k] = many[n] > 1 ? n + " " + std::to_string(++now[n]) : n;
      }
    int n = 0;
    for (int k : hidden) names[(size_t)k] = "Out of sight " + std::to_string(++n);   // far away, or worn at other times
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return p.surfaces[(size_t)a].shine < p.surfaces[(size_t)b].shine; });
    order.insert(order.end(), hidden.begin(), hidden.end());
    s.names.push_back(std::move(names));
    s.order.push_back(std::move(order));
  }
}

void CosmeticsUi::write(Canvas& c, const std::string& file, const std::vector<Write>& w) {
  Shown& s = *shown_;
  const uint32_t base = s.bases[file];
  // An animation's keys are read from the file as the launcher holds it, not from the memory the models draw from: a
  // color an animation moves through (Surface::Keys) is written there too, so the stage on show moves through the skin's.
  std::vector<const Archive*> held;
  for (size_t i = 0; i < s.parts.size(); ++i)
    if (s.parts[i].file == file && s.models[i].archive && std::find(held.begin(), held.end(), s.models[i].archive) == held.end()) held.push_back(s.models[i].archive);
  for (const Write& x : w) {
    if (x.bytes.size() <= 4)
      for (const Archive* a : held)
        if (const uint8_t* at = a->bytes(x.at, (uint32_t)x.bytes.size())) std::memcpy(const_cast<uint8_t*>(at), x.bytes.data(), x.bytes.size());
    if (base) c.rewrite(base + x.at, x.bytes.data(), x.bytes.size());
    if (x.bytes.size() == 8)   // a material's: the models keep their own copy
      for (size_t i = 0; i < s.parts.size(); ++i) if (s.parts[i].file == file && s.models[i].model) { s.models[i].model->set_material_colours(x.at, x.bytes.data()); s.models[i].model->set_tev_colours(x.at, x.bytes.data()); }
    if (x.bytes.size() == 3)   // a colour of a material that tints a surface (Surface::tints)
      for (size_t i = 0; i < s.parts.size(); ++i) if (s.parts[i].file == file && s.models[i].model) s.models[i].model->set_material_rgb(x.at, x.bytes.data());
  }
  if (s.stage && file == s.ground.file())                 // the stage's fog: the model keeps its own copy
    for (const Part& p : s.parts)
      if (p.file == file && p.index == cosmetics::kStageFog && !p.surfaces.empty())
        for (const Write& x : w) if (x.at == p.surfaces[0].at && x.bytes.size() >= 3) s.ground.set_fog_color(x.bytes.data());
  if (s.stage && file == s.ground.file())                 // and its lights
    for (const Part& p : s.parts)
      if (p.file == file && (p.index == cosmetics::kStageLights || p.index == cosmetics::kStageFighterLights))
        for (const Surface& l : p.surfaces)
          for (const Write& x : w) if (l.kind == Surface::Flat && x.at == l.at && x.bytes.size() == 4) s.ground.set_light_color(x.at - 0xC, x.bytes.data());
  for (const Part& p : s.parts)
    if (!s.stage && p.file == file && p.surfaces.size() == 2 && p.surfaces[0].kind == Surface::Flat) {   // Mr. Game & Watch's
      uint8_t rgba[2][4];
      for (int k = 0; k < 2; ++k) {
        const uint8_t* was = s.files[file].bytes(p.surfaces[(size_t)k].at, 4);
        std::memcpy(rgba[k], was, 4);
      }
      for (const Write& x : w) for (int k = 0; k < 2; ++k) if (x.at == p.surfaces[(size_t)k].at && x.bytes.size() == 4) std::memcpy(rgba[k], x.bytes.data(), 4);
      if (w.size() >= 2) s.fighter.set_flat_colours(rgba[0], rgba[1]);
    }
}

void CosmeticsUi::put_on(Canvas& c, const Skin* skin) {
  if (!shown_) return;
  Shown& s = *shown_;
  for (const auto& f : s.files) {
    std::vector<Part> parts;
    for (const Part& p : s.parts) if (p.file == f.first) parts.push_back(p);
    write(c, f.first, cosmetics::file_bytes(f.second, parts, skin));
  }
  s.key = skin ? cosmetics::to_json(*skin) : std::string();
}

void CosmeticsUi::put_surface(Canvas& c, int part, const Surface& x, const Skin& skin) {
  Shown& s = *shown_;
  const std::string& file = s.parts[(size_t)part].file;
  std::vector<Write> w;
  if (x.kind == Surface::Flat) { put_on(c, &skin_); return; }
  const Part& p = s.parts[(size_t)part];
  cosmetics::surface_bytes(s.files[file], x, cosmetics::edit_for(skin, p, x), w, cosmetics::places_for(skin, p, x));
  // A stage's plain colours that follow this picture (skin.h, followed): as the skin has them now.
  if (s.stage && x.kind == Surface::Texture)
    for (const Surface& o : p.surfaces) {
      if (o.kind != Surface::Vertex && o.kind != Surface::Material) continue;
      if (cosmetics::edit_for(skin, p, o)) continue;
      const std::vector<cosmetics::Change> follows = cosmetics::followed(s.files[file], skin, p, o);
      cosmetics::surface_bytes(s.files[file], o, follows.empty() ? nullptr : &follows, w);
    }
  write(c, file, w);
}

// ---------------------------------------------------------------- the view
CosmeticsUi::Box CosmeticsUi::box_of(int part, const std::vector<int>& meshes) const {
  const Shown& s = *shown_;
  const Model& m = s.models[(size_t)part];
  float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
  if (m.model && m.archive && m.corners.empty())   // each mesh's own box, found once
    for (int mesh = 0; mesh < m.model->mesh_count(); ++mesh) {
      std::array<float, 6> a = {1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f};
      if (m.model->mesh_bones(mesh).empty())
        for (int k = 0; k < m.model->mesh_parts(mesh); ++k)
          for (const auto& v : m.model->mesh_positions(*m.archive, mesh, k))
            for (size_t q = 0; q < 3; ++q) { a[q] = std::min(a[q], v[q]); a[q + 3] = std::max(a[q + 3], v[q]); }
      m.corners.push_back(a);
    }
  float from[3] = {1e30f, 1e30f, 1e30f}, to[3] = {-1e30f, -1e30f, -1e30f};   // a mesh that bends is where its bones are
  if (m.model)
    for (int mesh : meshes) {
      const int j = m.model->mesh_joint(mesh);
      if (j < 0 || mesh >= (int)m.corners.size()) continue;
      for (int bone : m.model->mesh_bones(mesh))
        for (int q = 0; q < 3; ++q) { const float v = m.model->joints()[(size_t)bone].world.m[q][3]; from[q] = std::min(from[q], v); to[q] = std::max(to[q], v); }
      const std::array<float, 6>& a = m.corners[(size_t)mesh];
      if (a[0] > a[3]) continue;
      for (int k = 0; k < 8; ++k) {
        const float v[3] = {a[k & 1 ? 3 : 0], a[k & 2 ? 4 : 1], a[k & 4 ? 5 : 2]};
        float at[3];
        m.model->joints()[(size_t)j].world.apply(v, at);
        for (int q = 0; q < 3; ++q) { lo[q] = std::min(lo[q], at[q]); hi[q] = std::max(hi[q], at[q]); }
      }
    }
  if (from[0] <= to[0])   // and a little more
    for (int q = 0; q < 3; ++q) {
      const float more = std::max({to[0] - from[0], to[1] - from[1], to[2] - from[2]}) * 0.15f;
      lo[q] = std::min(lo[q], from[q] - more); hi[q] = std::max(hi[q], to[q] + more);
    }
  Box b;
  if (lo[0] > hi[0]) return b;
  float r = 0;
  for (int q = 0; q < 3; ++q) { b.centre[q] = (lo[q] + hi[q]) * 0.5f; r += (hi[q] - lo[q]) * (hi[q] - lo[q]); }
  b.radius = std::max(0.2f, std::sqrt(r) * 0.5f);
  return b;
}

CosmeticsUi::Box CosmeticsUi::whole_box() const {
  const Shown& s = *shown_;
  Box b;
  if (s.stage) {
    const StageCamera& cam = s.ground.camera();
    b.centre[0] = cam.centre[0] + (cam.left + cam.right) * 0.5f;
    b.centre[1] = cam.centre[1] + (cam.top + cam.bottom) * 0.5f - 0.1f * (cam.top - cam.bottom);
    b.radius = std::max(40.0f, (cam.right - cam.left) * 0.5f);
    return b;
  }
  return s.stand;   // a motion's reach goes past it, but the view keeps still
}

void CosmeticsUi::turn(const Buttons& in, double dt, bool zoom) {
  const float k = (float)dt;
  const bool moved = std::fabs(in.stick_c[0]) > 0.15f || std::fabs(in.stick_c[1]) > 0.15f;
  if (moved) {
    yaw_ -= in.stick_c[0] * 3.2f * k;                          // the side facing the player follows the stick
    pitch_ = std::clamp(pitch_ + in.stick_c[1] * 2.2f * k, -1.5f, 1.5f);
    idle_ = 0;
  } else idle_ += k;
  if (zoom) {
    if (in.r && !(in.pad & 0x0020)) zoom_ = std::max(0.12f, zoom_ * 0.85f);       // the keyboard's: a step a press
    if (in.l && !(in.pad & 0x0040)) zoom_ = std::min(4.0f, zoom_ / 0.85f);
    if (in.pad & 0x0020) zoom_ = std::max(0.12f, zoom_ * std::exp(-1.6f * k));    // R: closer
    if (in.pad & 0x0040) zoom_ = std::min(4.0f, zoom_ * std::exp(1.6f * k));      // L: back
  }
  time_ += dt;
}

void CosmeticsUi::draw_subject(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1, int part, const Surface* pick, bool alone) {
  if (!shown_ || shown_->parts.empty()) return;
  Shown& s = *shown_;
  const bool article = part >= 0 && s.parts[(size_t)part].kind == Part::Article;
  Model* m = part >= 0 ? &s.models[(size_t)part] : nullptr;
  if (m && !m->model) m = nullptr;                          // a stage's pictures no model wears: the stage is all there is to show
  const bool apart = s.stage && m && m->own;                // a model the stage's layers don't have: it is drawn alone
  alone = alone || apart;
  // Pose.
  const float frame = (float)((time_ - anim_since_) * 60.0);
  if (s.stage) {
    s.ground.update((float)std::fmod(time_ * 60.0, 36000.0));
  } else {
    FighterModel& f = s.fighter;
    const Motion& motion = kMotions[std::clamp(anim_, 0, kMotionCount - 1)];
    const float frames = motion.state >= 0 ? f.action_frames(motion.state) : 0.0f;
    if (frames >= 1) f.pose_action(motion.state, std::fmod(frame, frames + (f.motion_loops(f.motion_of(motion.state)) ? 0.0f : 20.0f)) >= frames ? frames - 1 : std::fmod(frame, frames + (f.motion_loops(f.motion_of(motion.state)) ? 0.0f : 20.0f)));
    else f.pose_model();
    f.place_turned(0, 0, 0);
    if (article) { m->model->reset_pose(); m->model->compute(); }
  }
  // Where to look: the whole subject, the article, a stage's layer, or one picture's place on it.
  Box want = whole_box();
  if (article || (s.stage && alone && m)) {
    std::vector<int> all;
    for (int i = 0; i < m->model->mesh_count(); ++i) if (s.seen[(size_t)part][(size_t)i]) all.push_back(i);
    want = box_of(part, all);
  }
  // On its way there when that changes; then with it (Kongo Jungle's barrel flies about).
  const int looks = part < 0 || (!article && !(s.stage && alone)) ? -1 : part;
  if (looks != view_part_) { view_part_ = looks; view_since_ = time_; }
  const float k = view_set_ && time_ - view_since_ < 0.7 ? 1.0f - std::exp(-(float)std::clamp(time_ - last_time_, 0.0, 0.1) * 9.0f) : 1.0f;
  last_time_ = time_;
  for (int i = 0; i < 3; ++i) view_.centre[i] = ease(view_.centre[i], want.centre[i], k);
  view_.radius = ease(view_.radius, want.radius, k);
  view_set_ = true;

  // The page may be growing into place: 3D goes through its transform by hand.
  const Xform2D page = c.transform();
  float ax, ay, bx, by;
  page.apply(x0, y0, ax, ay);
  page.apply(x1, y1, bx, by);
  c.set_transform(Xform2D());
  c.set_clip(ax, ay, bx, by);
  c.clear_depth();
  View3D v;
  v.x = ax; v.y = ay; v.w = std::max(2.0f, bx - ax); v.h = std::max(2.0f, by - ay);
  v.aspect = v.w / v.h;
  v.fov_y = 30.0f;
  const float dist = view_.radius * zoom_ / std::tan(v.fov_y * 0.5f * kPi / 180.0f) / std::min(1.0f, v.aspect) * 1.05f;
  const float eye[3] = {view_.centre[0] + dist * std::sin(yaw_) * std::cos(pitch_), view_.centre[1] + dist * std::sin(pitch_), view_.centre[2] + dist * std::cos(yaw_) * std::cos(pitch_)};
  v.view = View3D::look_at(eye, view_.centre);
  const float deep = s.stage ? std::max(view_.radius * 4.0f, 6000.0f) : view_.radius * 6.0f;
  v.near_z = std::max(dist * 0.02f, 0.1f);
  v.far_z = dist + deep;
  if (s.stage) { v.lights = &s.ground.lights(); if (!alone) v.fog = s.ground.fog(); }

  // The one the cursor is on, over the rest in a slow pulse of light.
  auto light_up = [&](HsdModel& model) {
    if (!pick || level_ >= 2) return;
    const std::vector<bool> keep = model.mesh_visibility();
    std::vector<bool> only(keep.size(), false);
    for (int i : pick->meshes) if (i < (int)only.size()) only[(size_t)i] = true;
    model.set_mesh_visibility(only);
    const ColorOverlay3D was = model.color_overlay();
    ColorOverlay3D o;
    o.color = true;
    const uint8_t a = (uint8_t)(70 + 70 * std::sin(p.time * 5.0));
    const uint8_t rgba[4] = {255, 255, 255, a};
    std::memcpy(o.rgba, rgba, 4);
    model.set_color_overlay(&o);
    model.draw(c, v);
    model.set_color_overlay(&was);
    model.set_mesh_visibility(keep);
  };
  if (article) {
    m->model->draw(c, v);
    light_up(*m->model);
  } else if (s.stage) {
    if (alone && m) m->model->draw(c, v);
    else s.ground.draw(c, v);
    if (m) light_up(*m->model);
  } else {
    if (alone && pick && m && m->model && pick->kind != Surface::Flat) {
      const std::vector<bool> keep = m->model->mesh_visibility();
      std::vector<bool> only(keep.size(), false);
      for (int i : pick->meshes) if (i < (int)only.size()) only[(size_t)i] = true;
      m->model->set_mesh_visibility(only);
      m->model->draw(c, v);
      m->model->set_mesh_visibility(keep);
    } else s.fighter.draw(c, v);
    if (m && m->model && pick && pick->kind != Surface::Flat) light_up(*m->model);
  }
  c.clear_clip();
  c.set_transform(page);
}

void CosmeticsUi::set_source(const Skin* skin) {
  if (!disc_files_.disc_file) {   // once: every read of a file asks here first
    disc_files_ = files_;
    files_.disc_file = [this](const char* name, std::vector<uint8_t>& out) {
      if (!source_.empty()) {
        std::string stem = name;
        if (const size_t dot = stem.rfind('.'); dot != std::string::npos) stem.erase(dot);
        for (char& ch : stem) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
        if (stem == source_stem_ && cosmetics::downloads::read(source_, out)) return true;
      }
      return disc_files_.disc_file(name, out);
    };
  }
  source_.clear();
  source_stem_.clear();
  if (!skin || skin->stage || skin->source.sha256.empty()) return;
  source_ = skin->source.sha256;
  source_stem_ = cosmetics::costume_file(skin->subject, skin->costume);
  if (const size_t dot = source_stem_.rfind('.'); dot != std::string::npos) source_stem_.erase(dot);
  for (char& ch : source_stem_) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
}

void CosmeticsUi::want(bool stage, int subject, int costume, const Skin* skin) {
  set_source(skin);
  const std::string key = skin ? cosmetics::to_json(*skin) : std::string();
  if (!wanted_ || stage != want_stage_ || subject != want_subject_ || costume != want_costume_) want_since_ = time_;
  wanted_ = true;
  want_stage_ = stage; want_subject_ = subject; want_costume_ = costume;
  want_has_skin_ = skin != nullptr;
  if (key != want_key_ && skin) want_skin_ = *skin;
  want_key_ = key;
}

void CosmeticsUi::draw_window(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1) {
  if (!wanted_) return;
  const bool right = shown_ && shown_->stage == want_stage_ && shown_->subject == want_subject_ && shown_->costume == want_costume_ && loaded_source_ == source_;
  if (!right && (time_ - want_since_ > 0.2 || !shown_)) { load(c, want_stage_, want_subject_, want_costume_); wanted_ = true; anim_ = 1; anim_since_ = time_; }
  if (!shown_) return;
  if (anim_ != 1) { anim_ = 1; anim_since_ = time_; }   // back from the editor
  const bool now = shown_->stage == want_stage_ && shown_->subject == want_subject_ && shown_->costume == want_costume_;
  if (now && shown_->key != want_key_) put_on(c, want_has_skin_ ? &want_skin_ : nullptr);
  if (idle_ > 3.0f) yaw_ += 0.45f * (float)std::clamp(time_ - last_time_, 0.0, 0.1);   // left alone it turns, as a trophy does
  draw_subject(c, p, x0, y0, x1, y1, -1, nullptr, false);
}

// ---------------------------------------------------------------- the editor
void CosmeticsUi::edit(const Skin& skin, bool is_new) {
  set_source(&skin);
  skin_ = before_ = skin;
  new_ = is_new;
  touched_ = dirty_ = ask_ = alone_ = false;
  level_ = part_ = row_ = scroll_ = part_scroll_ = colour_ = channel_ = 0;
  anim_ = 1;
  anim_since_ = time_;
  yaw_ = 0.35f; pitch_ = 0.12f; zoom_ = 1.0f;
  message_.clear();
  found_.clear();
  flats_old_ = 2;
}

const Surface* CosmeticsUi::surface_row(int row) const {
  const Part* p = part();
  row -= mats();                                        // a costume's materials come first
  if (!p || row < 1 || row > (int)shown_->order[(size_t)part_].size()) return nullptr;
  return &p->surfaces[(size_t)shown_->order[(size_t)part_][(size_t)row - 1]];
}
const Surface* CosmeticsUi::surface() const { return level_ == 0 ? nullptr : surface_row(row_); }
int CosmeticsUi::rows() const {
  if (!shown_) return 0;
  if (level_ > 0 && flat()) return (int)flat()->map.parts.size();
  return level_ == 0 ? (int)(shown_->parts.size() + flats_.size()) : part() ? (int)part()->surfaces.size() + 1 + mats() : 0;
}
bool CosmeticsUi::can_animate() const { return shown_ && !shown_->stage && part() && part()->kind != Part::Article; }

Edit* CosmeticsUi::edit_of(int part, const Surface* s, bool make) {
  const Part& p = shown_->parts[(size_t)part];
  if (Edit* e = skin_.find(p.file, p.joint, !s, s ? s->at : 0)) return e;
  if (!make) return nullptr;
  Edit e;
  e.file = p.file; e.part = p.joint; e.whole = !s; e.at = s ? s->at : 0;
  if (!places(part, s)) e.colours = colours_now(part, s);   // by places: only the ones changed, the rest as the part's
  skin_.edits.push_back(std::move(e));
  return &skin_.edits.back();
}

std::vector<Change> CosmeticsUi::colours_now(int part, const Surface* s) {
  if (Edit* e = edit_of(part, s, false); e && !e->colours.empty()) return e->colours;
  const Part& p = shown_->parts[(size_t)part];
  std::vector<Rgb>& f = found_[{part, s ? s->at : kAll}];
  if (f.empty()) f = s ? cosmetics::colours_of(shown_->files[p.file], *s) : cosmetics::colours_of(shown_->files[p.file], p.surfaces);
  const Edit* all = s && !s->shine ? edit_of(part, nullptr, false) : nullptr;
  std::vector<Change> out;
  const cosmetics::Recolour rc(all ? all->colours : std::vector<Change>{});
  for (Rgb c : f) out.push_back({c, rc(c)});
  return out;
}

const cosmetics::PlaceMap* CosmeticsUi::places(int part, const Surface* s) {
  if (!shown_ || !s || s->kind != Surface::Texture) return nullptr;
  std::shared_ptr<const cosmetics::PlaceMap>& m = places_[{part, s->at}];
  if (!m) m = cosmetics::places_of(shown_->files[shown_->parts[(size_t)part].file], *s);
  return m->places.empty() ? nullptr : m.get();
}

std::vector<Change> CosmeticsUi::shades_now(int part, const Surface* s) {
  const cosmetics::PlaceMap* m = places(part, s);
  if (!m) return colours_now(part, s);
  const Part& p = shown_->parts[(size_t)part];
  const std::vector<Rgb> to = cosmetics::place_colours(*m, cosmetics::places_for(skin_, p, *s), cosmetics::edit_for(skin_, p, *s));
  std::vector<Change> out;
  for (size_t i = 0; i < to.size(); ++i) out.push_back({m->places[i].colour, to[i]});
  return out;
}

bool CosmeticsUi::fits() const { return cosmetics::to_json(skin_, true).size() <= cosmetics::kSkinBytesMax - 512; }

// A place's colour. As the whole part or its picture has it anyway: no colour of its own.
bool CosmeticsUi::set_place(const Surface* s, int index, Rgb to, bool back) {
  const cosmetics::PlaceMap& m = *places(part_, s);
  const Part& p = shown_->parts[(size_t)part_];
  const Rgb plain = cosmetics::place_colours(m, nullptr, cosmetics::edit_for(skin_, p, *s))[(size_t)index];
  if (back) to = plain;
  const bool had = edit_of(part_, s, false) != nullptr;
  if (to != plain && !had && skin_.edits.size() >= cosmetics::kEditsMax) return false;
  Edit* e = edit_of(part_, s, to != plain);
  if (!e) return false;
  auto it = std::find_if(e->places.begin(), e->places.end(), [&](const cosmetics::Place& q) { return m.at(q.picture, q.x, q.y) == index; });
  const size_t saved = e->places.size();
  if (it != e->places.end())                            // two pixels saved for what is one place now: one is kept
    e->places.erase(std::remove_if(it + 1, e->places.end(), [&](const cosmetics::Place& q) { return m.at(q.picture, q.x, q.y) == index; }), e->places.end());
  if (to == plain) {
    if (it == e->places.end()) return false;
    e->places.erase(it);
    if (e->places.empty() && e->colours.empty()) skin_.edits.erase(skin_.edits.begin() + (e - skin_.edits.data()));
  } else if (it != e->places.end()) {
    if (it->to == to && e->places.size() == saved) return false;
    it->to = to;
  } else {
    const cosmetics::PlaceMap::Spot& at = m.places[(size_t)index];
    if (e->places.size() >= cosmetics::kPlacesMax) return false;
    e->places.push_back({at.picture, at.x, at.y, to});
    if (!fits()) {
      e->places.pop_back();
      if (!had) skin_.edits.pop_back();
      return false;
    }
  }
  changed();
  return true;
}

// Its colour and another, in turn: both ways of the texture are made once, when the cursor comes to it.
void CosmeticsUi::blink(Canvas& c) {
  const Surface* s = level_ == 2 && !flat() ? surface() : nullptr;
  const cosmetics::PlaceMap* m = s ? places(part_, s) : nullptr;
  const std::array<int, 3> at = m && m->places.size() > 1 && colour_ < (int)m->places.size() ? std::array<int, 3>{{part_, (int)s->at, colour_}} : std::array<int, 3>{{-1, -1, -1}};
  const std::string& file = shown_->parts[(size_t)std::min(part_, (int)shown_->parts.size() - 1)].file;
  if (at != blinking_) {
    if (blinking_[0] >= 0 && blink_now_) write(c, shown_->parts[(size_t)blinking_[0]].file, blink_[0]);
    blinking_ = at;
    blink_now_ = 0;
    blink_since_ = time_;
    if (at[0] < 0) return;
    const Part& p = shown_->parts[(size_t)part_];
    const std::vector<Change>* colours = cosmetics::edit_for(skin_, p, *s);
    const std::vector<cosmetics::Place>* own = cosmetics::places_for(skin_, p, *s);
    std::vector<cosmetics::Place> lit = own ? *own : std::vector<cosmetics::Place>{};
    lit.erase(std::remove_if(lit.begin(), lit.end(), [&](const cosmetics::Place& q) { return m->at(q.picture, q.x, q.y) == colour_; }), lit.end());
    const Rgb now = shades_now(part_, s)[(size_t)colour_].to;
    const bool light = 0.299f * now.r + 0.587f * now.g + 0.114f * now.b > 140;
    const auto toward = [&](uint8_t v) { return (uint8_t)(light ? v * 0.4f : v + (255 - v) * 0.6f); };
    const cosmetics::PlaceMap::Spot& spot = m->places[(size_t)colour_];
    lit.push_back({spot.picture, spot.x, spot.y, {toward(now.r), toward(now.g), toward(now.b)}});
    for (std::vector<Write>& w : blink_) w.clear();
    cosmetics::surface_bytes(shown_->files[file], *s, colours, blink_[0], own);
    cosmetics::surface_bytes(shown_->files[file], *s, colours, blink_[1], &lit);
    return;
  }
  if (at[0] < 0) return;
  const int now = (int)((time_ - blink_since_) / 0.35) & 1;
  if (now != blink_now_) { blink_now_ = now; write(c, file, blink_[now]); }
}

bool CosmeticsUi::set_colour(int index, Rgb to) {
  if (const cosmetics::Material* mt = material()) return set_tone(*mt, index, to);
  const Surface* s = surface();
  if (const cosmetics::PlaceMap* m = places(part_, s)) return index >= 0 && index < (int)m->places.size() && set_place(s, index, to);
  return set_plain(s, index, to);
}

bool CosmeticsUi::set_plain(const Surface* s, int index, Rgb to) {
  const std::vector<Change> now = colours_now(part_, s);
  if (index < 0 || index >= (int)now.size() || now[(size_t)index].to == to) return false;
  if (skin_.edits.size() >= cosmetics::kEditsMax && !edit_of(part_, s, false)) return false;
  edit_of(part_, s, true)->colours[(size_t)index].to = to;
  if (!fits()) { edit_of(part_, s, true)->colours[(size_t)index].to = now[(size_t)index].to; return false; }
  changed();
  return true;
}

// ---------------------------------------------------------------- a costume's materials
// The fighter's other vanilla costumes are read here; splitting every texture and comparing them is the thread's.
void CosmeticsUi::start_materials() {
  materials_tried_ = true;
  Shown& s = *shown_;
  if (s.stage || s.subject == kGameWatch || s.parts.empty() || s.parts[0].kind != Part::Costume || s.parts[0].surfaces.empty()) return;
  auto job = std::make_shared<MaterialsJob>();
  const int n = cosmetics::costumes_of(s.subject);
  if (s.costume < 0 || s.costume >= n) return;
  job->files.resize((size_t)n); job->names.resize((size_t)n);
  job->subject = s.subject; job->costume = s.costume;
  for (int k = 0; k < n; ++k) {
    if (k == s.costume) { job->files[(size_t)k] = s.files[s.parts[0].file]; job->names[(size_t)k] = s.parts[0].file; continue; }
    std::vector<uint8_t> bytes;
    const std::string file = costume_file(files_, s.subject, k, &bytes);
    if (!file.empty() && job->files[(size_t)k].load(std::move(bytes))) job->names[(size_t)k] = file;
  }
  if (materials_job_.valid()) materials_job_.wait();
  materials_for_[0] = s.subject; materials_for_[1] = s.costume;
  materials_job_ = std::async(std::launch::async, [job] {
    std::vector<std::vector<Part>> parts(job->files.size());
    std::vector<cosmetics::CostumeFile> list(job->files.size());
    for (size_t k = 0; k < job->files.size(); ++k) {
      if (job->names[k].empty()) continue;
      parts[k] = cosmetics::scan_costume(job->files[k], job->names[k]);
      if (!parts[k].empty() && parts[k][0].kind == Part::Costume) list[k] = {&job->files[k], &parts[k][0]};
    }
    return cosmetics::materials_of(job->subject, job->costume, list);
  });
}

void CosmeticsUi::take_materials() {
  if (!materials_job_.valid() || materials_job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  cosmetics::Materials m = materials_job_.get();
  if (!shown_ || shown_->stage || shown_->subject != materials_for_[0] || shown_->costume != materials_for_[1] || shown_->parts.empty()) return;
  Shown& s = *shown_;
  if (m.names.size() != s.parts[0].surfaces.size() || m.list.empty()) return;
  // Its textures by what they are, numbered where a thing has several ("Hat 1", "Hat 2"); the ones out of sight keep saying so.
  std::map<std::string, int> many, now;
  for (int round = 0; round < 2; ++round)
    for (int k : s.order[0]) {
      const Surface& x = s.parts[0].surfaces[(size_t)k];
      if (m.names[(size_t)k].empty() || x.shine || s.names[0][(size_t)k].rfind("Out of sight", 0) == 0) continue;
      if (!round) { ++many[m.names[(size_t)k]]; continue; }
      s.names[0][(size_t)k] = many[m.names[(size_t)k]] > 1 ? m.names[(size_t)k] + " " + std::to_string(++now[m.names[(size_t)k]]) : m.names[(size_t)k];
    }
  s.materials = std::move(m);
  s.materials_part = 0;
  flats_old_ = 2;                                          // the stock icon follows the materials
  if (level_ > 0 && part_ == 0 && row_ >= 1) {              // the cursor stays on its row
    row_ += (int)s.materials.list.size();
    if (row_ >= scroll_ + kRowsShown) scroll_ = row_ - kRowsShown + 1;
  }
}

// A material's tones as they are now: each by its largest unit.
std::vector<Change> CosmeticsUi::tones_now(const cosmetics::Material& mt) {
  std::vector<Change> out;
  const Part& p = shown_->parts[(size_t)part_];
  for (const cosmetics::Material::Tone& t : mt.tones) {
    Rgb to = t.colour;
    if (!t.units.empty() && t.units[0].surface < (int)p.surfaces.size()) {
      const cosmetics::Material::Unit& u = t.units[0];
      const Surface* s = &p.surfaces[(size_t)u.surface];
      const std::vector<Change> now = u.place >= 0 ? shades_now(part_, s) : colours_now(part_, s);
      const int k = u.place >= 0 ? u.place : u.colour;
      if (k >= 0 && k < (int)now.size()) to = now[(size_t)k].to;
    }
    out.push_back({t.colour, to});
  }
  return out;
}

std::vector<Change> CosmeticsUi::row_colours() {
  if (const cosmetics::Material* mt = material()) return tones_now(*mt);
  return shades_now(part_, surface());
}

// A tone's color: every place it is on takes its own shade of it. back: each as it is without a color of its own.
bool CosmeticsUi::set_tone(const cosmetics::Material& mt, int index, Rgb to, bool back) {
  if (index < 0 || index >= (int)mt.tones.size()) return false;
  const cosmetics::Material::Tone& t = mt.tones[(size_t)index];
  const Part& p = shown_->parts[(size_t)part_];
  bool any = false;
  for (const cosmetics::Material::Unit& u : t.units) {
    if (u.surface >= (int)p.surfaces.size()) continue;
    const Surface* s = &p.surfaces[(size_t)u.surface];
    const Rgb c = cosmetics::unit_colour(t, u, to);
    if (u.place >= 0) {
      const cosmetics::PlaceMap* m = places(part_, s);
      if (m && u.place < (int)m->places.size()) any |= set_place(s, u.place, c, back);
    } else if (back) {
      const std::vector<Change> now = colours_now(part_, s);
      if (u.colour < (int)now.size() && edit_of(part_, s, false)) any |= set_plain(s, u.colour, now[(size_t)u.colour].from);
    } else any |= set_plain(s, u.colour, c);
  }
  return any;
}

const Surface* CosmeticsUi::picked() {
  const cosmetics::Material* mt = material();
  if (!mt) return surface();
  const Part& p = shown_->parts[(size_t)part_];
  picked_ = Surface();
  for (size_t i = 0; i < mt->tones.size(); ++i) {
    if (level_ >= 2 && (int)i != colour_ && colour_ < (int)mt->tones.size()) continue;   // one of its colors: only what that one is on
    for (const cosmetics::Material::Unit& u : mt->tones[i].units)
      if (u.surface < (int)p.surfaces.size()) for (int mesh : p.surfaces[(size_t)u.surface].meshes) if (std::find(picked_.meshes.begin(), picked_.meshes.end(), mesh) == picked_.meshes.end()) picked_.meshes.push_back(mesh);
  }
  return &picked_;
}

// The row's own colours forgotten: a picture's go back to the whole part's, the whole part's to the disc's.
bool CosmeticsUi::reset_row() {
  if (const cosmetics::Material* mt = material()) {
    bool any = false;
    for (int i = 0; i < (int)mt->tones.size(); ++i) any |= set_tone(*mt, i, mt->tones[(size_t)i].colour, true);
    return any;
  }
  Edit* e = edit_of(part_, surface(), false);
  if (!e) return false;
  skin_.edits.erase(skin_.edits.begin() + (e - skin_.edits.data()));
  changed();
  return true;
}

CosmeticsUi::Done CosmeticsUi::update(const Buttons& in, double dt, const std::function<void(int)>& sound) {
  if (ask_) {
    time_ += dt;
    if (in.left || in.right || in.up || in.down) { ask_yes_ = !ask_yes_; sound(kSoundMove); }
    if (in.b) { ask_ = false; sound(kSoundBack); }
    else if (in.a) { sound(ask_yes_ ? kSoundSelect : kSoundBack); ask_ = false; return ask_yes_ ? Done::Saved : Done::Dropped; }
    return Done::No;
  }
  turn(in, dt, level_ < 3);   // (on a color's red, green and blue, L and R move the value fast: they don't zoom there too)
  if (!shown_ || shown_->parts.empty()) {   // not drawn yet, or a file it couldn't read
    if (in.b) { sound(kSoundBack); return Done::Dropped; }
    return Done::No;
  }
  if (in.start) { sound(kSoundSelect); return Done::Saved; }
  if (in.x && !flat()) { alone_ = !alone_; sound(kSoundMove); }
  if (in.y && can_animate()) { anim_ = (anim_ + 1) % kMotionCount; anim_since_ = time_; sound(kSoundMove); }
  auto step = [&](int& v, int n, int& scroll) {
    if (n < 1 || !(in.up || in.down)) return;
    v = (v + (in.down ? 1 : n - 1)) % n;
    if (v < scroll) scroll = v;
    if (v >= scroll + kRowsShown) scroll = v - kRowsShown + 1;
    sound(kSoundMove);
  };
  auto leave = [&] {
    if (!touched_) { sound(kSoundBack); return Done::Dropped; }
    ask_ = ask_yes_ = true;
    sound(kSoundSelect);
    return Done::No;
  };
  const bool one_part = this->one_part();
  if (level_ > 1 && flat()) { update_flat(in, sound); return Done::No; }
  switch (level_) {
    case 0:
      if (one_part) { level_ = 1; part_ = 0; break; }
      step(part_, rows(), part_scroll_);
      if (in.a && flat() && flat()->posed) sound(kSoundError);   // posed from the model: it has no parts of its own
      else if (in.a) { level_ = 1; row_ = scroll_ = 0; if (flat()) colour_ = flat_choice(); sound(kSoundSelect); }
      else if (in.b) return leave();
      break;
    case 1:
      step(row_, rows(), scroll_);
      if (flat()) { update_flat(in, sound); break; }
      if (in.z) sound(reset_row() ? kSoundSelect : kSoundError);
      if (in.a) {
        if (row_colours().empty()) sound(kSoundError);
        else { level_ = 2; colour_ = 0; sound(kSoundSelect); }
      } else if (in.b) {
        if (one_part) return leave();
        level_ = 0;
        sound(kSoundBack);
      }
      break;
    case 2: {
      const std::vector<Change> now = row_colours();
      const int n = (int)now.size();
      colour_ = std::clamp(colour_, 0, std::max(0, n - 1));
      int to = colour_;
      if (in.left) to = (colour_ + n - 1) % n;
      if (in.right) to = (colour_ + 1) % n;
      if ((in.up || in.down) && n > 3 && n <= 6) to = colour_ < 3 ? std::min(n - 1, colour_ + 3) : colour_ - 3;   // two rows of three
      else if (in.up && n > 6 && colour_ >= kChipsAcross) to = colour_ - kChipsAcross;
      else if (in.down && n > 6 && colour_ / kChipsAcross < (n - 1) / kChipsAcross) to = std::min(n - 1, colour_ + kChipsAcross);
      if (to != colour_) { colour_ = to; sound(kSoundMove); }
      if (in.z) sound(set_colour(colour_, now[(size_t)colour_].from) ? kSoundSelect : kSoundError);
      if (in.a) { level_ = 3; channel_ = 0; sound(kSoundSelect); }
      else if (in.b) { level_ = 1; sound(kSoundBack); }
      break;
    }
    default: {
      const std::vector<Change> now = row_colours();
      if (colour_ >= (int)now.size()) { level_ = 1; break; }
      if (in.up) { channel_ = (channel_ + 2) % 3; sound(kSoundMove); }
      if (in.down) { channel_ = (channel_ + 1) % 3; sound(kSoundMove); }
      if (in.left || in.right) {   // held, it goes faster and faster
        run_ = time_ - run_time_ < 0.12 ? run_ + 1 : 0;
        run_time_ = time_;
        const int by = run_ < 6 ? 1 : run_ < 16 ? 4 : 10;
        const Rgb c = now[(size_t)colour_].to;
        if (set_colour(colour_, with(c, channel_, channel(c, channel_) + (in.right ? by : -by)))) { if (run_ % 3 == 0) sound(kSoundMove); }
        else if (!run_) sound(kSoundError);
      }
      if (in.z) sound(set_colour(colour_, now[(size_t)colour_].from) ? kSoundSelect : kSoundError);
      if (in.a || in.b) { level_ = 2; sound(in.a ? kSoundSelect : kSoundBack); }
      break;
    }
  }
  return Done::No;
}

void CosmeticsUi::draw_rows(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1) {
  paint::frame_box(c, x0, y0, x1, y1, 14.0f, 5.0f, paint::frame_colour(p.light), Color(6, 4, 20, 184));
  if (!shown_) return;
  const int n = rows(), top = level_ == 0 ? part_scroll_ : scroll_, at = level_ == 0 ? part_ : row_;
  const float first = y0 + (y1 - y0 - kRowH * kRowsShown) * 0.5f;
  bool busy = false;
  for (int i = 0; i < kRowsShown && top + i < n; ++i) {
    const int row = top + i;
    const bool sel = row == at, dim = level_ >= 2 && !sel;
    const float y = first + kRowH * (float)i, cy = y + kRowH * 0.5f;
    float right = x1 - 16;
    if (sel) right = paint::gold_plate(c, x0 + 9, x1 - 11, y + 1, kRowH - 2, (float)p.time, p.flash);
    const int owner = level_ == 0 ? row : part_, parts = (int)shown_->parts.size();
    if (owner >= parts) {   // the stock icon and the portrait, or one's parts
      const Flat& f = flats_[(size_t)(owner - parts)];
      bool own = false;
      for (size_t k = 0; k < f.looks.size(); ++k) own |= (level_ == 0 || (int)k == row) && f.looks[k].from >= cosmetics::PartLook::Picked;
      const int chips = level_ == 0 ? std::min((int)f.looks.size(), 4) : 1;
      for (int k = chips - 1; k >= 0; --k) {
        right -= 11;
        c.rect(right - 1, cy - 5.5f, right + 9, cy + 5.5f, Color(0, 0, 0, 200));
        c.rect(right, cy - 4.5f, right + 8, cy + 4.5f, to_color(f.looks[(size_t)(level_ == 0 ? k : row)].to, dim ? 120 : 255));
      }
      right -= 6;
      if (own) { right -= 8; c.rect(right, cy - 2.5f, right + 5, cy + 2.5f, sel ? Color(120, 50, 0) : kValue); right -= 4; }
      p.text(c, x0 + 24, cy - 7, 14, sel ? kInk : dim ? kLabel.alpha(0.45f) : kLabel,
             fit(p, level_ == 0 ? (f.which == cosmetics::Which::Stock ? "Stock icon" : "Portrait") : f.names[(size_t)row], 14, right - x0 - 26), 0.15f, !sel);
      continue;
    }
    const cosmetics::Material* mt = level_ == 0 ? nullptr : material_row(row);
    const Surface* s = level_ == 0 ? nullptr : surface_row(row);
    const std::string label = level_ == 0 ? shown_->models[(size_t)row].name : mt ? mt->name : !s ? std::string("All of it") : shown_->names[(size_t)part_][(size_t)shown_->order[(size_t)part_][(size_t)(row - 1 - mats())]];
    if (mt && row == mats() && i + 1 < kRowsShown && row + 1 < n) c.rect(x0 + 22, y + kRowH - 0.5f, x1 - 22, y + kRowH + 0.5f, Color(255, 255, 255, 46));   // under the last material: its textures follow
    // Its colours as they are now, and a mark when the skin changes them.
    const Edit* own = level_ > 0 && !mt ? edit_of(part_, s, false) : nullptr;
    bool split = s && places_.count({owner, s->at});     // a texture's are its places': one more of the list's a frame
    if (s && !split && s->kind == Surface::Texture && !busy) split = busy = true;
    const std::vector<Change> colours = mt ? tones_now(*mt) : split ? shades_now(owner, s) : colours_now(owner, s);
    bool edited = false;
    if (level_ == 0) { for (const Edit& e : skin_.edits) for (const Surface& x : shown_->parts[(size_t)row].surfaces) edited |= e.file == shown_->parts[(size_t)row].file && e.changes() && (e.whole ? e.part == shown_->parts[(size_t)row].joint : e.at == x.at); }
    else if (mt) { for (const Change& x : colours) edited |= x.from != x.to; }
    else edited = own && own->changes();
    const int chips = std::min((int)colours.size(), 4);
    for (int k = chips - 1; k >= 0; --k) {
      right -= 11;
      c.rect(right - 1, cy - 5.5f, right + 9, cy + 5.5f, Color(0, 0, 0, 200));
      c.rect(right, cy - 4.5f, right + 8, cy + 4.5f, to_color(colours[(size_t)k].to, dim ? 120 : 255));
    }
    right -= 6;
    if (edited) { right -= 8; c.rect(right, cy - 2.5f, right + 5, cy + 2.5f, sel ? Color(120, 50, 0) : kValue); right -= 4; }
    const float px = 14.0f;
    const float in = s && mats() ? 12.0f : 0.0f;         // a texture, under the materials
    p.text(c, x0 + 24 + in, cy - px * 0.5f, px, sel ? kInk : dim ? kLabel.alpha(0.45f) : kLabel, fit(p, label, px, right - x0 - 26 - in), 0.15f, !sel);
  }
  if (n > kRowsShown) {
    const float len = kRowH * kRowsShown, bx = x1 - 7;
    c.rect(bx, first, bx + 3, first + len, Color(255, 255, 255, 30));
    c.rect(bx, first + len * (float)top / (float)n, bx + 3, first + len * (float)(top + kRowsShown) / (float)n, kValue);
  }
}

namespace {
// A picture for the canvas; an icon's pixels are kept square, as many times larger as it is shown.
cosmetics::Bitmap enlarge(const cosmetics::Bitmap& b, int k) {
  if (k == 1) return b;
  cosmetics::Bitmap o;
  o.width = b.width * k; o.height = b.height * k;
  o.rgba.resize((size_t)(o.width * o.height * 4));
  for (int y = 0; y < o.height; ++y) for (int x = 0; x < o.width; ++x) std::memcpy(&o.rgba[(size_t)(y * o.width + x) * 4], &b.rgba[(size_t)(y / k * b.width + x / k) * 4], 4);
  return o;
}
void put_picture(Canvas& c, Texture& t, const cosmetics::Bitmap& b) {
  const cosmetics::Bitmap big = enlarge(b, b.width < 64 ? 8 : 1);
  const std::vector<uint8_t> texels = cosmetics::direct_texels(big);
  if (t) c.rewrite(t.addr, texels.data(), texels.size());
  else t = c.upload(texels.data(), texels.size(), big.width, big.height, (uint8_t)cosmetics::kDirectFormat);
}
}  // namespace

// The flat picture of what the cursor is on (its animation's pictures in turn), or a part's pictures together.
void CosmeticsUi::draw_picture(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1) {
  c.rect(x0 - 2, y0 - 2, x1 + 2, y1 + 2, Color(0, 0, 0, 220));
  for (int i = 0; i < 8; ++i)
    for (int k = 0; k < 8; ++k) {   // a chequered ground, for what is clear in it
      const float w = (x1 - x0) / 8, h = (y1 - y0) / 8;
      c.rect(x0 + w * (float)i, y0 + h * (float)k, x0 + w * (float)(i + 1), y0 + h * (float)(k + 1), (i + k) & 1 ? Color(58, 58, 74) : Color(40, 40, 54));
    }
  if (const Flat* f = flat()) {   // as it is on the disc
    const float k = std::min((x1 - x0) / (float)f->map.bitmap.width, (y1 - y0) / (float)f->map.bitmap.height), w = (float)f->map.bitmap.width * k * 0.5f, h = (float)f->map.bitmap.height * k * 0.5f;
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    if (f->was) c.image(f->was, cx - w, cy - h, cx + w, cy + h, 0, 0, 1, 1);
    return;
  }
  if (!shown_ || !part()) return;
  const uint32_t base = shown_->bases[part()->file];
  auto one = [&](const Surface& s, float a0, float b0, float a1, float b1, int mark) {   // mark: the place lit up, -1 none
    const std::vector<Change> now = s.kind == Surface::Texture ? std::vector<Change>{} : colours_now(part_, &s);
    const Color tint = now.empty() ? Color() : to_color(now[0].to);
    if (s.pictures.empty() || !base) { c.rect(a0, b0, a1, b1, tint); return; }
    size_t shot = (size_t)(p.time / 0.8) % s.pictures.size();
    const cosmetics::PlaceMap* m = mark >= 0 ? places(part_, &s) : nullptr;
    if (m && mark < (int)m->places.size()) shot = (size_t)m->places[(size_t)mark].picture;   // the one the place is in
    const cosmetics::Picture& pic = s.pictures[shot];
    Texture t;
    t.addr = base + pic.at; t.width = (uint16_t)pic.width; t.height = (uint16_t)pic.height; t.format = (uint8_t)pic.format;
    if (!s.palettes.empty()) { const cosmetics::Palette& pal = s.palettes[s.palettes.size() == s.pictures.size() ? shot : 0]; t.tlut_addr = base + pal.at; t.tlut_entries = (uint16_t)pal.entries; t.tlut_format = (uint8_t)pal.format; }
    const float k = std::min((a1 - a0) / (float)pic.width, (b1 - b0) / (float)pic.height), w = (float)pic.width * k * 0.5f, h = (float)pic.height * k * 0.5f, cx = (a0 + a1) * 0.5f, cy = (b0 + b1) * 0.5f;
    c.image(t, cx - w, cy - h, cx + w, cy + h, 0, 0, 1, 1, tint, Blend::Modulate);
    if (level_ != 2 || !m || m->places.size() < 2 || mark >= (int)m->places.size()) return;
    const std::array<int, 4> what{{part_, (int)s.at, (int)shot, mark}};   // the place, in a slow pulse of light
    if (place_marked_ != what) {
      cosmetics::Bitmap b;
      b.width = b.height = 128;
      b.rgba.assign(128 * 128 * 4, 255);
      for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) b.rgba[(size_t)(y * 128 + x) * 4 + 3] = m->at((int)shot, x * (int)pic.width / 128, y * (int)pic.height / 128) == mark ? 255 : 0;
      put_picture(c, place_mark_, b);
      place_marked_ = what;
    }
    c.image(place_mark_, cx - w, cy - h, cx + w, cy + h, 0, 0, 1, 1, Color(255, 255, 255, (uint8_t)(100 + 100 * std::sin(p.time * 5.0))));
  };
  if (const Surface* s = surface()) { one(*s, x0, y0, x1, y1, level_ >= 2 ? colour_ : -1); return; }
  const Part& all = *part();
  std::vector<const Surface*> list;
  if (const cosmetics::Material* mt = material()) {   // a material: the textures it is on; one of its colors: the largest, that place lit
    if (level_ >= 2 && colour_ < (int)mt->tones.size()) {
      for (const cosmetics::Material::Unit& u : mt->tones[(size_t)colour_].units)
        if (u.surface < (int)all.surfaces.size() && !all.surfaces[(size_t)u.surface].pictures.empty()) { one(all.surfaces[(size_t)u.surface], x0, y0, x1, y1, u.place); return; }
    }
    for (const cosmetics::Material::Tone& t : mt->tones)
      for (const cosmetics::Material::Unit& u : t.units) {
        if (u.surface >= (int)all.surfaces.size()) continue;
        const Surface* x = &all.surfaces[(size_t)u.surface];
        if (list.size() < 9 && std::find(list.begin(), list.end(), x) == list.end()) list.push_back(x);
      }
  } else
  for (int k : shown_->order[(size_t)part_]) if (!all.surfaces[(size_t)k].shine && list.size() < 9) list.push_back(&all.surfaces[(size_t)k]);
  const int side = list.size() > 4 ? 3 : list.size() > 1 ? 2 : 1;
  const float w = (x1 - x0) / (float)side, h = (y1 - y0) / (float)side;
  for (size_t i = 0; i < list.size(); ++i) {
    const float a = x0 + w * (float)((int)i % side), b = y0 + h * (float)((int)i / side);
    one(*list[i], a + 1, b + 1, a + w - 1, b + h - 1, -1);
  }
}

void CosmeticsUi::draw_colours(Canvas& c, const MenuPaint& p) {
  const std::vector<Change> now = shown_ && part() ? row_colours() : std::vector<Change>{};
  // The colours it is made of (a texture's: its places'), three to a row, or many and smaller: the disc's own in the corner
  // once it is another.
  const float gx = 142, gy = kPanelY0 + 14, cw = 40, ch = 36;
  if (now.size() > 6)
    for (int i = 0; i < (int)now.size(); ++i) {
      const float x = gx + 22.0f * (float)(i % kChipsAcross), y = kPanelY0 + 13 + 25.0f * (float)(i / kChipsAcross);
      if (level_ >= 2 && i == colour_) paint::round_box(c, x - 3, y - 3, x + 21, y + 24, 4, Color(255, 226, 122), Color(224, 164, 0));
      c.rect(x - 1, y - 1, x + 19, y + 22, Color(0, 0, 0));
      c.rect(x, y, x + 18, y + 21, to_color(now[(size_t)i].to, level_ >= 2 ? 255 : 210));
      if (now[(size_t)i].from != now[(size_t)i].to) { c.rect(x + 9, y + 12, x + 18, y + 21, Color(0, 0, 0)); c.rect(x + 10, y + 13, x + 18, y + 21, to_color(now[(size_t)i].from)); }
    }
  else for (int i = 0; i < (int)now.size(); ++i) {
    const float x = gx + (cw + 6) * (float)(i % 3), y = gy + (ch + 6) * (float)(i / 3);
    const bool sel = level_ >= 2 && i == colour_;
    if (sel) paint::round_box(c, x - 4, y - 4, x + cw + 4, y + ch + 4, 6, Color(255, 226, 122), Color(224, 164, 0));
    c.rect(x - 1, y - 1, x + cw + 1, y + ch + 1, Color(0, 0, 0));
    c.rect(x, y, x + cw, y + ch, to_color(now[(size_t)i].to, level_ >= 2 ? 255 : 210));
    if (now[(size_t)i].from != now[(size_t)i].to) {
      c.rect(x + cw - 14, y + ch - 14, x + cw, y + ch, Color(0, 0, 0));
      c.rect(x + cw - 13, y + ch - 13, x + cw, y + ch, to_color(now[(size_t)i].from));
    }
  }
  if (colour_ < (int)now.size()) draw_levels(c, p, now[(size_t)(level_ >= 2 ? colour_ : 0)].to);
}

// Red, green and blue: each bar runs through what the colour would be there.
void CosmeticsUi::draw_levels(Canvas& c, const MenuPaint& p, Rgb v) {
  const float bx0 = 318, bx1 = 552;
  static const char* const kNames[] = {"Red", "Green", "Blue"};
  {
    for (int k = 0; k < 3; ++k) {
      const float y = kPanelY0 + 18 + 27.0f * (float)k;
      const bool sel = level_ == 3 && k == channel_;
      const float fade = level_ >= 2 ? 1.0f : 0.45f;
      if (sel) paint::round_box(c, 284, y - 5, 606, y + 19, 6, Color(255, 226, 122), Color(224, 164, 0));
      p.text(c, 290, y + 1, 12, sel ? kInk : kLabel.alpha(fade), std::string(1, kNames[k][0]), 0.1f, !sel);
      c.rect(bx0 - 1, y, bx1 + 1, y + 14, Color(0, 0, 0));
      c.hgradient(bx0, y + 1, bx1, y + 13, to_color(with(v, k, 0)).alpha(fade), to_color(with(v, k, 255)).alpha(fade));
      const float at = bx0 + (bx1 - bx0) * (float)channel(v, k) / 255.0f;
      c.rect(at - 3, y - 3, at + 3, y + 17, Color(0, 0, 0));
      c.rect(at - 2, y - 2, at + 2, y + 16, kWhite);
      if (sel) { paint::arrow(c, bx0 - 12, y + 7, 9, false, Color(90, 50, 0)); paint::arrow(c, bx1 + 6, y + 7, 9, true, Color(90, 50, 0)); }
      const std::string number = std::to_string(channel(v, k));
      p.text(c, 602 - p.width(number, 14), y, 14, sel ? kInk : kValue.alpha(fade), number, 0.1f, !sel);
    }
  }
}

// ---------------------------------------------------------------- the stock icon and the portrait
void CosmeticsUi::load_flats(Canvas& c) {
  flats_tried_ = true;
  flats_.clear();
  if (!shown_ || shown_->stage || shown_->subject == kNana || shown_->parts.empty()) return;   // Nana has Popo's
  for (cosmetics::Which w : {cosmetics::Which::Stock, cosmetics::Which::Portrait}) {
    DatFile f;
    std::vector<uint8_t> bytes;
    bool there = false;
    for (const char* ending : {".usd", ".dat"}) {
      bytes.clear();
      if (files_.disc_file && files_.disc_file((std::string(cosmetics::picture_file(w)) + ending).c_str(), bytes) && f.load(std::move(bytes))) { there = true; break; }
    }
    if (!there) continue;
    Flat x;
    x.which = w;
    x.map = cosmetics::split(cosmetics::read_bitmap(f, w, shown_->subject, shown_->costume), w, shown_->subject, shown_->costume);
    if (w == cosmetics::Which::Portrait && x.map.bitmap && cosmetics::posed_portrait_known(shown_->subject)) {
      // Posed from the model: the files it is drawn from, as the disc has them.
      const int costume = shown_->costume;
      for (int who : {shown_->subject, shown_->subject == 14 ? kNana : -1}) {
        if (who < 0) continue;
        const std::string name = cosmetics::costume_file(who, costume);
        for (const std::string& n : {name, name.substr(0, 4) + ".dat"}) {
          std::vector<uint8_t> raw;
          if (!(files_.disc_file && (files_.disc_file((n.substr(0, n.size() - 3) + "usd").c_str(), raw) || files_.disc_file(n.c_str(), raw)))) raw.clear();
          x.posed_names.push_back(n);
          x.posed_files.push_back(std::move(raw));
        }
      }
      if (!x.posed_files[0].empty()) {
        x.posed = true;
        x.map.parts.clear();
        flats_.push_back(std::move(x));
        continue;
      }
    }
    x.vanilla = cosmetics::read_vanilla(f, w, shown_->subject, shown_->costume);
    if (!x.map.bitmap || x.map.parts.empty()) continue;
    std::map<std::string, int> many, at;
    const auto word = [](const cosmetics::PicturePart& q) { return q.material.empty() ? colour_word(q.colour) : q.material; };
    for (const cosmetics::PicturePart& q : x.map.parts) ++many[word(q)];
    for (const cosmetics::PicturePart& q : x.map.parts) { const std::string n = word(q); x.names.push_back(many[n] > 1 ? n + " " + std::to_string(++at[n]) : n); }
    x.looks.resize(x.map.parts.size());
    flats_.push_back(std::move(x));
  }
  flats_old_ = 2;
  refresh_flats(c);
}

std::vector<cosmetics::PartLook> CosmeticsUi::flat_looks(const Flat& f) const {
  if (!f.tones.empty()) return cosmetics::looks(f.map, f.which, skin_, f.tones, &f.vanilla);
  return cosmetics::looks(f.map, f.which, skin_, flat_colours_);
}

void CosmeticsUi::refresh_flats(Canvas& c) {
  Shown& s = *shown_;
  if (flats_old_ == 2 && !flats_.empty()) {
    flat_colours_.clear();
    for (const Part& p : s.parts) {
      if (p.kind != Part::Costume && p.kind != Part::Headgear) continue;
      if (!flat_colours_.empty() && p.kind == Part::Costume) continue;
      std::vector<Part> of;
      for (const Part& q : s.parts) if (q.file == p.file) of.push_back(q);
      flat_colours_ = cosmetics::skin_colours(s.files[p.file], of, skin_);
    }
    flat_order_.clear();
    for (int round = 0; round < 2; ++round)
      for (size_t i = 0; i < flat_colours_.size(); ++i) if ((flat_colours_[i].from == flat_colours_[i].to) == (round == 1)) flat_order_.push_back((int)i);
  }
  for (Flat& f : flats_) {
    if (f.posed) {                                         // drawn when it is next looked at (draw_flat): it takes a moment
      if (!f.was) put_picture(c, f.was, f.map.bitmap);
      f.stale = true;
      continue;
    }
    f.tones.clear();
    bool labelled = false;                                 // a picture whose pixels say what they show (pictures.h)
    for (const cosmetics::PicturePart& q : f.map.parts) labelled = labelled || !q.material.empty();
    if (labelled && s.materials_part == 0 && !s.materials.list.empty() && !s.parts.empty() && s.parts[0].kind == Part::Costume)
      f.tones = cosmetics::tone_colours(s.files[s.parts[0].file], s.parts[0], s.materials, skin_);
    f.looks = flat_looks(f);
    if (!f.was) put_picture(c, f.was, f.map.bitmap);
    put_picture(c, f.now, cosmetics::paint(f.map, f.looks));
  }
  flats_old_ = 0;
}

void CosmeticsUi::pose_portrait(Canvas& c, Flat& f) {
  f.stale = false;
  // The launcher's fighter model draws it off the screen (portrait_studio.h), from the disc's files with the skin's
  // colours in them: the parts the editor has of each file (Popo's editor has none of Nana's: hers stay as they are).
  FighterFiles files = files_;
  files.disc_file = [&](const char* name, std::vector<uint8_t>& out) {
    std::string asked = name;
    for (char& ch : asked) ch = (char)std::tolower((unsigned char)ch);
    for (size_t i = 0; i < f.posed_names.size(); ++i) {
      std::string mine = f.posed_names[i];
      for (char& ch : mine) ch = (char)std::tolower((unsigned char)ch);
      if (mine.substr(0, mine.find('.')) != asked.substr(0, asked.find('.')) || f.posed_files[i].empty()) continue;
      out = f.posed_files[i];
      DatFile file;
      std::vector<Part> of;
      for (const Part& q : shown_->parts) if (q.file == f.posed_names[i]) of.push_back(q);
      if (!of.empty() && file.load(out))
        for (const cosmetics::Write& w : cosmetics::file_bytes(file, of, &skin_))
          if (0x20 + (size_t)w.at + w.bytes.size() <= out.size()) std::memcpy(out.data() + 0x20 + w.at, w.bytes.data(), w.bytes.size());
      return true;
    }
    return files_.disc_file && files_.disc_file(name, out);
  };
  const cosmetics::Bitmap b = studio_portrait(files, shown_->subject, shown_->costume);
  put_picture(c, f.now, b ? b : f.map.bitmap);
}

void CosmeticsUi::draw_flat(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1) {
  Flat& f = *flat();
  if (f.posed && (f.stale || !f.now)) pose_portrait(c, f);
  const cosmetics::Bitmap& b = f.map.bitmap;
  const float k = std::min((x1 - x0) / (float)b.width, (y1 - y0) / (float)b.height), w = (float)b.width * k * 0.5f, h = (float)b.height * k * 0.5f, cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
  c.image(f.now, cx - w, cy - h, cx + w, cy + h, 0, 0, 1, 1);
  if (level_ != 1) return;
  if (f.marked != row_) {
    cosmetics::Bitmap m = b;
    for (size_t i = 0; i < f.map.part.size(); ++i) { std::memset(&m.rgba[i * 4], 255, 3); m.rgba[i * 4 + 3] = f.map.part[i] == row_ ? 255 : 0; }
    put_picture(c, f.mark, m);
    f.marked = row_;
  }
  c.image(f.mark, cx - w, cy - h, cx + w, cy + h, 0, 0, 1, 1, Color(255, 255, 255, (uint8_t)(100 + 100 * std::sin(p.time * 5.0))));
}

int CosmeticsUi::flat_choice() const {
  const Flat* f = flat();
  if (!f || row_ < 0 || row_ >= (int)f->looks.size()) return 0;
  for (size_t i = 0; i < flat_order_.size(); ++i) if (flat_order_[i] == f->looks[(size_t)row_].match) return (int)i;
  return 0;
}

void CosmeticsUi::set_flat(const cosmetics::PartColour* to) {
  Flat& f = *flat();
  cosmetics::set_part_colour(f.map, f.which, skin_, row_, to);
  touched_ = true;
  flats_old_ = std::max(flats_old_, 1);
}

void CosmeticsUi::update_flat(const Buttons& in, const std::function<void(int)>& sound) {
  Flat& f = *flat();
  row_ = std::clamp(row_, 0, (int)f.looks.size() - 1);
  const cosmetics::PartLook& look = f.looks[(size_t)row_];
  const int n = (int)flat_order_.size();
  if (in.z) {   // back to the match
    const bool own = look.from >= cosmetics::PartLook::Picked;
    if (own) set_flat(nullptr);
    sound(own ? kSoundSelect : kSoundError);
    if (own && level_ == 3) level_ = 2;
    return;
  }
  if (level_ == 1) {
    colour_ = flat_choice();
    if (in.a) { level_ = n ? 2 : 3; channel_ = 0; sound(kSoundSelect); }
    else if (in.b) { level_ = 0; sound(kSoundBack); }
    return;
  }
  if (level_ == 2) {
    int to = colour_ = std::clamp(colour_, 0, n - 1);
    if (in.left) to = (colour_ + n - 1) % n;
    if (in.right) to = (colour_ + 1) % n;
    if (in.up && colour_ >= kChipsAcross) to = colour_ - kChipsAcross;
    if (in.down && colour_ / kChipsAcross < (n - 1) / kChipsAcross) to = std::min(n - 1, colour_ + kChipsAcross);
    if (to != colour_) { colour_ = to; sound(kSoundMove); }
    if (in.a) {
      const cosmetics::SkinColour& pick = flat_colours_[(size_t)flat_order_[(size_t)colour_]];
      cosmetics::PartColour c;
      c.like = true;
      c.colour = pick.from;
      set_flat(&c);
      // Two pictures of the skin can turn one colour into two: named by what it was, it may be the other.
      if (flat_looks(f)[(size_t)row_].to != pick.to) { c.like = false; c.colour = pick.to; set_flat(&c); }
      level_ = 1;
      sound(kSoundSelect);
    } else if (in.y) { level_ = 3; channel_ = 0; sound(kSoundSelect); }
    else if (in.b) { level_ = 1; sound(kSoundBack); }
    return;
  }
  if (in.up || in.down) { channel_ = (channel_ + (in.down ? 1 : 2)) % 3; sound(kSoundMove); }
  if (in.left || in.right) {
    run_ = time_ - run_time_ < 0.12 ? run_ + 1 : 0;
    run_time_ = time_;
    const int by = run_ < 6 ? 1 : run_ < 16 ? 4 : 10;
    cosmetics::PartColour c;
    c.colour = with(look.to, channel_, channel(look.to, channel_) + (in.right ? by : -by));
    if (c.colour != look.to) { set_flat(&c); if (run_ % 3 == 0) sound(kSoundMove); }
    else if (!run_) sound(kSoundError);
  }
  if (in.a || in.b) { level_ = n && in.b ? 2 : 1; sound(in.a ? kSoundSelect : kSoundBack); }
}

// The skin's colours to pick from, the one the part has now marked; and the part's own as red, green and blue.
void CosmeticsUi::draw_flat_colours(Canvas& c, const MenuPaint& p) {
  const Flat& f = *flat();
  if (level_ == 0) {
    const bool posed = flat() && flat()->posed;
    p.text(c, 142, kPanelY0 + 30, 14, kLabel, posed ? "The skin itself, in its portrait's pose." : "Its parts follow the skin's colors by themselves.", 0.1f, true);
    p.text(c, 142, kPanelY0 + 52, 14, kLabel, posed ? "It changes with the costume's colors." : "Open it to give a part another color.", 0.1f, true);
    return;
  }
  if (row_ >= (int)f.looks.size()) return;
  const cosmetics::PartLook& look = f.looks[(size_t)row_];
  const int n = (int)flat_order_.size(), top = std::clamp(colour_ / kChipsAcross - kChipRows + 1, 0, std::max(0, (n - 1) / kChipsAcross));
  for (int i = top * kChipsAcross; i < std::min(n, (top + kChipRows) * kChipsAcross); ++i) {
    const float x = 142 + 22.0f * (float)(i % kChipsAcross), y = kPanelY0 + 13 + 21.0f * (float)(i / kChipsAcross - top);
    if (level_ == 2 && i == colour_) paint::round_box(c, x - 3, y - 3, x + 21, y + 20, 4, Color(255, 226, 122), Color(224, 164, 0));
    c.rect(x - 1, y - 1, x + 19, y + 18, Color(0, 0, 0));
    c.rect(x, y, x + 18, y + 17, to_color(flat_colours_[(size_t)flat_order_[(size_t)i]].to, level_ == 2 ? 255 : 150));
    if (flat_order_[(size_t)i] == look.match) { c.rect(x + 5, y + 5, x + 13, y + 12, Color(0, 0, 0)); c.rect(x + 6, y + 6, x + 12, y + 11, kWhite); }
  }
  draw_levels(c, p, level_ == 2 && n ? flat_colours_[(size_t)flat_order_[(size_t)std::min(colour_, n - 1)]].to : look.to);
}

void CosmeticsUi::draw_editor(Canvas& c, const MenuPaint& p) {
  // Its subject, on the first frame: the page is still growing out of the window that showed it.
  if (!shown_ || shown_->stage != skin_.stage || shown_->subject != skin_.subject || shown_->costume != skin_.costume || loaded_source_ != source_) {
    load(c, skin_.stage, skin_.subject, skin_.costume);
    if (shown_->parts.empty()) message_ = "Its files could not be read from the disc.";
  }
  if (!flats_tried_) load_flats(c);
  if (!materials_tried_) start_materials();
  take_materials();
  if (level_ == 0 && one_part()) level_ = 1;
  if (dirty_ || shown_->key.empty()) {
    const Surface* s = surface();
    if (const cosmetics::Material* mt = material(); mt && dirty_ && !shown_->key.empty()) {   // only what the material is on
      std::vector<int> done;
      for (const cosmetics::Material::Tone& t : mt->tones)
        for (const cosmetics::Material::Unit& u : t.units)
          if (u.surface < (int)part()->surfaces.size() && std::find(done.begin(), done.end(), u.surface) == done.end()) { done.push_back(u.surface); put_surface(c, part_, part()->surfaces[(size_t)u.surface], skin_); }
    } else
    if (dirty_ && s && !shown_->key.empty() && edit_of(part_, s, false)) put_surface(c, part_, *s, skin_);
    else put_on(c, &skin_);
    shown_->key = "editor";
    dirty_ = false;
    blinking_.fill(-1);
  }
  blink(c);
  if (flats_old_ && (level_ == 0 || flat())) refresh_flats(c);
  draw_rows(c, p, kListX0, kTop, kListX1, kBottom);
  paint::frame_box(c, kViewX0, kTop, kViewX1, kBottom, 10.0f, 3.0f, p.panel.alpha(0.85f), Color(10, 10, 26, 235), 10.0f);
  // Level 0 shows the part whole; a stage's layer alone unless the whole stage is asked for.
  if (flat()) draw_flat(c, p, kViewX0 + 12, kTop + 26, kViewX1 - 12, kBottom - 10);
  else draw_subject(c, p, kViewX0 + 2, kTop + 2, kViewX1 - 2, kBottom - 2, part_ < (int)shown_->parts.size() ? part_ : -1, picked(), shown_->stage ? !alone_ : alone_);
  paint::frame_edge(c, kViewX0, kTop, kViewX1, kBottom, 10.0f, 4.0f, p.panel);
  std::string note;
  const bool article = part() && part()->kind == Part::Article;
  if (shown_->stage) note = alone_ ? "Whole stage" : "This layer";
  else if (!article && alone_ && (surface() || material())) note = "This part only";
  if (flat() && level_ > 0 && row_ < (int)flat()->looks.size()) {
    static const char* const kFrom[] = {"No color of the skin is like it", "Matched to the skin", "Picked from the skin", "A color of its own"};
    note = kFrom[flat()->looks[(size_t)row_].from];
  }
  if (const cosmetics::Material* mt = material(); mt && level_ >= 2 && colour_ < (int)mt->tones.size())
    note = colour_word(mt->tones[(size_t)colour_].colour) + "  " + std::to_string(colour_ + 1) + "/" + std::to_string(mt->tones.size()) + (note.empty() ? "" : "   ") + note;
  else if (level_ >= 2 && !flat())   // which one it is, by the color it has on the disc
    if (const cosmetics::PlaceMap* m = places(part_, surface()); m && colour_ < (int)m->places.size())
      note = colour_word(m->places[(size_t)colour_].colour) + "  " + std::to_string(colour_ + 1) + "/" + std::to_string(m->places.size()) + (note.empty() ? "" : "   ") + note;
  if (flat() && flat()->posed) note = "Posed from the model";
  if (can_animate()) note += (note.empty() ? "" : "   ") + std::string(kMotions[anim_].name);
  p.text(c, kViewX1 - 14 - p.width(note, 12), kTop + 10, 12, kWhite, note, 0.1f, true);
  if (flat() && level_ > 0) p.text(c, kViewX0 + 14, kTop + 10, 12, kValue, flat()->which == cosmetics::Which::Stock ? "Stock icon" : "Portrait", 0.1f, true);
  if (part() && level_ > 0 && !one_part()) p.text(c, kViewX0 + 14, kTop + 10, 12, kValue, shown_->models[(size_t)part_].name, 0.1f, true);
  // The panel: the flat picture, its colours, red green and blue; the controls along the bottom.
  paint::frame_box(c, kPanelX0, kPanelY0, kPanelX1, kPanelY1, 12.0f, 3.0f, kBox, Color(6, 4, 20, 214), 0.0f);
  draw_picture(c, p, 34, kPanelY0 + 13, 116, kPanelY0 + 95);
  if (flat()) draw_flat_colours(c, p); else draw_colours(c, p);
  std::string hint;
  switch (level_) {
    case 0: hint = flat() && flat()->posed ? "B  Back    " : "A  Open    B  Back    "; break;
    case 1: hint = "A  Colors    Z  Undo    B  Back    "; break;
    case 2: hint = "A  Change    Z  Original    B  Back    "; break;
    default: hint = "Left/Right  Change    Z  Original    B  Done    "; break;
  }
  if (flat() && level_ > 0) hint = level_ == 1 ? "A  Colors    Z  Match    B  Back    " : level_ == 2 ? "A  Use it    Y  Red green blue    Z  Match    B  Back    " : "Left/Right  Change    Z  Match    A  Done    B  Back    ";
  if (shown_->stage) hint += alone_ ? "X  Layer    " : "X  Whole stage    ";
  else if (!article && !flat() && level_ > 0 && !(surface_row(1) && surface_row(1)->kind == Surface::Flat)) hint += alone_ ? "X  Whole    " : "X  Part    ";
  if (can_animate()) hint += "Y  Motion    ";
  hint += flat() ? "START  Save" : level_ >= 3 ? "C  Turn    START  Save" : "C  Turn    L R  Zoom    START  Save";
  if (!message_.empty()) hint = message_;
  float px = 11.5f;
  while (px > 8.5f && p.width(hint, px) > kPanelX1 - kPanelX0 - 30) px -= 0.25f;
  p.text(c, kPanelX0 + 15, kPanelY1 - 24, px, Color(200, 200, 220, 220), hint, 0.0f, false);
  if (!ask_) return;
  // Leaving with changes: the menu's yes/no window.
  c.rect(0, 0, 640, 480, Color(0, 0, 0, 160));
  const float w = 360, h = 150, x0 = 320 - w / 2, y0 = 240 - h / 2, x1 = x0 + w, y1 = y0 + h;
  paint::frame_box(c, x0, y0, x1, y1, 12.0f, 3.0f, paint::frame_colour(p.light), Color(6, 4, 20, 235));
  p.text(c, x0 + 22, y0 + 18, 22, kWhite, "Save this skin?", 0.2f, true);
  p.text(c, x0 + 22, y0 + 54, 14, Color(215, 215, 232), new_ ? "No: the new skin is not kept." : "No: it stays as it was before.", 0, true);
  for (int i = 0; i < 2; ++i) {
    const char* label = i == 0 ? "Yes" : "No";
    const bool chosen = (i == 0) == ask_yes_;
    const float bx = x0 + 50 + (float)i * 150, by = y1 - 52;
    if (chosen) paint::frame_box(c, bx, by, bx + 110, y1 - 18, 8.0f, 2.0f, paint::frame_colour(p.light), Color(40, 30, 90, 220), 6.0f);
    p.text(c, bx + 55 - p.width(label, 18) * 0.5f, by + 8, 18, chosen ? kWhite : Color(150, 150, 175), label, 0.1f, true);
  }
}

// ---------------------------------------------------------------- the name's keyboard
void CosmeticsUi::type_name(const std::string& name, const char* title) { typing_ = true; typed_ = name; typing_title_ = title; key_row_ = key_col_ = 0; }

int CosmeticsUi::update_typing(const Buttons& in, const std::function<void(int)>& sound) {
  auto put = [&](char ch) {
    if (typed_.size() < cosmetics::kNameMax && ch >= ' ' && ch < 127) { typed_ += ch; sound(kSoundMove); } else sound(kSoundError);
  };
  auto erase = [&] { if (typed_.empty()) sound(kSoundError); else { typed_.pop_back(); sound(kSoundBack); } };
  auto done = [&] {
    while (!typed_.empty() && typed_.back() == ' ') typed_.pop_back();
    if (typed_.empty()) { sound(kSoundError); return 0; }
    typing_ = false;
    sound(kSoundSelect);
    return 1;
  };
  for (char ch : in.typed) {
    if (ch == '\b') erase();
    else if (ch == '\n' || ch == '\r') return done();
    else put(ch);
  }
  if (in.up || in.down) {
    const int was = key_row_;
    key_row_ = (key_row_ + (in.down ? 1 : kKeyRows)) % (kKeyRows + 1);
    if (key_row_ == kKeyRows) key_col_ = std::min(2, key_col_ * 3 / kKeyCols);
    else if (was == kKeyRows) key_col_ = key_col_ * 5 + 1;
    sound(kSoundMove);
  }
  const int cols = key_row_ == kKeyRows ? 3 : kKeyCols;
  if (in.left || in.right) { key_col_ = (key_col_ + (in.right ? 1 : cols - 1)) % cols; sound(kSoundMove); }
  if (in.a) {
    if (key_row_ < kKeyRows) put(kKeys[key_row_][key_col_]);
    else if (key_col_ == 0) put(' ');
    else if (key_col_ == 1) erase();
    else return done();
  }
  if (in.x) erase();
  if (in.start) return done();
  if (in.b) { typing_ = false; sound(kSoundBack); return -1; }
  return 0;
}

void CosmeticsUi::draw_typing(Canvas& c, const MenuPaint& p) const {
  c.rect(0, 0, 640, 480, Color(0, 0, 0, 160));
  const float x0 = 80, x1 = 560, y0 = 88, y1 = 398;
  paint::frame_box(c, x0, y0, x1, y1, 14.0f, 5.0f, paint::frame_colour(p.light), Color(6, 4, 20, 240));
  p.text(c, x0 + 24, y0 + 18, 20, kWhite, typing_title_, 0.2f, true);
  c.rect(x0 + 24, y0 + 50, x1 - 24, y0 + 82, Color(0, 0, 0, 200));
  const bool blink = std::fmod(p.time, 1.0) < 0.5;
  p.text(c, x0 + 34, y0 + 56, 20, kValue, typed_ + (blink ? "_" : ""), 0.0f, true);
  const float cw = (x1 - x0 - 48) / (float)kKeyCols, ky = y0 + 98;
  for (int r = 0; r < kKeyRows; ++r)
    for (int k = 0; k < kKeyCols; ++k) {
      const float x = x0 + 24 + cw * (float)k, y = ky + 28.0f * (float)r;
      const bool sel = r == key_row_ && k == key_col_;
      if (sel) paint::round_box(c, x + 2, y, x + cw - 2, y + 26, 5, Color(255, 226, 122), Color(224, 164, 0));
      const std::string s(1, kKeys[r][k]);
      p.text(c, x + (cw - p.width(s, 18)) * 0.5f, y + 4, 18, sel ? kInk : kLabel, s, 0.0f, !sel);
    }
  for (int k = 0; k < 3; ++k) {
    const float w = (x1 - x0 - 48) / 3, x = x0 + 24 + w * (float)k, y = ky + 28.0f * kKeyRows + 6;
    const bool sel = key_row_ == kKeyRows && k == key_col_;
    if (sel) paint::round_box(c, x + 10, y, x + w - 10, y + 26, 5, Color(255, 226, 122), Color(224, 164, 0));
    p.text(c, x + (w - p.width(kKeyWords[k], 16)) * 0.5f, y + 5, 16, sel ? kInk : kLabel, kKeyWords[k], 0.1f, !sel);
  }
  p.text(c, x0 + 24, y1 - 22, 11.5f, Color(200, 200, 220, 200), "A  Type    X  Delete    START  Done    B  Back", 0, false);
}

}  // namespace launcher
