// A fighter drawn by the launcher (fighter_model.h). Tables are NTSC 1.02's main.dol, named as in the
// melee decomp: ftData_MotionStateList (0x803C2800, the common action states, 0x20 bytes each, the
// animation id first) and ftData_CharacterStateTables (0x803C12E0, a pointer per internal kind to its
// own states, numbered from 341). ftData (the Pl<xx>.dat root): +0x00 attributes (model scaling at
// +0x8C), +0x08 the part tables (FtPartsDesc), +0x0C the animation table (0x18 bytes each: name, offset
// and size in Pl<xx>AJ.dat).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "fighter_model.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>

namespace launcher {

namespace {
constexpr uint32_t kCommonStates = 0x803C2800u, kCharacterStates = 0x803C12E0u;
constexpr int kCommonStateCount = 341;
constexpr float kHalfPi = 1.57079632679f;

struct Character { const char* code; int kind; const char* costumes[6]; const char* demo; };
// By external id (then Nana, who has none: FighterModel::kNana). Costume file suffixes in the game's order.
const Character kCharacters[27] = {
    {"Ca", 2, {"Nr", "Gy", "Re", "Wh", "Gr", "Bu"}, "Captain"},  // Captain Falcon
    {"Dk", 3, {"Nr", "Bk", "Re", "Bu", "Gr"}, "Donkey"},        // Donkey Kong
    {"Fx", 1, {"Nr", "Or", "La", "Gr"}, "Fox"},              // Fox
    {"Gw", 24, {"Nr"}, "Gamewatch"},                               // Mr. Game & Watch (one model; costumes are colours)
    {"Kb", 4, {"Nr", "Ye", "Bu", "Re", "Gr", "Wh"}, "Kirby"},  // Kirby
    {"Kp", 5, {"Nr", "Re", "Bu", "Bk"}, "Koopa"},              // Bowser
    {"Lk", 6, {"Nr", "Re", "Bu", "Bk", "Wh"}, "Link"},        // Link
    {"Lg", 17, {"Nr", "Wh", "Aq", "Pi"}, "Luigi"},             // Luigi
    {"Mr", 0, {"Nr", "Ye", "Bk", "Bu", "Gr"}, "Mario"},        // Mario
    {"Ms", 18, {"Nr", "Re", "Gr", "Bk", "Wh"}, "Mars"},       // Marth
    {"Mt", 16, {"Nr", "Re", "Bu", "Gr"}, "Mewtwo"},             // Mewtwo
    {"Ns", 8, {"Nr", "Ye", "Bu", "Gr"}, "Ness"},              // Ness
    {"Pe", 9, {"Nr", "Ye", "Wh", "Bu", "Gr"}, "Peach"},        // Peach
    {"Pk", 12, {"Nr", "Re", "Bu", "Gr"}, "Pikachu"},             // Pikachu
    {"Pp", 10, {"Nr", "Gr", "Or", "Re"}, "Popo"},             // Ice Climbers (Popo)
    {"Pr", 15, {"Nr", "Re", "Bu", "Gr", "Ye"}, "Purin"},       // Jigglypuff
    {"Ss", 13, {"Nr", "Pi", "Bk", "Gr", "La"}, "Samus"},       // Samus
    {"Ys", 14, {"Nr", "Re", "Bu", "Ye", "Pi", "Aq"}, "Yoshi"}, // Yoshi
    {"Zd", 19, {"Nr", "Re", "Bu", "Gr", "Wh"}, "Zelda"},       // Zelda
    {"Sk", 7, {"Nr", "Re", "Bu", "Gr", "Wh"}, "Seak"},        // Sheik
    {"Fc", 22, {"Nr", "Re", "Bu", "Gr"}, "Falco"},             // Falco
    {"Cl", 20, {"Nr", "Re", "Bu", "Wh", "Bk"}, "Clink"},       // Young Link
    {"Dr", 21, {"Nr", "Re", "Bu", "Gr", "Bk"}, "Drmario"},       // Dr. Mario
    {"Fe", 26, {"Nr", "Re", "Bu", "Gr", "Ye"}, "Emblem"},       // Roy
    {"Pc", 23, {"Nr", "Re", "Bu", "Gr"}, "Pichu"},             // Pichu
    {"Gn", 25, {"Nr", "Re", "Bu", "Gr", "La"}, "Ganon"},       // Ganondorf
    {"Nn", 11, {"Nr", "Ye", "Aq", "Wh"}, "Nana"},              // Nana, the Ice Climbers' second (her costume follows Popo's)
};

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
}  // namespace

const char* FighterModel::file_code(int c) { return c >= 0 && c < 27 ? kCharacters[c].code : nullptr; }
const char* FighterModel::costume_code(int c, int costume) {
  return c >= 0 && c < 27 && costume >= 0 && costume < 6 ? kCharacters[c].costumes[costume] : nullptr;
}
int FighterModel::internal_kind(int c) { return c >= 0 && c < 27 ? kCharacters[c].kind : -1; }

// The variant each model part shows from the start (ftXx_Init_OnDeath: ftParts_80074A4C, after
// ftParts_800749CC has set them all to -1, none): by internal kind, some by costume. Kinds whose
// OnDeath sets none (the hands, the Sandbag) show each part's first variant.
std::vector<int8_t> FighterModel::default_parts(int kind, int costume, int count) {
  std::vector<int8_t> v((size_t)std::max(0, count), -1);
  auto set = [&](int m, int variant) { if (m >= 0 && m < count) v[(size_t)m] = (int8_t)variant; };
  switch (kind) {
    case 0: case 1: case 2: case 3: case 5: case 7: case 8: case 13: case 14: case 15: case 16: case 17:
    case 21: case 22: case 25: case 29: case 30: case 31:
      set(0, 0); break;
    case 4: case 10: case 11: case 12: case 18: case 19: case 26: set(0, 0); set(1, 0); break;   // Kirby: and his copy's hat (none)
    case 6: case 20: set(0, 0); set(1, 0); set(2, 0); break;
    case 9:   // Peach (ftPe_Init_OnDeath): costume 1 swaps the crown
      set(0, 0); set(2, 0); set(4, 0);
      if (costume == 1) set(5, 0);
      else { set(1, 0); set(6, 0); }
      break;
    case 23:  // Pichu (ftPc_Init_OnDeath): costumes 1-3 each wear one of its accessories
      set(0, 0);
      if (costume >= 1 && costume <= 3) set(costume, 0);
      break;
    case 24: set(0, 0); set(2, 0); set(3, 0); break;   // Mr. Game & Watch
    default: std::fill(v.begin(), v.end(), (int8_t)0); break;
  }
  return v;
}

int FighterModel::item_hold_joint() const {
  uint32_t ft = 0, parts = 0;
  if (!data_.root_at(0, &ft) || !data_.pointer(ft + 0x08, &parts)) return -1;
  const uint8_t* b = data_.bytes(parts + 0x10, 1);
  const int j = b ? bone_joint(b[0]) : -1;
  return j >= 0 && (size_t)j < model_.joints().size() ? j : -1;
}

float FighterModel::name_tag_height() const {
  uint32_t ft = 0, attrs = 0, w = 0;
  float v = 0.0f;
  if (data_.root_at(0, &ft) && data_.pointer(ft, &attrs) && data_.u32(attrs + 0xFC, &w)) std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : 0.0f;
}

bool FighterModel::camera_bone_pos(float out[3]) const {
  uint32_t ft = 0, attrs = 0, part = 0;
  if (!data_.root_at(0, &ft) || !data_.pointer(ft + 0x00, &attrs) || !data_.u32(attrs + 0x16C, &part)) return false;
  const int j = bone_joint((int)part);   // (a skeleton bone: ftLib_GetPartJObj, fp->parts[bone])
  if (j < 0 || (size_t)j >= model_.joints().size()) return false;
  float off[3] = {0, 0, 0};
  for (int k = 0; k < 3; ++k) { uint32_t w = 0; if (data_.u32(attrs + 0x170 + 4 * (uint32_t)k, &w)) std::memcpy(&off[k], &w, 4); }
  model_.joints()[(size_t)j].world.apply(off, out);
  return true;
}

void FighterModel::draw_shadow(Canvas& canvas, const View3D& view, uint8_t grey) {
  at_low_detail([&] { model_.draw_silhouette(canvas, view, grey); if (worn_.loaded()) worn_.draw_silhouette(canvas, view, grey); });
}

void FighterModel::draw_low(Canvas& canvas, const View3D& view) {
  View3D v = view;   // (shaken in a hit, as draw)
  if (shake_[0] != 0.0f || shake_[1] != 0.0f) {
    Mtx34 t;
    t.m[0][3] = shake_[0];
    t.m[1][3] = shake_[1];
    v.view = view.view * t;
  }
  at_low_detail([&] { model_.draw(canvas, v); draw_worn(canvas, v); });
}

void FighterModel::at_low_detail(const std::function<void()>& draw) {
  auto worn_detail = [&](int which) { for (int k = 0; k < 2; ++k) for (uint8_t i : worn_meshes_[k]) worn_.set_mesh_visible(i, k == which); };
  if (!worn_meshes_[1].empty()) worn_detail(1);
  struct Back { decltype(worn_detail)& f; bool on; ~Back() { if (on) f(0); } } back{worn_detail, !worn_meshes_[1].empty()};
  if (low_variants_.empty()) { draw(); return; }
  const std::vector<bool> keep = model_.mesh_visibility();
  for (const auto& m : part_variants_) for (const auto& g : m) for (uint8_t i : g) model_.set_mesh_visible(i, false);
  for (size_t m = 0; m < low_variants_.size(); ++m) {
    for (const auto& g : low_variants_[m]) for (uint8_t i : g) model_.set_mesh_visible(i, false);
    const int want = m < parts_shown_.size() ? parts_shown_[m] : -1;
    if (want >= 0 && (size_t)want < low_variants_[m].size())
      for (uint8_t i : low_variants_[m][(size_t)want]) model_.set_mesh_visible(i, true);
  }
  draw();
  model_.set_mesh_visibility(keep);
}

void FighterModel::set_parts(const std::vector<int8_t>& shown) {
  if (shown == parts_shown_) return;
  parts_shown_ = shown;
  for (size_t m = 0; m < part_variants_.size(); ++m) {
    const int want = m < shown.size() ? shown[m] : -1;
    for (size_t g = 0; g < part_variants_[m].size(); ++g)
      if ((int)g != want) for (uint8_t i : part_variants_[m][g]) model_.set_mesh_visible(i, false);
    if (want >= 0 && (size_t)want < part_variants_[m].size())
      for (uint8_t i : part_variants_[m][(size_t)want]) model_.set_mesh_visible(i, true);
  }
}

void FighterModel::read_variants(uint32_t lookup, std::vector<std::vector<uint8_t>>& out) const {
  uint32_t count = 0, groups = 0;
  if (!data_.u32(lookup, &count) || !data_.pointer(lookup + 4, &groups)) return;
  for (uint32_t g = 0; g < count && g < 16; ++g) {
    uint32_t k = 0, list = 0;
    if (!data_.u32(groups + 8 * g, &k) || !data_.pointer(groups + 8 * g + 4, &list)) continue;
    if (const uint8_t* idx = data_.bytes(list, k)) out.emplace_back(idx, idx + k);
  }
}

bool FighterModel::load(Canvas& canvas, const FighterFiles& files, int character, int costume) {
  files_ = files;
  character_ = character;
  costume_index_ = costume;
  kind_ = internal_kind(character);
  anims_.clear();
  for (FigaTree& t : wins_) t = FigaTree();
  wins_tried_ = false;
  if (kind_ < 0 || !files.disc_file) return false;
  const Character& ch = kCharacters[character];
  const std::string code = ch.code;
  std::vector<uint8_t> bytes;
  if (!files.disc_file(("Pl" + code + ".dat").c_str(), bytes) || !data_.load(std::move(bytes))) return false;
  // The costume: its file, the first when the index has none.
  int n = 0;
  while (n < 6 && ch.costumes[n]) ++n;
  const char* suffix = ch.costumes[(costume >= 0 && costume < n) ? costume : 0];
  Archive model;
  bytes.clear();
  // (One has a file for each language, Captain Falcon's red: PlCaRe.usd is the US game's, lbFileGetFullName.)
  if (!files.disc_file(("Pl" + code + suffix + ".usd").c_str(), bytes)) {
    bytes.clear();
    files.disc_file(("Pl" + code + suffix + ".dat").c_str(), bytes);
  }
  if (bytes.empty() || !model.load(std::move(bytes))) {
    bytes.clear();   // the first costume, rather than nothing
    if (!files.disc_file(("Pl" + code + ch.costumes[0] + ".dat").c_str(), bytes) || !model.load(std::move(bytes))) return false;
  }
  std::string root;
  for (size_t i = 0; i < model.root_count(); ++i) {
    const std::string& name = model.root_name(i);
    if (name.size() > 6 && name.compare(name.size() - 6, 6, "_joint") == 0 && name.find("matanim") == std::string::npos) { root = name; break; }
  }
  if (root.empty() || !model_.load(canvas, model, root.c_str())) return false;
  // The costume's texture animations at frame 0, as a fighter starts (its eyes and mouth).
  for (size_t i = 0; i < model.root_count(); ++i) {
    const std::string& name = model.root_name(i);
    uint32_t mat = 0;
    if (name.find("_matanim_joint") != std::string::npos && model.root_at(i, &mat)) { model_.apply_texture_animation(model, mat, 0.0f); costume_matanim_ = mat; break; }
  }
  costume_ = std::move(model);
  // The animated textures' list for this costume (ftData +0x08: +0x08 how many, +0x0C a list of
  // each costume's indices, the first costume's when its own is missing: ftAnim_80070200).
  costume_tobjs_.clear();
  texture_frames_.clear();
  {
    uint32_t ftd = 0, x8 = 0, lists = 0, count = 0, list = 0;
    if (data_.root_at(0, &ftd) && data_.pointer(ftd + 0x08, &x8) && data_.u32(x8 + 0x08, &count) && count < 64 && data_.pointer(x8 + 0x0C, &lists)) {
      const int c = (costume >= 0 && costume < n) ? costume : 0;
      if (!data_.pointer(lists + 4u * (uint32_t)c, &list)) data_.pointer(lists, &list);
      for (uint32_t i = 0; list && i < count; ++i) {
        uint16_t v = 0;
        if (!data_.u16(list + 2 * i, &v)) break;
        costume_tobjs_.push_back(v);
      }
    }
    texture_frames_.assign(costume_tobjs_.size(), 0.0f);
  }
  // ftData: the model's scale, the parts shown at full detail, the animation table.
  uint32_t ft = 0, attrs = 0, w = 0;
  data_.root_at(0, &ft);
  if (data_.pointer(ft + 0x00, &attrs) && data_.u32(attrs + 0x8C, &w)) { std::memcpy(&scale_, &w, 4); if (!(scale_ > 0.01f && scale_ < 100.0f)) scale_ = 1; }
  data_.pointer(ft + 0x0C, &anim_table_);
  // The camera's box around it (ftData +0x3C, six floats): where the box sits above its feet and
  // how far it reaches behind and ahead of it, then how far up, down and in depth.
  {
    uint32_t box = 0;
    has_camera_box_ = data_.pointer(ft + 0x3C, &box);
    for (uint32_t k = 0; k < 6 && has_camera_box_; ++k) {
      if (!data_.u32(box + 4 * k, &w)) { has_camera_box_ = false; break; }
      std::memcpy(&camera_box_[k], &w, 4);
    }
  }
  uint32_t parts = 0, vis = 0, models = 0;
  part_variants_.clear();
  low_variants_.clear();
  outline_variants_.clear();
  if (data_.pointer(ft + 0x08, &parts) && data_.u32(parts, &models) && data_.pointer(parts + 4, &vis)) {
    // vis_table[costume][4]: lookups for full detail (0) and low detail (1), each a list per model of
    // its variants (lists of mesh indices). Low detail is hidden; at full detail each model shows the
    // variant set_parts says (the defaults from the start).
    auto lookup = [&](uint32_t which, uint32_t* out) {
      return data_.pointer(vis + (uint32_t)costume * 16 + which * 4, out) || data_.pointer(vis + which * 4, out);
    };
    for (uint32_t which = 0; which < 2; ++which) {
      uint32_t lk = 0;
      if (!lookup(which, &lk)) continue;
      if (which == 0) part_variants_.resize(std::min<uint32_t>(models, 32));
      else low_variants_.resize(std::min<uint32_t>(models, 32));
      for (uint32_t m = 0; m < models && m < 32; ++m) {
        read_variants(lk + 8 * m, which == 0 ? part_variants_[m] : low_variants_[m]);
        if (which == 1) for (const auto& g : low_variants_[m]) for (uint8_t i : g) model_.set_mesh_visible(i, false);
      }
    }
  }
  part_defaults_ = default_parts(kind_, costume, (int)part_variants_.size());
  parts_shown_.clear();
  set_parts(part_defaults_);
  // Animations: the AJ file whole (a few MB, each animation read from it when asked for), and the
  // results screen's idle.
  aj_.clear();
  files.disc_file(("Pl" + code + "AJ.dat").c_str(), aj_);
  depth_scale_ = 1.0f;
  if (kind_ == 24) {   // Mr. Game & Watch (ftGw_Init_OnLoad: x34_scale.z = his attributes' width)
    uint32_t ft = 0, own = 0, w = 0;
    if (data_.root_at(0, &ft) && data_.pointer(ft + 0x04, &own) && data_.u32(own, &w)) {
      float v = 1.0f;
      std::memcpy(&v, &w, 4);
      if (v > 0.0f && v < 1.0f) depth_scale_ = v;
    }
    // His costume's colour over every material (attributes +0x4), his outline's (+0x14) and the outline's meshes: a
    // list like the parts', the 11th of his articles (ftData +0x48).
    uint32_t items = 0, lk = 0;
    const uint8_t* flat = own ? data_.bytes(own + 4 + 4 * (uint32_t)std::clamp(costume, 0, 3), 4) : nullptr;
    const uint8_t* line = own ? data_.bytes(own + 0x14, 4) : nullptr;
    if (flat && line && data_.pointer(ft + 0x48, &items) && data_.pointer(items + 4 * 10, &lk)) {
      std::memcpy(flat_rgba_, flat, 4);
      std::memcpy(outline_rgba_, line, 4);
      model_.set_diffuse(flat_rgba_);
      outline_variants_.resize(part_variants_.size());
      for (size_t m = 0; m < outline_variants_.size(); ++m) read_variants(lk + 8 * (uint32_t)m, outline_variants_[m]);
      for (const auto& m : outline_variants_) for (const auto& g : m) for (uint8_t i : g) model_.set_mesh_visible(i, false);
    }
  }
  lead_aj_.clear();
  lead_table_ = 0;
  if (kind_ == 11) {   // Nana: Popo's animations (ftData_80085FD4)
    std::vector<uint8_t> lead;
    uint32_t lead_ft = 0;
    if (files.disc_file("PlPp.dat", lead) && lead_data_.load(std::move(lead)) && lead_data_.root_at(0, &lead_ft) &&
        lead_data_.pointer(lead_ft + 0x0C, &lead_table_))
      files.disc_file("PlPpAJ.dat", lead_aj_);
    if (lead_aj_.empty()) lead_table_ = 0;
  }
  bytes.clear();
  if (files.disc_file(("Pl" + code + "DViWaitAJ.dat").c_str(), bytes)) {
    Archive wrap;
    uint32_t at = 0;
    if (wrap.load(bytes) && wrap.root_at(0, &at)) {
      // Its root is a whole archive (the figatree), stored inside.
      uint32_t size = 0;
      wrap.u32(at, &size);
      if (const uint8_t* b = wrap.bytes(at, size)) results_.load(std::vector<uint8_t>(b, b + size));
    }
  }
  // The classic mode versus screen's poses: IntroL (the player's side) and IntroR (the opponent's),
  // found by name in the animation table; their offsets count from ftDemoIntroMotionFile<name>, a
  // block in the intro scenes' archives.
  auto find_motion = [&](const char* suffix, uint32_t* offset, uint32_t* size) {
    for (uint32_t k = 0; anim_table_ && k < 1024; ++k) {
      const uint32_t e = anim_table_ + 0x18u * k;
      uint32_t name = 0;
      if (!data_.bytes(e, 0x18)) return false;
      if (!data_.pointer(e, &name)) continue;
      const uint8_t* n = data_.bytes(name, 1);
      if (!n) continue;
      const std::string str(reinterpret_cast<const char*>(n), strnlen(reinterpret_cast<const char*>(n), data_.size() - name));
      if (str.size() >= std::strlen(suffix) && str.compare(str.size() - std::strlen(suffix), std::strlen(suffix), suffix) == 0)
        return data_.u32(e + 4, offset) && data_.u32(e + 8, size);
    }
    return false;
  };
  uint32_t l_off = 0, l_size = 0, r_off = 0, r_size = 0;
  const bool have_l = find_motion("_IntroL_figatree", &l_off, &l_size), have_r = find_motion("_IntroR_figatree", &r_off, &r_size);
  for (const char* file : {"IrAls.dat", "IrEzTarg.dat", "IrEzTuki.dat", "IrEzFigG.dat"}) {
    if (!have_l && !have_r) break;
    bytes.clear();
    if (!files.disc_file(file, bytes)) continue;
    Archive wrap;
    uint32_t at = 0;
    const std::string symbol = std::string("ftDemoIntroMotionFile") + ch.demo;
    if (!wrap.load(bytes) || !wrap.root(symbol.c_str(), &at)) continue;
    if (have_l) if (const uint8_t* b = wrap.bytes(at + l_off, l_size)) intro_[0].load(std::vector<uint8_t>(b, b + l_size));
    if (have_r) if (const uint8_t* b = wrap.bytes(at + r_off, r_size)) intro_[1].load(std::vector<uint8_t>(b, b + r_size));
    if (intro_[0].loaded() || intro_[1].loaded()) break;
  }
  // What the versus screen puts in its hand (ft_0BF0.c: Fox's blaster on both sides, Ness's bat on
  // both, Dr. Mario's pill on the right): an article of ftData (+0x48, the item list), its model
  // (+0x10: joint, bone count, the joint the hand holds), held at the right thumb's joint
  // (RThumbNb, part 49).
  article_sides_ = 0;
  article_joint_ = hand_joint_ = -1;
  int item = -1, sides = 0;
  switch (kind_) {
    case 1: item = 1; sides = 3; break;    // Fox: the blaster
    case 8: item = 9; sides = 3; break;    // Ness: the bat
    case 21: item = 1; sides = 2; break;   // Dr. Mario: a vitamin
    default: break;
  }
  // PlCo.dat's parts table (entry 4 of ftLoadCommonData): part -> joint, for the hand and the head.
  head_joint_ = -1;
  int hand = -1;
  {
    std::vector<uint8_t> co;
    Archive common;
    uint32_t at = 0, list = 0, tbl = 0, p2j = 0;
    if (files.disc_file("PlCo.dat", co) && common.load(std::move(co)) && common.root_at(0, &at) && common.pointer(at + 16, &list) &&
        common.pointer(list + 4u * (uint32_t)kind_, &tbl) && common.pointer(tbl + 4, &p2j)) {
      const uint8_t* parts = common.bytes(p2j, 50);
      parts_.clear();
      for (uint32_t n = 0x50; n >= 50; n -= 2)
        if (const uint8_t* all = common.bytes(p2j, n)) { parts_.assign(all, all + n); break; }
      // The table numbers the bones as the game has them (bone_joint): each bone after an added
      // one is that many joints earlier here; an added bone itself is no joint (255).
      {
        uint32_t x14 = 0, entry = 0, bones = 0, count = 0;
        added_bones_.clear();
        if (common.pointer(at + 0x14, &x14) && common.pointer(x14 + 4u * (uint32_t)kind_, &entry) && common.pointer(entry, &bones) &&
            common.u32(entry + 4, &count) && count <= 64)
          for (uint32_t i = 0; i < count; ++i)
            if (const uint8_t* b = common.bytes(bones + 4u * i, 1)) added_bones_.push_back(*b);
        if (!added_bones_.empty())
          for (uint8_t& b : parts_) {
            if (b == 255) continue;
            const int j = bone_joint(b);
            b = j < 0 ? (uint8_t)255 : (uint8_t)j;
          }
      }
      parts = parts_.size() >= 50 ? parts_.data() : parts;
      if (parts && parts[34] < model_.joints().size()) head_joint_ = parts[34];        // HeadN
      else if (kind_ == 25 && model_.joints().size() > 54) head_joint_ = 54;            // Ganondorf: his table has no HeadN
      else if (parts && parts[33] < model_.joints().size()) head_joint_ = parts[33];   // NeckN (Yoshi)
      if (parts && parts[49] < model_.joints().size()) hand = parts[49];          // RThumbNb
    }
  }
  if (item >= 0 && hand >= 0) {
    uint32_t items = 0, art = 0, desc = 0, joint = 0, attr = 0, w = 0, bones = 0, attach = 0;
    if (data_.pointer(ft + 0x48, &items) && data_.pointer(items + 4u * (uint32_t)item, &art) && data_.pointer(art + 0x10, &desc) &&
        data_.pointer(desc, &joint)) {
      data_.u32(desc + 4, &bones);
      data_.u32(desc + 8, &attach);
      if (data_.pointer(art, &attr) && data_.u32(attr + 0x60, &w)) { std::memcpy(&article_scale_, &w, 4); if (!(article_scale_ > 0.01f && article_scale_ < 100.0f)) article_scale_ = 1; }
      if (article_.load_at(canvas, data_, joint)) {
        hand_joint_ = hand;
        // The held joint: by tree index when the model lists its bones, else down the first children.
        int j = 0;
        if (bones) j = (int)attach;
        else for (uint32_t k = 0; k < attach && j >= 0; ++k) {
          int child = -1;
          for (size_t q = 0; q < article_.joints().size(); ++q) if (article_.joints()[q].parent == j) { child = (int)q; break; }
          j = child;
        }
        if (j >= 0 && j < (int)article_.joints().size()) { article_joint_ = j; article_sides_ = sides; }
      }
    }
  }
  // The guard pose (ftData +0x20 -> +0: a joint tree laid out as the model's), joint by joint.
  guard_tree_.clear();
  {
    uint32_t x20 = 0, root = 0;
    if (data_.pointer(ft + 0x20, &x20) && data_.pointer(x20, &root)) {
      std::function<void(uint32_t)> walk = [&](uint32_t j) {
        for (int guard = 0; guard < 512 && guard_tree_.size() < 512; ++guard) {
          HsdModel::Srt srt;
          for (uint32_t k = 0; k < 3; ++k) {
            uint32_t w0 = 0;
            data_.u32(j + 0x14 + 4 * k, &w0); std::memcpy(&srt.rot[k], &w0, 4);
            data_.u32(j + 0x20 + 4 * k, &w0); std::memcpy(&srt.scale[k], &w0, 4);
            data_.u32(j + 0x2C + 4 * k, &w0); std::memcpy(&srt.pos[k], &w0, 4);
          }
          guard_tree_.push_back(srt);
          uint32_t child = 0, next = 0;
          if (data_.pointer(j + 8, &child)) walk(child);
          if (!data_.pointer(j + 0x0C, &next)) break;
          j = next;
        }
      };
      walk(root);
      if (guard_tree_.size() != model_.joints().size()) guard_tree_.clear();
    }
  }
  place(0, 0, 1);
  load_worn(canvas, suffix, costume);
  dynamics_.load(data_, kind_, model_, added_bones_);
  dynamics_.reset(model_);
  reset_worn();
  dynamics_frame = INT32_MIN;
  return true;
}

// ---------------------------------------------------------------- the shield's pose

namespace {
struct Quat { float x, y, z, w; };
Quat to_quat(const float* e) {   // EulerToQuat
  const float cx = std::cos(0.5f * e[0]), cy = std::cos(0.5f * e[1]), cz = std::cos(0.5f * e[2]);
  const float sx = std::sin(0.5f * e[0]), sy = std::sin(0.5f * e[1]), sz = std::sin(0.5f * e[2]);
  const float ss = sy * sz, cc = cy * cz;
  return {sx * cc - cx * ss, cz * (cx * sy) + sz * (sx * cy), sz * (cx * cy) - cz * (sx * sy), cx * cc + sx * ss};
}
Quat slerp(const Quat& p, const Quat& q, float t) {   // QuatSlerp
  const float cosom = p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w;
  float sp, sq;
  if (1.0f + cosom > 1e-10f) {
    if (1.0f - cosom > 1e-10f) {
      const float theta = std::acos(cosom), sinom = std::sin(theta);
      sp = std::sin((1.0f - t) * theta) / sinom;
      sq = std::sin(t * theta) / sinom;
    } else {
      sq = t;
      sp = 1.0f - t;
    }
    return {sp * p.x + sq * q.x, sp * p.y + sq * q.y, sp * p.z + sq * q.z, sp * p.w + sq * q.w};
  }
  const float a = t < 0.5f ? 1.0f - 2.0f * t : 1.0f - 2.0f * (t - 0.5f);
  sp = std::sin(1.5707964f * a);
  sq = std::sin(1.5707964f * (1.0f - a));
  return {sp * p.x + sq * q.x, sp * p.y + sq * q.y, sp * p.z + sq * q.z, sp * p.w + sq * q.w};
}
void to_euler(const Quat& q, float out[3]) {   // PSMTXQuat, MatToEuler
  const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  const float m00 = 1 - 2 * (yy + zz), m10 = 2 * (q.x * q.y + q.w * q.z), m20 = 2 * (q.x * q.z - q.w * q.y);
  const float m21 = 2 * (q.y * q.z + q.w * q.x), m22 = 1 - 2 * (xx + yy), m11 = 1 - 2 * (xx + zz), m12 = 2 * (q.y * q.z - q.w * q.x);
  const float l = std::sqrt(m00 * m00 + m10 * m10);
  if (l > 1e-5f) { out[0] = std::atan2(m21, m22); out[1] = std::atan2(-m20, l); out[2] = std::atan2(m10, m00); }
  else { out[0] = std::atan2(-m12, m11); out[1] = std::atan2(-m20, l); out[2] = 0; }
}
// lb_8000C868 / lb_8000C490: `a` weighted `t`, `b` weighted `1 - t` (rotations: a slerp from a to b
// by 1 - t, or a's own when they are all but equal).
// `raw`: the rotation as it is left on the joint (a's angles, or the quaternion's x, y, z).
void mix(const HsdModel::Srt& a, const HsdModel::Srt& b, float t, HsdModel::Srt& out, float* raw = nullptr) {
  const float u = 1.0f - t;
  HsdModel::Srt o;
  for (int k = 0; k < 3; ++k) { o.pos[k] = a.pos[k] * t + b.pos[k] * u; o.scale[k] = a.scale[k] * t + b.scale[k] * u; }
  if (std::fabs(a.rot[0] - b.rot[0]) <= 1e-4f && std::fabs(a.rot[1] - b.rot[1]) <= 1e-4f && std::fabs(a.rot[2] - b.rot[2]) <= 1e-4f) {
    std::memcpy(o.rot, a.rot, sizeof o.rot);
    if (raw) std::memcpy(raw, a.rot, sizeof o.rot);
  } else {
    const Quat qa = to_quat(a.rot);
    Quat qb = to_quat(b.rot);
    const float sum = (qa.x + qb.x) * (qa.x + qb.x) + (qa.y + qb.y) * (qa.y + qb.y) + (qa.z + qb.z) * (qa.z + qb.z) + (qa.w + qb.w) * (qa.w + qb.w);
    const float dif = (qa.x - qb.x) * (qa.x - qb.x) + (qa.y - qb.y) * (qa.y - qb.y) + (qa.z - qb.z) * (qa.z - qb.z) + (qa.w - qb.w) * (qa.w - qb.w);
    if (dif > sum) qb = {-qb.x, -qb.y, -qb.z, -qb.w};
    const Quat q = slerp(qa, qb, u);
    to_euler(q, o.rot);
    if (raw) { raw[0] = q.x; raw[1] = q.y; raw[2] = q.z; }
  }
  out = o;
}

// ftCommonData, PlCo.dat's first root: read once.
std::vector<uint8_t> g_common;
uint32_t g_common_at = 0;
std::atomic<bool> g_common_tried{false};   // (set when it has been read)
std::mutex g_common_mx;                     // two matches can load at once, on threads of their own
}  // namespace

float FighterModel::common_value(uint32_t offset, float fallback) const {
  if (!g_common_tried.load(std::memory_order_acquire)) {
    if (!files_.disc_file) return fallback;
    std::lock_guard<std::mutex> lock(g_common_mx);
    if (!g_common_tried.load(std::memory_order_relaxed)) {
    std::vector<uint8_t> bytes;
    Archive a;
    uint32_t root = 0, data = 0;
    if (files_.disc_file("PlCo.dat", bytes) && a.load(std::move(bytes)) && a.root_at(0, &root) && a.pointer(root, &data))
      if (const uint8_t* b = a.bytes(data, 0x800)) { g_common.assign(b, b + 0x800); g_common_at = data; }
    g_common_tried.store(true, std::memory_order_release);
    }
  }
  if ((size_t)offset + 4 > g_common.size()) return fallback;
  float v;
  const uint32_t w = be32(&g_common[offset]);
  std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : fallback;
}

int FighterModel::common_int(uint32_t offset, int fallback) const {
  common_value(0, 0.0f);   // reads PlCo.dat once
  if ((size_t)offset + 4 > g_common.size()) return fallback;
  return (int)be32(&g_common[offset]);
}

float FighterModel::motion_frames(int anim_id) {
  const FigaTree* t = anim_id >= 0 ? animation(anim_id) : nullptr;
  return t ? t->frames() : 0.0f;
}

float FighterModel::guard_on_frames() {
  const FigaTree* t = animation(0x25);
  return t ? t->frames() : 0.0f;
}

int FighterModel::shield_joint() const {
  uint32_t ft = 0, x8 = 0;
  const uint8_t* b = nullptr;
  if (!data_.root_at(0, &ft) || !data_.pointer(ft + 8, &x8) || !(b = data_.bytes(x8 + 0x11, 1))) return -1;
  const int j = bone_joint(b[0]);
  return j >= 0 && (size_t)j < model_.joints().size() ? j : -1;
}

void FighterModel::pose_guard(float weight, float tilt, float tilt_deg, int motion) {
  auto& pose = model_.pose();
  if (guard_tree_.empty() || guard_tree_.size() != pose.size()) return;
  // The target (the animation skeleton, x8AC): the guard pose, motion 38 played at the shield's
  // angle over it (ftAnim_8006FB88 then HSD_JObjAnimAll), pulled back toward the plain guard pose
  // as far as the tilt is short of 1 (ftAnim_80070108).
  std::vector<HsdModel::Srt> target = guard_tree_;
  const int trans_n = std::max(1, common_bone(1)), keep = common_bone(0x35);   // TransN (not always joint 1: Mewtwo's and Mr. Game & Watch's is 2); flags_b4: copied, never blended
  if (tilt > 0.0f) {
    if (const FigaTree* t = animation(38)) {
      // (The skeleton is put back as the model has it first, ftAnim_8006FB88 from the costume's
      // joints: what the motion has no track for is the model's, not the guard pose's.)
      const auto& joints = model_.joints();
      for (size_t j = (size_t)trans_n; j < target.size() && j < joints.size(); ++j) {
        std::memcpy(target[j].rot, joints[j].rot, sizeof target[j].rot);
        std::memcpy(target[j].scale, joints[j].scale, sizeof target[j].scale);
        std::memcpy(target[j].pos, joints[j].pos, sizeof target[j].pos);
      }
      t->apply(tilt_deg, target, -1);
      if (tilt < 1.0f)
        for (size_t j = (size_t)trans_n; j < target.size(); ++j) {
          if ((int)j == trans_n || (int)j == keep) target[j] = guard_tree_[j];
          else mix(guard_tree_[j], target[j], 1.0f - tilt, target[j]);
        }
    }
  }
  // Into the fighter's joints from TransN on (ftAnim_8006FE9C / 8006FF74 / 80070010 / 8006FA58).
  uint32_t ft = 0, x8 = 0;
  int only_rt = -1;   // ftData +8's x10 part: its rotation and translation only (lb_8000B5DC)
  if (data_.root_at(0, &ft) && data_.pointer(ft + 8, &x8))
    if (const uint8_t* b = data_.bytes(x8 + 0x10, 1)) only_rt = b[0];
  for (size_t j = (size_t)trans_n; j < pose.size(); ++j) {
    if (dynamics_.is_dynamic((int)j, motion)) continue;   // flags_b0: the dynamics' own
    HsdModel::Srt out;
    if (weight >= 1.0f || (int)j == trans_n || (int)j == keep) out = target[j];
    else mix(target[j], pose[j], weight, out);
    if ((int)j == only_rt) std::memcpy(out.scale, pose[j].scale, sizeof out.scale);
    pose[j] = out;
  }
  place(x_, y_, facing_);
}

// ---------------------------------------------------------------- the versus screen
bool VersusScene::load(const FighterFiles& files) {
  loaded_ = true;
  if (!files.disc_file) return false;
  auto f = [](const Archive& a, uint32_t at) { uint32_t w = 0; a.u32(at, &w); float x; std::memcpy(&x, &w, 4); return std::isfinite(x) ? x : 0.0f; };
  std::vector<uint8_t> bytes;
  // The camera the fighters are drawn with: IrRdMap's scene's first (HSD_CObjDesc, perspective).
  Archive map;
  uint32_t scene = 0, cams = 0, desc = 0, p = 0;
  if (files.disc_file("IrRdMap.dat", bytes) && map.load(std::move(bytes)) && map.root("ScItrAllstar_scene_data", &scene) &&
      map.pointer(scene + 4, &cams) && map.pointer(cams, &desc)) {
    if (map.pointer(desc + 0x18, &p)) for (int k = 0; k < 3; ++k) eye[k] = f(map, p + 4 + 4 * (uint32_t)k);
    if (map.pointer(desc + 0x1C, &p)) for (int k = 0; k < 3; ++k) interest[k] = f(map, p + 4 + 4 * (uint32_t)k);
    near_z = f(map, desc + 0x28); far_z = f(map, desc + 0x2C);
    fov = f(map, desc + 0x30); aspect = f(map, desc + 0x34);
    if (!(fov > 1 && fov < 170)) fov = 20;
    if (!(aspect > 0.1f && aspect < 10)) aspect = 1.216667f;
    if (!(near_z > 0 && far_z > near_z)) { near_z = 1; far_z = 5000; }
  }
  // The lights and the two places: IrAls's scene; its model's joints 4 and 5, where its animation
  // (the slide in) leaves them.
  bytes.clear();
  Archive als;
  if (files.disc_file("IrAls.dat", bytes) && als.load(std::move(bytes))) {
    load_scene_lights(als, "ScItrAllstar_scene_data", lights);
    uint32_t models = 0, model = 0, joint = 0, anims = 0, anim = 0;
    if (als.root("ScItrAllstar_scene_data", &scene) && als.pointer(scene, &models) && als.pointer(models, &model) && als.pointer(model, &joint)) {
      if (!(als.pointer(model + 4, &anims) && als.pointer(anims, &anim))) anim = 0;
      // Joints and animation joints side by side, depth first.
      struct Node { uint32_t joint, anim; };
      std::vector<Node> order;
      std::function<void(uint32_t, uint32_t, int)> walk = [&](uint32_t j, uint32_t a, int depth) {
        for (int guard = 0; guard < 256 && order.size() < 64 && depth < 32; ++guard) {
          order.push_back({j, a});
          uint32_t jc = 0, ac = 0, jn = 0, an = 0;
          if (als.pointer(j + 8, &jc)) walk(jc, a && als.pointer(a, &ac) ? ac : 0, depth + 1);
          if (!als.pointer(j + 0x0C, &jn)) break;
          j = jn;
          a = a && als.pointer(a + 4, &an) ? an : 0;
        }
      };
      walk(joint, anim, 0);
      for (int side = 0; side < 2; ++side) {
        const size_t k = 4 + (size_t)side;
        if (k >= order.size()) continue;
        for (int c = 0; c < 3; ++c) anchor_[side][c] = f(als, order[k].joint + 0x2C + 4 * (uint32_t)c);
        uint32_t aobj = 0, fobj = 0, data = 0;
        if (!order[k].anim || !als.pointer(order[k].anim + 8, &aobj)) continue;
        const float end = f(als, aobj + 4);
        for (bool more = als.pointer(aobj + 8, &fobj); more; more = als.pointer(fobj, &fobj)) {
          uint32_t length = 0;
          als.u32(fobj + 4, &length);
          const float start = f(als, fobj + 8);
          const uint8_t* h = als.bytes(fobj + 0x0C, 3);
          if (!h || h[0] < 5 || h[0] > 7 || !als.pointer(fobj + 0x10, &data)) continue;
          const uint8_t* b = als.bytes(data, length);
          if (b) anchor_[side][h[0] - 5] = evaluate_track(b, length, (int16_t)start, h[1], h[2], std::max(0.0f, end));
        }
      }
    }
  }
  // The placement table.
  bytes.clear();
  Archive ez;
  uint32_t t = 0;
  if (files.disc_file("GmIntEz.dat", bytes) && ez.load(std::move(bytes)) && ez.root("gmIntroEasyTable", &t) && ez.bytes(t, 0x6C + 28 * 0x1C)) {
    table_ = true;
    slot_x_ = f(ez, t + 0x00);                 // x00[0].vals[0]: one opponent
    slot_y_ = f(ez, t + 0x18 + 0x0C);          // x18[1].vals[0]
    slot_scale_ = f(ez, t + 0x3C + 0x0C);      // x3C[1].vals[0]
    for (uint32_t c = 0; c < 28; ++c) {
      const uint32_t e = t + 0x6C + 0x1C * c;
      chars_[c].x = f(ez, e); chars_[c].y = f(ez, e + 4);
      for (uint32_t k = 0; k < 3; ++k) chars_[c].scale[k] = f(ez, e + 8 + 4 * k);
    }
  }
  return true;
}

void VersusScene::side_point(int side, float out[3]) const {
  const int s = side == 1 ? 1 : 0;
  out[0] = anchor_[s][0] + (s == 0 ? -slot_x_ : slot_x_);
  out[1] = anchor_[s][1] + slot_y_;
  out[2] = anchor_[s][2];
}

void VersusScene::place(int side, int character, float pos[3], float scale[3], float own_scale) const {
  // fn_8018325C (left) and fn_80184138 (right): the anchor's translation plus the character's and
  // the slot's offsets (mirrored on the right); the character's scale times the slot's.
  const int s = side == 1 ? 1 : 0;
  Char c = character >= 0 && character < 28 ? chars_[character] : Char{};
  if (!table_) for (float& k : c.scale) k = own_scale * 1.2f;   // no table read: about the size it gives Fox
  side_point(s, pos);
  pos[0] += s == 0 ? c.x : -c.x;
  pos[1] += c.y;
  for (int k = 0; k < 3; ++k) scale[k] = c.scale[k] * slot_scale_;
}

bool FighterModel::pose_intro(float frame, int side) {
  const FigaTree& t = intro_[side == 1 && intro_[1].loaded() ? 1 : 0];
  if (!t.loaded()) return false;
  model_.reset_pose();
  // Played once, then held (as the versus screen does).
  t.apply(std::clamp(frame, 0.0f, std::max(0.0f, t.frames() - 1.0f)), model_.pose());
  place(x_, y_, facing_);
  return true;
}

int FighterModel::anim_id_of(int state) const {
  if (!files_.dol_read || state < 0) return -1;
  uint32_t entry = 0;
  if (state < kCommonStateCount) {
    entry = kCommonStates + 0x20u * (uint32_t)state;
  } else {
    uint8_t p[4];
    if (!files_.dol_read(kCharacterStates + 4u * (uint32_t)kind_, p, 4)) return -1;
    const uint32_t table = be32(p);
    if (!table) return -1;
    entry = table + 0x20u * (uint32_t)(state - kCommonStateCount);
  }
  uint8_t id[4];
  if (!files_.dol_read(entry, id, 4)) return -1;
  return (int)be32(id);
}

// A motion of Nana's whose entry has no animation loaded (its x14: none in her own file) is played
// from Popo's entry (ftData_80085FD4).
bool FighterModel::borrowed(int anim_id) const {
  uint32_t size = 0;
  if (!lead_table_ || anim_id < 0) return false;
  return !data_.u32(anim_table_ + 0x18u * (uint32_t)anim_id + 8, &size) || size == 0;
}

const FigaTree* FighterModel::animation(int anim_id) {
  if (anim_id < 0 || !anim_table_) return nullptr;
  auto it = anims_.find(anim_id);
  if (it != anims_.end()) return it->second.get();
  auto tree = std::make_unique<FigaTree>();
  uint32_t offset = 0, size = 0;
  const uint32_t e = anim_table_ + 0x18u * (uint32_t)anim_id;
  if (borrowed(anim_id)) {
    const uint32_t l = lead_table_ + 0x18u * (uint32_t)anim_id;
    if (lead_data_.u32(l + 4, &offset) && lead_data_.u32(l + 8, &size) && size && (uint64_t)offset + size <= lead_aj_.size())
      tree->load(std::vector<uint8_t>(lead_aj_.begin() + offset, lead_aj_.begin() + offset + size));
  } else if (data_.u32(e + 4, &offset) && data_.u32(e + 8, &size) && size && (uint64_t)offset + size <= aj_.size())
    tree->load(std::vector<uint8_t>(aj_.begin() + offset, aj_.begin() + offset + size));
  const FigaTree* out = tree->loaded() ? tree.get() : nullptr;
  anims_[anim_id] = std::move(tree);
  return out;
}

bool FighterModel::pose_results(float frame) {
  if (!results_.loaded()) return false;
  model_.reset_pose();
  const float n = std::max(1.0f, results_.frames());
  results_.apply(std::fmod(std::max(0.0f, frame), n), model_.pose());
  place(x_, y_, facing_);
  return true;
}

const FigaTree* FighterModel::win(int which) {
  if (!wins_tried_ && files_.disc_file && character_ >= 0) {
    wins_tried_ = true;
    static const uint32_t slot[4] = {0, 2, 5, 7};   // Win1, Win2, Win3, Selected in ftData +0x14's list
    const std::string name = std::string("GmRstM") + file_code(character_);
    std::vector<uint8_t> file;
    uint32_t ft = 0, list = 0;
    if ((files_.disc_file((name + ".usd").c_str(), file) || files_.disc_file((name + ".dat").c_str(), file)) &&
        data_.root_at(0, &ft) && data_.pointer(ft + 0x14, &list))
      for (int i = 0; i < 4; ++i) {   // each an archive of its own, its place counted from the file's data
        uint32_t at = 0, size = 0;
        if (data_.u32(list + 0x18 * slot[i] + 4, &at) && data_.u32(list + 0x18 * slot[i] + 8, &size) && size && (uint64_t)at + size + 0x20 <= file.size())
          wins_[i].load(std::vector<uint8_t>(file.begin() + 0x20 + at, file.begin() + 0x20 + at + size));
      }
  }
  return which >= 1 && which <= 4 && wins_[which - 1].loaded() ? &wins_[which - 1] : nullptr;
}

float FighterModel::win_frames(int which) { const FigaTree* t = win(which); return t ? t->frames() : 0.0f; }

bool FighterModel::pose_win(int which, float frame) {
  const FigaTree* t = win(which);
  if (!t) return false;
  model_.reset_pose();
  t->apply(std::clamp(frame, 0.0f, std::max(0.0f, t->frames() - 1.0f)), model_.pose());
  place(x_, y_, facing_);
  return true;
}

bool FighterModel::pose_action(int state, float frame) {
  const FigaTree* t = animation(anim_id_of(state));
  model_.reset_pose();
  if (t) apply_tree(*t, frame, thrown_state(state), motion_moves_fighter(anim_id_of(state)));
  place(x_, y_, facing_);
  return t != nullptr;
}

// A tree of this skeleton's joints, or (`shared`: the thrown animations, ThrownF/B/Hi/Lw/LwWomen)
// of the common parts, one node a Fighter_Part, played through the part table. With `moves_fighter`
// (the motion's flag, Fighter x594_b0) TransN's movement is the fighter's own (ftAnim_8006E054 takes
// it off the joint: it is in the replay's position); without it the joint keeps it, and the body
// moves over where the fighter stands (Marth's forward smash, Peach's jab and turnip pull).
// A thrown fighter's XRotN is held by a constraint to its thrower's TransN2 (ftCo_800DB368,
// lb_8000C1C0) and its position follows from there (ftCo_800DE508), so the joint stays where the
// model has it over the fighter's position, whatever the animation's track says.
void FighterModel::apply_tree(const FigaTree& t, float frame, bool shared, bool moves_fighter) {
  auto& pose = model_.pose();
  // (A tree of the common parts has one node a part: fewer than most skeletons' joints, more than Kirby's.)
  if (shared && t.nodes() != pose.size() && t.nodes() <= parts_.size()) {
    const int xrot = common_bone(2);
    HsdModel::Srt held{};
    const bool hold = xrot > 0 && (size_t)xrot < pose.size();
    if (hold) held = pose[(size_t)xrot];
    // (Their motions are the common kind's, 0x21, not the fighter's: ftAnim_8006F954 plays them
    // through ftAnim_8006F628, where only the flags_b3 parts take their translation tracks.)
    std::vector<int> whole;
    for (int part : {0, 1, 2, 3, 4, 0x34}) whole.push_back(common_bone(part));
    t.apply_mapped(std::max(0.0f, frame), pose, parts_, moves_fighter ? common_bone(1) : -1, &whole);
    if (hold) std::memcpy(pose[(size_t)xrot].pos, held.pos, sizeof held.pos);
  } else {
    t.apply(std::max(0.0f, frame), pose, moves_fighter ? std::max(1, common_bone(1)) : -1);   // TransN, by the part table
  }
}

// A slot of ftData +0x1C that is really there: the table is as long as the fighter has slots (two
// to five) and ends with an empty one, so a slot counts when the ones before it do, its first
// joint and its joint list are the skeleton's, and it has poses.
std::vector<int> FighterModel::part_joints(int slot) const {
  std::vector<int> out;
  uint32_t ft = 0, slots = 0, entry = 0, list = 0;
  if (!has_part_anims(slot) || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x1C, &slots) || !data_.pointer(slots + 4u * (uint32_t)slot, &entry) ||
      !data_.pointer(entry + 4, &list))
    return out;
  const uint8_t* b = data_.bytes(entry, 4);
  const size_t n = b ? (size_t)(b[2] << 8 | b[3]) : 0;
  const uint8_t* joints = n ? data_.bytes(list, (uint32_t)n) : nullptr;
  for (size_t k = 0; joints && k < n; ++k) out.push_back(joints[k]);
  return out;
}

bool FighterModel::has_part_anims(int slot) const {
  uint32_t ft = 0, slots = 0;
  if (slot < 0 || slot > 4 || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x1C, &slots)) return false;
  const size_t count = model_.joints().size();
  for (int s = 0; s <= slot; ++s) {
    uint32_t entry = 0, list = 0, anims = 0, anim = 0;
    if (!data_.pointer(slots + 4u * (uint32_t)s, &entry)) return false;
    const uint8_t* b = data_.bytes(entry, 4);
    if (!b) return false;
    const size_t first = (size_t)(b[0] << 8 | b[1]), n = (size_t)(b[2] << 8 | b[3]);
    if (first == 0 || first >= count || n == 0 || n > 64 || !data_.pointer(entry + 4, &list)) return false;
    const uint8_t* joints = data_.bytes(list, (uint32_t)n);
    if (!joints) return false;
    for (size_t k = 0; k < n; ++k) if (joints[k] >= count) return false;
    if (s == slot && (!data_.pointer(entry + 8, &anims) || !data_.pointer(anims, &anim))) return false;
  }
  return true;
}

// A timed pose (ftAnim_ApplyPartAnim with a time) comes on a frame at a time (ftAnim_800707B0): its
// count goes up by rate = the pose's length / time, and the joints move toward the pose by
// rate / (rate + time - count), all the way once the count reaches the time. The move is
// lb_8000C490, which leaves the joint's rotation a quaternion; the next frame reads those numbers
// back as angles (the joint's quaternion flag does not last the frame), so from the second frame
// on the turn left is about halved as well. The state logs show exactly that (the Ice Climbers'
// faces: 0.698, 0.628, 0.275, 0.120 ... where a plain blend would give 0.698, 0.628, 0.558).
bool FighterModel::pose_part_anim(int slot, int index, float time, int ticks) {
  uint32_t ft = 0, slots = 0, entry = 0, anims = 0, anim = 0;
  if (index < 0 || index > 15 || !has_part_anims(slot) || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x1C, &slots) ||
      !data_.pointer(slots + 4u * (uint32_t)slot, &entry) || !data_.pointer(entry + 8, &anims) || !data_.pointer(anims + 4u * (uint32_t)index, &anim))
    return false;
  const uint8_t* b = data_.bytes(entry, 2);
  const size_t first = b ? (size_t)(b[0] << 8 | b[1]) : 0;
  if (first == 0 || first >= model_.joints().size()) return false;
  const float rate = time > 0.0f ? part_anim_length(slot, index) / time : 0.0f;
  if (!(time > 0.0f) || !(rate > 0.0f) || (float)ticks * rate >= time) {
    apply_anim_joint(data_, anim, 0.0f, model_, false, first, false);
    return true;
  }
  const std::vector<HsdModel::Srt> before = model_.pose();
  apply_anim_joint(data_, anim, 0.0f, model_, false, first, false);
  auto& pose = model_.pose();
  for (size_t j = first; j < pose.size() && j < before.size(); ++j) {
    const HsdModel::Srt target = pose[j];
    HsdModel::Srt cur = before[j];
    if (std::memcmp(&target, &cur, sizeof cur) == 0) continue;
    float count = 0.0f;
    bool angles = true;   // the rotation shown is `cur.rot` as angles (else `shown`)
    Quat shown{};
    for (int k = 0; k < ticks; ++k) {
      count += rate;
      const float w = rate / (rate + (time - count)), u = 1.0f - w;
      for (int c = 0; c < 3; ++c) { cur.pos[c] = target.pos[c] * w + cur.pos[c] * u; cur.scale[c] = target.scale[c] * w + cur.scale[c] * u; }
      if (std::fabs(target.rot[0] - cur.rot[0]) <= 1e-4f && std::fabs(target.rot[1] - cur.rot[1]) <= 1e-4f && std::fabs(target.rot[2] - cur.rot[2]) <= 1e-4f) {
        std::memcpy(cur.rot, target.rot, sizeof cur.rot);
        angles = true;
        continue;
      }
      const Quat qa = to_quat(target.rot);
      Quat qb = to_quat(cur.rot);
      const float sum = (qa.x + qb.x) * (qa.x + qb.x) + (qa.y + qb.y) * (qa.y + qb.y) + (qa.z + qb.z) * (qa.z + qb.z) + (qa.w + qb.w) * (qa.w + qb.w);
      const float dif = (qa.x - qb.x) * (qa.x - qb.x) + (qa.y - qb.y) * (qa.y - qb.y) + (qa.z - qb.z) * (qa.z - qb.z) + (qa.w - qb.w) * (qa.w - qb.w);
      if (dif > sum) qb = {-qb.x, -qb.y, -qb.z, -qb.w};
      shown = slerp(qa, qb, u);
      angles = false;
      cur.rot[0] = shown.x; cur.rot[1] = shown.y; cur.rot[2] = shown.z;   // read back as angles the next frame
    }
    if (!angles) to_euler(shown, cur.rot);
    pose[j] = cur;
  }
  return true;
}

float FighterModel::part_anim_length(int slot, int index) const {
  uint32_t ft = 0, slots = 0, entry = 0, anims = 0, anim = 0;
  if (index < 0 || index > 15 || !has_part_anims(slot) || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x1C, &slots) ||
      !data_.pointer(slots + 4u * (uint32_t)slot, &entry) || !data_.pointer(entry + 8, &anims) || !data_.pointer(anims + 4u * (uint32_t)index, &anim))
    return 0.0f;
  // The first joint of the tree that is animated (lb_8000BECC), child first, then the next.
  uint32_t stack[64];
  int sp = 0;
  stack[sp++] = anim;
  for (int guard = 0; guard < 512 && sp > 0; ++guard) {
    const uint32_t at = stack[--sp];
    uint32_t desc = 0, child = 0, next = 0, w = 0;
    if (data_.pointer(at + 8, &desc)) { float f = 0.0f; if (data_.u32(desc + 4, &w)) std::memcpy(&f, &w, 4); return f; }
    if (data_.pointer(at + 4, &next) && sp < 63) stack[sp++] = next;
    if (data_.pointer(at, &child) && sp < 63) stack[sp++] = child;
  }
  return 0.0f;
}

void FighterModel::reset_visibility() {
  for (HsdModel::Joint& j : model_.joints()) j.hidden = (j.flags & 0x10u) != 0;   // JOBJ_HIDDEN, as loaded
}

bool FighterModel::motion_has_visibility(int anim_id) {
  const FigaTree* t = animation(anim_id);
  return t && t->has_visibility();
}

void FighterModel::motion_visibility(int anim_id, float frame) {
  auto& joints = model_.joints();
  const FigaTree* t = animation(anim_id);
  if (!t || !t->has_visibility()) return;
  const float n = t->frames();
  t->apply_visibility(n > 0.0f && motion_loops(anim_id) ? std::fmod(std::max(0.0f, frame), n) : std::max(0.0f, frame), joints);
}

int FighterModel::motion_handover_joint(int anim_id) const {
  uint32_t ft = 0, table = 0;
  if (anim_id < 0 || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x0C, &table)) return -1;
  const uint8_t* b = data_.bytes(table + 0x18u * (uint32_t)anim_id + 0x10u, 4);
  if (!b) return -1;
  const int bone = ((b[2] << 8 | b[3]) >> 6) & 7;
  if (bone == 0) return -1;
  const int j = bone_joint(bone);   // (a bone of the skeleton, fp->parts[bone]: not a common part)
  return j > 0 && (size_t)j < model_.joints().size() ? j : -1;
}

bool FighterModel::motion_moves_fighter(int anim_id) const {
  uint32_t ft = 0, table = 0;
  if (anim_id < 0 || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x0C, &table)) return true;
  const uint8_t* b = data_.bytes(table + 0x18u * (uint32_t)anim_id + 0x10u, 1);
  return !b || (b[0] & 0x80u);
}

bool FighterModel::pose_action_from(FighterModel& owner, int state, float frame) {
  const FigaTree* t = owner.animation(owner.anim_id_of(state));
  model_.reset_pose();
  // The motion's flags are the thrower's (Fighter_ChangeMotionState takes them from the anim
  // owner's x24): whether TransN's movement stays on the joint is its flag x594_b0, set on most
  // fighters' ThrownF/B/Hi/LwWomen but not on ThrownLw, Nana's, or the carried ones.
  if (t) apply_tree(*t, frame, thrown_state(state), owner.motion_moves_fighter(owner.anim_id_of(state)));
  place(x_, y_, facing_);
  return t != nullptr;
}

void FighterModel::blend(const HsdModel::Srt& a, const HsdModel::Srt& b, float t, HsdModel::Srt& out) { mix(a, b, t, out); }

float FighterModel::motion_blend(int anim_id) const {
  uint32_t ft = 0, table = 0;
  if (anim_id < 0 || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x10, &table)) return 0.0f;
  const uint8_t* b = data_.bytes(table + 2u * (uint32_t)anim_id, 1);
  return b ? (float)b[0] : 0.0f;
}

bool FighterModel::motion_loops(int anim_id) const {
  uint32_t ft = 0, table = 0;
  if (anim_id < 0 || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x0C, &table)) return false;
  // (the entry the animation comes from: ftAnim_8006EDD0 reads the loop flag through ftData_80085FD4)
  const uint8_t* b = borrowed(anim_id) ? lead_data_.bytes(lead_table_ + 0x18u * (uint32_t)anim_id + 0x10u, 1)
                                       : data_.bytes(table + 0x18u * (uint32_t)anim_id + 0x10u, 1);
  return b && (b[0] & 0x40u);
}

void FighterModel::blend_from(const std::vector<HsdModel::Srt>& from, float t, int motion) {
  auto& pose = model_.pose();
  if (from.size() != pose.size() || t >= 1.0f) return;
  for (size_t j = 1; j < pose.size(); ++j) {
    if (copied_joint((int)j) || dynamics_.is_dynamic((int)j, motion)) continue;
    mix(pose[j], from[j], t, pose[j]);
  }
}

void FighterModel::blend_motion(int anim_id, float frame, float w) {
  const FigaTree* t = animation(anim_id);
  if (!t || w <= 0.0f) return;
  std::vector<HsdModel::Srt> shown = model_.pose();
  model_.reset_pose();
  const float n = t->frames();
  apply_tree(*t, n > 0.0f ? std::fmod(std::max(0.0f, frame), n) : frame, false, motion_moves_fighter(anim_id));   // looped (its x10_b1)
  std::vector<HsdModel::Srt> other = model_.pose();
  for (size_t j = 1; j < shown.size() && j < other.size(); ++j) {
    if (copied_joint((int)j) || w >= 1.0f) shown[j] = other[j];
    else mix(other[j], shown[j], w, shown[j]);
  }
  model_.pose() = shown;
  place(x_, y_, facing_);
}

bool FighterModel::pose_anim(int anim_id, float frame) {
  const FigaTree* t = animation(anim_id);
  model_.reset_pose();
  if (t) {
    const float n = t->frames();
    apply_tree(*t, n > 0.0f ? std::fmod(std::max(0.0f, frame), n) : frame, false, motion_moves_fighter(anim_id));
  }
  place(x_, y_, facing_);
  return t != nullptr;
}

void FighterModel::mix_anim(int anim_id, float frame, float w, int motion) {
  const FigaTree* t = animation(anim_id);
  if (!t || w == 0.0f) return;
  std::vector<HsdModel::Srt> shown = model_.pose();
  pose_anim(anim_id, frame);
  std::vector<HsdModel::Srt> other = model_.pose();
  const int keep = common_bone(0x35);
  lean_raw_.assign(shown.size(), std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f});
  for (size_t j = 1; j < shown.size() && j < other.size(); ++j) {
    if (dynamics_.is_dynamic((int)j, motion)) continue;
    float raw[3];
    if (copied_joint((int)j) || w >= 1.0f) { shown[j] = other[j]; std::memcpy(raw, other[j].rot, sizeof raw); }
    else mix(other[j], shown[j], w, shown[j], raw);
    lean_raw_[j] = {raw[0], raw[1], raw[2], 1.0f};
  }
  model_.pose() = shown;
  place(x_, y_, facing_);
}

void FighterModel::lean_stale(int anim_id, int32_t frame) {
  auto& pose = model_.pose();
  lean_shift(frame);
  if (lean_before_frame_ != frame - 1 || lean_before_.size() != pose.size()) return;
  const FigaTree* t = animation(anim_id);
  if (!t) return;
  for (size_t j = 1; j < pose.size(); ++j) {
    if (lean_before_[j][3] == 0.0f) continue;
    for (int c = 0; c < 3; ++c)
      if (!t->has_track(j, 1 + c)) pose[j].rot[c] = lean_before_[j][c];
  }
}

bool FighterModel::dol_floats(uint32_t address, float* out, int count) const {
  if (!files_.dol_read) return false;
  for (int i = 0; i < count; ++i) {
    uint8_t b[4];
    if (!files_.dol_read(address + 4u * (uint32_t)i, b, 4)) return false;
    const uint32_t w = be32(b);
    std::memcpy(&out[i], &w, 4);
    if (!std::isfinite(out[i])) return false;
  }
  return true;
}

float FighterModel::attribute(uint32_t offset, float fallback) const {
  uint32_t ft = 0, attrs = 0, w = 0;
  if (!data_.root_at(0, &ft) || !data_.pointer(ft, &attrs) || !data_.u32(attrs + offset, &w)) return fallback;
  float v;
  std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : fallback;
}

int FighterModel::own_int(uint32_t offset, int fallback) const {
  uint32_t ft = 0, own = 0, w = 0;
  if (!data_.root_at(0, &ft) || !data_.pointer(ft + 0x04, &own) || !data_.u32(own + offset, &w)) return fallback;
  return (int)w;
}

float FighterModel::own_value(uint32_t offset, float fallback) const {
  uint32_t ft = 0, own = 0, w = 0;
  if (!data_.root_at(0, &ft) || !data_.pointer(ft + 0x04, &own) || !data_.u32(own + offset, &w)) return fallback;
  float v;
  std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : fallback;
}

void FighterModel::pose_model() {
  model_.reset_pose();
  place(x_, y_, facing_);
}

void FighterModel::place_free(const float pos[3], float yaw) {
  auto& pose = model_.pose();
  if (pose.empty()) return;
  HsdModel::Srt& top = pose[0];
  std::memcpy(top.pos, pos, sizeof top.pos);
  top.rot[0] = top.rot[2] = 0.0f;
  top.rot[1] = yaw;
  model_.compute();
  attach_article();
  attach_worn();
}

void FighterModel::place_turned(float x, float y, float yaw) {
  turned_ = true;
  yaw_ = yaw;
  place(x, y, facing_);
}

void FighterModel::place_scene(const float pos[3], const float scale[3], float yaw) {
  scene_ = true;
  scene_yaw_ = yaw;
  std::memcpy(scene_pos_, pos, sizeof scene_pos_);
  std::memcpy(scene_scale_, scale, sizeof scene_scale_);
  place(pos[0], pos[1], facing_);
}

namespace {
struct V3 { float x = 0, y = 0, z = 0; };
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(V3 a) { return std::sqrt(dot(a, a)); }
V3 unit(V3 a) { const float n = length(a); return n > 1e-10f ? a * (1.0f / n) : a; }
float angle_between(V3 a, V3 b) { const float n = length(a) * length(b); return n > 1e-10f ? std::acos(std::clamp(dot(a, b) / n, -1.0f, 1.0f)) : 0.0f; }
V3 column(const Mtx34& m, int c) { return {m.m[0][c], m.m[1][c], m.m[2][c]}; }

// A joint turned by -`angle` about a direction of the world (fn_8002113C), its turn kept in the pose.
void turn_about(HsdModel& model, int j, V3 axis, float angle) {
  // Its own axes in the world, each parent's scale left out (fn_80020AEC).
  Mtx34 world;
  for (int k = j; k >= 0; k = model.joints()[(size_t)k].parent) {
    const int p = model.joints()[(size_t)k].parent;
    Mtx34 own = p >= 0 ? model.joints()[(size_t)p].world.inverse() * model.joints()[(size_t)k].world : model.joints()[(size_t)k].world;
    for (int c = 0; c < 3; ++c) { const V3 v = unit(column(own, c)); own.m[0][c] = v.x; own.m[1][c] = v.y; own.m[2][c] = v.z; }
    for (int r = 0; r < 3; ++r) own.m[r][3] = 0.0f;
    world = own * world;
  }
  const V3 a = unit({dot(column(world, 0), axis), dot(column(world, 1), axis), dot(column(world, 2), axis)});
  const float s = std::sin(-angle), c = std::cos(-angle), t = 1.0f - c;
  Mtx34 by;
  by.m[0][0] = t * a.x * a.x + c;       by.m[0][1] = t * a.x * a.y - s * a.z; by.m[0][2] = t * a.x * a.z + s * a.y;
  by.m[1][0] = t * a.x * a.y + s * a.z; by.m[1][1] = t * a.y * a.y + c;       by.m[1][2] = t * a.y * a.z - s * a.x;
  by.m[2][0] = t * a.x * a.z - s * a.y; by.m[2][1] = t * a.y * a.z + s * a.x; by.m[2][2] = t * a.z * a.z + c;
  float* rot = model.pose()[(size_t)j].rot;
  static constexpr float one[3] = {1, 1, 1}, zero[3] = {0, 0, 0};
  const Mtx34 m = Mtx34::srt(one, rot, zero) * by;
  const float flat = std::sqrt(m.m[0][0] * m.m[0][0] + m.m[1][0] * m.m[1][0]);   // HSD_QuatLib_8037EB28
  if (flat > 1e-5f) { rot[0] = std::atan2(m.m[2][1], m.m[2][2]); rot[2] = std::atan2(m.m[1][0], m.m[0][0]); }
  else { rot[0] = std::atan2(-m.m[1][2], m.m[1][1]); rot[2] = 0.0f; }
  rot[1] = std::atan2(-m.m[2][0], flat);
}
}  // namespace

// ft_80089B08: each leg's hip and knee turned so the sole meets the floor under it (fn_8008998C, lbBgFlash_80021410:
// two bones and the cosine rule), then the foot turned with the floor (lbBgFlash_80020E38). The game puts the joints' turns
// back after and only what is drawn keeps them: the pose is put back here too.
void FighterModel::plant_feet() {
  const std::vector<StageFloor>& floors = *floors_;
  uint32_t ft = 0, legs = 0;
  if (floor_ < 0 || (size_t)floor_ >= floors.size() || !data_.root_at(0, &ft) || !data_.pointer(ft + 0x58, &legs)) return;
  const uint8_t* d = data_.bytes(legs, 0x1C);
  if (!d) return;
  auto value = [&](int at) { const uint32_t w = (uint32_t)d[at] << 24 | (uint32_t)d[at + 1] << 16 | (uint32_t)d[at + 2] << 8 | d[at + 3]; float f; std::memcpy(&f, &w, 4); return f; };
  const float reach = scale_ * (value(0xC) + value(0x18));
  auto& joints = model_.joints();
  auto& pose = model_.pose();
  auto place_of = [&](int j) { return column(joints[(size_t)j].world, 3); };
  for (int side = 0; side < 2; ++side) {
    if (!(feet_ & (side ? 1u : 2u))) continue;
    const int hip = bone_joint(d[side]), knee = bone_joint(d[8 + side]), ankle = bone_joint(d[0x10 + side]);
    const int most = (int)std::min(joints.size(), pose.size());
    if (hip <= 0 || knee <= 0 || ankle <= 0 || hip >= most || knee >= most || ankle >= most) continue;
    V3 p0 = place_of(hip), p1 = place_of(knee);
    const V3 p2 = place_of(ankle);
    const V3 p3 = unit(p2 - p1) * reach + p1;   // the sole, straight on past the ankle
    V3 p4 = p3;
    // The floor there: along the lines joined to the one it stands on; past their end, the end's height.
    int line = floor_;
    float nx = 0.0f, ny = 0.0f, dy = 0.0f;
    for (int n = 0, way = 0; n < 64; ++n) {
      const StageFloor& l = floors[(size_t)line];
      const int next = p3.x < l.x0 && way <= 0 ? l.before : p3.x > l.x1 && way >= 0 ? l.after : -2;
      if (next >= 0 && (size_t)next < floors.size()) { way = p3.x < l.x0 ? -1 : 1; line = next; continue; }
      const bool off = next != -2 && (p3.x < l.x0 - 0.1f || p3.x > l.x1 + 0.1f);
      const float x = std::clamp(p3.x, l.x0, l.x1), w = l.x1 - l.x0;
      dy = (w > 0.0f ? (l.y1 - l.y0) * (x - l.x0) / w : 0.0f) + l.y0 + (off ? 0.0f : 0.0001f) - y_;
      const float len = std::sqrt((l.y1 - l.y0) * (l.y1 - l.y0) + w * w);
      if (!off && len > 0.0f) { nx = -(l.y1 - l.y0) / len; ny = w / len; }
      break;
    }
    const HsdModel::Srt was[3] = {pose[(size_t)hip], pose[(size_t)knee], pose[(size_t)ankle]};
    if (std::fabs(dy) >= 0.0002f) {   // (the game's 0.0001: the replay's height is rounded)
      const float dx = p3.x - x_;
      if (dx == 0.0f) dy = 0.0f;
      else if (dy / dx > 0.45f) dy = 0.45f * dx;
      else if (dy / dx < -0.45f) dy = -0.45f * dx;
      p4.y += dy;
      // All on the plane the knee bends in.
      const V3 axis = unit(column(joints[(size_t)knee].world, 2));
      const float plane = dot(axis, p1);
      p4 = p4 + axis * (plane - dot(axis, p4));
      p0 = p0 + axis * (plane - dot(axis, p0));
      const float hip_now = angle_between(p4 - p0, p1 - p0), knee_now = kHalfPi * 2.0f - angle_between(p2 - p1, p1 - p0);
      float c = length(p0 - p4);
      const float a = length(p0 - p1), b = length(p1 - p3);
      // Never quite straight: near its full length the reach eases toward it.
      const float most_c = 10.0f * (a + b) / 11.0f;
      if (c > most_c) c = 11.0f * most_c / 10.0f - most_c * std::pow(most_c / c, 10.0f) / 10.0f;
      if (a > 1e-4f && b > 1e-4f && c > 1e-4f) {
        const float at_hip = std::acos(std::clamp((a * a + c * c - b * b) / (2.0f * a * c), -1.0f, 1.0f));
        float at_knee = std::acos(std::clamp((a * a + b * b - c * c) / (2.0f * a * b), -1.0f, 1.0f));
        const float left = 3.1415927f - at_knee;
        if (left < 0.17453292f) at_knee = 2.9670597f + std::fabs(left) / 0.17453292f * (at_knee - 2.9670597f);
        turn_about(model_, hip, axis, at_hip - hip_now);
        model_.compute_below(hip);
        turn_about(model_, knee, axis, at_knee - knee_now);
        model_.compute_below(knee);
      }
    }
    if (nx != 0.0f || ny != 0.0f) {
      const V3 z = unit(column(joints[(size_t)ankle].world, 2));
      pose[(size_t)ankle].rot[2] += std::clamp(std::atan2(-nx * z.z, ny), -0.34906584f, 0.34906584f);
      model_.compute_below(ankle);
    }
    pose[(size_t)hip] = was[0]; pose[(size_t)knee] = was[1]; pose[(size_t)ankle] = was[2];
  }
}

void FighterModel::place(float x, float y, float facing) {
  x_ = x; y_ = y; facing_ = facing;
  auto& pose = model_.pose();
  if (!pose.empty()) {
    HsdModel::Srt& top = pose[0];
    if (scene_) {
      // The versus screen sets the top joint itself: its place and scale, facing 0 (the camera).
      // Flipped: the model is mirrored through x = 0, so it stands at -x to land where it should.
      std::memcpy(top.pos, scene_pos_, sizeof top.pos);
      if (flip_) top.pos[0] = -top.pos[0];
      top.rot[0] = top.rot[2] = 0;
      top.rot[1] = scene_yaw_;
      std::memcpy(top.scale, scene_scale_, sizeof top.scale);
    } else {
      top.pos[0] = x; top.pos[1] = y; top.pos[2] = depth_;
      top.rot[0] = turned_ ? 0.0f : lean_; top.rot[1] = turned_ ? yaw_ : kHalfPi * (facing < 0 ? -1.0f : 1.0f) + turn_; top.rot[2] = 0;
      top.scale[0] = top.scale[1] = top.scale[2] = scale_;
      if (depth_scale_ != 1.0f) top.scale[0] = depth_scale_;
      if (height_ >= 0.0f) top.scale[1] = height_;
      top.scale[1] *= squash_y_; top.scale[2] *= squash_z_;
    }
  }
  const bool mirror = scene_ && flip_;
  model_.set_mirrored(mirror);
  article_.set_mirrored(mirror);
  model_.compute();
  if (feet_ && !scene_) plant_feet();
  attach_article();
  attach_worn();
}

void FighterModel::turn_part_x(int part, float angle) {
  const int j = common_bone(part);
  auto& pose = model_.pose();
  if (j <= 0 || (size_t)j >= pose.size()) return;
  pose[(size_t)j].rot[0] = angle;
  place(x_, y_, facing_);
}

bool FighterModel::head(float out[3]) const {
  if (head_joint_ < 0 || (size_t)head_joint_ >= model_.joints().size()) return false;
  const Mtx34& m = model_.joints()[(size_t)head_joint_].world;
  for (int k = 0; k < 3; ++k) out[k] = m.m[k][3];
  return true;
}

void FighterModel::attach_article() {
  if (!article_.loaded() || hand_joint_ < 0 || article_joint_ < 0) return;
  // The item's own scale (its attributes' +0x60) at its root; the held joint takes the hand's place
  // and the hand's orientation (columns normalised, times its own scale).
  const float s[3] = {article_scale_, article_scale_, article_scale_}, zero[3] = {0, 0, 0};
  const Mtx34 root = Mtx34::srt(s, zero, zero);
  article_.reset_pose();
  article_.compute(root);
  const Mtx34& own = article_.joints()[(size_t)article_joint_].world;
  const Mtx34& hand = model_.joints()[(size_t)hand_joint_].world;
  Mtx34 pin;
  for (int k = 0; k < 3; ++k) {
    float hm = 0, om = 0;
    for (int r = 0; r < 3; ++r) { hm += hand.m[r][k] * hand.m[r][k]; om += own.m[r][k] * own.m[r][k]; }
    hm = std::sqrt(hm); om = std::sqrt(om);
    const float f = hm > 1e-10f ? om / hm : 0.0f;
    for (int r = 0; r < 3; ++r) pin.m[r][k] = hand.m[r][k] * f;
  }
  for (int r = 0; r < 3; ++r) pin.m[r][3] = hand.m[r][3];
  article_.compute_pinned(root, article_joint_, pin);
}

// ftPr_Init_8013C360: a second model in the costume's file, Ply<name><costume>Hat_TopN_joint (the first
// costume has none), its meshes for each detail in the fighter's second article (ftData +0x48: +4 how
// many models, +8 the table laid out as the fighter's own), and two swinging chains for the costumes
// ftCo_8009DC54 names (the third and the fourth: ftData +0x2C's chains 1-2 and 3-4).
void FighterModel::load_worn(Canvas& canvas, const char* suffix, int costume) {
  worn_ = HsdModel{};
  worn_dynamics_ = FighterDynamics{};
  worn_joint_ = -1;
  for (auto& m : worn_meshes_) m.clear();
  uint32_t joint = 0;
  const std::string root = std::string("Ply") + kCharacters[character_].demo + suffix + "Hat_TopN_joint";
  if (!costume_.root(root.c_str(), &joint)) return;
  // It takes the place of skeleton bone 6 (FtPart_LLegJA used as a bone: ftPr_Init_UnkMtxFunc0).
  const int on = bone_joint(6);
  if (on < 0 || (size_t)on >= model_.joints().size() || !worn_.load_at(canvas, costume_, joint, model_.base())) return;
  worn_joint_ = on;
  uint32_t ft = 0, items = 0, art = 0, models = 0, vis = 0;
  if (data_.root_at(0, &ft) && data_.pointer(ft + 0x48, &items) && data_.pointer(items + 4, &art) && data_.u32(art + 4, &models) && data_.pointer(art + 8, &vis))
    for (uint32_t which = 0; which < 2; ++which) {
      uint32_t lk = 0;
      if (!data_.pointer(vis + (uint32_t)std::max(costume, 0) * 16 + which * 4, &lk) && !data_.pointer(vis + which * 4, &lk)) continue;
      for (uint32_t m = 0; m < models && m < 12; ++m) {
        uint32_t count = 0, groups = 0;
        if (!data_.u32(lk + 8 * m, &count) || !data_.pointer(lk + 8 * m + 4, &groups)) continue;
        for (uint32_t g = 0; g < count && g < 16; ++g) {
          uint32_t k = 0, list = 0;
          if (!data_.u32(groups + 8 * g, &k) || !data_.pointer(groups + 8 * g + 4, &list)) continue;
          if (const uint8_t* idx = data_.bytes(list, k)) worn_meshes_[which].insert(worn_meshes_[which].end(), idx, idx + k);
        }
      }
      for (uint8_t i : worn_meshes_[which]) worn_.set_mesh_visible(i, which == 0);
    }
  if (costume == 2 || costume == 3) worn_dynamics_.load_worn(data_, worn_, costume == 2 ? 1 : 3, 2);
}

void FighterModel::attach_worn() {
  if (!worn_.loaded()) return;
  worn_.set_mirrored(scene_ && flip_);
  worn_.compute_pinned(Mtx34(), 0, model_.joints()[(size_t)worn_joint_].world);
}

void FighterModel::reset_worn() {
  if (!worn_.loaded()) return;
  worn_.reset_pose();
  attach_worn();
  worn_dynamics_.reset(worn_);
}

void FighterModel::step_worn(bool ground_check, const std::vector<StageFloor>& floors, const Wind& wind) {
  if (worn_.loaded() && worn_dynamics_.any()) worn_dynamics_.step(worn_, 0, ground_check, floors, wind, [&] { attach_worn(); });
}

void FighterModel::draw_worn(Canvas& canvas, const View3D& view) {
  if (!worn_.loaded()) return;
  worn_.set_color_overlay(&model_.color_overlay());
  worn_.draw(canvas, view);
}

// ftDrawCommon_80080E18: the outline's meshes, his own (the parts shown), then the outline's into the depth alone.
void FighterModel::draw_outlined(Canvas& canvas, const View3D& view) {
  const std::vector<bool> keep = model_.mesh_visibility();
  for (const auto& m : part_variants_) for (const auto& g : m) for (uint8_t i : g) model_.set_mesh_visible(i, false);
  for (size_t m = 0; m < outline_variants_.size(); ++m) {
    const int want = m < parts_shown_.size() ? parts_shown_[m] : -1;
    if (want >= 0 && (size_t)want < outline_variants_[m].size())
      for (uint8_t i : outline_variants_[m][(size_t)want]) model_.set_mesh_visible(i, true);
  }
  const std::vector<bool> line = model_.mesh_visibility();
  model_.set_layer(HsdModel::Layer::Outline, outline_rgba_);
  model_.draw(canvas, view);
  model_.set_layer(HsdModel::Layer::Body);
  model_.set_mesh_visibility(keep);
  model_.draw(canvas, view);
  model_.set_layer(HsdModel::Layer::OutlineDepth);
  model_.set_mesh_visibility(line);
  model_.draw(canvas, view);
  model_.set_layer(HsdModel::Layer::Body);
  model_.set_mesh_visibility(keep);
}

void FighterModel::draw(Canvas& canvas, const View3D& view, int side) {
  if (shake_[0] != 0.0f || shake_[1] != 0.0f) {
    View3D v = view;
    Mtx34 t;
    t.m[0][3] = shake_[0];
    t.m[1][3] = shake_[1];
    v.view = view.view * t;
    if (outlined()) draw_outlined(canvas, v); else model_.draw(canvas, v);
    draw_worn(canvas, v);
    if (side >= 0 && has_article(side)) article_.draw(canvas, v);
    return;
  }
  if (outlined()) draw_outlined(canvas, view); else model_.draw(canvas, view);
  draw_worn(canvas, view);
  if (side >= 0 && has_article(side)) article_.draw(canvas, view);
}

void FighterModel::set_texture_frames(const std::vector<float>& frames) {
  if (!costume_matanim_) return;
  for (size_t i = 0; i < costume_tobjs_.size() && i < frames.size(); ++i) {
    if (texture_frames_[i] == frames[i]) continue;
    texture_frames_[i] = frames[i];
    model_.apply_texture_animation_of(costume_, costume_matanim_, costume_tobjs_[i], frames[i]);
  }
}

bool FighterModel::damage_shift(int table, int index, float out[2]) const {
  static std::atomic<bool> tried{false};
  static std::vector<std::vector<std::array<float, 2>>> tables;
  if (!tried.load(std::memory_order_acquire)) {
    if (!files_.disc_file) return false;
    static std::mutex mx;
    std::lock_guard<std::mutex> lock(mx);
    if (!tried.load(std::memory_order_relaxed)) {
    std::vector<uint8_t> bytes;
    Archive a;
    uint32_t root = 0, list = 0;
    if (files_.disc_file("PlCo.dat", bytes) && a.load(std::move(bytes)) && a.root_at(0, &root) && a.pointer(root + 0x24, &list))
      for (int k = 0; k < 3; ++k) {
        uint32_t at = 0;
        const uint8_t* n = a.bytes(list + 8u * (uint32_t)k + 4u, 4);
        if (!n || !a.pointer(list + 8u * (uint32_t)k, &at)) break;
        const uint32_t count = be32(n);
        const uint8_t* v = count && count < 64 ? a.bytes(at, count * 8u) : nullptr;
        if (!v) break;
        std::vector<std::array<float, 2>> t;
        for (uint32_t i = 0; i < count; ++i) {
          float f[2];
          for (int c = 0; c < 2; ++c) { const uint32_t w = be32(v + 8 * i + 4 * c); std::memcpy(&f[c], &w, 4); }
          t.push_back({f[0], f[1]});
        }
        tables.push_back(std::move(t));
      }
    tried.store(true, std::memory_order_release);
    }
  }
  if (table < 0 || (size_t)table >= tables.size() || tables[(size_t)table].empty() || index < 0) return false;
  const auto& t = tables[(size_t)table];
  out[0] = t[(size_t)index % t.size()][0];
  out[1] = t[(size_t)index % t.size()][1];
  return true;
}

}  // namespace launcher
